function Read-GitHubStatus([string]$Path) {
    $result=@{checked=[DateTime]::UtcNow.ToString('o');branch='';status='Git unavailable';changes=$null}
    if (!(Get-Command git -ErrorAction SilentlyContinue)) { return $result }
    $ErrorActionPreference='Continue'
    $inside=git --no-optional-locks -C $Path rev-parse --is-inside-work-tree 2>$null
    if ($inside -ne 'true') { $result.status='No Git working tree'; return $result }
    $result.branch=git -C $Path symbolic-ref --short -q HEAD 2>$null
    $files=@(git --no-optional-locks -C $Path -c core.fsmonitor=false status --porcelain --untracked-files=normal 2>$null)
    if ($LASTEXITCODE -eq 0) {$result.changes=$files.Count}
    if (!$result.branch) {$result.status='Detached HEAD'; return $result}
    $remotes=@(git -C $Path remote)
    $github=@($remotes | Where-Object {
        $url=git -C $Path remote get-url --push $_ 2>$null
        $url -match '^(https?://([^/@]+@)?github\.com/|git@github\.com:|ssh://git@github\.com/)'
    })
    if (!$github.Count) {$result.status='No GitHub remote configured'; return $result}
    $comparison=git -C $Path for-each-ref '--format=%(upstream:remotename)' "refs/heads/$($result.branch)"
    if ($comparison -notin $github) {$result.status='No GitHub tracking branch configured'; return $result}
    $fetchUrl=git -C $Path remote get-url $comparison
    $pushUrl=git -C $Path remote get-url --push $comparison
    if ($fetchUrl -ne $pushUrl) {$result.status='Separate push destination; verify remote'; return $result}
    $counts=git -C $Path rev-list --left-right --count 'HEAD...@{upstream}' 2>$null
    if ($LASTEXITCODE -ne 0) {$result.status='Tracking reference unavailable'; return $result}
    $ahead,$behind=$counts.Trim() -split '\s+'
    $result.status=if ([long]$ahead -and [long]$behind) {"Branches diverged ($ahead ahead, $behind behind)"} elseif ([long]$ahead) {"Push pending ($ahead ahead)"} elseif ([long]$behind) {"Local branch behind by $behind"} else {'Up to date with last fetched reference'}
    return $result
}
