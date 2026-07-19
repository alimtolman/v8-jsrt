@echo off
setlocal EnableExtensions
cd /d "%~dp0"
call "%~dp0..\config\env.bat" || exit /b 1

echo ============================================================
echo  [0/5] Checking prerequisites
echo ============================================================
echo.

set "FAIL=0"

rem --- Git ---
where git >nul 2>&1
if errorlevel 1 (
  echo [FAIL] Git is not on PATH.
  echo        Install: https://git-scm.com/download/win
  echo        Or: winget install --id Git.Git -e --source winget
  set "FAIL=1"
) else (
  for /f "delims=" %%V in ('git --version') do echo [OK]   %%V
)

rem --- Visual Studio C++ toolchain via vswhere ---
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo [FAIL] Visual Studio Installer / vswhere not found.
  echo        Install Visual Studio 2022 or newer with workload:
  echo          "Desktop development with C++"
  echo        Or: winget install --id Microsoft.VisualStudio.2022.Community -e --source winget --override "--wait --passive --add Microsoft.VisualStudio.Workload.NativeDesktop --includeRecommended"
  set "FAIL=1"
) else (
  for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
  if not defined VSINSTALL (
    echo [FAIL] Visual Studio found, but C++ tools ^(VC.Tools.x86.x64^) are missing.
    echo        Open Visual Studio Installer and add workload:
    echo          "Desktop development with C++"
    set "FAIL=1"
  ) else (
    echo [OK]   Visual Studio C++ tools: %VSINSTALL%
  )
)

rem --- Disk space under JSRT_WORK drive ---
for %%I in ("%JSRT_WORK%") do set "WORKDRIVE=%%~dI"
for /f "tokens=3" %%F in ('dir /-c "%WORKDRIVE%\" 2^>nul ^| findstr /C:"bytes free"') do set "FREEBYTES=%%F"
echo [INFO] Build workspace: %JSRT_WORK%
echo [INFO] Free space hint on %WORKDRIVE%: check you have at least 40 GB free.

rem --- Long paths ---
reg query "HKLM\SYSTEM\CurrentControlSet\Control\FileSystem" /v LongPathsEnabled 2>nul | findstr /C:"0x1" >nul
if errorlevel 1 (
  echo [WARN] Windows long paths are NOT enabled. V8 checkouts often need them.
  echo        As Administrator, run:
  echo          reg add "HKLM\SYSTEM\CurrentControlSet\Control\FileSystem" /v LongPathsEnabled /t REG_DWORD /d 1 /f
  echo        Then reboot if prompted.
) else (
  echo [OK]   Long paths enabled
)

if "%FAIL%"=="1" (
  echo.
  echo Prerequisites missing. Fix the items marked [FAIL], then re-run.
  echo See README.md section "Manual install".
  exit /b 1
)

echo.
echo All required tools look present.
exit /b 0
