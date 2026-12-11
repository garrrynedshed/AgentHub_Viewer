$ErrorActionPreference = 'Stop'
# The only folders the watcher reads: the ones the user connected in AgentHub. Nothing is read until there is one.
$connectionFile = Join-Path $PSScriptRoot 'connections.local.json'
function Read-ConnectedFolders {
  try { $list = (Get-Content -LiteralPath $connectionFile -Raw -Encoding UTF8 | ConvertFrom-Json).folders } catch { return @() }
  @($list | Where-Object { $_ -is [string] -and [IO.Path]::IsPathRooted($_) -and (Test-Path -LiteralPath $_ -PathType Container) } | ForEach-Object { $_.TrimEnd('\') })
}
# The connected folder a session ran in, or none.
function Find-Folder([string]$path, $folders) {
  foreach ($f in $folders) { if ($path -ieq $f -or $path.StartsWith($f + '\', [StringComparison]::OrdinalIgnoreCase)) { return $f } }
}
# Keep one writer for the office snapshot in this Windows session.
$created = $false
$watcherMutex = [Threading.Mutex]::new($false, 'Local\AgentHub_Watcher', [ref]$created)
if (!$created) { $watcherMutex.Dispose(); return }
$roleFile = Join-Path $PSScriptRoot 'session-roles.local.json'
$sessionRoles = if (Test-Path -LiteralPath $roleFile) { Get-Content -LiteralPath $roleFile -Raw -Encoding UTF8 | ConvertFrom-Json }
$cache = @{}
$events = @()
$claudeCache=@{}
$output = Join-Path $PSScriptRoot 'office-state.js'
function ShortText($value) { $s = ([string]$value -replace '\s+', ' ').Trim(); return $s.Substring(0,[Math]::Min(280,$s.Length)) }
. (Join-Path $PSScriptRoot 'read-management-dashboard.ps1')
# R11: each app's board files go into the snapshot as text, so -Depth 5 cannot cut nested notes.
$boardCache=@{}
function Read-Board([string]$projectPath) {
  $boardPath=Join-Path $projectPath 'board'
  if (!(Test-Path -LiteralPath $boardPath -PathType Container)) { return @{present=$false;files=@();problems=@()} }
  $files=@()
  $problems=@()
  $list=@(Get-ChildItem -LiteralPath (Join-Path $boardPath 'ideas') -Filter *.json -File -ErrorAction SilentlyContinue | Sort-Object Name)
  $pm=Get-Item -LiteralPath (Join-Path $boardPath 'pm-record.json') -ErrorAction SilentlyContinue
  foreach ($f in @($list) + @($pm | Where-Object {$_})) {
    # Only board/pm-record.json is the manager's record; posters can write in ideas/.
    $isPm=$pm -and $f.FullName -eq $pm.FullName
    if (!$isPm -and $f.Name -eq 'pm-record.json') { $problems+="ideas/pm-record.json is ignored: only board/pm-record.json is the manager's record"; continue }
    # The record only grows, so it gets a far higher cap than an idea.
    $cap=if ($isPm) {512KB} else {16KB}
    if ($f.Length -gt $cap) { $problems+="$($f.Name) is larger than $($cap/1KB) KB"; continue }
    $stamp=$f.LastWriteTimeUtc.Ticks
    if ($boardCache[$f.FullName].stamp -ne $stamp) {
      # An agent may be saving the file right now; it is read again on the next pass.
      try { $boardCache[$f.FullName]=@{stamp=$stamp;text=[IO.File]::ReadAllText($f.FullName)} } catch { $problems+="$($f.Name) could not be read"; continue }
    }
    $files+=@{name=$f.Name;pm=[bool]$isPm;text=$boardCache[$f.FullName].text}
  }
  @{present=$true;files=$files;problems=$problems}
}
function Read-Roster([string]$projectPath) {
  @(foreach ($x in @(@{tool='claude';dir='.claude/agents';filter='*.md'},@{tool='codex';dir='.codex/agents';filter='*.toml'})) {
    Get-ChildItem -LiteralPath (Join-Path $projectPath $x.dir) -Filter $x.filter -File -ErrorAction SilentlyContinue | Sort-Object Name |
      ForEach-Object { @{tool=$x.tool;role=$_.BaseName;file=($x.dir+'/'+$_.Name)} }
  })
}
# R12: the activity log must never stop the watcher.
try { . (Join-Path $PSScriptRoot 'activity-log.ps1') } catch {}
$alive=(Get-Item -LiteralPath $output -ErrorAction SilentlyContinue).LastWriteTimeUtc
$turns=[Collections.Generic.List[object]]::new()
$turnIds=[Collections.Generic.HashSet[string]]::new()
function Add-Turn([string]$session,[string]$id,$time) { if ($turnIds.Add($id)) { $turns.Add(@{session=$session;time=$time}) } }
# A workflow adds a result line to its journal when one of its helpers finishes.
$journals=@{}
function Read-FinishedHelpers([string]$folder) {
  if (!$journals[$folder]) { $journals[$folder]=@{offset=0;finished=@{}} }
  $journal=$journals[$folder]
  $file=[IO.FileInfo]::new("$folder\journal.jsonl")
  if ($file.Exists -and $file.Length -gt $journal.offset) {
    try {
      $stream=[IO.File]::Open($file.FullName,'Open','Read','ReadWrite')
      try { $stream.Position=$journal.offset; $chunk=[IO.StreamReader]::new($stream).ReadToEnd() } finally { $stream.Dispose() }
      $chunk=$chunk.Substring(0,$chunk.LastIndexOf("`n")+1)
      foreach ($line in $chunk.Split("`n")) {
        try { $r=$line | ConvertFrom-Json } catch { continue }
        if ($r.type -eq 'result' -and $r.agentId) { $journal.finished["agent-$($r.agentId)"]=$true }
      }
      $journal.offset+=[Text.Encoding]::UTF8.GetByteCount($chunk)
    } catch {}
  }
  $journal.finished
}
function Describe-Tool([string]$name) {
  switch -Regex ($name) {
    '(^|[._])(exec_command|Bash|PowerShell)$' { 'Running a command'; break }
    '(^|[._])(apply_patch|Edit|Write)$' { 'Editing files'; break }
    '(^|[._])(Read|Glob|Grep)$' { 'Inspecting files'; break }
    '(^|[._])(Agent|Task|spawn_agent|followup_task)$' { 'Delegating work'; break }
    '(^|[._])(wait_agent|wait_threads)$' { 'Waiting for other agents'; break }
    default { 'Using a tool' }
  }
}
function Read-SkillEvidence($payload) {
  $command=''
  if ($payload.name -match '(^|[.])exec_command$') {
    try { $command=($payload.arguments | ConvertFrom-Json).cmd } catch {}
  } elseif ($payload.type -eq 'custom_tool_call' -and $payload.name -eq 'exec') {
    $command=$payload.input
  }
  if (!$command) { return }
  # shortcut: recognize direct file reads, extend when additional tool formats appear in session logs.
  $pattern=@'
(?im)(?:^|[;{,\x60"'\n])\s*(?:Get-Content|cat|head|sed|type)\s+[^\r\n;\x60]*?[/\\](?<skill>[a-z0-9][a-z0-9_-]*)[/\\]SKILL\.md\b
'@
  foreach ($match in [regex]::Matches($command,$pattern.Trim())) {
    $source=[regex]::Match($match.Value,'(?i)[a-z]:[/\\][^"''\x60\r\n;]*[/\\]SKILL\.md$').Value
    @{name=$match.Groups['skill'].Value.ToLowerInvariant();source=$source}
  }
}
while ($true) {
  $folders = @(Read-ConnectedFolders)
  $root = if ($folders.Count) { $folders[0] } else { '' }
  # A session outside every folder is remembered as outside until the folders change.
  $folderKey = $folders -join '|'
  if ($folderKey -ne $lastFolders) { foreach ($key in @($cache.Keys)) { if (!$cache[$key]) { $cache.Remove($key) } }; $lastFolders = $folderKey }
  # Sessions from a folder the user disconnected leave the floor.
  foreach ($key in @($cache.Keys)) { if ($cache[$key] -and !(Find-Folder $cache[$key].agent.workspace $folders)) { $cache.Remove($key) } }
  foreach ($key in @($claudeCache.Keys)) { if ($claudeCache[$key].agent -and !(Find-Folder $claudeCache[$key].agent.workspace $folders)) { $claudeCache.Remove($key) } }
  $codexSessions = if ($folders.Count) { Get-ChildItem "$env:USERPROFILE\.codex\sessions" -Filter '*.jsonl' -File -Recurse -ErrorAction SilentlyContinue }
  foreach ($file in @($codexSessions)) {
    $key = $file.FullName
    if (!$cache.ContainsKey($key)) {
      try { $meta = (Get-Content -LiteralPath $key -TotalCount 1 -Encoding UTF8 | ConvertFrom-Json).payload } catch { continue }
      if (!$meta) { continue }
      $workspace=Find-Folder (([string]$meta.cwd -replace '^\\\\\?\\','').TrimEnd('\')) $folders
      if (!$workspace) { $cache[$key]=$false; continue }
      $spawn = $meta.source.subagent.thread_spawn
      $role = $meta.agent_role
      if (!$role) { $role = $spawn.agent_role }
      if (!$role -and $spawn.agent_path) { $role = ($spawn.agent_path.TrimEnd('/') -split '/')[-1] }
      if (!$role -and $spawn) { $role = 'Subagent' }
      if ($sessionRoles -and $sessionRoles.PSObject.Properties[[string]$meta.id]) {
        $role = $sessionRoles.PSObject.Properties[[string]$meta.id].Value
      }
      if (!$role) { $role = 'Project lead' }
      $name = $meta.agent_nickname
      if (!$name) { $name = $spawn.agent_nickname }
      if (!$name) { $name = $role }
      $cache[$key] = @{offset=0; start=$meta.timestamp; assignment=""; skillCalls=@{}; agent=@{provider='codex';workspace=$workspace;history=@();completed=0;stopped=0;lastResult="";id=$meta.id; role=$role; name=$name; task=''; action=''; active=$false; time=$meta.timestamp; parent=$spawn.parent_thread_id; skills=@();skillFiles=@()}}
    }
    $entry = $cache[$key]
    if (!$entry -or $entry.offset -ge $file.Length) { continue }
    $stream = [IO.File]::Open($key,'Open','Read','ReadWrite')
    try {
      $stream.Position = $entry.offset
      $reader = New-Object IO.StreamReader($stream)
      $chunk = $reader.ReadToEnd()
      $end = $chunk.LastIndexOf("`n")
      if ($end -lt 0) { continue }
      $chunk = $chunk.Substring(0,$end+1)
      $entry.offset += [Text.Encoding]::UTF8.GetByteCount($chunk)
      $a = $entry.agent
      foreach ($line in $chunk.Split("`n")) {
        if (!$line.Trim()) { continue }
        try { $r = $line | ConvertFrom-Json } catch { continue }
        $p = $r.payload
        $note = ''
        $peer = $null; $sharedTask = $null
        if ($r.type -eq 'response_item' -and $p.call_id -and $p.type -in @('custom_tool_call_output','function_call_output') -and $entry.skillCalls.ContainsKey($p.call_id)) {
          $result=if ($p.output -is [string]) {$p.output} else {($p.output | ForEach-Object {$_.text}) -join "`n"}
          $result=$result.Replace('\"','"').Replace('\r\n',"`n").Replace('\n',"`n")
          $succeeded=$result -match '(?i)(?:exit(?:ed with)? code\s*[:=]?\s*0\b|"exit_code"\s*:\s*0\b)'
          $failed=$result -match '(?i)(?:exit(?:ed with)? code\s*[:=]?\s*[1-9]|"exit_code"\s*:\s*[1-9]|cannot find path|no such file)'
          $reads=@($entry.skillCalls[$p.call_id] | Where-Object {
            ($succeeded -and !$failed) -or $result -match ('(?im)^\s*name:\s*["'']?'+[regex]::Escape($_.name)+'["'']?\s*$')
          })
          $a.skills=@(($a.skills + @($reads | ForEach-Object {$_.name})) | Sort-Object -Unique)
          $a.skillFiles=@(($a.skillFiles + @($reads | ForEach-Object {$_.source} | Where-Object {$_})) | Sort-Object -Unique)
          $entry.skillCalls.Remove($p.call_id)
        }
        if ($r.type -eq 'response_item' -and $p.name -match '(^|[.])request_user_input$' -and $p.arguments) {
          try {
            $inputArgs=$p.arguments | ConvertFrom-Json
            $questions=@($inputArgs.questions | ForEach-Object {$_.question})
            if ($questions.Count) { $a.request=@{id=$p.call_id;text=($questions -join " ");kind='question'} }
          } catch {}
        }
        if ($r.type -eq 'response_item' -and $p.type -eq 'function_call' -and $p.arguments -match 'require_escalated') {
          try {
            $approvalArgs=$p.arguments | ConvertFrom-Json
            if ($approvalArgs.sandbox_permissions -eq 'require_escalated') {
              $a.request=@{id=$p.call_id;text=($approvalArgs.justification + " " + $approvalArgs.cmd);kind='approval'}
            }
          } catch {}
        }
        if ($a.request -and (($p.type -match 'tool_call_output|function_call_output' -and $p.call_id -eq $a.request.id) -or $p.type -in @('turn_aborted','task_complete','task_started'))) { $a.Remove('request') }
        if ($r.type -eq 'event_msg') {
          switch ($p.type) {
            task_started { $entry.assignment=""; $a.task=""; $a.active=$true; $a.state='working'; $a.action=''; $a.skills=@(); $a.skillFiles=@(); $entry.skillCalls.Clear() }
            task_complete {
              # A forked thread starts with copies of its parent's turns, which began before the fork.
              try { if ($p.started_at -ge [DateTimeOffset]::Parse($entry.start,[cultureinfo]::InvariantCulture).ToUnixTimeSeconds()-2) { Add-Turn $a.id $p.turn_id $r.timestamp } } catch {}
              $text = $entry.assignment + " " + $p.last_agent_message
              $ids = @([regex]::Matches($text,'(?i)\bR\d+\b') | ForEach-Object {$_.Value.ToUpperInvariant()} | Select-Object -Unique)
              $a.history += @{time=$r.timestamp; task=$a.task; summary=(ShortText $p.last_agent_message); requirements=$ids}
              $a.completed++; $a.lastResult=ShortText $p.last_agent_message; $a.active=$false; $a.state='finished'; $a.action=$a.lastResult }
            turn_aborted { $a.stopped++; $a.active=$false; $a.state='stopped'; $a.action='' }
            user_message { if ($p.message -and $p.message -notmatch '^\s*<') { if (!$a.firstTask) {$a.firstTask=ShortText $p.message}; $entry.assignment=$p.message; $a.task=ShortText $p.message } }
            agent_message { if ($p.message) { $a.action=ShortText $p.message } }
          }
        } elseif ($r.type -eq 'response_item' -and $p.type -eq 'message') {
          $msg = ($p.content | ForEach-Object {$_.text}) -join ' '
          if ($p.role -eq 'user') {
            $invoked=[regex]::Matches($msg,'(?is)(?:^|\n)\s*<skill>\s*<name>([a-z0-9][a-z0-9_-]*)</name>\s*<path>([^<]*[/\\]SKILL\.md)</path>.*?</skill>')
            if ($invoked.Count) {
              $a.skills=@(($a.skills + @($invoked | ForEach-Object {$_.Groups[1].Value.ToLowerInvariant()})) | Sort-Object -Unique)
              $a.skillFiles=@(($a.skillFiles + @($invoked | ForEach-Object {$_.Groups[2].Value} | Where-Object {$_ -match '^[a-z]:[/\\]'})) | Sort-Object -Unique)
            }
          }
          if ($p.role -eq 'user' -and $msg -and $msg -notmatch '^\s*<') { if (!$a.firstTask) {$a.firstTask=ShortText $msg}; $entry.assignment=$msg; $a.task=ShortText $msg }
          if ($p.role -eq 'assistant' -and $msg) { $a.action=ShortText $msg }
        } elseif ($r.type -eq 'response_item' -and $p.type -in @('function_call','custom_tool_call')) {
          if ($p.call_id) {
            $skillReads=@(Read-SkillEvidence $p)
            if ($skillReads.Count) { $entry.skillCalls[$p.call_id]=$skillReads }
          }
          $a.action=Describe-Tool $p.name
          if ($p.name -match '(spawn_agent|send_message$|followup_task)') {
            try { $argsObj = $p.arguments | ConvertFrom-Json; $note = $a.name + ' · ' + $p.name + ' ' + (ShortText ($argsObj.target + ' ' + $argsObj.message)); $peer=$argsObj.target; $sharedTask=ShortText $argsObj.message; $a.handoff=$r.timestamp } catch {}
          }
        } elseif ($r.type -eq 'session_meta' -and $a.parent) { $peer=$a.parent; $note='Project lead delegated to ' + $a.name + ' (' + $a.role + ')' }
        $a.time=$r.timestamp
        if ($note) { $events += @{time=$r.timestamp;note=$note;actor=$a.id;peer=$peer;sharedTask=$sharedTask;delegation=($r.type -eq 'session_meta')} }
      }
    } finally { $stream.Dispose() }
  }
  $agents=@($cache.Values | Where-Object {$_} | ForEach-Object {$_.agent} | Sort-Object { $_.time } -Descending)
  $events=@($events | Sort-Object { $_.time } -Descending | Select-Object -First 30)
  foreach ($workspace in $folders) {
  $claudeRoot=Join-Path "$env:USERPROFILE\.claude\projects" ($workspace -replace '[^A-Za-z0-9]','-')
  $logs=@(Get-ChildItem -LiteralPath $claudeRoot -File -Filter '*.jsonl' -ErrorAction SilentlyContinue)
  $logs+=@(Get-ChildItem -LiteralPath $claudeRoot -Recurse -File -Filter '*.meta.json' -ErrorAction SilentlyContinue | ForEach-Object {
    Get-Item -LiteralPath ($_.FullName -replace '\.meta\.json$', '.jsonl') -ErrorAction SilentlyContinue
  })
  foreach ($info in $logs) {
    $log=$info.FullName
    $metaFile=Get-Item -LiteralPath ([IO.Path]::ChangeExtension($log,'.meta.json')) -ErrorAction SilentlyContinue
    $resulted=if ($metaFile) { (Read-FinishedHelpers $info.DirectoryName)[$info.BaseName] }
    $stamp="$($info.Length)-$($info.LastWriteTimeUtc.Ticks)-$($metaFile.LastWriteTimeUtc.Ticks)-$resulted"
    if ($claudeCache[$log].stamp -ne $stamp) {
      $m=$null
      if ($metaFile) {
        try { $m=Get-Content -LiteralPath $metaFile.FullName -Raw -Encoding UTF8 | ConvertFrom-Json } catch { continue }
      }
      $previous=$claudeCache[$log]
      $scan=$previous.scan
      if (!$scan -or $scan.offset -gt $info.Length) {
        $scan=@{offset=0;ids=@{};result='';request=$null;time=$info.LastWriteTimeUtc.ToString('o');task='';action='';state=''}
      }
      $ids=$scan.ids
      $result=$scan.result
      $request=$scan.request
      $time=$scan.time
      $task=$scan.task
      $action=$scan.action
      $state=$scan.state
      # Only consume complete UTF-8 lines while Claude can still be writing.
      try {
        $stream=[IO.File]::Open($log,'Open','Read','ReadWrite')
        try {
          $stream.Position=$scan.offset
          $reader=[IO.StreamReader]::new($stream,[Text.UTF8Encoding]::new($false),$false)
          $chunk=$reader.ReadToEnd()
        } finally { $stream.Dispose() }
      } catch { if ($previous.agent) { $agents+=$previous.agent }; continue }
      $end=$chunk.LastIndexOf("`n")
      $chunk=$chunk.Substring(0,$end+1)
      $offset=$scan.offset+[Text.Encoding]::UTF8.GetByteCount($chunk)
      $lines=$chunk.TrimStart([char]0xFEFF).Split("`n")
      foreach ($line in $lines) {
        try { $msg=$line | ConvertFrom-Json } catch { continue }
        if ($msg.type -notin @('user','assistant') -or $msg.isMeta) { continue }
        if ($msg.timestamp) { $time=$msg.timestamp }
        if ($msg.type -eq 'assistant' -and $msg.message.stop_reason -in @('end_turn','stop_sequence')) {
          $state='finished'; $request=$null
          # Claude Code writes an API error as a synthetic message; that is not a finished turn.
          if (!$metaFile -and $msg.message.model -ne '<synthetic>') { Add-Turn $info.BaseName $msg.message.id $msg.timestamp }
        }
        foreach ($part in @($msg.message.content)) {
          if ($part.type -eq 'tool_use') { $state='working'; $action=Describe-Tool $part.name }
          if ($part.type -eq 'tool_use' -and $part.name -eq 'AskUserQuestion') {
            $request=@{id=$part.id;text=(($part.input.questions | ForEach-Object {$_.question}) -join ' ');kind='question'}
          } elseif ($request -and $part.type -eq 'tool_result' -and $part.tool_use_id -eq $request.id) { $request=$null }
          $body=if ($part -is [string]) {$part} else {$part.text}
          if (!$body -or ($part -isnot [string] -and $part.type -ne 'text')) { continue }
          if ($msg.type -eq 'user') {
            if ($body -match '^\s*\[Request interrupted') { $state='stopped'; $request=$null; $action=''; continue }
            if ($body -match '^\s*<') { continue }
            $task=ShortText $body
            $state='working'; $request=$null; $action=''; $result=''
          } else {
            $result=ShortText $body
            $action=$result
            if ($state -ne 'finished') { $state='working' }
          }
          foreach ($hit in [regex]::Matches($body,'(?i)\bR\d+\b')) { $ids[$hit.Value.ToUpperInvariant()]=$true }
        }
      }
      $scan=@{offset=$offset;ids=$ids;result=$result;request=$request;time=$time;task=$task;action=$action;state=$state}
      if ($m.description) { $task=ShortText $m.description }
      if ($m.finished -or $resulted) {
        if ($state -ne 'stopped') { $state='finished' }
        $request=$null
      } elseif ($m -and $state -ne 'stopped') { $state='working' }
      if ($m -and $state -eq 'finished' -and $previous.agent.state -ne 'finished') { Add-Turn $info.BaseName "$($info.BaseName) $time" $time }
      if (!$m -and !$task) { $claudeCache[$log]=@{stamp=$stamp;scan=$scan}; continue }
      $history=@()
      if ($m -and $state -eq 'finished') { $history+=@{task=$task;summary=$result;time=$time;requirements=@($ids.Keys)} }
      $role=if ($m.agentType) {$m.agentType} else {'Project lead'}
      $parent=if ($m) {Split-Path ($log -replace '\\subagents\\.*$') -Leaf} else {$info.BaseName}
      $lastResult=if ($state -eq 'finished') {$result} else {''}
      if ($state -eq 'finished') { $action=$lastResult }
      $claudeCache[$log]=@{stamp=$stamp;scan=$scan;agent=@{provider='claude';state=$state;workspace=$workspace;request=$request;parentSession=$parent;name=(Get-Culture).TextInfo.ToTitleCase($role);role=$role;id=$info.BaseName;task=$task;active=($state -eq 'working');time=$time;action=$action;lastResult=$lastResult;completed=$(if ($m) {$history.Count} else {-1});stopped=$(if ($m) {[int]($state -eq 'stopped')} else {-1});history=$history;references=@($ids.Keys)}}
    }
    $a=$claudeCache[$log].agent
    # A helper with no result and no record for 15 minutes is no longer working.
    if ($metaFile -and $a.active -and ([DateTime]::UtcNow-$info.LastWriteTimeUtc).TotalMinutes -ge 15) { $a.active=$false; $a.state='' }
    if ($a) { $agents+=$a }
  }
  }
  $portfolio=@()
  foreach ($projectPath in $folders) {
  $requirements=@()
  $confidence=$null
  foreach ($line in Get-Content -Encoding UTF8 (Join-Path $projectPath 'project/requirements.md') -ErrorAction SilentlyContinue) {
    if ($line -match 'Project confidence:\s*(\d+)%') { $confidence=[int]$Matches[1] }
    if ($line -match '^\| R\d+ \|') {
      $c=$line.Trim('|').Split('|') | ForEach-Object {$_.Trim()}
      if ($c.Count -ge 10) { $requirements+=@{id=$c[0];title=$c[1];priority=$c[2];proven=($c[7] -eq '20');score=$c[9];remaining=@(if ($c[3] -ne '25') {'Clarify requirement'}; if ($c[4] -ne '20') {'Agree acceptance test'}; if ($c[5] -ne '25') {'Confirm feasibility'}; if ($c[6] -ne '10') {'Approve design'}; if ($c[7] -ne '20') {'Verify acceptance test'}; if ($c[8] -notmatch '^(none|-)$') {$c[8]})} }
    }
  }
  $deliveries=@()
  $section=$false
  foreach ($line in Get-Content -Encoding UTF8 (Join-Path $projectPath 'project/log.md') -ErrorAction SilentlyContinue) {
    if ($line -match '^## ') { $section=$line.Trim() -eq '## Deliveries' }
    if ($section -and $line -match '^\| \d{4}-') {
      $c=$line.Trim('|').Split('|') | ForEach-Object {$_.Trim()}
      $deliveries+=@{date=$c[0];title=$c[1];status=$c[-1]}
    }
  }
  $ledger=$null
  try { $ledger=Get-Content (Join-Path $projectPath 'dashboard/tasks.json') -Raw -Encoding UTF8 -ErrorAction Stop | ConvertFrom-Json } catch {}
  $portfolio+=@{path=$projectPath;requirements=$requirements;deliveries=$deliveries;confidence=$confidence;tasks=@($ledger.tasks | Where-Object {$_});hasLedger=($null -ne $ledger.tasks);board=(Read-Board $projectPath);roster=(Read-Roster $projectPath)}
  }
  # Management shows the first connected folder, if it keeps project/requirements.md or dashboard/tasks.json.
  $management=@{dashboard=$null;requirements=@();confidence=$null}
  $requirements=@(); $deliveries=@(); $confidence=$null
  if ($root) {
    $primary=$portfolio | Where-Object {$_.path -eq $root}
    $management=Read-ManagementDashboard $root
    $primary.requirements=$management.requirements
    $primary.confidence=$management.confidence
    if ($management.dashboard.scope) { $primary.tasks=$management.dashboard.tasks; $primary.hasLedger=$true }
    $requirements=$primary.requirements
    $deliveries=$primary.deliveries
    $confidence=$primary.confidence
  }
  $data=@{dashboard=$management.dashboard;portfolio=$portfolio;primaryWorkspace=$root;confidence=$confidence;requirements=$requirements;deliveries=$deliveries;agents=$agents;events=$events;updated=[DateTime]::UtcNow.ToString('o')} | ConvertTo-Json -Depth 5 -Compress
  # A page reading the snapshot can block the swap. Keep the old one and retry on the next pass.
  try {
    [IO.File]::WriteAllText("$output.tmp","window.officeSnapshot = $data;")
    if ([IO.File]::Exists($output)) { [IO.File]::Replace("$output.tmp",$output,"$output.previous"); [IO.File]::Delete("$output.previous") } else { [IO.File]::Move("$output.tmp",$output) }
  } catch {}
  try { Update-ActivityLog @{agents=$agents;portfolio=$portfolio} (Join-Path $PSScriptRoot 'activity-log.local.txt') ([DateTime]::UtcNow) $alive $turns } catch {}
  Start-Sleep -Seconds 2
}













