# Building LongLegSeatedFix

Everything needed to compile the plugin from source. Written for people who
clone the repository, not for players — players only need the released DLL.

## Repository layout

```
LongLegSeatedFix/
├─ src/                     10 files
│  ├─ PluginEntry.cpp       SKSE entry point: config, messaging, version data
│  ├─ Config.h              ini parsing (Unicode paths), dial<->compensation math, version constants
│  ├─ Main.h / Main.cpp     core: vtable hook, polling, sampling, bone writes
│  ├─ RaceMenuBridge.h/.cpp NiOverride transform interface (skee64 exchange), spine overlay writes
│  ├─ UI.h  / UI.cpp        menu: resolves SKSEMenuFramework symbols at runtime
│  ├─ I18n.h                18 language tables
│  ├─ pch.h                 precompiled header
│  └─ BuildCompat.h         force-included: defines DLLEXPORT
├─ cmake/
│  ├─ Version.h.in          generated into build/generated/Version.h
│  └─ Version.rc.in         generated into build/generated/Version.rc
├─ extern/CommonLibSSE-NG   dependency source, unmodified (GPL-3.0 + exceptions)
├─ LongLegSeatedFix.ini     ini template shipped with releases
├─ README.md                mod description (Nexus)
└─ CMakeLists.txt / vcpkg.json
```

**The SKSE Menu Framework SDK is deliberately not vendored.** The menu is optional and
every symbol is resolved at runtime with `GetProcAddress` on `SKSEMenuFramework.dll`
(see the top of `UI.cpp`), so no header or import library is needed to build or run.
Do not link `SKSEMenuFramework.lib`: that would turn the framework into a load-time
dependency, and the plugin would fail to load with SKSE error 126 for anyone who does
not have it installed — which defeats the whole point of the optional menu.

