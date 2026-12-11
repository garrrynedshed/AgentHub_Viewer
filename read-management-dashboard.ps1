# Dashboard records are data files in the observed project. Only this Hub-owned script is executed.
function Read-ManagementDashboard([string]$ProjectRoot) {
    $issues = [Collections.Generic.List[string]]::new()
    $dashboard = @{
        scope = ''; tasks = @(); tokens = @(@{owner=$null; total=$null})
        asOfUtc = $null; coverage = ''; gate = $null; issues = @()
    }
    $result = @{requirements=@(); confidence=$null; dashboard=$dashboard}
    function Read-Record($filename) {
        $record = Get-Content -LiteralPath (Join-Path $ProjectRoot "dashboard/$filename") -Encoding UTF8 -Raw -ErrorAction Stop | ConvertFrom-Json -ErrorAction Stop
        if ($record.schemaVersion -ne 1) { throw 'Unsupported schema version.' }
        return $record
    }
    function Required-Text($item,[string]$key) {
        if ($item.$key -isnot [string] -or [string]::IsNullOrWhiteSpace($item.$key)) { throw "Missing or invalid $key." }
        return $item.$key.Trim()
    }
    try {
        $lines = @(Get-Content -Encoding UTF8 -LiteralPath (Join-Path $ProjectRoot 'project/requirements.md') -ErrorAction Stop)
        $gate = $null
        $header = -1
        for ($i=0; $i -lt $lines.Count; $i++) {
            if ($lines[$i] -match '^\*\*Project confidence:.*?\bgate:\s*(\d{1,3})%') { $gate = [int]$Matches[1] }
            if ($lines[$i] -match '^\|\s*ID\s*\|\s*Requirement\s*\|') { $header = $i }
        }
        if ($null -eq $gate -or $gate -gt 100 -or $header -lt 0 -or $lines[$header+1] -notmatch '^\|\s*-') { throw 'Missing gate or requirements table.' }
        $headings = @($lines[$header].Trim().Trim('|').Split('|') | ForEach-Object {$_.Trim()})
        $columns = @{}
        foreach ($name in 'ID','Requirement','Priority','Clear 25','Testable 20','Feasible 25','Designed 10','Proven 20','Blocker','Score') {
            $columns[$name]=[array]::IndexOf($headings,$name)
            if ($columns[$name] -lt 0) { throw "Missing column $name." }
        }
        $rows = @()
        $ids = @{}
        for ($i=$header+2; $i -lt $lines.Count -and $lines[$i].TrimStart().StartsWith('|'); $i++) {
            $cells = @($lines[$i].Trim().Trim('|').Split('|') | ForEach-Object {$_.Trim()})
            if ($cells.Count -ne $headings.Count) { throw "Malformed row at line $($i+1)." }
            $id=$cells[$columns.ID]; $title=$cells[$columns.Requirement]; $priority=$cells[$columns.Priority]; $blocker=$cells[$columns.Blocker]
            $score=$cells[$columns.Score]; $proof=$cells[$columns['Proven 20']]
            if ($id -notmatch '^R\d+$' -or $ids.ContainsKey($id) -or !$title -or !$priority -or !$blocker -or $score -notmatch '^\d+$' -or [int]$score -gt 100) { throw "Invalid requirement at line $($i+1)." }
            $ids[$id]=$true
            if ($proof -in @('', '-', [string][char]0x2013, [string][char]0x2014)) { $proof=0 }
            if ("$proof" -notmatch '^\d+$' -or [int]$proof -gt 20) { throw "Invalid proof points for $id." }
            if ($blocker -ne 'none') { $score=[Math]::Min(60,[int]$score) }
            $remaining = @(
                if ($cells[$columns['Clear 25']] -ne '25') {'Clarify requirement'}
                if ($cells[$columns['Testable 20']] -ne '20') {'Agree acceptance test'}
                if ($cells[$columns['Feasible 25']] -ne '25') {'Confirm feasibility'}
                if ($cells[$columns['Designed 10']] -ne '10') {'Approve design'}
                if ([int]$proof -ne 20) {'Verify acceptance test'}
                if ($blocker -ne 'none') {$blocker}
            )
            $rows += @{id=$id; title=$title; priority=$priority; blocker=$blocker; score=[int]$score; provenPoints=[int]$proof; proven=([int]$proof -eq 20); remaining=$remaining}
        }
        if (!$rows.Count) { throw 'Empty requirements table.' }
        $result.requirements = $rows
        $dashboard.gate = $gate
        $must = @($rows | Where-Object {$_.priority -eq 'Must'} | ForEach-Object {$_.score})
        if ($must.Count) { $result.confidence = [int](($must | Measure-Object -Minimum).Minimum) }
        else { $issues.Add('No Must requirements.') }
    } catch { $issues.Add("requirements.md: $($_.Exception.Message)") }
    try {
        $record = Read-Record 'tasks.json'
        $scope = Required-Text $record 'scope'
        if ($record.tasks -isnot [array]) { throw 'Expected an array of assignments.' }
        $list = @()
        $ids = @{}
        foreach ($task in $record.tasks) {
            $row = @{}
            foreach ($key in 'id','owner','role','title','status','evidence') { $row[$key] = Required-Text $task $key }
            if ($row.status -eq 'in progress') { $row.status='active' }
            if ($ids.ContainsKey($row.id)) { throw "Duplicate assignment $($row.id)." }
            $usageValue=$task.PSObject.Properties['tokensUsed']
            if ($usageValue -and ($usageValue.Value -is [long] -or $usageValue.Value -is [int]) -and $usageValue.Value -ge 0) {
                $row.tokensUsed=$usageValue.Value
            }
            $ids[$row.id]=$true
            $list+=$row
        }
        $dashboard.tasks=$list; $dashboard.scope=$scope
    } catch { $issues.Add("tasks.json: $($_.Exception.Message)") }
    try {
        $record = Read-Record 'tokens.json'
        $coverage = Required-Text $record 'coverage'
        $stamp = [DateTimeOffset]::Parse($record.asOfUtc,[cultureinfo]::InvariantCulture)
        if ($record.tokens -isnot [array]) { throw 'Expected an array of token buckets.' }
        $list=@(); $owners=@{}
        foreach ($bucket in $record.tokens) {
            if ($null -eq $bucket.PSObject.Properties['total'] -or $null -eq $bucket.PSObject.Properties['owner']) { throw 'Missing token field.' }
            $owner=$bucket.owner; $total=$bucket.total
            if ($null -ne $owner) { $owner = Required-Text $bucket 'owner' }
            if ($owners.ContainsKey([string]$owner)) { throw 'Duplicate token owner.' }
            $owners[[string]$owner]=$true
            if ($null -ne $total -and (($total -isnot [int] -and $total -isnot [long]) -or $total -lt 0 -or $total -gt 9007199254740991)) { throw 'Invalid token count for browser display.' }
            $list+=@{owner=$owner;total=$total}
        }
        if (!$owners.ContainsKey('')) { $list+=@{owner=$null;total=$null} }
        $dashboard.tokens=$list; $dashboard.coverage=$coverage; $dashboard.asOfUtc=$stamp.ToUniversalTime().ToString('o')
    } catch { $issues.Add("tokens.json: $($_.Exception.Message)") }
    $dashboard.issues=$issues.ToArray()
    return $result
}



