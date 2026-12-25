@echo off
setlocal
set "Runner=powershell.exe"
where pwsh.exe >nul 2>nul && set "Runner=pwsh.exe"
"%Runner%" -NoProfile -File "%~dp0Install.ps1" %*
if errorlevel 1 echo Installation did not complete. See README.md for manual setup.
pause

