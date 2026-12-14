# R17. Index one app's requirement file once. Do not look up an ID in another app.
function Get-RequirementIndex([string[]]$Lines) {
    $index=@{}; $head=@(); $section=$null; $entry=$null
    function Find-Record([string]$id) {
        if (!$index.ContainsKey($id)) { $index[$id]=@{id=$id;entries=@();sections=0;rows=0;line=0} }
        $index[$id]
    }
    for ($j=0;$j -lt $Lines.Count;$j++) {
        $s=$Lines[$j]
        if ($s -match '^\s*\|\s*(?:ID|R\d+)\s*\|') {
            $cells=@(($s.Trim() -replace '^\|' -replace '(?<!\\)\|$') -split '(?<!\\)\|' | ForEach-Object {$_.Trim()})
            if ($cells[0] -eq 'ID') { $head=$cells; continue }
            if ($head -contains 'Requirement' -and $head -contains 'Proven 20') {
                $rec=Find-Record $cells[0]
                $rec.rows++
                if ($head.Count -eq $cells.Count) {
                    $rec.line=$j+1
                    for ($k=1;$k -lt $head.Count;$k++) {
                        switch ($head[$k]) {
                            'Requirement' { $rec.title=$cells[$k] }
                            'Proven 20' { $rec.proven=$cells[$k] }
                            'Testable 20' { $rec.testable=$cells[$k] }
                        }
                    }
                }
            }
        }
        if ($s -notmatch '^\s*\|') { $head=@() }
        if ($s -match '^#{1,2}\s') {
            $section=$null; $entry=$null
            if ($s -match '^##\s+(R\d+)\b[:\s]*(.*)$') {
                $section=Find-Record $Matches[1]
                $section.sections++
                if (!$section.title) { $section.title=$Matches[2]; $section.titleLine=$j+1 }
            }
            continue
        }
        if (!$section) { continue }
        if ($s -match '^(?<indent>\s*)-\s+(?<mark>\*{1,2})(?<label>.+?)\k<mark>(?<paren>\s*\([^)]*\))?') {
            $entry=@{line=$j+1;indent=$Matches.indent.Length;label=$Matches.label;head=$Matches.label+$Matches.paren;text=$s.Trim()}
            $section.entries+=$entry
        } elseif ($entry -and $s.Trim() -and $s.Length-$s.TrimStart().Length -gt $entry.indent) {
            $entry.text+=[char]10+$s.TrimEnd()
        } else { $entry=$null }
    }
    $index
}

