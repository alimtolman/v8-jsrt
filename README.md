# jsrt

Embedded [V8](https://v8.dev/) JavaScript runtime as a **single Windows x64 DLL**.

- Snapshot and ICU data are compiled into the binary (no `snapshot_blob.bin`, no `icudtl.dat`)
- Build flags aim to match the Chrome release JS environment (sandbox, pointer compression, WebAssembly, Temporal, Sparkplug / Maglev / TurboFan, …)
- Public API is a plain **C ABI** (`src/main.h`) so any toolchain can load the DLL

This repository contains the library sources and Windows batch scripts that automate fetching V8 and producing `jsrt.dll`.

---

## Requirements

| Resource | Recommendation |
|----------|----------------|
| OS | Windows 10 or 11, 64-bit |
| Disk | **≥ 40 GB** free (V8 checkout + build) |
| RAM | **≥ 16 GB** (32 GB comfortable) |
| Network | Stable; first sync downloads several GB |
| Time | First full build often **1–3 hours** |

Default build workspace: `C:\jsrt-build` (override with `JSRT_WORK`).

---

## Manual install

Do these once on a fresh PC. Everything after this is scripted.

### 1. Git for Windows

- Download: https://git-scm.com/download/win
- Or: `winget install --id Git.Git -e --source winget`

Accept defaults. Open a **new** Command Prompt after install so `git` is on `PATH`.

### 2. Visual Studio (C++ tools)

V8’s Windows build needs the MSVC toolchain and Windows SDK even though the compile uses Chromium’s clang.

- Install **Visual Studio 2022** (or newer) **Community / Professional / Enterprise**
- Workload: **Desktop development with C++**
- Keep the default Windows 10/11 SDK

Or with winget (large download):

```bat
winget install --id Git.Git -e --source winget
winget install --id Microsoft.VisualStudio.2022.Community -e --source winget --override "--wait --passive --add Microsoft.VisualStudio.Workload.NativeDesktop --includeRecommended"
```

**Reboot** when Visual Studio finishes, then open a **new** Command Prompt.

### 3. Enable long paths (Administrator)

V8 trees hit Windows’ legacy 260-character path limit without this.

1. Right-click Command Prompt → **Run as administrator**
2. Run:

```bat
reg add "HKLM\SYSTEM\CurrentControlSet\Control\FileSystem" /v LongPathsEnabled /t REG_DWORD /d 1 /f
```

3. Reboot if Windows asks (recommended once).

### 4. (Optional) Defender exclusion

Scanning `C:\jsrt-build` during compile can slow the build a lot. Add that folder as an exclusion in Windows Security if you can.

You do **not** need to install Python, depot_tools, CMake, or Ninja by hand — the scripts pull Chromium’s `depot_tools`, which provides them.

---

## Automated build

From a normal (non-admin) **Command Prompt**, `cd` into this repo, then either:

### One shot

```bat
scripts\build-all.bat
```

Runs checks → depot_tools → fetch V8 → configure → build → package.

### Step by step (recommended first time)

```bat
scripts\00-check-prerequisites.bat
scripts\01-setup-depot-tools.bat
scripts\02-fetch-v8.bat
scripts\03-configure.bat
scripts\04-build.bat
scripts\05-package.bat
```

| Script | What it does |
|--------|----------------|
| `00-check-prerequisites.bat` | Verify Git, VS C++ tools, long-path hint |
| `01-setup-depot-tools.bat` | Git defaults + clone/update Chromium `depot_tools` |
| `02-fetch-v8.bat` | `fetch v8`, checkout `V8_BRANCH`, `gclient sync`, PGO profiles |
| `03-configure.bat` | Copy `src/` + `chrome/VERSION` + `args.gn`, `gn gen` |
| `04-build.bat` | Re-copy sources, then `autoninja -C out\x64.release jsrt` |
| `05-package.bat` | Copy DLL / import lib / header / LICENSE into `dist\` |
| `build-all.bat` | Runs `00` → `05` in order |

### Output

After a successful package step:

```
dist\
  bin\jsrt.dll          ← ship this (standalone)
  lib\jsrt.dll.lib      ← link against this
  include\jsrt.h        ← C API header (copy of src\main.h)
  LICENSE
  VERSION
  BUILDINFO.txt
  README.txt
```

Raw build outputs also remain under:

`%JSRT_WORK%\v8\v8\out\x64.release\jsrt.dll`

---

## Configuration

Edit `config\env.bat` (or set variables before running a script):

| Variable | Default | Meaning |
|----------|---------|---------|
| `JSRT_WORK` | `C:\jsrt-build` | Download + build workspace |
| `V8_BRANCH` | `15.2.100` | Exact V8 version branch (`refs/heads/15.2.100`) |
| `GIT_USER_NAME` | `Google Dev` | Used only if global `user.name` is unset |
| `GIT_USER_EMAIL` | `v8-builder@localhost.localdomain` | Used only if global `user.email` is unset |

GN flags live in `config\args.gn`. Library sources live in `src\`. Package version is `VERSION` (see `CHANGELOG.md`).

Example — use another drive or another V8 version branch:

```bat
set JSRT_WORK=D:\jsrt-build
set V8_BRANCH=15.2.100
scripts\build-all.bat
```

`is_official_build = true` needs Chromium’s `//chrome/VERSION`. Standalone V8 has no `chrome/` tree, so `03-configure.bat` copies `config\chrome_VERSION` to `%V8_SRC%\chrome\VERSION` automatically.

---

## Rebuild after editing C++ sources

If V8 is already synced and configured:

```bat
scripts\04-build.bat
scripts\05-package.bat
```

`04-build.bat` re-copies `src\` into the V8 tree before compiling.

---

## Using the DLL

1. `#include "jsrt.h"` (from `dist\include`)
2. Link `jsrt.dll.lib`
3. Ship `jsrt.dll` next to your executable — **no other V8 data files**
4. Call `initialize()` once at process start; `dispose()` only at process exit
5. One `runtime_st` per thread (or hand off between threads; never use the same runtime concurrently)
6. Free every `char*` returned by the API with `delete_string()`
7. Pump timers with `process_timeout_tasks()`; `dispose_runtime()` cancels pending timers without running them

See comments in `src\main.h` for the full API.
