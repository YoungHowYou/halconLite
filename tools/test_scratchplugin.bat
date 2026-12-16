@echo off
rem Load ScratchDetect.dll the way the host does (LOAD_WITH_ALTERED_SEARCH_PATH
rem so its dependencies resolve from the plugin folder) and report the error code.
rem %1 = bin\x64\<Config> folder
setlocal
set "PATH=C:\Windows\system32;C:\Windows"
set "DIR=%~1"
"%~dp0pkglprobe.exe" "%DIR%\plugins\ScratchDetect.dll" "%DIR%\plugins\Qt5Core.dll" "%DIR%\plugins\MLDefectDetection.dll"
echo PLUGIN_RC=%ERRORLEVEL%
endlocal
