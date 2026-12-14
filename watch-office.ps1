# Use the configured project and this checkout, plus workspaces discovered in local sessions.
param([string]$Project = $env:AGENTHUB_PROJECT, [string[]]$Apps = @($PSScriptRoot))
if ([string]::IsNullOrWhiteSpace($Project)) { $Project = Join-Path (Split-Path -Parent $PSScriptRoot) 'SimulationDev_App' }
$ErrorActionPreference = 'Stop'
# One app is one folder, however a session spells it: letter case, slash direction or a slash at the end. The configured spelling is used.
# Compared by characters, as Windows does: language rules would make F:\Straße and F:\Strasse one app.
$spellings=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
function Unique-Paths($paths) { $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase); $paths | Where-Object { $seen.Add($_) } | Sort-Object }
function App-Path([string]$path) {
  $path=($path -replace '^\\\\\?\\','').TrimEnd('\','/')
  $key=$path.Replace('/','\')
  if (!$spellings.ContainsKey($key)) { $spellings[$key]=$path }
  $spellings[$key]
}
$root = App-Path (Resolve-Path $Project).Path
$Apps = @($Apps | ForEach-Object { App-Path $_ })
# Keep one writer for the office snapshot in this Windows session.
$created = $false
$watcherMutex = [Threading.Mutex]::new($false, 'Local\AgentHub_ViewPlatform_Watcher', [ref]$created)
if (!$created) { $watcherMutex.Dispose(); return }
$roleFile = Join-Path $PSScriptRoot 'session-roles.local.json'
$sessionRoles = if (Test-Path -LiteralPath $roleFile) { Get-Content -LiteralPath $roleFile -Raw -Encoding UTF8 | ConvertFrom-Json }
$cache = @{}
$events = @()
$claudeCache=@{}
$output = Join-Path $PSScriptRoot 'office-state.js'
. (Join-Path $PSScriptRoot 'hide-secrets.ps1')
# R20: keys are hidden before the text is cut, or part of one could be left.
function ShortText($value) { $s = ((Hide-Text ([string]$value)) -replace '\s+', ' ').Trim(); return $s.Substring(0,[Math]::Min(280,$s.Length)) }
. (Join-Path $PSScriptRoot 'read-management-dashboard.ps1')
. (Join-Path $PSScriptRoot 'read-delivery-records.ps1')
# R11: each app's board files go into the snapshot as text, so -Depth 5 cannot cut nested notes.
$boardCache=[Collections.Hashtable]::new([StringComparer]::OrdinalIgnoreCase)
function Read-Board([string]$projectPath) {
  $boardPath=Join-Path $projectPath 'board'
  if (!(Test-Path -LiteralPath $boardPath -PathType Container)) { return @{present=$false;files=@();problems=@();unreadable=@()} }
  $files=@()
  $problems=@()
  $unreadable=@()  # R15: record files that exist but could not be read
  $list=@(Get-ChildItem -LiteralPath (Join-Path $boardPath 'ideas') -Filter *.json -File -ErrorAction SilentlyContinue | Sort-Object Name)
  $pm=Get-Item -LiteralPath (Join-Path $boardPath 'pm-record.json') -ErrorAction SilentlyContinue
  foreach ($f in @($list) + @($pm | Where-Object {$_})) {
    # Only board/pm-record.json is the manager's record; posters can write in ideas/.
    $isPm=$pm -and $f.FullName -eq $pm.FullName
    if (!$isPm -and $f.Name -eq 'pm-record.json') { $problems+="ideas/pm-record.json is ignored: only board/pm-record.json is the manager's record"; continue }
    # The record only grows, so it gets a far higher cap than an idea.
    $cap=if ($isPm) {512KB} else {16KB}
    $rel=if ($isPm) {'board/pm-record.json'} else {"board/ideas/$($f.Name)"}
    if ($f.Length -gt $cap) { $problems+="$($f.Name) is larger than $($cap/1KB) KB"; $unreadable+="$rel (larger than $($cap/1KB) KB)"; continue }
    $stamp=$f.LastWriteTimeUtc.Ticks
    if ($boardCache[$f.FullName].stamp -ne $stamp) {
      # An agent may be saving the file right now; it is read again on the next pass.
      try { $boardCache[$f.FullName]=@{stamp=$stamp;text=[IO.File]::ReadAllText($f.FullName)} } catch { $problems+="$($f.Name) could not be read"; $unreadable+="$rel (could not be read)"; continue }
    }
    $files+=@{name=$f.Name;pm=[bool]$isPm;text=$boardCache[$f.FullName].text}
  }
  @{present=$true;files=$files;problems=$problems;unreadable=$unreadable}
}
function Read-Roster([string]$projectPath) {
  @(foreach ($x in @(@{tool='claude';dir='.claude/agents';filter='*.md'},@{tool='codex';dir='.codex/agents';filter='*.toml'})) {
    Get-ChildItem -LiteralPath (Join-Path $projectPath $x.dir) -Filter $x.filter -File -ErrorAction SilentlyContinue | Sort-Object Name |
      ForEach-Object { @{tool=$x.tool;role=$_.BaseName;file=($x.dir+'/'+$_.Name)} }
  })
}
. (Join-Path $PSScriptRoot 'github-status.ps1')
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
$gitChecks=[Collections.Hashtable]::new([StringComparer]::OrdinalIgnoreCase)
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
function Read-ReplyTime($value) {
  if ($value -is [datetime] -and $value.Kind -ne 'Unspecified') { return [DateTimeOffset]$value }
  if ($value -is [string] -and $value -match '^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(\.\d+)?(Z|[+-]\d\d:\d\d)$') {
    try { return [DateTimeOffset]::Parse($value,[cultureinfo]::InvariantCulture) } catch {}
  }
}

# Only the file cache holds turn and call IDs. Activity, message text and metadata never start a timer.
function Update-Reply($entry,$record,[DateTimeOffset]$now) {
  $p=$record.payload
  $id=$p.turn_id
  $event=$record.type -eq 'event_msg'
  $at=Read-ReplyTime $record.timestamp
  $last=$entry.lastRecord
  $ordered=$at -and $at -le $now -and $at -ge $last
  if ($ordered) { $entry.lastRecord=$at }
  if (($record.type -eq 'turn_context' -or ($event -and $p.type -eq 'task_started')) -and
      (($p.session_id -and ![string]::Equals($p.session_id,$entry.agent.id)) -or ($p.thread_id -and ![string]::Equals($p.thread_id,$entry.agent.id)))) {
    $entry.reply=$null
    return
  }
  if ($event -and $p.type -in 'task_complete','turn_aborted') {
    if ($id) { $entry.seen[$id]=$true }
    $entry.openTurn=$null
    $entry.reply=$null
    return
  }
  if ($event -and $p.type -eq 'task_started') {
    $entry.reply=$null
    if ($id -isnot [string] -or [string]::IsNullOrWhiteSpace($id) -or $entry.seen[$id]) { return }
    $entry.seen[$id]=$true
    # Keep the turn identity even if an unrelated completion invalidates its time.
    $entry.openTurn=$id
    # Require the source's Unix start second to agree with the envelope, including on replay.
    if (!$ordered -or !$entry.created -or $at -lt $entry.created -or $entry.agent.active -or
        [string]$p.started_at -cne [string]$at.ToUnixTimeSeconds()) { return }
    $entry.reply=@{id=$id;start=$at;calls=[Collections.Hashtable]::new([StringComparer]::Ordinal);waited=$false}
    return
  }
  $reply=$entry.reply
  if (!$reply) {
    if ($id) { $entry.seen[$id]=$true }
    return
  }
  $sameTurn=[string]::Equals($id,$reply.id)
  if (!$ordered -or $record.type -eq 'session_meta' -or ($id -and !$sameTurn) -or
      ($record.type -eq 'turn_context' -and !$id)) { $entry.reply=$null; return }
  $outputCall=$record.type -eq 'response_item' -and $p.type -in 'custom_tool_call_output','function_call_output'
  # A quiet command can bridge the inactivity limit only with a matching return or turn.
  if (($at-$last).TotalMinutes -ge 15 -and !$sameTurn -and !$outputCall) { $entry.reply=$null; return }
  if ($outputCall) {
    if (!$p.call_id -or $reply.calls[$p.call_id] -cne $p.type) { $entry.reply=$null; return }
    $reply.calls[$p.call_id]=$null # A completed ID cannot be used to bridge a second gap.
    if ([string]::Equals($reply.waiting,$p.call_id)) { $reply.waited=$true; $reply.waiting=$null }
  } elseif ($record.type -eq 'response_item' -and $p.type -in 'function_call','custom_tool_call') {
    if (!$p.call_id -or $reply.calls.ContainsKey($p.call_id)) { $entry.reply=$null; return }
    $reply.calls[$p.call_id]=$p.type+'_output'
    if ([string]::Equals($entry.agent.request.id,$p.call_id)) {
      if ($reply.waiting) { $entry.reply=$null; return }
      $reply.waiting=$p.call_id
    }
  }
}

function Set-ReplyTiming($agents,$sources,[DateTimeOffset]$now) {
  $parents=[Collections.Hashtable]::new([StringComparer]::Ordinal)
  foreach ($a in $agents) {
    if ($a.parent) { $parents[$a.parent]=$true }
    if ($a.parentSession -and ![string]::Equals($a.parentSession,$a.id)) { $parents[$a.parentSession]=$true }
  }
  foreach ($a in $agents) {
    $a.Remove('replyStart')
    $a.Remove('replyWaited')
    $a.Remove('replyTiming')
    if (!$a.active -or $a.state -ne 'working' -or $a.request) { continue }
    if ((!$a.parent -and (!$a.parentSession -or [string]::Equals($a.parentSession,$a.id))) -or $parents[[string]$a.id]) { $a.replyTiming='lead'; continue }
    $a.replyTiming='unavailable'
    $entry=$sources[[string]$a.id]
    if ($a.provider -ne 'codex' -or !$entry.reply -or ![object]::ReferenceEquals($a,$entry.agent) -or $entry.partial -or $entry.reply.waiting -or
        $now -lt $entry.lastRecord -or ($now-$entry.lastRecord).TotalMinutes -ge 15) { continue }
    $a.replyTiming='recorded'
    $a.replyStart=$entry.reply.start.UtcDateTime.ToString('o')
    $a.replyWaited=$entry.reply.waited
  }
}

function Read-OfficeSessions {
  [DateTimeOffset]$now=Get-Date
  $sources=[Collections.Hashtable]::new([StringComparer]::Ordinal)
  foreach ($file in Get-ChildItem "$env:USERPROFILE\.codex\sessions" -Filter '*.jsonl' -File -Recurse) {
    $key = $file.FullName
    $old=$cache[$key]
    if ($old -and ($file.Length -lt $old.size -or ($file.Length -eq $old.size -and $file.LastWriteTimeUtc -ne $old.write))) { $cache.Remove($key) }
    if (!$cache.ContainsKey($key)) {
      try { $header = Get-Content -LiteralPath $key -TotalCount 1 -Encoding UTF8 | ConvertFrom-Json } catch { continue }
      $meta=$header.payload
      if (!$meta) { continue }
      $workspace=App-Path $meta.cwd
      if (!$workspace -or $workspace.StartsWith([IO.Path]::GetTempPath(),[StringComparison]::OrdinalIgnoreCase)) { $cache[$key]=$false; continue }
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
      if ($header.type -eq 'session_meta') { $cache[$key].created=Read-ReplyTime $meta.timestamp }
      $cache[$key].seen=[Collections.Hashtable]::new([StringComparer]::Ordinal)
    }
    $entry = $cache[$key]
    if (!$entry) { continue }
    $id=[string]$entry.agent.id
    if ($id -and !$sources.ContainsKey($id)) { $sources[$id]=$entry } else { $sources[$id]=$null }
    if ($now -lt $entry.pass) { $entry.reply=$null }
    $entry.pass=$now
    $entry.size=$file.Length
    $entry.write=$file.LastWriteTimeUtc
    if ($entry.offset -ge $file.Length) { continue }
    $entry.partial=$true
    try { $stream = [IO.File]::Open($key,'Open','Read','ReadWrite') } catch { continue }
    try {
      $stream.Position = $entry.offset
      $reader=[IO.StreamReader]::new($stream,[Text.UTF8Encoding]::new($false),$false)
      $chunk = $reader.ReadToEnd()
      # A start written during a long scan can be newer than the beginning of this pass.
      [DateTimeOffset]$readAt=Get-Date
      $end = $chunk.LastIndexOf("`n")
      if ($end -lt 0) { continue }
      $chunk = $chunk.Substring(0,$end+1)
      $entry.offset += [Text.Encoding]::UTF8.GetByteCount($chunk)
      $entry.partial=$entry.offset -ne $stream.Length
      $a = $entry.agent
      foreach ($line in $chunk.TrimStart([char]0xFEFF).Split("`n")) {
        if (!$line.Trim()) { continue }
        try { $r = $line | ConvertFrom-Json } catch { $entry.reply=$null; continue }
        $p = $r.payload
        # A different turn's end cannot close this one, or verify that it is still running.
        if ($r.type -eq 'event_msg' -and $p.type -in 'task_complete','turn_aborted' -and
            (($entry.openTurn -and $p.turn_id -and ![string]::Equals($p.turn_id,$entry.openTurn)) -or ($p.session_id -and ![string]::Equals($p.session_id,$a.id)) -or
             ($p.thread_id -and ![string]::Equals($p.thread_id,$a.id)))) { $entry.reply=$null; continue }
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
        if ($r.type -eq 'response_item' -and $p.name -match '(^|[.])request_user_input$') {
          try {
            $inputArgs=$p.arguments | ConvertFrom-Json
            $questions=@($inputArgs.questions | ForEach-Object {$_.question})
            if ($inputArgs.questions -and $questions.Count -and $p.call_id) { $a.request=@{id=$p.call_id;text=($questions -join " ");kind='question';since=$r.timestamp} }
            else { $entry.reply=$null }
          } catch { $entry.reply=$null }
        }
        if ($r.type -eq 'response_item' -and $p.type -eq 'function_call' -and $p.arguments -match 'require_escalated') {
          try {
            $approvalArgs=$p.arguments | ConvertFrom-Json
            if ($approvalArgs.sandbox_permissions -eq 'require_escalated') {
              $a.request=@{id=$p.call_id;text=($approvalArgs.justification + " " + $approvalArgs.cmd);kind='approval';since=$r.timestamp}
            }
          } catch { $entry.reply=$null }
        }
        Update-Reply $entry $r $readAt
        if ($a.request -and (($p.type -match 'tool_call_output|function_call_output' -and [string]::Equals($p.call_id,$a.request.id)) -or $p.type -in @('turn_aborted','task_complete','task_started'))) { $a.Remove('request') }
        if ($r.type -eq 'event_msg') {
          switch ($p.type) {
            task_started { $entry.assignment=""; $a.task=""; $a.active=$true; $a.state='working'; $a.action=''; $a.progress=''; $a.skills=@(); $a.skillFiles=@(); $entry.skillCalls.Clear() }
            task_complete {
              # A forked thread starts with copies of its parent's turns, which began before the fork.
              try { if ($p.started_at -ge [DateTimeOffset]::Parse($entry.start,[cultureinfo]::InvariantCulture).ToUnixTimeSeconds()-2) { Add-Turn $a.id $p.turn_id $r.timestamp } } catch {}
              $text = $entry.assignment + " " + $p.last_agent_message
              $ids = @([regex]::Matches($text,'(?i)\bR\d+\b') | ForEach-Object {$_.Value.ToUpperInvariant()} | Select-Object -Unique)
              $a.history += @{time=$r.timestamp; task=$a.task; summary=(ShortText $p.last_agent_message); requirements=$ids}
              $a.completed++; $a.lastResult=ShortText $p.last_agent_message; $a.active=$false; $a.state='finished'; $a.action=$a.lastResult }
            turn_aborted { $a.stopped++; $a.active=$false; $a.state='stopped'; $a.action='' }
            user_message { if ($p.message -and $p.message -notmatch '^\s*<') { if (!$a.firstTask) {$a.firstTask=ShortText $p.message}; $entry.assignment=$p.message; $a.task=ShortText $p.message } }
            agent_message { if ($p.message) { $a.action=ShortText $p.message; if ($p.phase -eq 'commentary') { $a.progress=$a.action } } }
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
          if ($p.role -eq 'assistant' -and $msg) {
            $a.action=ShortText $msg
            if ($p.phase -eq 'commentary') { $a.progress=$a.action }
          }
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
        if ($note) { $script:events += @{time=$r.timestamp;note=$note;actor=$a.id;peer=$peer;sharedTask=$sharedTask;delegation=($r.type -eq 'session_meta')} }
      }
    } finally { $stream.Dispose() }
  }
  $agents=@($cache.Values | Where-Object {$_} | ForEach-Object {$_.agent} | Sort-Object { $_.time } -Descending)
  $script:events=@($events | Sort-Object { $_.time } -Descending | Select-Object -First 30)
  foreach ($workspace in @(Unique-Paths (@($root, (App-Path $PSScriptRoot)) + @($agents | ForEach-Object {$_.workspace})))) {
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
        # R18: Claude can end a main turn with a synthetic usage-limit error.
        # Check the envelope first so a normal reply about limits still counts.
        if (!$metaFile -and $msg.type -eq 'assistant' -and ($msg.isApiErrorMessage -or $msg.message.model -eq '<synthetic>') -and
            ($msg.error -in 'rate_limit','rate_limit_error','usage_limit' -or
             ($msg.message.content.text -join ' ') -match '(?i)(?:hit (?:your|the) limit|usage limit|rate limit|reached (?:your|the) .{0,30}limit)')) {
          $state='stopped'; $request=$null; $action='Claude usage limit reached'; $result=''
          continue
        }
        if ($msg.type -eq 'assistant' -and $msg.message.stop_reason -in @('end_turn','stop_sequence')) {
          $state='finished'; $request=$null
          # Claude Code writes an API error as a synthetic message; that is not a finished turn.
          if (!$metaFile -and $msg.message.model -ne '<synthetic>') { Add-Turn $info.BaseName $msg.message.id $msg.timestamp }
        }
        foreach ($part in @($msg.message.content)) {
          if ($part.type -eq 'tool_use') { $state='working'; $action=Describe-Tool $part.name }
          if ($part.type -eq 'tool_use' -and $part.name -eq 'AskUserQuestion') {
            $request=@{id=$part.id;text=(($part.input.questions | ForEach-Object {$_.question}) -join ' ');kind='question';since=$msg.timestamp}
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
    if ($a.active) { $a.progress=$claudeCache[$log].scan.result }
    # A helper with no result and no record for 15 minutes is no longer working.
    if ($metaFile -and $a.active -and ($now.UtcDateTime-$info.LastWriteTimeUtc).TotalMinutes -ge 15) { $a.active=$false; $a.state='' }
    if ($a) { $agents+=$a }
  }
  }
  Set-ReplyTiming $agents $sources (Get-Date)
  $agents
}

while ($true) {
  $agents=@(Read-OfficeSessions)
  $portfolio=@()
  foreach ($projectPath in @(Unique-Paths (@($root) + $Apps + @($agents | ForEach-Object {$_.workspace})))) {
  # R15: a missing record file is not a problem; one that exists but cannot be read is named.
  # Only a configured app counts as missing; an old agent folder that is gone is not reported.
  $exists=Test-Path -LiteralPath $projectPath -PathType Container
  $unreadable=@(if ([Array]::IndexOf($Apps,$projectPath) -ge 0 -and !$exists) {'app folder (not found)'})
  if (!$exists) {
    # Nothing to read. On a drive that is gone, Join-Path, Get-Content and Get-ChildItem would stop the watcher.
    $portfolio+=@{git=@{checked=[DateTime]::UtcNow.ToString('o');branch='';status='No Git working tree';changes=$null};path=$projectPath;requirements=@();deliveries=@();confidence=$null;tasks=@();hasLedger=$false;board=@{present=$false;files=@();problems=@();unreadable=@()};roster=@();openQuestions=@();unreadable=$unreadable}
    continue
  }
  $requirements=@()
  $confidence=$null
  $requirementLines=@(); $requirementProblem=''
  try { $requirementLines=[IO.File]::ReadAllLines((Join-Path $projectPath 'project/requirements.md'),[Text.UTF8Encoding]::new($false,$true)) }
  catch {
    $requirementProblem=switch ($_.Exception.GetBaseException().GetType().Name) {
      'FileNotFoundException' {'file not found'}
      'DirectoryNotFoundException' {'folder not found'}
      'UnauthorizedAccessException' {'access denied'}
      'DecoderFallbackException' {'invalid text encoding'}
      default {'file unavailable'}
    }
  }
  # R26: a missing requirements file is not a problem; one that could not be read is named.
  if ($requirementProblem -and $requirementProblem -notlike '*not found') { $unreadable+="project/requirements.md ($requirementProblem)" }
  foreach ($line in $requirementLines) {
    if ($line -match 'Project confidence:\s*(\d+)%') { $confidence=[int]$Matches[1] }
    if ($line -match '^\| R\d+ \|') {
      $c=$line.Trim('|').Split('|') | ForEach-Object {$_.Trim()}
      if ($c.Count -ge 10) { $requirements+=@{id=$c[0];title=$c[1];priority=$c[2];proven=($c[7] -eq '20');score=$c[9];remaining=@(if ($c[3] -ne '25') {'Clarify requirement'}; if ($c[4] -ne '20') {'Agree acceptance test'}; if ($c[5] -ne '25') {'Confirm feasibility'}; if ($c[6] -ne '10') {'Approve design'}; if ($c[7] -ne '20') {'Verify acceptance test'}; if ($c[8] -notmatch '^(none|-)$') {$c[8]})} }
    }
  }
  $deliveries=@()
  $openQuestions=@()
  $logLines=@()
  $logFile=Join-Path $projectPath 'project/log.md'
  if (Test-Path -LiteralPath $logFile -PathType Leaf) {
    try { $logLines=@(Get-Content -LiteralPath $logFile -Encoding UTF8 -ErrorAction Stop) } catch { $unreadable+="project/log.md ($(ShortText $_.Exception.Message))" }
  }
  $section=''; $logLineNumber=0; $tableHead=@()
  foreach ($line in $logLines) {
    $logLineNumber++
    if ($line -match '^## ') { $section=$line.Trim() }
    if ($line -notmatch '^\s*\|') { $tableHead=@() }
    if ($section -eq '## Deliveries' -and $line -match '^\s*\|\s*(Date\s*\||\d{4}-)') {
      $c=@(($line.Trim() -replace '^\|' -replace '(?<!\\)\|$') -split '(?<!\\)\|' | ForEach-Object {$_.Trim()})
      if ($c[0] -eq 'Date') { $tableHead=$c; continue }
      if ($c.Count -ge 2) { $deliveries+=@{date=$c[0];title=$c[1];status=$c[-1];line=$logLineNumber;head=$tableHead;cells=$c} }
    } elseif ($section -eq '## Open questions for the customer') {
      # A numbered item, and any indented lines that continue it. Kept whole: the customer reads the question.
      if ($line -match '^\d+\.\s+(.+)') { $openQuestions+=($Matches[1] -replace '\s+',' ').Trim() }
      elseif ($openQuestions.Count -and $line -match '^\s+\S') { $openQuestions[-1]=(($openQuestions[-1]+' '+$line) -replace '\s+',' ').Trim() }
    }
  }
  $ledger=$null
  if ($deliveries.Count) { Add-DeliveryRecords $deliveries $requirementLines $requirementProblem }
  $ledgerFile=Join-Path $projectPath 'dashboard/tasks.json'
  if (Test-Path -LiteralPath $ledgerFile -PathType Leaf) {
    try {
      $ledgerText=Get-Content -LiteralPath $ledgerFile -Raw -Encoding UTF8 -ErrorAction Stop
      # An empty ledger exists but records nothing readable, so it is named rather than treated as missing.
      if ([string]::IsNullOrWhiteSpace($ledgerText)) { $unreadable+='dashboard/tasks.json (empty file)' } else { $ledger=$ledgerText | ConvertFrom-Json -ErrorAction Stop }
    } catch { $unreadable+="dashboard/tasks.json ($(ShortText $_.Exception.Message))" }
  }
  $board=Read-Board $projectPath
  if (!$gitChecks[$projectPath] -or ([DateTime]::UtcNow-[DateTimeOffset]::Parse($gitChecks[$projectPath].checked).UtcDateTime).TotalSeconds -ge 60) {
    try {$gitChecks[$projectPath]=Read-GitHubStatus $projectPath} catch {$gitChecks[$projectPath]=@{checked=[DateTime]::UtcNow.ToString('o');status='Git check unavailable'}}
  }
  $portfolio+=@{git=$gitChecks[$projectPath];path=$projectPath;requirements=$requirements;deliveries=$deliveries;confidence=$confidence;tasks=@($ledger.tasks | Where-Object {$_});hasLedger=($null -ne $ledger.tasks);board=$board;roster=(Read-Roster $projectPath);openQuestions=@($openQuestions);unreadable=@($unreadable + $board.unreadable)}
  }
  $primary=$portfolio | Where-Object {[string]::Equals($_.path,$root,[StringComparison]::OrdinalIgnoreCase)}
  $management=Read-ManagementDashboard $root
  $primary.requirements=$management.requirements
  # R26: the dashboard reads some files that the strict check above can't. If it has the requirements, the file is not named.
  if ($primary.requirements) { $primary.unreadable=@(@($primary.unreadable) -notlike 'project/requirements.md*') }
  $primary.confidence=$management.confidence
  $primary.tasks=$management.dashboard.tasks
  $primary.hasLedger=($management.dashboard.scope -ne '')
  # R15: a primary ledger that parses but fails the dashboard's checks gives no tasks, so the app is named as unreadable.
  if ((Test-Path -LiteralPath (Join-Path $root 'dashboard/tasks.json') -PathType Leaf) -and !($primary.unreadable -like 'dashboard/tasks.json*')) {
    foreach ($issue in @($management.dashboard.issues) -like 'tasks.json: *') { $primary.unreadable=@($primary.unreadable) + "dashboard/tasks.json ($(ShortText $issue.Substring(12)))" }
  }
  # R26: the same for a main requirements file with a damaged table, which gives no requirements.
  if (!($primary.unreadable -like 'project/requirements.md*') -and (Test-Path -LiteralPath (Join-Path $root 'project/requirements.md') -PathType Leaf)) {
    foreach ($issue in @($management.dashboard.issues) -like 'requirements.md: *') { $primary.unreadable=@($primary.unreadable) + "project/requirements.md ($(ShortText $issue.Substring(17)))" }
  }
  $requirements=$primary.requirements
  $deliveries=$primary.deliveries
  $confidence=$primary.confidence
  # R20: everything in the snapshot passes here. If it can't be checked, only the app folders are listed, and the watcher goes on.
  try { $data=Protect-Json (@{waitingVersion=1;dashboard=$management.dashboard;portfolio=$portfolio;primaryWorkspace=$root;confidence=$confidence;requirements=$requirements;deliveries=$deliveries;agents=$agents;events=$events;updated=[DateTime]::UtcNow.ToString('o')} | ConvertTo-Json -Depth 8 -Compress) } catch {
    $data=@{waitingVersion=1;primaryWorkspace=$root;agents=@();events=@();portfolio=@(Unique-Paths (@($root)+$Apps) | ForEach-Object { @{path=$_;unreadable=@('agent activity and records (AgentHub could not check them for keys)')} });updated=[DateTime]::UtcNow.ToString('o')} | ConvertTo-Json -Depth 5 -Compress
  }
  # Publish the matching activity first, so a return card sees this pass's records.
  try { Update-ActivityLog @{agents=$agents;portfolio=$portfolio} (Join-Path $PSScriptRoot 'activity-log.local.txt') ([DateTime]::UtcNow) $alive $turns } catch {}
  # A page reading the snapshot can block the swap. Keep the old one and retry on the next pass.
  try {
    [IO.File]::WriteAllText("$output.tmp","window.officeSnapshot = $data;")
    if ([IO.File]::Exists($output)) { [IO.File]::Replace("$output.tmp",$output,"$output.previous"); [IO.File]::Delete("$output.previous") } else { [IO.File]::Move("$output.tmp",$output) }
  } catch {}
  Start-Sleep -Seconds 2
}
