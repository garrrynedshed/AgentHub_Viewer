param([string]$Project = $env:AGENTHUB_PROJECT)
if (!$Project) { $Project = Join-Path $PSScriptRoot '../SimulationDev_App' }
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path $Project).Path
# Keep one writer for the office snapshot in this Windows session.
$created = $false
$watcherMutex = [Threading.Mutex]::new($false, 'Local\AgentHub_ViewPlatform_Watcher', [ref]$created)
if (!$created) { $watcherMutex.Dispose(); return }
$cache = @{}
$events = @()
$claudeCache=@{}
$output = Join-Path $PSScriptRoot 'office-state.js'
function ShortText($value) { $s = ([string]$value -replace '\s+', ' ').Trim(); return $s.Substring(0,[Math]::Min(280,$s.Length)) }
. (Join-Path $PSScriptRoot 'read-management-dashboard.ps1')
. (Join-Path $PSScriptRoot 'github-status.ps1')
$gitChecks=@{}
while ($true) {
  foreach ($file in Get-ChildItem "$env:USERPROFILE\.codex\sessions" -Filter '*.jsonl' -File -Recurse) {
    $key = $file.FullName
    if (!$cache.ContainsKey($key)) {
      try { $meta = (Get-Content -LiteralPath $key -TotalCount 1 -Encoding UTF8 | ConvertFrom-Json).payload } catch { continue }
      if (!$meta) { continue }
      $workspace=([string]$meta.cwd -replace '^\\\\\?\\','').TrimEnd('\')
      if (!$workspace -or $workspace.StartsWith([IO.Path]::GetTempPath(),[StringComparison]::OrdinalIgnoreCase)) { $cache[$key]=$false; continue }
      $role = $meta.agent_role
      if (!$role) { $role = 'Project lead' }
      $name = $meta.agent_nickname
      if (!$name) { $name = $role }
      $cache[$key] = @{offset=0; assignment=""; agent=@{workspace=$workspace;history=@();completed=0;stopped=0;lastResult="";id=$meta.id; role=$role; name=$name; task='Awaiting a recorded assignment'; action='Session opened'; active=$false; time=$meta.timestamp; parent=$meta.source.subagent.thread_spawn.parent_thread_id}}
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
            task_started { $entry.assignment=""; $a.task="Awaiting a recorded assignment"; $a.active=$true; $a.action='Turn started' }
            task_complete {
              $text = $entry.assignment + " " + $p.last_agent_message
              $ids = @([regex]::Matches($text,'(?i)\bR\d+\b') | ForEach-Object {$_.Value.ToUpperInvariant()} | Select-Object -Unique)
              $a.history += @{time=$r.timestamp; task=$a.task; summary=(ShortText $p.last_agent_message); requirements=$ids}
              $a.completed++; $a.lastResult=ShortText $p.last_agent_message; $a.active=$false; $a.action='Turn completed' }
            turn_aborted { $a.stopped++; $a.active=$false; $a.action='Turn stopped' }
            user_message { if ($p.message -and $p.message -notmatch '^\s*<') { if (!$a.firstTask) {$a.firstTask=ShortText $p.message}; $entry.assignment=$p.message; $a.task=ShortText $p.message } }
            agent_message { if ($p.message) { $a.action=ShortText $p.message } }
          }
        } elseif ($r.type -eq 'response_item' -and $p.type -eq 'message') {
          $msg = ($p.content | ForEach-Object {$_.text}) -join ' '
          if ($p.role -eq 'user' -and $msg -and $msg -notmatch '^\s*<') { if (!$a.firstTask) {$a.firstTask=ShortText $msg}; $entry.assignment=$msg; $a.task=ShortText $msg }
          if ($p.role -eq 'assistant' -and $msg) { $a.action=ShortText $msg }
        } elseif ($r.type -eq 'response_item' -and $p.type -in @('function_call','custom_tool_call')) {
          $a.action='Using ' + $p.name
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
  foreach ($workspace in @(@($root) + @($agents | ForEach-Object {$_.workspace}) | Sort-Object -Unique)) {
  $claudeRoot=Join-Path "$env:USERPROFILE\.claude\projects" ($workspace -replace '[^A-Za-z0-9]','-')
  foreach ($metaFile in Get-ChildItem -LiteralPath $claudeRoot -Recurse -Filter '*.meta.json' -ErrorAction SilentlyContinue) {
    $log=$metaFile.FullName.Replace('.meta.json','.jsonl')
    $info=Get-Item -LiteralPath $log -ErrorAction SilentlyContinue
    if (!$info) { continue }
    $stamp="$($info.Length)-$($metaFile.LastWriteTimeUtc.Ticks)"
    if ($claudeCache[$log].stamp -ne $stamp) {
      try { $m=Get-Content $metaFile.FullName -Raw -Encoding UTF8 | ConvertFrom-Json } catch { continue }
      $ids=@{}
      $result=''
      $request=$null
      $time=$metaFile.LastWriteTimeUtc.ToString('o')
      # An agent may be writing this log right now. Try again on the next pass.
      try { $lines=[IO.File]::ReadAllLines($log) } catch { if ($claudeCache[$log]) { $agents+=$claudeCache[$log].agent }; continue }
      foreach ($line in $lines) {
        try { $msg=$line | ConvertFrom-Json } catch { continue }
        if ($msg.timestamp) { $time=$msg.timestamp }
        foreach ($part in @($msg.message.content)) {
          if ($part.type -eq 'tool_use' -and $part.name -eq 'AskUserQuestion') {
            $request=@{id=$part.id;text=(($part.input.questions | ForEach-Object {$_.question}) -join ' ');kind='question'}
          } elseif ($request -and $part.type -eq 'tool_result' -and $part.tool_use_id -eq $request.id) { $request=$null }
          $body=if ($part -is [string]) {$part} else {$part.text}
          if (!$body -or $msg.type -notin @('user','assistant')) { continue }
          foreach ($hit in [regex]::Matches($body,'(?i)\bR\d+\b')) { $ids[$hit.Value.ToUpperInvariant()]=$true }
          if ($msg.type -eq 'assistant') { $result=ShortText $body }
        }
      }
      if ($m.finished) { $request=$null }
      $history=@()
      if ($m.finished) { $history+=@{task=$m.description;summary=$result;time=$time;requirements=@($ids.Keys)} }
      $claudeCache[$log]=@{stamp=$stamp;agent=@{workspace=$workspace;request=$request;parentSession=$metaFile.Directory.Parent.Name;name=(Get-Culture).TextInfo.ToTitleCase($m.agentType);role=$m.agentType;id=$metaFile.BaseName.Replace('.meta','');task=$m.description;active=!$m.finished;time=$time;action=$result;lastResult=$result;completed=$history.Count;stopped=0;history=$history;references=@($ids.Keys)}}
    }
    $agents+= $claudeCache[$log].agent
  }
  }
  $portfolio=@()
  foreach ($projectPath in @(@($root) + @($agents | ForEach-Object {$_.workspace}) | Sort-Object -Unique)) {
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
  if (!$gitChecks[$projectPath] -or ([DateTime]::UtcNow-[DateTimeOffset]::Parse($gitChecks[$projectPath].checked).UtcDateTime).TotalSeconds -ge 60) {
    try {$gitChecks[$projectPath]=Read-GitHubStatus $projectPath} catch {$gitChecks[$projectPath]=@{checked=[DateTime]::UtcNow.ToString('o');status='Git check unavailable'}}
  }
  $portfolio+=@{git=$gitChecks[$projectPath];path=$projectPath;requirements=$requirements;deliveries=$deliveries;confidence=$confidence;tasks=@($ledger.tasks | Where-Object {$_});hasLedger=($null -ne $ledger.tasks)}
  }
  $primary=$portfolio | Where-Object {$_.path -eq $root}
  $management=Read-ManagementDashboard $root
  $primary.requirements=$management.requirements
  $primary.confidence=$management.confidence
  $primary.tasks=$management.dashboard.tasks
  $primary.hasLedger=($management.dashboard.scope -ne '')
  $requirements=$primary.requirements
  $deliveries=$primary.deliveries
  $confidence=$primary.confidence
  $data=@{dashboard=$management.dashboard;portfolio=$portfolio;primaryWorkspace=$root;confidence=$confidence;requirements=$requirements;deliveries=$deliveries;agents=$agents;events=$events;updated=[DateTime]::UtcNow.ToString('o')} | ConvertTo-Json -Depth 5 -Compress
  # A page reading the snapshot can block the swap. Keep the old one and retry on the next pass.
  try {
    [IO.File]::WriteAllText("$output.tmp","window.officeSnapshot = $data;")
    if ([IO.File]::Exists($output)) { [IO.File]::Replace("$output.tmp",$output,"$output.previous"); [IO.File]::Delete("$output.previous") } else { [IO.File]::Move("$output.tmp",$output) }
  } catch {}
  Start-Sleep -Seconds 2
}
