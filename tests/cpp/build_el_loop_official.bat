@echo off
rem Build the same EL loop driver against the SHIPPED HALCON, so its per-round
rem working set can be compared with the self-built runtime's.
rem Runs only with the installed HALCON on PATH (it links halconcpp/hdevenginecpp).
setlocal
set ROOT=%~dp0..\..
set HALCONROOT=C:\Program Files\MVTec\HALCON-24.11-Progress-Steady
set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat

if not exist "%HALCONROOT%\lib\x64-win64\hdevenginecpp.lib" goto :nohalcon
if not exist "%VCVARS%" goto :novc

call "%VCVARS%"

pushd "%ROOT%"
cl /nologo /EHsc /MD /O2 /std:c++17 /W3 /DEL_LOOP_OFFICIAL /I "%HALCONROOT%\include" /I "%HALCONROOT%\include\halconcpp" /I "%HALCONROOT%\include\hdevengine" /Fe:"%ROOT%\build\official_loop\engine_el_loop_official.exe" /Fd:"%ROOT%\build\official_loop\engine_el_loop_official.pdb" /Fo:"%ROOT%\build\tests\\" "tests\cpp\engine_el_loop.cpp" "%HALCONROOT%\lib\x64-win64\hdevenginecpp.lib" "%HALCONROOT%\lib\x64-win64\halconcpp.lib" "%HALCONROOT%\lib\x64-win64\halcon.lib" /link /SUBSYSTEM:CONSOLE psapi.lib
set RC=%ERRORLEVEL%
popd
if not "%RC%"=="0" exit /b %RC%
echo [build] built %ROOT%\build\official_loop\engine_el_loop_official.exe
endlocal
exit /b 0

:nohalcon
echo [build] shipped HALCON not found in %HALCONROOT%
exit /b 1

:novc
echo [build] vcvars64.bat not found: %VCVARS%
exit /b 1
