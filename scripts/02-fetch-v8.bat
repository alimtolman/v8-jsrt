@echo off
setlocal EnableExtensions
cd /d "%~dp0"
call "%~dp0..\config\env.bat" || exit /b 1

echo ============================================================
echo  [2/5] Fetch / sync V8 (%V8_BRANCH%)
echo ============================================================
echo.
echo This downloads several gigabytes and can take 30-90+ minutes
echo depending on your network. Workspace: %V8_ROOT%
echo.

if not exist "%DEPOT_TOOLS%\gclient.bat" (
  echo depot_tools missing. Run 01-setup-depot-tools.bat first.
  exit /b 1
)

call :configure_git
if errorlevel 1 exit /b 1
echo.

if not exist "%JSRT_WORK%" mkdir "%JSRT_WORK%"
if not exist "%V8_ROOT%" mkdir "%V8_ROOT%"

rem fetch v8 creates %%V8_ROOT%%\v8\ (sources) and %%V8_ROOT%%\.gclient
if not exist "%V8_SRC%\DEPS" (
  pushd "%V8_ROOT%"
  echo Running: fetch v8
  call fetch v8
  if errorlevel 1 (
    echo fetch v8 failed.
    popd
    exit /b 1
  )
  popd
) else (
  echo Existing V8 checkout found at %V8_SRC%
)

rem Ensure builtins PGO profiles are fetched on sync.
call :write_gclient

pushd "%V8_SRC%"

echo Fetching V8 version branch refs/heads/%V8_BRANCH%...
call git -c core.longpaths=true fetch origin "+refs/heads/%V8_BRANCH%:refs/remotes/origin/%V8_BRANCH%"
if errorlevel 1 (
  echo git fetch of %V8_BRANCH% failed.
  echo Tip: confirm the branch exists at
  echo   https://chromium.googlesource.com/v8/v8.git/+/refs/heads/%V8_BRANCH%
  popd
  exit /b 1
)

echo Checking out %V8_BRANCH%...
call git -c core.longpaths=true checkout -B "%V8_BRANCH%" "origin/%V8_BRANCH%"
if errorlevel 1 (
  echo checkout %V8_BRANCH% failed. Check config\env.bat V8_BRANCH.
  popd
  exit /b 1
)

echo On commit:
call git -c core.longpaths=true log -1 --oneline
popd

echo Running gclient sync -D (deps + toolchains + PGO profiles)...
pushd "%V8_ROOT%"
call gclient sync -D
if errorlevel 1 (
  echo gclient sync failed.
  popd
  exit /b 1
)
popd

echo.
call :ensure_builtins_pgo
if errorlevel 1 exit /b 1

echo.
echo V8 %V8_BRANCH% ready at %V8_SRC%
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
git config --global --get user.name >nul 2>&1
if errorlevel 1 (
  git config --global user.name "%GIT_USER_NAME%"
  if errorlevel 1 exit /b 1
)
git config --global --get user.email >nul 2>&1
if errorlevel 1 (
  git config --global user.email "%GIT_USER_EMAIL%"
  if errorlevel 1 exit /b 1
)
git config --global core.autocrlf false
git config --global core.filemode false
git config --global core.preloadindex true
git config --global core.fscache true
git config --global branch.autosetuprebase always
git config --global core.longpaths true
exit /b 0

:write_gclient
(
  echo solutions = [
  echo   {
  echo     "name": "v8",
  echo     "url": "https://chromium.googlesource.com/v8/v8.git",
  echo     "deps_file": "DEPS",
  echo     "managed": False,
  echo     "custom_deps": {},
  echo     "custom_vars": {
  echo       "checkout_v8_builtins_pgo_profiles": True,
  echo     },
  echo   },
  echo ]
) > "%V8_ROOT%\.gclient"
exit /b 0

:ensure_builtins_pgo
echo Ensuring builtins PGO profiles...
if not exist "%V8_SRC%\DEPS" (
  echo V8 sources missing.
  exit /b 1
)
if not exist "%V8_SRC%\tools\builtins-pgo\download_profiles.py" (
  echo download_profiles.py not found in this V8 tree.
  exit /b 1
)

set "PGO_DIR=%V8_SRC%\tools\builtins-pgo\profiles"
set "NEED_DOWNLOAD=0"

if exist "%PGO_DIR%\x64-rl.profile" goto :pgo_validate
if exist "%PGO_DIR%\x64.profile" goto :pgo_validate

echo Profiles missing under %PGO_DIR%
set "NEED_DOWNLOAD=1"
goto :pgo_download

:pgo_validate
echo Found existing profile^(s^):
dir /b "%PGO_DIR%\*.profile" 2>nul
pushd "%V8_SRC%"
call python3 tools\builtins-pgo\download_profiles.py validate --depot-tools="%DEPOT_TOOLS%"
if errorlevel 1 (
  echo Validation failed - re-downloading profiles...
  set "NEED_DOWNLOAD=1"
  popd
  goto :pgo_download
)
popd
echo Profiles OK.
exit /b 0

:pgo_download
if not "%NEED_DOWNLOAD%"=="1" exit /b 0
call :write_gclient
pushd "%V8_SRC%"
echo Running: python3 tools\builtins-pgo\download_profiles.py download --force
call python3 tools\builtins-pgo\download_profiles.py download --force --depot-tools="%DEPOT_TOOLS%"
if errorlevel 1 (
  echo Profile download failed ^(needs network access to Google Cloud Storage^).
  echo Or set in config\args.gn: v8_enable_builtins_optimization = false
  popd
  exit /b 1
)
popd
if exist "%PGO_DIR%\x64-rl.profile" goto :pgo_done
if exist "%PGO_DIR%\x64.profile" goto :pgo_done
echo Download finished but no x64*.profile found.
dir /b "%PGO_DIR%" 2>nul
exit /b 1

:pgo_done
echo Profiles installed:
dir /b "%PGO_DIR%\*.profile"
exit /b 0
