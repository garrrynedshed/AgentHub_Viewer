# Tests the snapshot and log rules, then builds AgentHub.exe in the Hub folder. Close AgentHub first.
# One build runs at a time on this PC. Unchanged parts, and tests that already passed on exactly the same files, are reused. -Force tests and compiles everything again.
param([string]$Out = '../AgentHub.exe', [switch]$Force)
$ErrorActionPreference = 'Stop'
$gcc = Get-Command g++ -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
if (!$gcc) { $gcc = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*\mingw64\bin\g++.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
if (!$gcc) { throw 'Install the compiler first: winget install BrechtSanders.WinLibs.POSIX.UCRT' }
$env:PATH = (Split-Path $gcc) + ';' + $env:PATH
New-Item -ItemType Directory -Force (Join-Path $PSScriptRoot 'build') | Out-Null
$cache = Join-Path ([IO.Path]::GetTempPath()) 'agenthub-build-cache'   # Shared by every copy of the source. Named by content, so a copy can't get another's parts.
New-Item -ItemType Directory -Force $cache | Out-Null

function Get-TextHash([string]$text) { $sha = [Security.Cryptography.SHA256]::Create(); try { -join ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($text)) | ForEach-Object { $_.ToString('x2') }) } finally { $sha.Dispose() } }
# A source file and every local file it includes, by content.
function Get-SourceHash([string]$file) {
  $seen = [ordered]@{}; $todo = [Collections.Generic.Queue[string]]::new(); $todo.Enqueue([IO.Path]::GetFullPath((Join-Path $PSScriptRoot $file)))
  while ($todo.Count) {
    $f = $todo.Dequeue(); if ($seen.Contains($f)) { continue }
    if (!(Test-Path -LiteralPath $f -PathType Leaf)) { continue }   # A system header written with quotes.
    $seen[$f] = (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash
    foreach ($m in [regex]::Matches([IO.File]::ReadAllText($f), '(?m)^\s*#\s*include\s*"([^"]+)"')) { $todo.Enqueue([IO.Path]::GetFullPath((Join-Path (Split-Path $f) $m.Groups[1].Value))) }
  }
  Get-TextHash (($seen.Keys | ForEach-Object { (Split-Path $_ -Leaf) + $seen[$_] }) -join "`n")
}
$common = '-std=c++20', '-D_WIN32_WINNT=0x0A00', '-Wall', '-Wextra', '-Wno-missing-field-initializers'
$compiler = "$gcc $((Get-Item $gcc).Length) $((Get-Item $gcc).LastWriteTimeUtc.Ticks)"
$script:compiled = 0; $script:reused = 0
function Get-Object([string]$source, [string[]]$flags) {
  $object = Join-Path $cache ((Get-TextHash "$compiler $common $flags $source $(Get-SourceHash $source)") + '.o')
  if (!$Force -and (Test-Path -LiteralPath $object)) { (Get-Item -LiteralPath $object).LastWriteTime = Get-Date; $script:reused++; return $object }
  g++ @common @flags -c $source -o "$object.$PID" | Out-Host
  if ($LASTEXITCODE) { throw "$source did not compile." }
  Move-Item -LiteralPath "$object.$PID" $object -Force; $script:compiled++
  $object
}
# Runs a test program, unless exactly this program and these test files already passed.
function Invoke-Tests([string]$exe, [string[]]$objects, [string]$failed) {
  $pass = Join-Path $cache ((Get-TextHash "$(($objects | Split-Path -Leaf) -join ' ') $testFiles") + '.passed')
  if (!$Force -and (Test-Path -LiteralPath $pass)) { "Unchanged: $exe passed on $(Get-Content -LiteralPath $pass) with exactly these files. Not run again. Use -Force to run it."; return }
  & ".\build\$exe"
  if ($LASTEXITCODE) { throw $failed }
  Get-Date -Format 'yyyy-MM-dd HH:mm:ss' | Set-Content -LiteralPath $pass
}

$turn = [Threading.Mutex]::new($false, 'Local\AgentHub_Build'); $mine = $false
Push-Location $PSScriptRoot
try {
  try { if (!($mine = $turn.WaitOne(0))) { 'Waiting for another AgentHub build to finish.'; $mine = $turn.WaitOne([TimeSpan]::FromMinutes(20)) } } catch [Threading.AbandonedMutexException] { $mine = $true }
  if (!$mine) { throw 'Another AgentHub build is still running after 20 minutes. Nothing was built.' }
  for ($i = 0; ($os = Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / $os.TotalVisibleMemorySize -lt .25; $i++) {   # Leaves room for other programs.
    if ($i -eq 0) { 'Waiting: memory is over 75% in use.' }
    if ($i -ge 60) { throw 'Memory stayed over 75% in use for 10 minutes. Nothing was built.' }
    Start-Sleep -Seconds 10
  }
  [Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'
  Get-ChildItem -LiteralPath $cache -File | Where-Object LastWriteTime -lt (Get-Date).AddDays(-7) | Remove-Item -Force
  $testFiles = Get-TextHash ((@('../tests/secret-cases.json', '../secret-rules.inc', '../studio-skills.json', 'studio-skills.json', 'app.rc', 'agenthub.ico') + @(Get-ChildItem '../tests/away', '../tests/stats' -File -ErrorAction SilentlyContinue | Sort-Object FullName | ForEach-Object FullName) |
    Where-Object { Test-Path -LiteralPath $_ } | ForEach-Object { (Split-Path $_ -Leaf) + (Get-FileHash -LiteralPath $_).Hash }) -join "`n")

  $shared = 'model', 'live', 'manage', 'studio', 'board', 'run_stats', 'waiting', 'secrets' | ForEach-Object { Get-Object "$_.cpp" '-O2' }   # The app's own, also used by both test programs.
  $tests = Get-Object 'tests.cpp' @()
  g++ -static $shared $tests -o build/tests.exe -licu -lole32 -lwindowscodecs
  if ($LASTEXITCODE) { throw 'The tests did not compile.' }
  Invoke-Tests 'tests.exe' ($shared + $tests) 'The tests failed.'
  windres app.rc -O coff -o build/app.o
  if ($LASTEXITCODE) { throw 'The icon and manifest did not compile.' }
  $ticks = Get-Object 'tick_tests.cpp' @()
  g++ -static $ticks $shared build/app.o -o build/tick_tests.exe -licu -ld2d1 -ldwrite -ldwmapi -lole32 -lwindowscodecs -lwinhttp -lgdi32
  if ($LASTEXITCODE) { throw 'The tick tests did not compile.' }
  Invoke-Tests 'tick_tests.exe' ($shared + $ticks) 'The tick tests failed.'
  $main = Get-Object 'main.cpp' '-O2', '-municode'
  g++ -static -s -municode -mwindows $main $shared build/app.o -o $Out -licu -ld2d1 -ldwrite -ldwmapi -lole32 -lwindowscodecs -lwinhttp
  if ($LASTEXITCODE) { throw 'AgentHub.exe did not build. Close AgentHub if it is open.' }
} finally { Pop-Location; if ($mine) { $turn.ReleaseMutex() }; $turn.Dispose() }
"Parts compiled: $compiled, reused: $reused"
'Built AgentHub.exe'
