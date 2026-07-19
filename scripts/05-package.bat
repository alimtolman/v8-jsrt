@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"
call "%~dp0..\config\env.bat" || exit /b 1

echo ============================================================
echo  [5/5] Package release artifacts
echo ============================================================
echo.

set "DLL=%V8_SRC%\%OUT_DIR%\jsrt.dll"
set "LIB=%V8_SRC%\%OUT_DIR%\jsrt.dll.lib"
set "HDR=%JSRT_REPO%\src\main.h"
set "LIC=%JSRT_REPO%\LICENSE"
set "VERFILE=%JSRT_REPO%\VERSION"

if not exist "%DLL%" (
  echo jsrt.dll not found. Run 04-build.bat first.
  echo Expected: %DLL%
  exit /b 1
)

if not exist "%LIB%" (
  echo jsrt.dll.lib not found. Run 04-build.bat first.
  echo Expected: %LIB%
  exit /b 1
)

if not exist "%PACKAGE_DIR%" mkdir "%PACKAGE_DIR%"
if not exist "%PACKAGE_DIR%\include" mkdir "%PACKAGE_DIR%\include"
if not exist "%PACKAGE_DIR%\lib" mkdir "%PACKAGE_DIR%\lib"
if not exist "%PACKAGE_DIR%\bin" mkdir "%PACKAGE_DIR%\bin"

copy /Y "%DLL%" "%PACKAGE_DIR%\bin\jsrt.dll" >nul
if errorlevel 1 ( echo Failed to copy jsrt.dll & exit /b 1 )
copy /Y "%LIB%" "%PACKAGE_DIR%\lib\jsrt.dll.lib" >nul
if errorlevel 1 ( echo Failed to copy jsrt.dll.lib & exit /b 1 )
copy /Y "%HDR%" "%PACKAGE_DIR%\include\jsrt.h" >nul
if errorlevel 1 ( echo Failed to copy jsrt.h & exit /b 1 )

if exist "%LIC%" (
  copy /Y "%LIC%" "%PACKAGE_DIR%\LICENSE" >nul
  if errorlevel 1 ( echo Failed to copy LICENSE & exit /b 1 )
)

if exist "%VERFILE%" (
  copy /Y "%VERFILE%" "%PACKAGE_DIR%\VERSION" >nul
  if errorlevel 1 ( echo Failed to copy VERSION & exit /b 1 )
  set /p JSRT_VER=<"%VERFILE%"
) else (
  >"%PACKAGE_DIR%\VERSION" echo 0.0.0-dev
  set "JSRT_VER=0.0.0-dev"
)

(
  echo jsrt Windows x64 release package
  echo Built: %DATE% %TIME%
  echo jsrt version: !JSRT_VER!
  echo V8 version branch: %V8_BRANCH%
  echo.
  echo Layout:
  echo   bin\jsrt.dll          - ship this next to your app ^(single file, data embedded^)
  echo   lib\jsrt.dll.lib      - import library for the linker
  echo   include\jsrt.h        - C ABI header
  echo   LICENSE               - project license ^(V8 notices also apply to the DLL^)
  echo   VERSION               - jsrt package version
  echo   BUILDINFO.txt         - build metadata
  echo.
  echo No snapshot_blob.bin or icudtl.dat is required.
) > "%PACKAGE_DIR%\README.txt"

(
  echo jsrt_version=!JSRT_VER!
  echo v8_branch=%V8_BRANCH%
  echo built=%DATE% %TIME%
  echo target=windows-x64
) > "%PACKAGE_DIR%\BUILDINFO.txt"

echo Packaged to: %PACKAGE_DIR%
echo   bin\jsrt.dll
echo   lib\jsrt.dll.lib
echo   include\jsrt.h
echo   LICENSE
echo   VERSION
echo   BUILDINFO.txt
echo   README.txt
exit /b 0
