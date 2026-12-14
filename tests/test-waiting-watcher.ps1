# R15: checks what the watcher records for Waiting on you, from a copy with its own mutex, made-up home and made-up apps.
# powershell -NoProfile -ExecutionPolicy Bypass -File tests/test-waiting-watcher.ps1
param([string]$Out = $env:TEMP)
$ErrorActionPreference='Stop'
$app=Split-Path $PSScriptRoot
$Out=Join-Path $Out "agenthub-waiting-test-$PID"
New-Item -ItemType Directory -Force $Out | Out-Null
$failed=0; $passed=0
function Check([string]$what,[bool]$ok) { if ($ok) {$script:passed++} else {$script:failed++; "FAIL $what"} }
function Put([string]$path,[string]$text) { New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null; [IO.File]::WriteAllText($path,$text) }

$copy=New-Item -ItemType Directory (Join-Path $Out 'hub')
Copy-Item (Join-Path $app 'hide-secrets.ps1'),(Join-Path $app 'secret-rules.inc'),(Join-Path $app 'activity-log.ps1'),(Join-Path $app 'github-status.ps1'),(Join-Path $app 'read-management-dashboard.ps1'),(Join-Path $app 'read-delivery-records.ps1') $copy
$code=[IO.File]::ReadAllText((Join-Path $app 'watch-office.ps1'))
$mutex="Local\AgentHub_ViewPlatform_Watcher'"; $sleep='Start-Sleep -Seconds 2'
if (!$code.Contains($mutex) -or !$code.Contains($sleep)) { throw 'The watcher changed; update this test first.' }
[IO.File]::WriteAllText("$copy\watch-office.ps1",$code.Replace($mutex,"Local\AgentHub_waiting_test_$PID'").Replace($sleep,'break'),[Text.UTF8Encoding]::new($true))

# Main is the primary app. Its ledger is valid JSON but fails the dashboard's checks (empty evidence).
$main="$Out\apps\Ma$([char]0xDF)"; $alpha="$Out\apps\Alpha"; $beta="$Out\apps\Beta"; $gamma="$Out\apps\Gamma"
Put "$main\dashboard\tasks.json" '{"schemaVersion":1,"scope":"S","tasks":[{"id":"t1","owner":"Cy","role":"student","title":"Check fits","status":"awaiting customer review","evidence":""}]}'
# Alpha: deliveries and open questions in its log; an empty ledger.
Put "$alpha\project\log.md" "# Log`n`n## Deliveries`n`n| Date | Delivery | Evidence | Customer review |`n|---|---|---|---|`n| 2026-12-03 | Widget report | tests | Awaiting customer review |`n`n## Open questions for the customer`n`n1. R1: first?`n2. R2: a question that`n   continues here?`n`n## Decisions`n`n1. Not a question.`n"
Put "$alpha\dashboard\tasks.json" "  `r`n"
# Beta: a ledger that is not JSON, and a readable one-idea board. Gamma is configured but missing.
Put "$beta\dashboard\tasks.json" '{"tasks":[ not json'
Put "$beta\board\ideas\20261209-chart.json" '{"id":"20261209-chart","title":"Chart","posted":"2026-12-09"}'

# Language rules call the primary's folder and this one equal. Both have a board file of the same name and time.
$mass="$Out\apps\Mass"
foreach ($folder in $main,$mass) {
  Put "$folder\board\ideas\20261209-same.json" "{""id"":""20261209-same"",""title"":""$(if ($folder.Equals($mass)) {'Mass'} else {'Main'})""}"
  (Get-Item -LiteralPath "$folder\board\ideas\20261209-same.json").LastWriteTimeUtc='2026-12-09T12:00:00'
}

