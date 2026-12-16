@echo off
rem Emulate the host: working directory = bin\x64\<Config> (that is how the app
rem finds pluginsystem.dll and friends), load the plugin from plugins\ the way
rem Qt does (LOAD_WITH_ALTERED_SEARCH_PATH), and report the loader result.
rem %1 = bin\x64\<Config>
setlocal
set "PATH=C:\Windows\system32;C:\Windows"
cd /d "%~1" || exit /b 2
"%~dp0pkglprobe.exe" "%~1\plugins\MLDefectDetection.dll"
"%~dp0pkglprobe.exe" "%~1\plugins\ScratchDetect.dll"
echo PLUGIN_RC=%ERRORLEVEL%
endlocal
