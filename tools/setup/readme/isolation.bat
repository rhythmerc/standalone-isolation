@echo off
rem Makes the headset app of Alien: Isolation's first level from your own copy, and installs it. See README-WINDOWS.txt.
setlocal
if not exist "%~dp0python\windows\python.exe" (
  echo Please extract the whole zip first, then start this from the extracted folder.
  pause
  exit /b 1
)
"%~dp0python\windows\python.exe" -I -X utf8 "%~dp0app\setup.py" %*
set result=%errorlevel%
if "%~1"=="" pause
exit /b %result%
