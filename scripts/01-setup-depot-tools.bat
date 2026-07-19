@echo off
setlocal EnableExtensions
cd /d "%~dp0"
call "%~dp0..\config\env.bat" || exit /b 1

echo ============================================================
echo  [1/5] Setup depot_tools
echo ============================================================
echo.
echo Target: %DEPOT_TOOLS%
echo.

rem Git name/email + Chromium defaults before cloning / depot_tools hooks.
call :configure_git
if errorlevel 1 exit /b 1
echo.

if not exist "%JSRT_WORK%" mkdir "%JSRT_WORK%"

if exist "%DEPOT_TOOLS%\gclient.bat" (
  echo depot_tools already present. Updating...
  pushd "%DEPOT_TOOLS%"
  call git -c core.longpaths=true pull
  if errorlevel 1 (
    echo git pull failed.
    popd
    exit /b 1
  )
  popd
) else (
  echo Cloning depot_tools...
  call git -c core.longpaths=true clone https://chromium.googlesource.com/chromium/tools/depot_tools.git "%DEPOT_TOOLS%"
  if errorlevel 1 (
    echo Clone failed.
    exit /b 1
  )
)

rem First-run bootstrap: gclient updates CIPD packages on first invoke.
echo Bootstrapping gclient (first run may take a few minutes)...
call "%DEPOT_TOOLS%\gclient" --version
if errorlevel 1 (
  echo gclient bootstrap failed. Check network / proxy.
  exit /b 1
)

echo.
echo depot_tools ready.
echo Add permanently to User PATH if you want (optional):
echo   %DEPOT_TOOLS%
exit /b 0

rem ---------------------------------------------------------------------------
:configure_git
set "GIT_TERMINAL_PROMPT=0"
set "GCM_INTERACTIVE=never"

where git >nul 2>&1
if errorlevel 1 (
  echo Git is not on PATH. Install Git first ^(see README.md^).
  exit /b 1
)

echo Configuring git for Chromium / large googlesource clones...
git --version

git config --global --get user.name >nul 2>&1
if errorlevel 1 (
  echo   user.name not set - writing "%GIT_USER_NAME%"
  git config --global user.name "%GIT_USER_NAME%"
  if errorlevel 1 exit /b 1
)

git config --global --get user.email >nul 2>&1
if errorlevel 1 (
  echo   user.email not set - writing "%GIT_USER_EMAIL%"
  git config --global user.email "%GIT_USER_EMAIL%"
  if errorlevel 1 exit /b 1
)

git config --global core.autocrlf false
git config --global core.filemode false
git config --global core.preloadindex true
git config --global core.fscache true
git config --global branch.autosetuprebase always
git config --global core.longpaths true

echo Git configuration ready.
exit /b 0
