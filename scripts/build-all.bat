@echo off
setlocal EnableExtensions
cd /d "%~dp0"
call "%~dp0..\config\env.bat" || exit /b 1

echo ============================================================
echo  jsrt - full automated build
echo ============================================================
echo.
echo Runs steps 00 -^> 05 in order. First run is long (hours).
echo Workspace: %JSRT_WORK%
echo Package:   %PACKAGE_DIR%
echo Press Ctrl+C to abort.
echo.
pause

call "%~dp0\00-check-prerequisites.bat"
if errorlevel 1 exit /b 1

call "%~dp0\01-setup-depot-tools.bat"
if errorlevel 1 exit /b 1

call "%~dp0\02-fetch-v8.bat"
if errorlevel 1 exit /b 1

call "%~dp0\03-configure.bat"
if errorlevel 1 exit /b 1

call "%~dp0\04-build.bat"
if errorlevel 1 exit /b 1

call "%~dp0\05-package.bat"
if errorlevel 1 exit /b 1

echo.
echo ============================================================
echo  ALL DONE
echo ============================================================
echo Artifacts: %PACKAGE_DIR%
echo   bin\jsrt.dll
echo   lib\jsrt.dll.lib
echo   include\jsrt.h
exit /b 0
