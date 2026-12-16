@echo off
rem VisionExt one-shot rebuild: regenerates the glue, rebuilds the package,
rem deploys it to the venue and rebuilds the venue help .num gate.
rem   extension_package\rebuild.bat            (after editing def/ or source/)
rem Prereqs: halconLite release build done once (hcomp.exe exists).
setlocal
set PKG=%~dp0
set ROOT=%PKG%..
set HCOMP=%ROOT%\build\vs2019-x64\out\bin\Release\hcomp.exe
set OUT=%ROOT%\build\extpkg-build

if not exist "%HCOMP%" (
  echo [rebuild] hcomp.exe not found - build halconLite first:
  echo   cmake --preset vs2019-x64 ^&^& cmake --build --preset release
  exit /b 1
)

echo [rebuild] 1/5 forwards.c
python "%PKG%gen_forwards.py" || exit /b 1

echo [rebuild] 2/5 HVisionExt.c (hcomp)
pushd "%PKG%build"
"%HCOMP%" -H -u -pVisionExt "%PKG%def\Halcon_Math.def" "%PKG%def\Halcon_OpenCV.def" "%PKG%def\Halcon_OpenVino.def" "%PKG%def\Halcon_TensorRT.def" || exit /b 1
popd

echo [rebuild] 3/5 VisionExt.dll
if not exist "%OUT%\CMakeCache.txt" (
  cmake -S "%PKG%." -B "%OUT%" -G "Visual Studio 16 2019" -A x64 || exit /b 1
)
cmake --build "%OUT%" --config Release || exit /b 1

echo [rebuild] 4/5 deploy to venue
copy /y "%OUT%\bin\Release\VisionExt.dll" "%ROOT%\build\acceptance\bin\VisionExt\" >nul || exit /b 1

echo [rebuild] 5/5 help .num gate (operator count changed?)
python "%ROOT%\tools\gen_op_tsv.py" || exit /b 1
python "%ROOT%\tools\gen_help_num.py" || exit /b 1

echo [rebuild] done.
echo   dll:   %OUT%\bin\Release\VisionExt.dll
echo   venue: %ROOT%\build\acceptance\bin\VisionExt\VisionExt.dll
echo   next:  cd build\acceptance\bin ^&^& literun.exe -d ^<script^>
endlocal