function Add-DeliveryRecords($Deliveries,[string[]]$Lines,[string]$Problem) {
    $index=Get-RequirementIndex $Lines
    $req='project/requirements.md'; $log='project/log.md'
    $scoreHeading='^Testable\s+20\b'
    function Part([string]$kind,[string]$id,[string]$file,[int]$line,[string]$text,[string]$note,[string]$state) {
        if (!$state) { $state=if ($text) {'copied'} else {'not recorded'} }
        @{kind=$kind;id=$id;file=$file;line=$line;text=$text;note=$note.Trim();state=$state}
    }
    function Test-ApprovedScoreEntry($entry) {
        if ($entry.head -notmatch $scoreHeading -or
            $entry.head -match '\b(previous|replaced|superseded|obsolete|old|withdrawn|reconfirm\w*|proposed|draft|awaiting|pending|not|until|unconfirmed)\b') { return $false }
        if ($entry.text -notmatch '(?s)^-\s+(?<mark>\*{1,2}).+?\k<mark>\s*:?\s*(?:\u201c(?<quote>[^\u201d]+)\u201d|"(?<quote>[^"]+)")\s*(?<body>.*)$') { return $false }
        $quote=$Matches.quote; $body=$Matches.body.Trim()
        # The score and a confirmation alone do not identify the test the customer approved.
        $quote -match '^\s*(?:yes\b[,\s]+)?(?:approve|confirm|accept|agree to|use)\s+(?:the|this)\s+(?:acceptance\s+)?test\b' -and
        $quote -notmatch '\b(if|unless|until|once|pending|not|provided|subject to)\b' -and
        $body -and $body -notmatch '^[\s.:;]*(?:$|(?:same test|(?:the|this) (?:same|previous|existing) test|see (?:above|below)|as (?:above|before)|(?:both\s+)?confirm\w*|reconfirm\w*|counted once|unchanged)\b)'
    }
    function Test-Record($r,[bool]$partial,[string]$date) {
        $id=$r.id
        $tests=@($r.entries | Where-Object { $_.head -match '\bacceptance test\b' -and
            $_.head -notmatch $scoreHeading -and $_.head -notmatch '\b(previous|replaced|superseded|obsolete|old|withdrawn)\b' })
        $agreed=@($tests | Where-Object { $_.head -match '\b(agreed|accepted|confirmed)\b' -and
            $_.head -notmatch '\b(proposed|draft|awaiting|pending|not|until|unconfirmed)\b' })
        $agreed+=@($r.entries | Where-Object { Test-ApprovedScoreEntry $_ })
        if ($agreed.Count -gt 1) { return Part test $id $req 0 '' "$($agreed.Count) agreed tests are recorded for $id, and not which one applies." }
        if (!$agreed.Count -and !$tests.Count) { return Part test $id $req 0 '' '' }
        if (!$agreed.Count -and $tests.Count -gt 1) { return Part test $id $req 0 '' "Several tests are recorded for $id, and not which one applies." }
        $t=if ($agreed.Count) { $agreed[0] } else { $tests[0] }
        $note=if ($partial) { "This test is for all of $id, not only this delivery. " } else {''}
        if (!$agreed.Count) { $note+="Not recorded. The record has a test for $id, but does not say you agreed to it. It reads: " }
        elseif ($r.testable -and $r.testable -ne '20') {
            return Part test $id $req $t.line '' "A test is marked agreed, but the current requirement no longer confirms it as testable."
        } elseif ($t.head -match '\b\d{4}-\d\d-\d\d\b' -and $Matches[0] -gt $date) {
            $note+="This test was agreed on $($Matches[0]), after this delivery ($date). "
        }
        $extra=@($r.entries | Where-Object { $_.line -ne $t.line -and $_.label -match '\btest (additions?|step)\b' })
        if ($extra.Count) { $note+="See also the test additions in this requirement on line $($extra.line -join ', ')." }
        Part test $id $req $t.line $t.text $note
    }
    function Row-Record($row,$columns,[string]$kind,[string]$heading,[string]$fallback) {
        if (!$columns.Count) { return Part $kind '' $log $row.line '' 'The row and its table have different columns.' }
        $value=$columns[$heading]
        if ($value) {
            $note=if ($kind -eq 'unchecked' -and $value -match '^None known\.?$') { "These are the Project Manager's words. They do not mean everything was checked." }
            return Part $kind '' $log $row.line $value $note
        }
        $note=''
        if ($kind -eq 'unchecked') { $note='Nothing was written about what was left out. That does not mean everything was checked.' }
        if ($kind -eq 'result' -and !$columns.ContainsKey($heading)) { $note='The table this delivery is in has no place for a result.' }
        if ($fallback -and ($kind -eq 'unchecked' -or !$columns.ContainsKey($heading))) {
            $found=@(foreach ($id in $ids) {
                $r=$index[$id]
                if (!$r -or $r.sections -gt 1 -or $r.rows -gt 1) { continue }
                $matchesFound=@($r.entries | Where-Object {$_.label -match $fallback})
                if ($matchesFound.Count -eq 1) {
                    $item=$matchesFound[0]
                    Part $kind $id $req $item.line $item.text "Not recorded. $note The following is recorded for $id, not for this delivery:"
                }
            })
            if ($found.Count) { return $found }
        }
        Part $kind '' $log $row.line '' $note
    }
    foreach ($row in $Deliveries) {
        $columns=@{}
        if ($row.head.Count -eq $row.cells.Count) {
            for ($c=0;$c -lt $row.head.Count;$c++) { $columns[$row.head[$c]]=$row.cells[$c] }
        }
        if ($columns['Delivery']) { $row.title=$columns['Delivery'] }
        $row.Remove('head'); $row.Remove('cells')
        $coverage=[string]$columns['Requirement covered']
        $named=if ($columns.ContainsKey('Requirement covered')) { $coverage } else { $row.title }
        $ids=@([regex]::Matches($named,'\bR\d+\b') | ForEach-Object {$_.Value} | Select-Object -Unique)
        $tests=@(); $proofs=@(); $requirements=@()
        if (!$ids.Count) {
            $none='The delivery record names no requirement.'
            $requirements+=Part requirement '' $log $row.line '' $none
            $tests+=Part test '' $log $row.line '' $none
            $proofs+=Part proof '' $log $row.line '' $none
        }
        foreach ($id in $ids) {
            $r=$index[$id]
            $partial=$coverage -match "\b$id\s*\(part\)"
            $scope=if ($partial) { "This delivery is only part of $id." }
                elseif ($coverage -match "\b$id\s*\(whole\)") { "Recorded as covering all of $id." }
                else { "Not recorded. Whether this delivery covers all of $id or only part of it." }
            if ($Problem -or !$r -or $r.sections -gt 1 -or $r.rows -gt 1) {
                $state=if ($Problem) {'could not read'} else {'not recorded'}
                $why=if ($Problem) {$Problem} elseif (!$r) {"$id is not in this app's requirements file."} else {"$id is recorded more than once."}
                $requirements+=Part requirement $id $req 0 '' $why $state
                $tests+=Part test $id $req 0 '' $why $state
                $proofs+=Part proof $id $req 0 '' $why $state
            } else {
                $at=if ($r.titleLine) {$r.titleLine} else {$r.line}
                $requirements+=Part requirement $id $req $at $r.title $scope
                $tests+=Test-Record $r $partial $row.date
                $text=''; $at=$r.line; $note=''; $state='not recorded'
                if ($r.proven -match '^(?:20|0|-|\u2013|\u2014)$') {
                    $state='copied'
                    $note=if ($r.proven -eq '20') {"Recorded as proven. This is the team's record of its own test, not your acceptance."} else {'Recorded as not proven yet.'}
                    $evidence=@($r.entries|Where-Object {$_.label -match '^(Evidence, )?Proven$'})
                    if ($evidence.Count -eq 1) {
                        $note+=" Proof status from line $at."
                        $text=$evidence[0].text; $at=$evidence[0].line
                    }
                }
                if ($partial) { $note+=" This is about all of $id, not only this delivery." }
                $proofs+=Part proof $id $req $at $text $note $state
            }
            if ($partial) { $requirements+=Part requirement $id $log $row.line $coverage 'The part, as recorded:' }
        }
        $row.parts=@(
            $requirements
            Row-Record $row $columns unchecked 'Not checked' '^Not (tested|checked)$'
            $tests
            Row-Record $row $columns result 'Acceptance test result' '^(Evidence, )?Proven$'
            $proofs
            Row-Record $row $columns version 'Version checked' ''
        )
    }
}
