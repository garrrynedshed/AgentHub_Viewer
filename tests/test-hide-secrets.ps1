# R20: checks that keys and passwords are hidden in the snapshot and in the Claude export, with made-up secrets, a made-up home and made-up apps.
# powershell -NoProfile -ExecutionPolicy Bypass -File tests/test-hide-secrets.ps1
param([string]$Out = $env:TEMP, [string]$App = (Split-Path $PSScriptRoot))
$ErrorActionPreference='Stop'
$Out=Join-Path $Out "agenthub-secrets-test-$PID"
New-Item -ItemType Directory -Force $Out | Out-Null
$failed=0; $passed=0
function Check([string]$what,[bool]$ok) { if ($ok) {$script:passed++} else {$script:failed++; "FAIL $what"} }
function Put([string]$path,[string]$text) { New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null; [IO.File]::WriteAllText($path,$text) }
function Lines($records) { (($records | ForEach-Object { $_ | ConvertTo-Json -Compress -Depth 8 }) -join "`n") + "`n" }

# --- The shared cases, as text and inside JSON ---
if (Test-Path -LiteralPath (Join-Path $App 'hide-secrets.ps1')) {
  . (Join-Path $App 'hide-secrets.ps1')
  $cases=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'secret-cases.json')) | ConvertFrom-Json
  foreach ($c in $cases) {
    $want=if ($null -ne $c.want) {$c.want} else {$c.text}
    $shown=Hide-Text $c.text
    Check "$($c.name): [$shown]" ($shown -ceq $want -and (Hide-Text $shown) -ceq $want)
    $file=@{note=$c.text} | ConvertTo-Json -Compress   # An idea file, held as one string in the snapshot.
    $json=Hide-Json (@{n=1;text=$c.text;file=$file} | ConvertTo-Json -Compress) | ConvertFrom-Json
    Check "$($c.name), in JSON" ($json.n -eq 1 -and $json.text -ceq $want -and ($json.file | ConvertFrom-Json).note -ceq $want)
  }
  $ordinary='{"a": "the password page",  "token": 5, "secret": null, "tokens": {"password": ""}}'
  Check 'ordinary JSON is not changed by a byte' ((Hide-Json $ordinary) -ceq $ordinary)
  $pair=Hide-Json '{"password": "made \"up\" \\", "db_pwd":-12, "apiKey" : "x", "b": ["token=madeup"]}'
  Check 'a name and its value in two strings' ($pair -ceq '{"password": "[hidden password]", "db_pwd":"[hidden password]", "apiKey" : "[hidden key]", "b": ["token=[hidden key]"]}')
  Check 'JSON that is cut off is replaced' ((Hide-Json '{"a":"password: madeup') -notmatch 'madeup')
  # A rules file that can't be read, and a text that takes too long.
  $file=$secretRuleFile; $rules=$secretRules
  $secretRuleFile="$Out\none.inc"; $secretRules=@()
  Check 'no rules: the text is replaced' ((Hide-Text 'madeup') -ceq $notChecked -and (Hide-Json '{"a":"madeup"}') -notmatch 'madeup')
  $secretRuleFile=$file; $secretRules=$rules
  Check 'a text that takes too long is replaced' ((Hide-Text ('sk-a-'*400000 + ' password: madeup')) -ceq $notChecked)
} else { Check 'the hiding rules exist' $false }

# --- The watcher, from a copy with its own mutex ---
$copy=New-Item -ItemType Directory (Join-Path $Out 'hub')
foreach ($name in 'hide-secrets.ps1','secret-rules.inc','activity-log.ps1','github-status.ps1','read-management-dashboard.ps1','read-delivery-records.ps1','Export-ClaudeContext.ps1') { Copy-Item (Join-Path $App $name) $copy -ErrorAction SilentlyContinue }
$code=[IO.File]::ReadAllText((Join-Path $App 'watch-office.ps1'))
$mutex="'Local\AgentHub_ViewPlatform_Watcher'"; $sleep='Start-Sleep -Seconds 2'
if (!$code.Contains($mutex) -or !$code.Contains($sleep)) { throw 'The watcher changed; update this test first.' }
[IO.File]::WriteAllText("$copy\watch-office.ps1",$code.Replace($mutex,'([guid]::NewGuid().ToString())').Replace($sleep,'break'),[Text.UTF8Encoding]::new($true))

