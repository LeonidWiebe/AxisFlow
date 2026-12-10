@echo off
REM Build the FreeCAD 26.3 NSIS installer from the same verified stage.
REM Set MAKENSIS to override the NSIS compiler.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0stage_dist.ps1" -Action Installer
exit /b %ERRORLEVEL%
