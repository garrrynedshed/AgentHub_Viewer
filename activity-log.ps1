# The watcher's activity log for Agent stats: ids and states only, never names, titles or message text.
$activity=$null
function Activity-Key([string]$role) { $role.ToLowerInvariant().Replace('-',' ').Trim() }
function Activity-Time($value) { [DateTimeOffset]::Parse([string]$value,[cultureinfo]::InvariantCulture).UtcDateTime }
function Activity-Line([DateTime]$time,[string]$agent,[string]$session,[string]$state,$tasks) {
  $line=[ordered]@{time=$time.ToString('o');agent=$agent;session=$session;state=$state}
  if ($state -in 'tasks','closed') { $line.tasks=@($tasks) }
  $line | ConvertTo-Json -Compress
}
# The value a line leaves in force. Finished turns and closed tasks are events, so they leave none.
function Set-ActivityLast($last,$line) {
  if (!$line.time -or !$line.state -or $line.state -in 'closed','turn') { return }
  $value=if ($line.state -eq 'tasks') {'tasks '+(@($line.tasks) -join ' ')} else {$line.state}
  $last["$($line.agent)|$($line.session)"]=@{value=$value;line=$line}
}
# Drops lines older than the cutoff. A value in force at the cutoff is kept, restamped to it.
function Limit-ActivityLog([string]$path,[DateTime]$cutoff) {
  if (!(Test-Path -LiteralPath $path)) { return }
  $at=$cutoff.ToString('o'); $last=@{}; $dropped=$false
  $kept=[Collections.Generic.List[string]]::new()
  foreach ($text in [IO.File]::ReadAllLines($path)) {
    # Every line starts with its 28-character time, so newer lines need no parsing.
    if ($text.Length -gt 37 -and [string]::CompareOrdinal($text.Substring(9,28),$at) -ge 0) { $kept.Add($text); continue }
    $dropped=$true
    try { Set-ActivityLast $last ($text | ConvertFrom-Json) } catch {}
  }
  if (!$dropped) { return }
  $carried=@($last.Values | Where-Object {$_.line.state -notin 'done','idle'} |
    ForEach-Object { Activity-Line $cutoff $_.line.agent $_.line.session $_.line.state $_.line.tasks })
  # The copy's name also matches the *.local.txt rule in .gitignore.
  $copy=[IO.Path]::ChangeExtension($path,'copy.local.txt')
  [IO.File]::WriteAllLines($copy,[string[]]($carried+$kept))
  [IO.File]::Replace($copy,$path,[NullString]::Value)
}
# $alive: when the previous watcher last wrote its snapshot; only the first pass uses it.
# $turns: a list of @{session;time} for the turns just finished; it is emptied once they are on disk.
function Update-ActivityLog($snapshot,[string]$path,[DateTime]$now,$alive,$turns) {
  if (!$script:activity) {
    $last=@{}
    if (Test-Path -LiteralPath $path) { foreach ($text in [IO.File]::ReadAllLines($path)) { try { Set-ActivityLast $last ($text | ConvertFrom-Json) } catch {} } }
    $script:activity=@{last=$last;complete=@{};pass=$alive;start=$now;day=''}
  }
  $act=$script:activity
  # A file that is in use is retried on the next pass.
  if ($act.day -ne $now.ToString('yyyy-MM-dd')) { try { Limit-ActivityLog $path $now.AddDays(-30); $act.day=$now.ToString('yyyy-MM-dd') } catch {} }
  $ledgers=@{}
  $new=[Collections.Generic.List[string]]::new()

  # A gap between passes means the watcher was closed or the computer slept: that time is unknown.
  if ($act.last['|'].value -ne 'on' -or !$act.pass -or ($now-$act.pass).TotalSeconds -gt 60) {
    if ($act.last['|'].value -eq 'on' -and $act.pass) { $new.Add((Activity-Line $act.pass '' '' 'off')) }
    $new.Add((Activity-Line $now '' '' 'on'))
  }

  # Sessions. A turn with no record for 15 minutes ended at its last record.
  $state=@{}; $when=@{}; $parent=@{}; $agentOf=@{}
  foreach ($a in $snapshot.agents) {
    if (!$a.time) { continue }
    $agentOf[$a.id]="$($a.workspace)|$(Activity-Key $a.role)"
    $when[$a.id]=Activity-Time $a.time
    $parent[$a.id]=if ($a.parent) {$a.parent} elseif ($a.parentSession -ne $a.id) {$a.parentSession}
    $state[$a.id]=if ($a.request) {'blocked'} elseif ($a.active) { if (($now-$when[$a.id]).TotalMinutes -lt 15) {'busy'} else {'idle'} } elseif ($a.state -eq 'finished') {'done'} else {'idle'}
  }
  # Turns from before this watcher started are history, not new work.
  foreach ($t in $turns) {
    $time=Activity-Time $t.time
    if ($agentOf[$t.session] -and $time -ge $act.start) { $new.Add((Activity-Line $time $agentOf[$t.session] $t.session 'turn')) }
  }
  # A lead is busy while any helper under it is busy, otherwise blocked while any is blocked (R12), and its change is timed by the last of them.
  foreach ($id in @($state.Keys)) {
    $up=$parent[$id]; $seen=@{}; $from=$state[$id]
    while ($up -and $state[$up] -and !$seen[$up]) { $seen[$up]=$true; if ($from -eq 'busy' -or ($from -eq 'blocked' -and $state[$up] -ne 'busy')) {$state[$up]=$from}; if ($when[$id] -gt $when[$up]) {$when[$up]=$when[$id]}; $up=$parent[$up] }
  }
  foreach ($id in $state.Keys) {
    $before=$act.last["$($agentOf[$id])|$id"]; $was=$before.value
    if ($state[$id] -eq $was -or ($was -in $null,'done','idle' -and $state[$id] -in 'done','idle')) { continue }
    # The reader sorts by time, so a change never predates the one before it.
    $time=$when[$id]
    if ($before -and $time -lt (Activity-Time $before.line.time)) { $time=Activity-Time $before.line.time }
    $new.Add((Activity-Line $time $agentOf[$id] $id $state[$id]))
  }
  # A running session that left the snapshot has stopped.
  $ledgerAgents=@()
  foreach ($k in $act.last.Keys) {
    $agent,$id=$k -split '\|(?=[^|]*$)'
    if (!$id) { $ledgerAgents+=$agent } elseif ($agentOf[$id] -ne $agent -and $act.last[$k].value -in 'busy','blocked') { $new.Add((Activity-Line $now $agent $id 'idle')) }
  }

  # Open ledger tasks, one line per agent of each app.
  $agents=@($agentOf.Values | Sort-Object -Unique)
  foreach ($p in $snapshot.portfolio) {
    $roles=@{}
    foreach ($agent in $agents) { $app,$r=$agent -split '\|'; if ($app -eq $p.path) { $roles[$r]=$true } }
    foreach ($r in $p.roster) { $roles[(Activity-Key $r.role)]=$true }
    $open=@{}
    foreach ($r in $roles.Keys) { $open[$r]=@() }
    foreach ($agent in $ledgerAgents) { $app,$r=$agent -split '\|'; if ($app -eq $p.path) { $open[$r]=@() } }
    $complete=@{}; $before=$act.complete[$p.path]; $closed=@{}
    foreach ($t in $(if ($p.hasLedger) {$p.tasks})) {
      if (!$t.id) { continue }
      $owner=Activity-Key $t.owner
      if ($owner -eq 'pm') { $owner='project lead' }
      if (!$roles[$owner]) { $owner=Activity-Key (([string]$t.role -split '/')[0]) }
      if (!$roles[$owner]) { $owner='(no matching agent)' }
      if ($t.status -ne 'complete') { $open[$owner]=@($open[$owner] | Where-Object {$_})+$t.id; continue }
      $complete[$t.id]=$true
      $wasOpen=$act.last["$($p.path)|$owner|"].value -and $t.id -in ($act.last["$($p.path)|$owner|"].value -split ' ')
      if (($before -and !$before[$t.id]) -or (!$before -and $wasOpen)) { $closed[$owner]=@($closed[$owner] | Where-Object {$_})+$t.id }
    }
    if ($p.hasLedger) { $ledgers[$p.path]=$complete }
    foreach ($r in $closed.Keys) { $new.Add((Activity-Line $now "$($p.path)|$r" '' 'closed' $closed[$r])) }
    foreach ($r in $open.Keys) {
      $ids=@($open[$r] | Sort-Object); $value=if ($p.hasLedger) {'tasks '+($ids -join ' ')} else {'noledger'}
      if ($act.last["$($p.path)|$r|"].value -ne $value) { $new.Add((Activity-Line $now "$($p.path)|$r" '' ($value -split ' ')[0] $ids)) }
    }
  }
  # Remember the values only once they are on disk, so a file that is in use is retried on the next pass.
  if ($new.Count) { try { [IO.File]::AppendAllLines($path,$new) } catch { return } }
  $act.pass=$now
  foreach ($app in $ledgers.Keys) { $act.complete[$app]=$ledgers[$app] }
  foreach ($text in $new) { Set-ActivityLast $act.last ($text | ConvertFrom-Json) }
  if ($turns) { $turns.Clear() }
}