# A Codex session asks a question, from a folder that no longer exists and is not one of the apps.
$testHome=Join-Path $Out 'home'
$gone=Join-Path $env:SystemDrive "R15-gone-folder-$PID"   # Not created.
# An older session, and a configured app, on a drive that does not exist.
$used=[IO.DriveInfo]::GetDrives().Name
$drive=[char[]](90..68) | Where-Object { $used -notcontains "${_}:\" } | Select-Object -First 1
if (!$drive) { throw 'Every drive letter is in use, so a missing drive cannot be simulated.' }
$lostFolder="${drive}:\R15-lost-folder-$PID"; $lostApp="${drive}:\R15-lost-app-$PID"
$old='2026-12-11T18:57:00.000Z'
Put "$testHome\.codex\sessions\s0.jsonl" ((@{timestamp=$old;type='session_meta';payload=@{id='22222222-2222-2222-2222-222222222222';cwd=$lostFolder;timestamp=$old}} | ConvertTo-Json -Compress -Depth 6) + "`n")
$asked='2026-12-11T18:58:00.000Z'   # Not $stamp: the watcher runs in this scope and has its own.
Put "$testHome\.codex\sessions\s1.jsonl" (((@(
  @{timestamp=$asked;type='session_meta';payload=@{id='11111111-1111-1111-1111-111111111111';cwd=$gone;timestamp=$asked}},
  @{timestamp=$asked;type='event_msg';payload=@{type='task_started'}},
  @{timestamp=$asked;type='response_item';payload=@{type='message';role='assistant';phase='commentary';content=@(@{text='Checking office assignments after restart.'})}},
  @{timestamp=$asked;type='response_item';payload=@{type='function_call';name='request_user_input';call_id='c1';arguments=(@{questions=@(@{question='Which colour?'})} | ConvertTo-Json -Compress -Depth 4)}}
) | ForEach-Object { $_ | ConvertTo-Json -Compress -Depth 6 }) -join "`n") + "`n")

# Sessions that spell Alpha's folder other ways, and one Claude chat in it. They are all one app.
$spelled=@($alpha.ToUpperInvariant(),$alpha.Replace('\','/'),"$alpha\","\\?\$($alpha.ToLowerInvariant())")
for ($i=0; $i -lt $spelled.Count; $i++) {
  Put "$testHome\.codex\sessions\a$i.jsonl" ((@{timestamp=$old;type='session_meta';payload=@{id="33333333-3333-3333-3333-33333333333$i";cwd=$spelled[$i];timestamp=$old}} | ConvertTo-Json -Compress -Depth 6) + "`n")
}
Put "$testHome\.claude\projects\$($alpha -replace '[^A-Za-z0-9]','-')\chat-1.jsonl" ((@{type='user';timestamp=$old;message=@{content='Check the report'}} | ConvertTo-Json -Compress -Depth 4) + "`n")

# Two folders that Windows keeps apart but language rules call equal: one is an app that exists, one only an old session's.
$sharp="$Out\apps\Stra$([char]0xDF)e"; $double="$Out\apps\Strasse"
Put "$sharp\project\log.md" '# Log'
Put "$testHome\.codex\sessions\d1.jsonl" ((@{timestamp=$old;type='session_meta';payload=@{id='44444444-4444-4444-4444-444444444444';cwd=$double;timestamp=$old}} | ConvertTo-Json -Compress -Depth 6) + "`n")
Put "$testHome\.codex\sessions\d2.jsonl" ((@{timestamp=$old;type='session_meta';payload=@{id='55555555-5555-5555-5555-555555555555';cwd=$mass;timestamp=$old}} | ConvertTo-Json -Compress -Depth 6) + "`n")

$realHome=$env:USERPROFILE; $realTemp=$env:TMP
# These folders are in the real temporary folder, and the watcher leaves out sessions from there.
try { $env:USERPROFILE=$testHome; $env:TMP=$testHome; . "$copy\watch-office.ps1" -Project $main -Apps $alpha,$beta,$gamma,$lostApp,$sharp } finally { $env:USERPROFILE=$realHome; $env:TMP=$realTemp }

$raw=[IO.File]::ReadAllText("$copy\office-state.js")
$snap=$raw.Substring($raw.IndexOf('{')).TrimEnd(';') | ConvertFrom-Json
function App([string]$path) { $snap.portfolio | Where-Object { $path.Equals($_.path) } }
Check 'the snapshot says it records what Waiting on you needs' ($snap.waitingVersion -eq 1)
Check 'every configured app is in the snapshot, with the primary' (@($main,$alpha,$beta,$gamma | Where-Object { App $_ }).Count -eq 4)
Check 'a question keeps the time it was asked' ((@($snap.agents)[0].request.since) -eq $asked -and @($snap.agents)[0].request.kind -eq 'question')
Check 'progress survives a later tool call on an untitled turn' (@($snap.agents)[0].progress -eq 'Checking office assignments after restart.' -and !@($snap.agents)[0].task)
Check 'deliveries are carried with their app' (@((App $alpha).deliveries).Count -eq 1 -and (App $alpha).deliveries[0].status -eq 'Awaiting customer review')
Check 'open questions are read, continuation lines joined, other sections ignored' (((App $alpha).openQuestions -join '|') -eq 'R1: first?|R2: a question that continues here?')
Check 'an empty ledger is unreadable, not missing' (@((App $alpha).unreadable) -contains 'dashboard/tasks.json (empty file)')
Check 'a ledger that is not JSON is unreadable' (@(@((App $beta).unreadable) -like 'dashboard/tasks.json (*').Count -eq 1)
Check 'a primary ledger that fails the dashboard checks is unreadable' (@((App $main).unreadable) -contains 'dashboard/tasks.json (Missing or invalid evidence.)')
Check 'a configured app folder that is missing is named' (@((App $gamma).unreadable) -contains 'app folder (not found)')
Check 'an old agent folder that is gone is not named' ((App $gone) -and @((App $gone).unreadable).Count -eq 0)
Check 'a session on a missing drive keeps its agent, and its folder is not named' (@($snap.agents | Where-Object { $_.workspace -eq $lostFolder }).Count -eq 1 -and (App $lostFolder) -and @((App $lostFolder).unreadable).Count -eq 0)
Check 'a configured app on a missing drive is named' (@((App $lostApp).unreadable) -contains 'app folder (not found)')
$ofAlpha=@($snap.agents | Where-Object { ([string]$_.workspace).Replace('/','\').TrimEnd('\') -eq $alpha })
Check 'every spelling of an app folder is that app, spelled as configured' ($ofAlpha.Count -eq 5 -and @($ofAlpha | Where-Object { $_.workspace -cne $alpha }).Count -eq 0)
Check 'the app is in the portfolio once, and its Claude chat is read once' (@($snap.portfolio | Where-Object { ([string]$_.path).Replace('/','\').TrimEnd('\') -eq $alpha }).Count -eq 1 -and @($snap.agents | Where-Object { $_.id -eq 'chat-1' }).Count -eq 1)
$paths=@($snap.portfolio | ForEach-Object { $_.path })
Check 'folders that only language rules call equal are two apps' ([Array]::IndexOf($paths,$sharp) -ge 0 -and [Array]::IndexOf($paths,$double) -ge 0)
Check 'a missing folder is not named because its name resembles a configured app' (@($snap.portfolio | Where-Object { $double.Equals($_.path) } | ForEach-Object { $_.unreadable }).Count -eq 0)
Check 'the primary and a look-alike folder each keep their own board' ((App $main).board.files[0].text -like '*"Main"*' -and (App $mass).board.files[0].text -like '*"Mass"*' -and @((App $mass).tasks).Count -eq 0)
Check 'a readable app has nothing unreadable, and its board is carried' (@((App $beta).board.files).Count -eq 1 -and @((App $alpha).unreadable).Count -eq 1)
"$passed checks passed, $failed failed"
Remove-Item -LiteralPath $Out -Recurse -Force
if ($failed) { exit 1 }
