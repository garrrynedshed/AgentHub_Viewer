# R17. One real watcher pass on synthetic projects and a separate user profile.
# -Template saves the synthetic snapshot for testing a private Viewer build.
param([string]$Template)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$work=Join-Path $env:TEMP ('hub-r17-'+[guid]::NewGuid().ToString('N'))
$copy=Join-Path $work 'watcher'
$profilePath=Join-Path $work 'home'
$checks=0
function Check($description,$ok) {
    if (!$ok) { throw "Failed: $description" }
    $script:checks++
}
function Read-Part($row,$kind) { $row.parts | Where-Object kind -eq $kind }
function Put($path,$text) { [IO.File]::WriteAllText($path,$text) }
try {
    $null=New-Item -ItemType Directory -Path $copy,$profilePath,"$profilePath\.codex\sessions","$profilePath\.claude\projects"
    foreach ($name in 'read-delivery-records.ps1','hide-secrets.ps1','secret-rules.inc','activity-log.ps1','github-status.ps1','read-management-dashboard.ps1') {
        Copy-Item -LiteralPath (Join-Path $root $name) -Destination $copy
    }
    $source=[IO.File]::ReadAllText("$root\watch-office.ps1")
    $source=$source.Replace('Local\AgentHub_ViewPlatform_Watcher','Local\AgentHub_R17_'+$PID).Replace('Start-Sleep -Seconds 2','break')
    if (!$source.Contains('Local\AgentHub_R17_') -or $source.Contains('Start-Sleep -Seconds 2')) { throw 'Update the watcher fixture' }
    [IO.File]::WriteAllText("$copy\watch-office.ps1",$source,[Text.UTF8Encoding]::new($true))
    $apps=@('Garden','Lake','Book','Alpha','Beta' | ForEach-Object { Join-Path $work $_ })
    foreach ($app in $apps) { $null=New-Item -ItemType Directory -Path "$app\project" }
    foreach ($app in 'Alpha','Beta') {
        Copy-Item "$root\prototypes\R17-before-you-accept\cases\$app\project\*.md" "$work\$app\project"
    }
    $longTest='The student reads the total, checks the printed tax and compares it with the amount paid. '*10
    $longResult='The first four customers confirmed the order amount. The fifth customer requested a second copy. '*10
    Put "$work\Garden\project\requirements.md" @"
| ID | Requirement | Testable 20 | Proven 20 |
|---|---|---|---|
| R1 | Count packets | 20 | 20 |
| R2 | Receipts | 20 | - |
| R3 | Colour labels | - | - |
| R4 | Check print runs | 20 | - |

## R1 Count packets
- **Agreed acceptance test** (customer, 2026-11-20): Place three packets in the tray and read the counter.
- **Evidence, Proven**: Three packets counted.
## R2: Receipts
- **Reconfirmation, customer, 2026-12-09.** "Yes, use this test." Both confirm the same test.
- **Testable 20, customer, 2026-12-09.** $([char]0x201c)Yes, approve the acceptance test.$([char]0x201d) Print and email the same receipt.
## R3: Colour labels
- **Previous acceptance test** (replaced): OLD_REPLACED
- **Proposed acceptance test**: Read the green label in daylight.
- **Not tested**: The red label in sunlight.
## R4: Check print runs
- **Agreed acceptance test**: $longTest
"@
    $log=@"
## Deliveries
| Date | Delivery | Requirement covered | Tasks | Acceptance test result | Version checked | Not checked | Status |
|---|---|---|---|---|---|---|---|
| 2026-11-21 | Packet counter | R1 (whole) | Garden: count | Student counted three packets. | Garden 1.0 | Overflow was not tried. | Awaiting customer review |
| 2026-11-23 | Colour labels | R3 (whole) | Garden: green | Read by two people. | Garden 1.1 | | Awaiting customer review |
| 2026-11-24 | Paper receipts | R2 (part): paper only | Garden: receipt | Paper copy printed. | Garden 1.2 | None known | Awaiting customer review |
| 2026-11-25 | Label artwork | None | Garden: logo | Two colours compared. | Garden 1.3 | None known | Awaiting customer review |
| 2026-11-26 | Compare receipts on the screen and in print across five orders with mixed tax rates and several refunds in the same shift | R4 (whole) | Garden: print | $longResult | Garden 1.4 | Weekend shifts | Awaiting customer review |
| 2026-11-28 | Two checks | R1 (whole), R2 (part): emailed only | Garden: two | Both observations recorded. | Garden 1.5 | Untested cases | Awaiting customer review |
"@
    Put "$work\Garden\project\log.md" ($log.Replace("review |","review |   "))
    Put "$work\Lake\project\log.md" @"
## Deliveries
| Date | Delivery | Status |
|---|---|---|
| 2026-11-22 | R1 Lake signal | Awaiting customer review |
"@
    Put "$work\Lake\project\requirements.md" @"
| ID | Requirement | Testable 20 | Proven 20 |
|---|---|---|---|
| R1 | Lake signal | 20 | - |
## R1: Lake signal
- **Agreed acceptance test**: The signal flashes twice.
"@
    Put "$work\Book\project\log.md" @"
## Deliveries
| Date | Delivery | Status |
|---|---|---|
| 2026-11-27 | R1 Book cover | Awaiting customer review |
"@
    $homeOld=$env:USERPROFILE; $tempOld=$env:TMP
    try {
        $env:USERPROFILE=$profilePath; $env:TMP=$profilePath
        & "$copy\watch-office.ps1" -Project $apps[0] -Apps $apps
    } finally { $env:USERPROFILE=$homeOld; $env:TMP=$tempOld }
    $raw=[IO.File]::ReadAllText("$copy\office-state.js")
    $snap=$raw.Substring($raw.IndexOf('{')).TrimEnd(';') | ConvertFrom-Json
    function Rows($name) { ($snap.portfolio | Where-Object { (Split-Path $_.path -Leaf) -eq $name }).deliveries }
    $garden=@(Rows 'Garden')
    $full=$garden[0]
    Check 'six rows including spaces after the final separator' ($garden.Count -eq 6 -and @($garden|Where-Object status -ne 'Awaiting customer review').Count -eq 0)
    Check 'parts ordered' (($full.parts.kind -join ',') -eq 'requirement,unchecked,test,result,proof,version')
    Check 'six parts with sources' (@($full.parts|Where-Object {$_.state -eq 'copied' -and $_.line -gt 0 -and $_.file}).Count -eq 6)
    Check 'complete delivery' ($full.parts[0].text -ceq 'Count packets' -and $full.parts[0].note -like '*all of R1*' -and $full.parts[1].text -ceq 'Overflow was not tried.' -and $full.parts[2].text -ceq '- **Agreed acceptance test** (customer, 2026-11-20): Place three packets in the tray and read the counter.' -and $full.parts[3].text -ceq 'Student counted three packets.' -and $full.parts[4].text -ceq '- **Evidence, Proven**: Three packets counted.' -and $full.parts[4].note -like 'Recorded as proven*' -and $full.parts[5].text -ceq 'Garden 1.0')
    Check 'primary deliveries also have records' ($snap.deliveries[0].parts.Count -eq 6)
    Check 'proposed test retained and labelled' ((Read-Part $garden[1] test).text -like '*Proposed acceptance test*' -and (Read-Part $garden[1] test).note -like '*does not say you agreed*')
    Check 'replaced test absent' (!$raw.Contains('OLD_REPLACED') -and !$raw.Contains('HIDDEN old Alpha'))
    Check 'requirement fallback' ((Read-Part $garden[1] unchecked).text -like '*red label*' -and (Read-Part $garden[1] unchecked).note -like '*not for this delivery*')
    Check 'part' ($garden[2].parts[1].text -ceq 'R2 (part): paper only' -and (Read-Part $garden[2] proof).note -like '*all of R2*')
    Check 'later test' ((Read-Part $garden[2] test).note -like '*2026-12-09*after*2026-11-24*')
    $scoredTest=Read-Part $garden[2] test
    Check 'scored test shows the approved test body once' ($scoredTest.state -eq 'copied' -and $scoredTest.text.EndsWith('Print and email the same receipt.') -and $scoredTest.note -notlike '*does not say you agreed*')
    Check 'none known caution' ((Read-Part $garden[2] unchecked).note -like '*everything was checked*')
    Check 'no requirement' (@($garden[3].parts|Where-Object note -like '*names no requirement*').Count -eq 3)
    Check 'long text' ((Read-Part $garden[4] result).text -ceq $longResult.Trim() -and (Read-Part $garden[4] test).text.EndsWith($longTest.Trim()))
    Check 'several requirements' (((Read-Part $garden[5] test).id -join ',') -eq 'R1,R2')
    $lake=Rows Lake
    Check 'same ID, different app' ((Read-Part $lake test).text -ceq '- **Agreed acceptance test**: The signal flashes twice.' -and ($garden|ConvertTo-Json -Depth 8) -notlike '*signal flashes*')
    Check 'gaps' (@($lake.parts | Where-Object state -eq 'not recorded').Count -eq 3 -and (Read-Part $lake result).note -eq 'The table this delivery is in has no place for a result.')
    Check 'unknown coverage' ($lake.parts[0].note -like '*Whether*this delivery*')
    Check 'unreadable requirements' (@((Rows Book).parts | Where-Object { $_.state -eq 'could not read' -and $_.file -eq 'project/requirements.md' -and $_.note }).Count -eq 3)
    Check 'unreadable reason distinct from a gap' ((Rows Book).parts[0].note -eq 'file not found')
    $alpha=@(Rows Alpha)
    Check 'old and new tables' ($alpha.Count -eq 10 -and $alpha[9].status -eq 'Yes, accepted 2026-11-02')
    Check 'source lines' ($alpha[3].line -eq 10 -and (Read-Part $alpha[3] test).line -eq 15)
    Check 'escaped pipe' ((Read-Part $alpha[3] result).text -ceq 'Alpha counted **12** of 12 ('+ [char]96 + 'count.log' + [char]96 + ' \| run 2).')
    Check 'multiple agreed tests' ((Read-Part $alpha[6] test).note -like '2 agreed tests*')
    Check 'malformed row' ((Read-Part $alpha[8] result).note -like '*different columns*')
    Check 'legacy fallback' ((Read-Part (Rows Beta) result).text -like '*turned green twice*')
    . "$root\read-delivery-records.ps1"
    function Scored-TestPart([string[]]$entries,[string]$score='20') {
        $rows=@(@{date='2026-12-13';title='Trial';line=5;head=@('Requirement covered');cells=@('R22 (whole)')})
        $lines=@('| ID | Requirement | Testable 20 | Proven 20 |',"| R22 | Trial | $score | 20 |",'## R22: Trial')+$entries
        Add-DeliveryRecords $rows $lines ''
        Read-Part $rows[0] test
    }
    $approved='- **Testable 20, customer, 2026-12-13.** "Yes, use this test." Turn the key and check the light.'
    Check 'straight quotes and same-day scored test' (($part=Scored-TestPart @($approved)).state -eq 'copied' -and $part.line -eq 4 -and !$part.note)
    Check 'scored test still needs a recorded body' ((Scored-TestPart @('- **Testable 20.** "Yes, use this test."')).state -eq 'not recorded')
    Check 'legacy wording in a score heading does not supply a test body' ((Scored-TestPart @('- **Testable 20, confirmed acceptance test.** "Yes, use this test."')).state -eq 'not recorded')
    Check 'scored test reference alone is not a body' ((Scored-TestPart @('- **Testable 20.** "Yes, use this test." See above.')).state -eq 'not recorded')
    Check 'scored reconfirmation alone is not a body' ((Scored-TestPart @('- **Testable 20.** "Yes, use this test." Both confirm the same test. Counted once.')).state -eq 'not recorded')
    Check 'draft heading does not approve a scored test' ((Scored-TestPart @($approved.Replace('Testable 20,','Testable 20, draft,'))).state -eq 'not recorded')
    Check 'conditional quote does not approve a scored test' ((Scored-TestPart @($approved.Replace('use this test.','use this test if the customer agrees.'))).state -eq 'not recorded')
    Check 'a revised ledger score still blocks an agreed test' ((Scored-TestPart @($approved) '0').note -like '*no longer confirms it as testable*')
    Check 'mixed agreed test headings are ambiguous' (($part=Scored-TestPart @($approved,'- **Agreed acceptance test:** Confirm a separate result.')).state -eq 'not recorded' -and $part.note -like '2 agreed tests*')
    if ($Template) {
        $sample=@(foreach ($name in 'Garden','Lake','Book') {
            @{path="F:\$name";hasLedger=$true;tasks=@();deliveries=@(Rows $name)}
        })
        $data=@{waitingVersion=1;updated='__NOW__';primaryWorkspace='F:\Garden';portfolio=$sample;agents=@();events=@();deliveries=$garden}
        Put $Template ('window.officeSnapshot = '+($data|ConvertTo-Json -Compress -Depth 9)+';')
    }
    "$checks delivery checks passed, 0 failed"
} finally {
    if ((Test-Path -LiteralPath $work) -and (Resolve-Path -LiteralPath $work).Path -eq $work -and (Split-Path $work -Leaf) -match '^hub-r17-[0-9a-f]{32}$') {
        Remove-Item -LiteralPath $work -Force -Recurse
    }
}

