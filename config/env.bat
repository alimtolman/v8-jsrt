@echo off
rem Shared paths and versions for all build scripts.
rem Override any of these before calling a script, e.g.:
rem   set JSRT_WORK=D:\build
rem   scripts\01-setup-depot-tools.bat

rem Absolute path to this repository (parent of config\ and scripts\).
for %%I in ("%~dp0..") do set "JSRT_REPO=%%~fI"

rem Scratch / download / build workspace (needs ~40 GB free).
if not defined JSRT_WORK set "JSRT_WORK=C:\jsrt-build"

set "DEPOT_TOOLS=%JSRT_WORK%\depot_tools"
set "V8_ROOT=%JSRT_WORK%\v8"
set "V8_SRC=%V8_ROOT%\v8"
set "OUT_DIR=out\x64.release"
set "PACKAGE_DIR=%JSRT_REPO%\dist"

rem Exact V8 version branch (refs/heads/15.2.100). This is the release line
rem whose include/v8-version.h reports 15.2.100.0 — not branch-heads/15.2 tip.
if not defined V8_BRANCH set "V8_BRANCH=15.2.100"

rem Placeholder git identity used only when the machine has none configured.
if not defined GIT_USER_NAME set "GIT_USER_NAME=My Name"
if not defined GIT_USER_EMAIL set "GIT_USER_EMAIL=my-name@chromium.org"

rem Use the locally installed Visual Studio toolchain (not Google's CIPD package).
set "DEPOT_TOOLS_WIN_TOOLCHAIN=0"

rem Ensure depot_tools is first on PATH for this session.
set "PATH=%DEPOT_TOOLS%;%PATH%"
