@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d "%~dp0"
cl /nologo /MD /O2 /W3 pkglprobe.c /Fe:pkglprobe.exe >nul
echo CL_RC=%ERRORLEVEL%
endlocal
