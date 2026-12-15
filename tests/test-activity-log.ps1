# Checks the activity log on made-up data, then the watcher itself in a temporary folder with a made-up home.
# powershell -NoProfile -ExecutionPolicy Bypass -File tests/test-activity-log.ps1
param([string]$Out = $env:TEMP)
$ErrorActionPreference='Stop'
$app=Split-Path $PSScriptRoot
$Out=Join-Path $Out "agenthub-test-$PID"
New-Item -ItemType Directory -Force $Out | Out-Null
$failed=0; $passed=0
function Check([string]$what,[bool]$ok) { if ($ok) {$script:passed++} else {$script:failed++; "FAIL $what"} }

# --- The log writer ---
. (Join-Path $app 'activity-log.ps1')
$testLog=Join-Path $Out 'activity-log.local.txt'
$t0=[DateTime]::new(2030,1,1,12,0,0,[DateTimeKind]::Utc)
function At([double]$minutes) { $t0.AddMinutes($minutes) }
function Agent($id,$role,$state,[double]$minutes,$parentSession=$id,$request=$null) {
  @{id=$id;role=$role;name=$role;workspace='X:\App';provider='claude';state=$state;active=($state -eq 'working');time=(At $minutes).ToString('o');parentSession=$parentSession;request=$request;task='SECRET';action='SECRET';lastResult='SECRET'}
}
function Task($id,$owner,$status) { @{id=$id;owner=$owner;role='Student / reviewer';title='SECRET';status=$status;evidence='SECRET'} }
function Snap($agents,$tasks,[bool]$ledger=$true) { @{agents=@($agents);portfolio=@(@{path='X:\App';tasks=@($tasks);hasLedger=$ledger;board=@{files=@(@{pm=$true;text='{"promotions":[{"persona":"Erlang-B"}]}'})};roster=@(@{role='student'},@{role='visual-designer'})})} }
function Lines($agent,$session,$state) {
  @(foreach ($text in [IO.File]::ReadAllLines($testLog)) { $text | ConvertFrom-Json }) | Where-Object { (!$agent -or $_.agent -eq $agent) -and ($null -eq $session -or $_.session -eq $session) -and (!$state -or $_.state -eq $state) }
}
$turns=[Collections.Generic.List[object]]::new()
function Pass([double]$minutes,$snapshot) { for ($m=$script:clock; $m -le $minutes; $m+=0.5) { Update-ActivityLog $snapshot $testLog (At $m) $null $turns }; $script:clock=$minutes+0.5 }
$clock=0

$lead=Agent 'lead' 'Project lead' 'finished' -1
$turns.Add(@{session='lead';time=(At -1).ToString('o')})
$s=Snap @($lead,(Agent 'h' 'designer' 'working' 0 'lead')) @((Task 't1' 'Student' 'assigned'),(Task 't2' 'Nobody known' 'complete'),(Task 't5' 'Visual Designer' 'review'),@{title='no id';status='complete'})
Pass 0 $s; $n=@(Lines).Count
Pass 2 $s
Check 'nothing is written while nothing changes' (@(Lines).Count -eq $n)
Check 'a lead waiting on a helper is busy' (@(Lines $null 'lead' 'busy').Count -eq 1)
Check 'open task ids are recorded for the owner' ((@(Lines 'X:\App|student')[-1].tasks -join ' ') -eq 't1')
Check 'a hyphen in a role file matches a space in the ledger' ((@(Lines 'X:\App|visual designer')[-1].tasks -join ' ') -eq 't5')
Check 'a turn from before the watcher started is not counted' (@(Lines $null $null 'turn').Count -eq 0 -and !$turns.Count)

$turns.Add(@{session='lead';time=(At 1.8).ToString('o')}); $turns.Add(@{session='gone';time=(At 1.8).ToString('o')})
Pass 3 (Snap @($lead,(Agent 'h' 'designer' 'finished' 2 'lead')) @((Task 't1' 'Student' 'assigned')))
Check 'the lead stays busy until its helper ends' (@(Lines $null 'lead' 'done' | Where-Object {(Activity-Time $_.time) -eq (At 2)}).Count -eq 1)
Check 'a turn finished under a busy helper is recorded once' ((@(Lines $null $null 'turn' | ForEach-Object {"$($_.agent) $($_.session)"}) -join ',') -eq 'X:\App|project lead lead')
$x=@{}; Set-ActivityLast $x @{time='x';agent='a';session='s';state='turn'}
Check 'a turn leaves the state alone' ($x.Count -eq 0)

