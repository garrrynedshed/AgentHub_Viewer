# R26: checks that an app's project/requirements.md is named when it could not be read, with a made-up home and made-up apps.
# powershell -NoProfile -ExecutionPolicy Bypass -File tests/test-requirements-watcher.ps1
param([string]$Out = $env:TEMP, [string]$App = (Split-Path $PSScriptRoot), [string]$Watcher = (Join-Path $App 'watch-office.ps1'))
$ErrorActionPreference='Stop'
$Out=Join-Path $Out "agenthub-requirements-test-$PID"
$failed=0; $passed=0
function Check([string]$what,[bool]$ok) { if ($ok) {$script:passed++} else {$script:failed++; "FAIL $what"} }
function Put([string]$path,[string]$text,$encoding=[Text.UTF8Encoding]::new($false)) { New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null; [IO.File]::WriteAllText($path,$text,$encoding) }

$copy=New-Item -ItemType Directory -Force (Join-Path $Out 'hub')
foreach ($name in 'hide-secrets.ps1','secret-rules.inc','activity-log.ps1','github-status.ps1','read-management-dashboard.ps1','read-delivery-records.ps1') { Copy-Item (Join-Path $App $name) $copy }
$code=[IO.File]::ReadAllText($Watcher)
$mutex="'Local\AgentHub_ViewPlatform_Watcher'"; $sleep='Start-Sleep -Seconds 2'
if (!$code.Contains($mutex) -or !$code.Contains($sleep)) { throw 'The watcher changed; update this test first.' }
[IO.File]::WriteAllText("$copy\watch-office.ps1",$code.Replace($mutex,'([guid]::NewGuid().ToString())').Replace($sleep,'break'),[Text.UTF8Encoding]::new($true))

# Garden and Lake will be locked. Book is saved in the old Windows encoding. Kite has no requirements file, Lamp no project folder. Mill is good. Torn has a damaged row.
$names='Garden','Lake','Book','Kite','Lamp','Mill','Torn'
$table="**Project confidence: 80%, gate: 70%**`n`n| ID | Requirement | Priority | Clear 25 | Testable 20 | Feasible 25 | Designed 10 | Proven 20 | Blocker | Score |`n|---|---|---|---|---|---|---|---|---|---|`n| R1 | Caf$([char]0xE9) sign | Must | 25 | 20 | 25 | 10 | 0 | none | 80 |`n"
foreach ($name in $names) {
  Put "$Out\apps\$name\dashboard\tasks.json" '{"schemaVersion":1,"scope":"S","tasks":[{"id":"t1","owner":"Cy","role":"student","title":"Check fits","status":"active","evidence":"none yet"}]}'
  if ($name -notin 'Kite','Lamp') { Put "$Out\apps\$name\project\requirements.md" $table $(if ($name -eq 'Book') {[Text.Encoding]::GetEncoding(1252)} else {[Text.UTF8Encoding]::new($false)}) }
}
Put "$Out\apps\Torn\project\requirements.md" ($table+"| R2 | Two | halves | Must | 25 | 20 | 25 | 10 | 0 | none | 80 |`n")
Put "$Out\apps\Kite\project\log.md" '# Log'
# A listed delivery already says why the file could not be read. The app is still named once.
Put "$Out\apps\Lake\project\log.md" "## Deliveries`n`n| Date | Delivery | Status |`n|---|---|---|`n| 2026-12-03 | R1 Sign | Awaiting customer review |`n"

$testHome=Join-Path $Out 'home'; New-Item -ItemType Directory -Force "$testHome\.codex\sessions","$testHome\.claude\projects" | Out-Null
# One pass with this app as the main one. The watcher leaves out sessions from the temporary folder, so that is made up too.
function Watch([string]$main) {
  $realHome=$env:USERPROFILE; $realTemp=$env:TMP
  try { $env:USERPROFILE=$testHome; $env:TMP=$testHome; & "$copy\watch-office.ps1" -Project "$Out\apps\$main" -Apps ($names | ForEach-Object { "$Out\apps\$_" }) } finally { $env:USERPROFILE=$realHome; $env:TMP=$realTemp }
  $raw=[IO.File]::ReadAllText("$copy\office-state.js"); Remove-Item "$copy\office-state.js"
  $script:snap=$raw.Substring($raw.IndexOf('{')).TrimEnd(';') | ConvertFrom-Json
}
function App([string]$name) { $snap.portfolio | Where-Object { $_.path -eq "$Out\apps\$name" } }
function Named([string]$name) { @((App $name).unreadable) -join '|' }
$locked='project/requirements.md (file unavailable)'; $encoding='project/requirements.md (invalid text encoding)'

$held=@('Garden','Lake' | ForEach-Object { [IO.File]::Open("$Out\apps\$_\project\requirements.md",'Open','Read','None') })
try { Watch 'Garden' } finally { $held | ForEach-Object { $_.Dispose() } }
Check "a locked file in the main app is named once: [$(Named Garden)]" ((Named Garden) -ceq $locked)
Check "a locked file in another app is named once: [$(Named Lake)]" ((Named Lake) -ceq $locked)
Check 'its delivery still gives the reason' (@((App Lake).deliveries[0].parts | Where-Object { $_.state -eq 'could not read' -and $_.note -eq 'file unavailable' }).Count -gt 0)
Check "a wrongly encoded file in another app is named once: [$(Named Book)]" ((Named Book) -ceq $encoding)
Check 'a missing file or folder is not named' ((App Kite) -and (App Lamp) -and !(Named Kite) -and !(Named Lamp))
Check 'a good file is not named, and its requirement is read' (!(Named Mill) -and (App Mill).requirements.title -ceq "Caf$([char]0xE9) sign")
Check 'every app still loads its tasks' (@($snap.portfolio).Count -eq 7 -and @($snap.portfolio | Where-Object { $_.tasks.title -ceq 'Check fits' }).Count -eq 7)

Watch 'Book'
Check "a wrongly encoded file in the main app is not named, because its requirement is read: [$(Named Book)]" (!(Named Book) -and (App Book).requirements.id -eq 'R1')
Check 'a file that is no longer locked is not named' (!(Named Garden) -and !(Named Lake) -and (App Garden).requirements.id -eq 'R1')
foreach ($name in 'Kite','Lamp','Mill') { Watch $name; Check "the main app $name is not named: [$(Named $name)]" ((App $name) -and !(Named $name)) }
Watch 'Torn'
Check "a damaged table in the main app, which hides all its requirements, is named once: [$(Named Torn)]" ((Named Torn) -ceq 'project/requirements.md (Malformed row at line 6.)' -and !(App Torn).requirements)
"$passed checks passed, $failed failed"
Remove-Item -LiteralPath $Out -Recurse -Force
if ($failed) { exit 1 }
