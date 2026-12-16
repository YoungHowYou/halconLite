@echo off
rem Load a DLL with a PATH that only contains the Windows directories, which is
rem what a field machine without our dev environment looks like.
rem %1 = dll to load, %2 = optional dll to preload first.
setlocal
set "PATH=C:\Windows\system32;C:\Windows"
if "%~2"=="" (
  "%~dp0pkglprobe.exe" "%~1"
) else (
  "%~dp0pkglprobe.exe" "%~1" "%~2"
)
echo PROBE_RC=%ERRORLEVEL%
endlocal
