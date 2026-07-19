@echo off
setlocal EnableExtensions
cd /d "%~dp0"
call "%~dp0..\config\env.bat" || exit /b 1

echo ============================================================
echo  [4/5] Build jsrt.dll (official / x64)
echo ============================================================
echo.
echo First build typically takes 1-3 hours on a modern machine.
echo Subsequent rebuilds of jsrt alone are much faster.
echo.

if not exist "%V8_SRC%\%OUT_DIR%\build.ninja" (
  echo Build directory not generated. Run 03-configure.bat first.
  exit /b 1
)

rem Re-copy sources / stubs so local edits are picked up without re-running 03.
set "JSRT_DST=%V8_SRC%\custom_deps\jsrt"
if not exist "%JSRT_DST%" mkdir "%JSRT_DST%"
copy /Y "%JSRT_REPO%\src\main.cpp" "%JSRT_DST%\main.cpp" >nul
copy /Y "%JSRT_REPO%\src\main.h"   "%JSRT_DST%\main.h"   >nul
copy /Y "%JSRT_REPO%\src\BUILD.gn" "%JSRT_DST%\BUILD.gn" >nul
if not exist "%V8_SRC%\chrome" mkdir "%V8_SRC%\chrome"
copy /Y "%JSRT_REPO%\config\chrome_VERSION" "%V8_SRC%\chrome\VERSION" >nul
copy /Y "%JSRT_REPO%\config\args.gn" "%V8_SRC%\%OUT_DIR%\args.gn" >nul

echo Ensuring builtins PGO profiles...
set "PGO_DIR=%V8_SRC%\tools\builtins-pgo\profiles"
if exist "%PGO_DIR%\x64-rl.profile" goto :pgo_ok
if exist "%PGO_DIR%\x64.profile" goto :pgo_ok
echo Missing builtins PGO profiles. Re-run 02-fetch-v8.bat
exit /b 1
:pgo_ok
echo.

pushd "%V8_SRC%"
echo Running: autoninja -C %OUT_DIR% jsrt
call autoninja -C "%OUT_DIR%" jsrt
if errorlevel 1 (
  echo Build failed.
  popd
  exit /b 1
)
popd

echo.
echo Build succeeded.
echo DLL: %V8_SRC%\%OUT_DIR%\jsrt.dll
echo LIB: %V8_SRC%\%OUT_DIR%\jsrt.dll.lib
exit /b 0