# A helper with records at minutes 3 and 5, still "working" at minute 20.
foreach ($x in @(3,5),@(5,20)) { Pass $x[1] (Snap @($lead,(Agent 'stale' 'designer' 'working' $x[0] 'lead')) @((Task 't1' 'Student' 'assigned'))) }
Check 'a silent session ends at its last record' (@(Lines $null 'stale' 'idle' | Where-Object {(Activity-Time $_.time) -eq (At 5)}).Count -eq 1)

$asking=Agent 'lead' 'Project lead' 'working' 20 'lead' @{text='SECRET'}
Pass 21 (Snap @($asking) @((Task 't1' 'Student' 'complete'),(Task 't3' 'Student' 'complete'),(Task 't4' 'Nobody known' 'active')))
Check 'a pending question is blocked' (@(Lines $null 'lead')[-1].state -eq 'blocked')
Check 'closed tasks are recorded once, also when added complete' ((@(Lines $null $null 'closed' | ForEach-Object {$_.tasks}) -join ' ') -eq 't1 t3')

# A session that disappears, and then comes back with a record older than its idle line.
Pass 22 (Snap @() @())
Check 'a blocked session that disappears goes idle' (@(Lines $null 'lead')[-1].state -eq 'idle')
Pass 23 (Snap @((Agent 'lead' 'Project lead' 'working' 21),@{id='p';role='programmer';name='Erlang-B';workspace='X:\App';state='working';active=$true;time=(At 22.5).ToString('o')}) @())
$x=@(Lines $null 'lead')
Check 'a change never predates the one before it' ($x[-1].state -eq 'busy' -and (Activity-Time $x[-1].time) -ge (Activity-Time $x[-2].time))
Check 'a nickname is logged under its role' (@(Lines 'X:\App|programmer' 'p' 'busy').Count -eq 1 -and !@(Lines 'X:\App|erlang b').Count)

# The watcher restarts ten minutes later; a ledger that cannot be read is not "no open tasks".
$n=@(Lines).Count; $activity=$null
Update-ActivityLog (Snap @((Agent 'lead' 'Project lead' 'working' 21)) @() $false) $testLog (At 33) (At 23) $turns
$added=@(Lines | Select-Object -Skip $n)
Check 'watcher downtime is recorded off then on' (($added[0..1].state -join ' ') -eq 'off on' -and (Activity-Time $added[0].time) -eq (At 23))
Check 'the new watcher knows which sessions were running' (@($added | Where-Object {$_.session -eq 'p' -and $_.state -eq 'idle'}).Count -eq 1)
Check 'an unreadable ledger is recorded as such' (@($added | Where-Object {$_.agent -eq 'X:\App|student' -and $_.state -eq 'noledger'}).Count -eq 1)
Check 'only ids and states are stored' (!([IO.File]::ReadAllText($testLog) -match 'SECRET'))
Check 'the file has no BOM' ([IO.File]::ReadAllBytes($testLog)[0] -eq [byte][char]'{')

# Thirty days on. While a reader holds the file, nothing is lost and nothing throws.
$quiet=Snap @() @() $false
$turns.Add(@{session='lead';time=(At 34).ToString('o')})
$activity.day=''; $before=[IO.File]::ReadAllText($testLog); $now=(At 22.75).AddDays(30)
$held=[IO.File]::Open($testLog,'Open','Read','Read')
try { Update-ActivityLog $quiet $testLog $now $null $turns } finally { $held.Dispose() }
Check 'a file in use is left alone' ([IO.File]::ReadAllText($testLog) -eq $before -and $activity.day -eq '' -and $turns.Count -eq 1)
Update-ActivityLog $quiet $testLog $now $null $turns
Check 'lines past 30 days are dropped on the next pass' (@(Lines | Where-Object {(Activity-Time $_.time) -lt (At 22.75)}).Count -eq 0 -and !$turns.Count)
Check 'newer lines are kept' (@(Lines | Where-Object {$_.agent -and (Activity-Time $_.time) -eq (At 33)}).Count -eq @($added | Where-Object {$_.agent}).Count)
Check 'a value in force at the cutoff is kept' (@(Lines 'X:\App|student' '' 'tasks' | Where-Object {(Activity-Time $_.time) -eq (At 22.75)}).Count -eq 1)
Check 'finished turns are not carried' (@(Lines $null $null 'turn').Count -eq 0)

# An update restarts the watcher within a minute, before there is any log.
$fresh=Join-Path $Out 'fresh.local.txt'; $activity=$null
foreach ($x in 40,40.5) { Update-ActivityLog $quiet $fresh (At $x) (At 39.2) $turns }
Check 'the first recording starts even after a quick restart' (@([IO.File]::ReadAllLines($fresh) -match '"state":"on"').Count -eq 1)

