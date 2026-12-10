@echo off
REM Build the FreeCAD 26.3 ZIP from the verified stage.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0stage_dist.ps1" -Action Zip
exit /b %ERRORLEVEL%
