@echo off
setlocal EnableExtensions
cd /d "%~dp0"
call "%~dp0..\config\env.bat" || exit /b 1

echo ============================================================
echo  [3/5] Install jsrt sources + GN args into V8 tree
echo ============================================================
echo.

if not exist "%V8_SRC%\DEPS" (
  echo V8 sources missing. Run 02-fetch-v8.bat first.
  exit /b 1
)

echo Ensuring builtins PGO profiles ^(required by args.gn^)...
set "PGO_DIR=%V8_SRC%\tools\builtins-pgo\profiles"
if exist "%PGO_DIR%\x64-rl.profile" goto :pgo_ok
if exist "%PGO_DIR%\x64.profile" goto :pgo_ok
echo Missing builtins PGO profiles under:
echo   %PGO_DIR%
echo Re-run 02-fetch-v8.bat ^(it downloads them^), or set in config\args.gn:
echo   v8_enable_builtins_optimization = false
exit /b 1
:pgo_ok
echo Profiles OK.
echo.

set "JSRT_DST=%V8_SRC%\custom_deps\jsrt"
if not exist "%JSRT_DST%" mkdir "%JSRT_DST%"

echo Copying sources -^> %JSRT_DST%
copy /Y "%JSRT_REPO%\src\main.cpp" "%JSRT_DST%\main.cpp" >nul || exit /b 1
copy /Y "%JSRT_REPO%\src\main.h"   "%JSRT_DST%\main.h"   >nul || exit /b 1
copy /Y "%JSRT_REPO%\src\BUILD.gn" "%JSRT_DST%\BUILD.gn" >nul || exit /b 1

if not exist "%JSRT_DST%\main.cpp" (
  echo Failed to copy sources to %JSRT_DST%
  exit /b 1
)

rem is_official_build=true pulls Chromium version tooling that expects
rem //chrome/VERSION. Standalone V8 has no chrome/ tree — create a stub.
set "CHROME_DIR=%V8_SRC%\chrome"
if not exist "%CHROME_DIR%" mkdir "%CHROME_DIR%"
echo Writing %CHROME_DIR%\VERSION ^(required for is_official_build^)
copy /Y "%JSRT_REPO%\config\chrome_VERSION" "%CHROME_DIR%\VERSION" >nul
if errorlevel 1 (
  echo Failed to write chrome\VERSION.
  exit /b 1
)

set "OUT_ABS=%V8_SRC%\%OUT_DIR%"
if not exist "%OUT_ABS%" mkdir "%OUT_ABS%"

echo Writing %OUT_ABS%\args.gn
copy /Y "%JSRT_REPO%\config\args.gn" "%OUT_ABS%\args.gn" >nul
if errorlevel 1 (
  echo Failed to copy args.gn.
  exit /b 1
)

echo Generating Ninja files (gn gen)...
pushd "%V8_SRC%"
call gn gen "%OUT_DIR%"
if errorlevel 1 (
  echo gn gen failed. Read the error above ^(often a missing VS component or VERSION file^).
  popd
  exit /b 1
)
popd

echo.
echo Configure done. Next: 04-build.bat
exit /b 0