# Every made-up secret has MADEUP in it, so one search finds any part that is left.
$key='sk-ant-usr01-'+('MADEUP0madeup_-'*6)+'end'   # 106 characters, like a real one.
$key=$key.Substring(0,106)
$say="Use $key now"; $cut=('word '*54)+$key            # The watcher cuts at 280 characters, inside the key.
$main="$Out\apps\Main"; $other="$Out\apps\Other"; $testHome=Join-Path $Out 'home'; $at='2026-12-11T18:58:00.000Z'
Put "$main\dashboard\tasks.json" (@{schemaVersion=1;scope="Scope $key";tasks=@(@{id='t1';owner='Cy';role='student';title="Task password: MADEUP1";status='active';evidence="e $key"})} | ConvertTo-Json -Depth 5)
Put "$main\project\requirements.md" "**Project confidence: 50%, gate: 70%**`n`n| ID | Requirement | Priority | Clear 25 | Testable 20 | Feasible 25 | Designed 10 | Proven 20 | Blocker | Score |`n|---|---|---|---|---|---|---|---|---|---|`n| R1 | Log in with token=MADEUP2 | Must | 25 | 20 | 25 | 10 | 0 | needs $key | 60 |`n"
Put "$main\project\log.md" "## Deliveries`n`n| 2026-12-03 | Build $key | x | Awaiting, api key: MADEUP3 |`n`n## Open questions for the customer`n`n1. Is $key right?`n"
Put "$other\project\requirements.md" "| R2 | Other $key | Must | 25 | 20 | 25 | 10 | 0 | none | 80 |`n"
Put "$other\dashboard\tasks.json" (@{tasks=@(@{id='t2';title="Other $key";status='active';owner='Cy'})} | ConvertTo-Json -Depth 5)
Put "$main\board\ideas\a.json" (@{id='a';title="Idea $key";description="Say `"password: MADEUP4`" twice\";password='MADEUP5';pwd=1234;posted='2026-12-09'} | ConvertTo-Json)
Put "$main\board\ideas\b.json" "{ not json, $key"
Put "$main\board\pm-record.json" (@{decisions=@(@{idea='a';note="Because $key"})} | ConvertTo-Json -Depth 5)
function Codex($type,$payload) { @{timestamp=$at;type=$type;payload=$payload} }
function Meta($id,$name) { Codex 'session_meta' @{id=$id;cwd=$main;timestamp=$at;agent_role='designer';agent_nickname=$name} }
$one='11111111-1111-1111-1111-11111111111'
Put "$testHome\.codex\sessions\s1.jsonl" (Lines @((Meta "${one}1" 'Ann'),(Codex 'event_msg' @{type='user_message';message=$cut}),
  (Codex 'response_item' @{type='function_call';name='send_message';call_id='c1';arguments=(@{target='Ben';message=$say} | ConvertTo-Json -Compress)}),
  (Codex 'event_msg' @{type='agent_message';message=$say}),(Codex 'event_msg' @{type='task_complete';last_agent_message=$cut;started_at=0;turn_id='x'})))
Put "$testHome\.codex\sessions\s2.jsonl" (Lines @((Meta "${one}2" "Ben $key"),(Codex 'response_item' @{type='message';role='user';content=@(@{text="Sk-ant-usr01-MADEUP first"})}),
  (Codex 'response_item' @{type='function_call';name='request_user_input';call_id='c2';arguments=(@{questions=@(@{question="Is $key right?"})} | ConvertTo-Json -Compress -Depth 4)}),
  (Codex 'response_item' @{type='message';role='assistant';content=@(@{text='the password page, token usage: 323,050'})})))
Put "$testHome\.codex\sessions\s3.jsonl" (Lines @((Meta "${one}3" 'Cy'),(Codex 'response_item' @{type='function_call';name='exec';call_id='c3';arguments=(@{sandbox_permissions='require_escalated';justification='Run';cmd="login --password=MADEUP6"} | ConvertTo-Json -Compress)})))
$claude="$testHome\.claude\projects\$($main -replace '[^A-Za-z0-9]','-')"
Put "$claude\chat.jsonl" (Lines @(@{type='user';timestamp=$at;message=@{content=$cut}},@{type='assistant';timestamp=$at;message=@{id='m';model='m';stop_reason='end_turn';content=@(@{type='text';text=$say})}}))
Put "$claude\ask.jsonl" (Lines @(@{type='user';timestamp=$at;message=@{content='the password page'}},@{type='assistant';timestamp=$at;message=@{content=@(@{type='tool_use';id='q';name='AskUserQuestion';input=@{questions=@(@{question="Bearer MADEUP0madeup0?"})}})}}))
Put "$claude\chat\subagents\agent-h.jsonl" (Lines @(@{type='user';timestamp=$at;message=@{content=$say}},@{type='assistant';timestamp=$at;message=@{id='h';model='m';stop_reason='end_turn';content=@(@{type='text';text=$cut})}}))
Put "$claude\chat\subagents\agent-h.meta.json" (@{agentType='programmer';description="Check $key";finished=$true} | ConvertTo-Json)
Put "$claude\notes.md" "Use $key`n"

$realHome=$env:USERPROFILE; $realTemp=$env:TMP
# These folders are in the real temporary folder, and the watcher leaves out sessions from there.
function Watch { try { $env:USERPROFILE=$testHome; $env:TMP=$testHome; & "$copy\watch-office.ps1" -Project $main -Apps $other } finally { $env:USERPROFILE=$realHome; $env:TMP=$realTemp } }
Watch
$raw=[IO.File]::ReadAllText("$copy\office-state.js")
$snap=$raw.Substring($raw.IndexOf('{')).TrimEnd(';') | ConvertFrom-Json
Check "no part of a made-up secret is in the snapshot ($([regex]::Matches($raw,'(?i)MADEUP').Count) found)" ($raw -notmatch '(?i)MADEUP')
Check 'nor in any other file the watcher wrote' (!(Get-ChildItem $copy -File | Where-Object { $_.Name -like '*.local.txt' -or $_.Name -like 'office-state*' } | Select-String 'MADEUP'))
function Agent([string]$id) { $snap.agents | Where-Object { $_.id -eq $id } }
$short=('word '*54)+'[hidden ke'
Check 'a key is hidden before the text is cut' ((Agent "${one}1").task -ceq $short -and @((Agent "${one}1").history)[0].summary -ceq $short -and (Agent 'chat').task -ceq $short)
Check 'the rest of the text is kept' ((Agent 'chat').lastResult -ceq 'Use [hidden key] now' -and (Agent "${one}2").request.text -ceq 'Is [hidden key] right?' -and (Agent "${one}3").request.text -ceq 'Run login --password=[hidden password]')
Check 'a completed turn of a helper' (@((Agent 'agent-h').history)[0].task -ceq 'Check [hidden key]' -and @((Agent 'agent-h').history)[0].summary -ceq $short)
Check 'a message between agents' (@($snap.events | Where-Object { $_.sharedTask -ceq 'Use [hidden key] now' }).Count -eq 1)
Check 'ordinary text is not changed' ((Agent "${one}2").action -ceq 'the password page, token usage: 323,050' -and (Agent 'ask').task -ceq 'the password page')
$app1=$snap.portfolio | Where-Object { $_.path -eq $main }; $idea=@($app1.board.files | Where-Object { $_.name -eq 'a.json' })[0].text | ConvertFrom-Json
Check 'an idea is still a readable file' ($idea.title -ceq 'Idea [hidden key]' -and $idea.description -ceq 'Say "password: [hidden password] twice\' -and $idea.password -ceq '[hidden password]' -and $idea.pwd -ceq '[hidden password]')
Check 'requirements, tasks, deliveries and questions are still there' ($app1.requirements.title -ceq 'Log in with token=[hidden key]' -and $app1.tasks.title -ceq 'Task password: [hidden password]' -and $app1.deliveries.title -ceq 'Build [hidden key]' -and @($app1.openQuestions)[0] -ceq 'Is [hidden key] right?')

# The export of conversations for Claude.
$env:USERPROFILE=$testHome
try { $null=& "$copy\Export-ClaudeContext.ps1" -Destination "$Out\export" } finally { $env:USERPROFILE=$realHome }
$made=@(Get-ChildItem "$Out\export" -Recurse -File)
Check 'the Claude export has every file and no made-up secret' ($made.Count -eq 11 -and !($made | Select-String 'MADEUP'))
$bad=0; foreach ($f in $made | Where-Object { $_.Extension -eq '.jsonl' }) { foreach ($line in [IO.File]::ReadAllLines($f.FullName)) { try { $null=$line | ConvertFrom-Json } catch { $bad++ } } }
Check 'every exported record can still be read' ($bad -eq 0)

# The rules can't be read: the watcher goes on, and shows no text.
Put "$copy\secret-rules.inc" 'damaged'
$secretRules=@()
Watch
$raw=[IO.File]::ReadAllText("$copy\office-state.js"); $snap=$raw.Substring($raw.IndexOf('{')).TrimEnd(';') | ConvertFrom-Json
Check 'without rules, only the app folders are listed' ($raw -notmatch '(?i)MADEUP|word' -and @($snap.portfolio).Count -eq 2 -and !@($snap.agents).Count -and @($snap.portfolio)[0].unreadable -like '*could not check*')
"$passed checks passed, $failed failed"
Remove-Item -LiteralPath $Out -Recurse -Force
if ($failed) { exit 1 }
