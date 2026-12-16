@echo off
rem Build el_engine.exe -- the C++ HDevEngine driver for EL.hdev.
rem Links only the self-built runtime: litecpp.dll (halconcpp surface),
rem litedevengine.dll (hdevenginecpp surface), litecore.dll.
rem Prerequisite: cmake --build --preset release
setlocal
set ROOT=%~dp0..\..
set OUTLIB=%ROOT%\build\vs2019-x64\out\lib\Release
set VENUE=%ROOT%\build\acceptance\bin
set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat

if not exist "%OUTLIB%\litecpp.lib" goto :nobuild
if not exist "%VCVARS%" goto :novc

call "%VCVARS%" >nul

pushd "%ROOT%"
if defined EL_RELEASE_EXIT set EXTDEF=/DEL_RELEASE_EXIT
cl /nologo /EHsc /MD /O2 /std:c++17 /W3 %EXTDEF% /I "%ROOT%\include" /I "%ROOT%\include\halconcpp" /I "%ROOT%\include\hdevengine" /Fe:"%ROOT%\build\tests\el_engine.exe" /Fd:"%ROOT%\build\tests\el_engine.pdb" /Fo:"%ROOT%\build\tests\\" "tests\cpp\el_engine.cpp" "%OUTLIB%\litecpp.lib" "%OUTLIB%\litedevengine.lib" "%OUTLIB%\litecore.lib" /link /SUBSYSTEM:CONSOLE
set RC=%ERRORLEVEL%
popd
if not "%RC%"=="0" exit /b %RC%

copy /y "%ROOT%\build\tests\el_engine.exe" "%VENUE%\el_engine.exe" >nul
echo [build] built %VENUE%\el_engine.exe
endlocal
exit /b 0

:nobuild
echo [build] litecpp.lib missing - run: cmake --build --preset release
exit /b 1

:novc
echo [build] vcvars64.bat not found: %VCVARS%
exit /b 1
