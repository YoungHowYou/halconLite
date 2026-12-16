@echo off
rem Run MLDefectDetectionTest.exe from %1 with a PATH containing only the
rem Windows directories -- no vcpkg, no dev environment. This is the field
rem condition: if the bundle is not self-contained it fails here.
setlocal
set "PATH=C:\Windows\system32;C:\Windows"
cd /d "%~1" || exit /b 2
MLDefectDetectionTest.exe
echo RUN_RC=%ERRORLEVEL%
endlocal
