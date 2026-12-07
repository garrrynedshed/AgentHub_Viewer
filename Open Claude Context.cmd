@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Export-ClaudeContext.ps1"
if errorlevel 1 (
  pause
  exit /b 1
)
pushd "%LOCALAPPDATA%\AgentHub\Claude Context"
where claude >nul 2>nul
if errorlevel 1 (
  explorer.exe .
) else (
  call claude "Read @INDEX.md and use the exported conversations as reference for this workspace."
)
popd
