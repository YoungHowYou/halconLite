@echo off
rem Build the OFFICIAL-HALCON variant of el_engine.exe: the same source, linked
rem against the shipped SDK instead of the self-built runtime. It exists to
rem compare behaviour (outputs, teardown, tuple values) with the self-built
rem run; nothing here is part of the product.
rem Prerequisite: an installed HALCON 24.11 Progress Steady.
setlocal
set ROOT=%~dp0..\..
set OFC=%HALCONROOT%
if not defined OFC set OFC=C:\Program Files\MVTec\HALCON-24.11-Progress-Steady
set OUT=%ROOT%\build\acceptance\test\ofc
set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat

if not exist "%OFC%\lib\x64-win64\halconcpp.lib" goto :noofc
if not exist "%VCVARS%" goto :novc

if not exist "%OUT%" mkdir "%OUT%"
call "%VCVARS%" >nul

pushd "%ROOT%"
if defined EL_RELEASE_EXIT set EXTDEF=/DEL_RELEASE_EXIT
cl /nologo /EHsc /MD /O2 /std:c++17 /W3 %EXTDEF% /I "%OFC%\include" /Fe:"%OUT%\el_engine_ofc.exe" /Fd:"%OUT%\el_engine_ofc.pdb" /Fo:"%OUT%\\" "tests\cpp\el_engine.cpp" "%OFC%\lib\x64-win64\hdevenginecpp.lib" "%OFC%\lib\x64-win64\halconcpp.lib" "%OFC%\lib\x64-win64\halconc.lib" "%OFC%\lib\x64-win64\halcon.lib" /link /SUBSYSTEM:CONSOLE
set RC=%ERRORLEVEL%
popd
if not "%RC%"=="0" exit /b %RC%
echo [build] built %OUT%\el_engine_ofc.exe
endlocal
exit /b 0

:noofc
echo [build] official HALCON SDK not found under %OFC%
exit /b 1

:novc
echo [build] vcvars64.bat not found: %VCVARS%
exit /b 1