# R12: busy wins, else a blocked helper at any depth makes its lead blocked, also a done or idle lead. Own log.
$testLog=Join-Path $Out 'blocked.local.txt'; $activity=$null; $clock=50
$ask=@{text='SECRET'}
$leads=@((Agent 'l1' 'Project lead' 'finished' 50),(Agent 'l2' 'Project lead' 'finished' 50),(Agent 'l3' 'Project lead' 'waiting' 50),(Agent 'h3' 'designer' 'finished' 50 'l3'))
Pass 51 (Snap ($leads+@((Agent 'b1' 'designer' 'working' 50 'l1' $ask),(Agent 'w2' 'designer' 'working' 50 'l2'),(Agent 'b2' 'designer' 'working' 50 'l2' $ask),(Agent 'g3' 'designer' 'working' 50 'h3' $ask))) @())
Check 'a done lead with a blocked helper is blocked' (@(Lines $null 'l1')[-1].state -eq 'blocked')
Check 'a lead with a busy and a blocked helper is busy' (@(Lines $null 'l2')[-1].state -eq 'busy' -and !@(Lines $null 'l2' 'blocked').Count)
Check 'a blocked helper of a helper makes an idle top lead blocked' (@(Lines $null 'l3')[-1].state -eq 'blocked' -and @(Lines $null 'h3')[-1].state -eq 'blocked')
Pass 52 (Snap ($leads+@((Agent 'b1' 'designer' 'finished' 51.5 'l1'),(Agent 'w2' 'designer' 'working' 50 'l2'),(Agent 'b2' 'designer' 'working' 50 'l2' $ask),(Agent 'g3' 'designer' 'working' 50 'h3' $ask))) @())
Check 'a lead whose blocked helper ends goes back to its own state' (@(Lines $null 'l1')[-1].state -eq 'done' -and @(Lines $null 'l3')[-1].state -eq 'blocked')

# --- The watcher, from a copy with its own mutex, home and project ---
$copy=New-Item -ItemType Directory (Join-Path $Out 'hub')
Copy-Item (Join-Path $app 'hide-secrets.ps1'),(Join-Path $app 'secret-rules.inc'),(Join-Path $app 'activity-log.ps1'),(Join-Path $app 'github-status.ps1'),(Join-Path $app 'read-management-dashboard.ps1'),(Join-Path $app 'read-delivery-records.ps1') $copy
$code=[IO.File]::ReadAllText((Join-Path $app 'watch-office.ps1'))
$mutex="Local\AgentHub_ViewPlatform_Watcher'"; $sleep='Start-Sleep -Seconds 2'
if (!$code.Contains($mutex) -or !$code.Contains($sleep)) { throw 'The watcher changed; update this test first.' }
[IO.File]::WriteAllText("$copy\watch-office.ps1",$code.Replace($mutex,"Local\AgentHub_test_$PID'").Replace($sleep,'. $testStep'),[Text.UTF8Encoding]::new($true))

