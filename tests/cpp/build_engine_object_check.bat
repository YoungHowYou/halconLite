@echo off
rem Build the two HDevEngineCpp boundary checks:
rem   engine_object_check -- iconic input handover, single and repeated calls
rem   cross_call_check    -- a dict made in call 1 used by call 2 (init/process)
setlocal
set ROOT=%~dp0..\..
set OUTLIB=%ROOT%\build\vs2019-x64\out\lib\Release
set VENUE=%ROOT%\build\acceptance\bin
set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat

if not exist "%OUTLIB%\litedevengine.lib" goto :nobuild
if not exist "%VCVARS%" goto :novc

call "%VCVARS%"

pushd "%ROOT%"
for %%T in (engine_object_check cross_call_check engine_leak_check engine_el_loop) do (
  cl /nologo /EHsc /MD /O2 /std:c++17 /W3 /I "%ROOT%\include" /I "%ROOT%\include\halconcpp" /I "%ROOT%\include\hdevengine" /Fe:"%ROOT%\build\tests\%%T.exe" /Fd:"%ROOT%\build\tests\%%T.pdb" /Fo:"%ROOT%\build\tests\\" "tests\cpp\%%T.cpp" "%OUTLIB%\litecpp.lib" "%OUTLIB%\litedevengine.lib" "%OUTLIB%\litecore.lib" /link /SUBSYSTEM:CONSOLE
  if errorlevel 1 goto :failed
  copy /y "%ROOT%\build\tests\%%T.exe" "%VENUE%\%%T.exe" >nul
)
copy /y "%ROOT%\tests\cpp\obj_handoff.hdev" "%VENUE%\obj_handoff.hdev" >nul
copy /y "%ROOT%\tests\cpp\cross_call_dict.hdev" "%VENUE%\cross_call_dict.hdev" >nul
popd
echo [build] built engine_object_check + cross_call_check into %VENUE%
endlocal
exit /b 0

:failed
popd
echo [build] compile failed
exit /b 1

:nobuild
echo [build] litedevengine.lib missing - run: cmake --build --preset release
exit /b 1

:novc
echo [build] vcvars64.bat not found: %VCVARS%
exit /b 1
