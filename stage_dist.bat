@echo off
REM Stage the tested Windows x64 module for official FreeCAD 26.3.
REM Set AXISFLOW_PYD_SHA256 to the approved hash. Optional overrides:
REM AXISFLOW_PYD, AXISFLOW_BUILD_DIR, CONFIG, or the PowerShell arguments.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0stage_dist.ps1" -Action Stage %*
exit /b %ERRORLEVEL%
