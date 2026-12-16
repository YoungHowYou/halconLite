@echo off
rem Build the two runtime checks that cover the extension-package boundary:
rem   dict_bridge_check  -- the dict round trip a package performs on its input
rem   hcpar_tuple_check  -- HTuple(Hcpar*, n), the shape an operator body gets
rem   image_dict_check   -- GenImage1 -> dict -> GetImagePointer1 round trip
rem Both link only the self-built runtime.
setlocal
set ROOT=%~dp0..\..
set OUTLIB=%ROOT%\build\vs2019-x64\out\lib\Release
set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat

if not exist "%OUTLIB%\litecpp.lib" goto :nobuild
if not exist "%VCVARS%" goto :novc

call "%VCVARS%"

pushd "%ROOT%"
for %%T in (dict_bridge_check hcpar_tuple_check image_dict_check) do (
  cl /nologo /EHsc /MD /O2 /std:c++17 /W3 /I "%ROOT%\include" /I "%ROOT%\include\halconcpp" /Fe:"%ROOT%\build\tests\%%T.exe" /Fd:"%ROOT%\build\tests\%%T.pdb" /Fo:"%ROOT%\build\tests\\" "tests\cpp\%%T.cpp" "%OUTLIB%\litecpp.lib" "%OUTLIB%\litecore.lib" /link /SUBSYSTEM:CONSOLE
  if errorlevel 1 goto :failed
)
popd
echo [build] built both checks into %ROOT%\build\tests
endlocal
exit /b 0

:failed
popd
echo [build] compile failed
exit /b 1

:nobuild
echo [build] litecpp.lib missing - run: cmake --build --preset release
exit /b 1

:novc
echo [build] vcvars64.bat not found: %VCVARS%
exit /b 1
