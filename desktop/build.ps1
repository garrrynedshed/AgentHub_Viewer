# Tests the snapshot and log rules, then builds AgentHub.exe in the Hub folder. Close AgentHub first.
param([string]$Out = '../AgentHub.exe')
$ErrorActionPreference = 'Stop'
$gcc = Get-Command g++ -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
if (!$gcc) { $gcc = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*\mingw64\bin\g++.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
if (!$gcc) { throw 'Install the compiler first: winget install BrechtSanders.WinLibs.POSIX.UCRT' }
$env:PATH = (Split-Path $gcc) + ';' + $env:PATH
New-Item -ItemType Directory -Force (Join-Path $PSScriptRoot 'build') | Out-Null
Push-Location $PSScriptRoot
try {
  g++ -std=c++20 -D_WIN32_WINNT=0x0A00 -Wall -Wextra -Wno-missing-field-initializers -static model.cpp live.cpp manage.cpp studio.cpp board.cpp run_stats.cpp tests.cpp -o build/tests.exe
  if ($LASTEXITCODE) { throw 'The tests did not compile.' }
  & .\build\tests.exe
  if ($LASTEXITCODE) { throw 'The tests failed.' }
  windres app.rc -O coff -o build/app.o
  if ($LASTEXITCODE) { throw 'The icon and manifest did not compile.' }
  g++ -std=c++20 -D_WIN32_WINNT=0x0A00 -O2 -Wall -Wextra -Wno-missing-field-initializers -static -s -municode -mwindows main.cpp model.cpp live.cpp manage.cpp studio.cpp board.cpp run_stats.cpp build/app.o -o $Out -ld2d1 -ldwrite -ldwmapi -lole32 -lwinhttp
  if ($LASTEXITCODE) { throw 'AgentHub.exe did not build. Close AgentHub if it is open.' }
} finally { Pop-Location }
'Built AgentHub.exe'