$testProject=(New-Item -ItemType Directory (Join-Path $Out 'project')).FullName
$testHome=Join-Path $Out 'home'
$claude=Join-Path $testHome ('.claude\projects\'+($testProject -replace '[^A-Za-z0-9]','-'))
$run="$claude\lead1\subagents\workflows\wf_1"; $codex="$testHome\.codex\sessions"
New-Item -ItemType Directory -Force $run,$codex | Out-Null
function Put([string]$path,$record) { [IO.File]::AppendAllText($path,($record | ConvertTo-Json -Depth 6 -Compress)+"`n") }
function Stamp([double]$minutes=0) { [DateTime]::UtcNow.AddMinutes($minutes).ToString('o') }
function Reply([string]$id,[string]$kind,[double]$minutes=0,$model='m') { @{type='assistant';timestamp=(Stamp $minutes);message=@{id=$id;model=$model;stop_reason='end_turn';content=@(@{type=$kind;text='SECRET'})}} }
function Work([string]$id) { Put "$run\agent-$id.jsonl" @{type='user';timestamp=(Stamp);message=@{content='SECRET'}} }
function Helper([string]$id) { Put "$run\agent-$id.meta.json" @{agentType='programmer'}; Work $id }
function Thread([string]$id) { Put "$codex\$id.jsonl" @{timestamp=(Stamp);type='session_meta';payload=@{id=$id;cwd="$env:SystemDrive\agenthub no such app";timestamp=(Stamp);agent_role='designer'}} }
function Complete([string]$id,[string]$turn,[double]$started) { Put "$codex\$id.jsonl" @{timestamp=(Stamp);type='event_msg';payload=@{type='task_complete';turn_id=$turn;started_at=[DateTimeOffset]::UtcNow.AddMinutes($started).ToUnixTimeSeconds()}} }
function Turned { (@(Lines $null $null 'turn' | ForEach-Object {$_.session} | Sort-Object) -join ' ') }
function Found($id) { $agents | Where-Object {$_.id -eq $id} }

Put "$claude\lead1.jsonl" @{type='user';timestamp=(Stamp -60);message=@{content='SECRET'}}
Put "$claude\lead1.jsonl" (Reply 'm0' 'text' -59)
Put "$claude\limit1.jsonl" @{type='user';timestamp=(Stamp -1);message=@{content='SECRET'}}
'a1','a2','a3' | ForEach-Object { Helper $_ }
(Get-Item "$run\agent-a2.jsonl").LastWriteTimeUtc=[DateTime]::UtcNow.AddMinutes(-20)
Put "$run\journal.jsonl" @{type='started';agentId='a1'}
Thread 'c1'; Complete 'c1' 'old' -0.01
$testLog=Join-Path $copy 'activity-log.local.txt'
$pass=0
$testStep={
  $pass++
  switch ($pass) {
    1 {
      Check 'a workflow helper belongs to the real session' ((Found 'agent-a1').parentSession -eq 'lead1')
      Check 'a running helper is working' (Found 'agent-a1').active
      Check 'a helper silent for 15 minutes is not' (!(Found 'agent-a2').active)
      Check 'the lead is busy through its helpers' (@(Lines $null 'lead1' 'busy').Count -eq 1)
      Check 'the first pass counts no turns' ((Turned) -eq '')
      $limit=Reply 'error1' 'text' 0 '<synthetic>'
      $limit.message.content[0].text="You've hit your limit · resets tomorrow"
      Put "$claude\limit1.jsonl" $limit
      Work 'a1'; Work 'a3'
      Put "$run\journal.jsonl" @{type='result';agentId='a1';result='SECRET'}
      [IO.File]::AppendAllText("$run\journal.jsonl",'{"type":"result",')
      Put "$claude\lead1.jsonl" (Reply 'm1' 'thinking'); Put "$claude\lead1.jsonl" (Reply 'm1' 'text'); Put "$claude\lead1.jsonl" (Reply 'm2' 'text' 0 '<synthetic>')
      Complete 'c1' 'new' 0
      Thread 'f1'; Complete 'f1' 'old' -5; Complete 'f1' 'new' 0; Complete 'f1' 'lost' -5
    }
    2 {
      Check 'a result line finishes the helper' ((Found 'agent-a1').state -eq 'finished' -and !(Found 'agent-a1').active)
      Check 'a half-written result waits' (Found 'agent-a3').active
      Check 'each finished turn counts once, and copies do not' ((Turned) -eq 'agent-a1 c1 lead1')
      Check 'a usage limit stops the main session' ((Found 'limit1').state -eq 'stopped' -and @(Lines $null 'limit1')[-1].state -eq 'idle')
      [IO.File]::AppendAllText("$run\journal.jsonl","`"agentId`":`"a3`"}`n")
      Complete 'f1' 'own' 0; Work 'a1'
      $script:held=[IO.File]::Open($testLog,'Open','Read','None')
    }
    3 {
      $script:held.Dispose()
      Check 'a locked log does not stop the snapshot' ((Found 'agent-a3').state -eq 'finished' -and (Turned) -eq 'agent-a1 c1 lead1')
    }
    4 {
      Check 'turns held back by a locked log are written later' ((Turned) -eq 'agent-a1 agent-a3 c1 f1 lead1')
      Check 'the lead is done once its helpers are' (@(Lines $null 'lead1')[-1].state -eq 'done')
      Check 'the watcher logs only ids and states' (!([IO.File]::ReadAllText($testLog) -match 'SECRET'))
    }
  }
  if ($pass -ge 4) { break }
}
$realHome=$env:USERPROFILE
try { $env:USERPROFILE=$testHome; . "$copy\watch-office.ps1" -Project $testProject } finally { $env:USERPROFILE=$realHome }
Check 'the watcher ran every pass' ($pass -eq 4)
"$passed checks passed, $failed failed"
Remove-Item -LiteralPath $Out -Recurse -Force
if ($failed) { exit 1 }