**The version number that reaches the binary lives in exactly one place**:
`project(LongLegSeatedFix VERSION x.y.z)` in `CMakeLists.txt`. CMake expands it into
`Version.h` (used by the plugin version data, log lines and menu title) and
`Version.rc` (the DLL's file properties), so those can never disagree. Bump the
number, reconfigure, rebuild — nothing else.

`vcpkg.json` carries a `version-string` as well, but that is manifest metadata
only; it never reaches the DLL. Keep it in step for tidiness.

`build/` is not tracked. A full build produces roughly 1.4 GB of object files
because CommonLibSSE-NG is compiled from source.

## Reading order

1. `PluginEntry.cpp` — shows how SKSE loads the plugin and the legacy-DLL warning
2. `Config.h` — where every tunable comes from; `DialToCompensation` maps the
   0-100 UI dial onto the internal 0.00-1.00 range
3. `Main.cpp` — the core, four parts worth reading:
   - `RefreshRoots` / `RefreshNodePointers` / `InvalidateRootPointers` — root
     and same-address node identity checks
   - `StateLogic.h` — host-tested baseline, conflict and restore decisions
   - `ResampleNodes` — re-reads the standing value on every sit unless the node still holds our own residue
   - `ApplyCompensation` — computes and writes the target Z
   - `Poll` — the state machine (sit / stand / rebuild / disabled)
   - `ApplySpinePitchStandalone` / `ApplySpineLiftStandalone` — upper-body correction, standing-pose baseline, no cross-frame node cache
4. `UI.cpp` — every menu symbol is resolved with `GetProcAddress`, so the
   plugin works without SKSE Menu Framework
5. `I18n.h` — plain lookup tables

Comments are in Chinese; the non-obvious API decisions are documented next to
the code (why `igCombo_Str_arr` instead of `igCombo_Str`, why `igCalcTextSize`
cannot be called through a normal `ImVec2` return convention).

## Toolchain

- Visual Studio 2022 with the C++ workload (MSVC 14.4x)
- CMake 3.21+
- vcpkg providing `spdlog`, `fmt`, `directxtk`, `directxmath`
- CommonLibSSE-NG at `extern/CommonLibSSE-NG` (already vendored here)

The checked-in `build/` uses the **Visual Studio 17 2022** generator. Ninja also
works; the output directory differs (`build/Release/` vs `build/`).

Run everything from an **x64 Native Tools Command Prompt for VS 2022** — a plain
PowerShell session has no `cl.exe` on `PATH`.

## Dependencies: all four must be static

`spdlog` and `fmt` must come from `x64-windows-static`, not `x64-windows`.
The dynamic triplet links import libraries, which puts `spdlog.dll` and
`fmt.dll` into the import table. The game does not ship those files, and SKSE
then fails to load the plugin with error 126 (`ERROR_MOD_NOT_FOUND`).

`directxtk` and `directxmath` are usually only built as static, so they are
taken from `packages/`.

## Configure and build

With `VCPKG_ROOT` set, `CMakeLists.txt` selects the vcpkg toolchain and the
static triplet automatically:

```bat
set VCPKG_ROOT=C:\dev\vcpkg
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 ^
  -DBUILD_TESTS=OFF -DENABLE_SKYRIM_VR=OFF
cmake --build build --config Release
```

A full first build takes a while because CommonLibSSE-NG is compiled from
source. For Ninja, use a single-config build directory:

```bat
cmake -S . -B build-ninja -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DBUILD_TESTS=OFF -DENABLE_SKYRIM_VR=OFF
cmake --build build-ninja
```

Output: `build\Release\LongLegSeatedFix.dll` (Visual Studio) or
`build-ninja\LongLegSeatedFix.dll` (Ninja).

## Tests

The tuning and state decisions live in `src/Tuning.h` and
`src/StateLogic.h` with no SKSE/CommonLib runtime dependency. Tests are enabled
by default and are not linked into the released DLL:

```bat
cmake -S . -B build -DBUILD_PLUGIN_TESTS=ON
cmake --build build --config Release --target LongLegSeatedFixTests
ctest --test-dir build -C Release
```

The tests cover compensation math, pitch values, protected baseline samples,
owned values, third-value conflicts and restore ownership.

## Verifying the artifact

```bat
dumpbin /DEPENDENTS build\Release\LongLegSeatedFix.dll
```

The list must be `KERNEL32.dll`, `ole32.dll`, `VERSION.dll`, `USER32.dll`,
`SHELL32.dll` and nothing else. Any `spdlog.dll`, `fmt.dll`, `MSVCP140.dll` or
`VCRUNTIME140.dll` means the build will not load in game.

```bat
dumpbin /EXPORTS build\Release\LongLegSeatedFix.dll
```

Must show `SKSEPlugin_Load` and `SKSEPlugin_Version`. The plugin deliberately
does not export `SKSEPlugin_Query` — that export is obsolete in current SKSE.

## Installing

```
<ModOrganizer mod folder>/SKSE/Plugins/
├─ LongLegSeatedFix.dll
└─ LongLegSeatedFix.ini
```

If upgrading from 1.0.x, delete the old `LegSeatFix.dll` and `LegSeatFix.ini`
first; SKSE would otherwise load both DLLs. SKSE loads plugins once at startup,
so the game must be restarted after replacing the DLL.

## Runtime log

```
Documents/My Games/Skyrim Special Edition/SKSE/LongLegSeatedFix.log
```

The log is truncated on every launch — read it before restarting the game.

| Line | Meaning |
|---|---|
| `LongLegSeatedFix 1.1.1 loaded` | plugin loaded |
| `config: ... compensation=0.65 rules=10` | ini parsed |
| `config file not found: ...` | using built-in defaults; check the path |
| `legacy LegSeatFix.dll is still present` | remove the old 1.0.x DLL |
| `ui language: zhs` | detected UI language |
| `menu registered under LongLegSeatedFix/General` | menu hook installed |
| `=== SIT ENTER (from WaitingForSitAnim) ===` / `=== SIT EXIT ===` | sit / stand transitions |
| `apply: ... 5.0000 -> 1.7500 (comp 65%)` | value actually written |
| `restore: ... 1.7500 -> 5.0000` | value restored on standing |
| `force restore: ...` | menu toggle or disable asked for an immediate restore |
| `spine pitch/lift skipped: no standing baseline` | 3D rebuilt while seated; upper-body correction waits for the next sit |
| `baseline changed: ... 22.0000 -> 5.0000` | the node's standing value changed (RaceMenu preset switch, another bone mod); the old baseline is discarded and the new one adopted |
| `external write while seated: ...` | a value that is neither the standing original nor our target appeared; this node is released until the next sit |
| `restore skipped: ... holds X, ours was Y` | the leg node no longer holds our value, so the cached original is stale and is **not** written back |
| `main 3D root changed; validating preserved leg baselines` | the 3D tree was rebuilt and known standing values are being checked against the new nodes |

## Troubleshooting

| Symptom | Cause |
|---|---|
| `couldn't load plugin ... (126)` | missing DLL dependency — see the static triplet note above |
| Plugin loaded, nothing happens when seated | no CME node had `|Z| > fMinOffset`; check `resample` lines with `bDiagnosticOnly = 1` |
| Menu missing | SKSE Menu Framework not installed, or its exports changed — the log names the missing symbol |
| Bones stay modified after standing | a restore was interrupted; set `bEnabled = 0` and back to `1`, or reload the save |
| Two plugins writing the same nodes | old `LegSeatFix.dll` still present — delete it |

## Design notes

- Node list is fixed in `Config.h` (five CME leg nodes, third and first person).
  Supporting a different skeleton scheme means editing that list.
- The upper-body correction writes `CME Spine [Spn0]`; its baseline is the
  standing pose. It is intentionally not part of the leg conflict state machine
  because the spine is animated every frame.
- The upper-body correction is last-writer-wins. SKSE vfunc hooks chain, so the
  last installer's post-Update write runs last: place this plugin after other
  CME Spine writers. If the lean flickers, disable `bSpinePitch`.
- Config scalars are `std::atomic`: the menu may run on the render thread while
  `Poll` reads them on the game thread.
- The config path uses wide Win32 APIs, so non-ASCII install directories work.
- Only the player is processed; NPC bodies come from OBody BodySlide morphs,
  which carry no bone offsets.
- The plugin never reads `.jslot` files and never calls RaceMenu. It only looks
  at the resulting bone values, so ECE presets and hand-edited bones are
  corrected the same way.
