# Building LegSeatFix

Everything needed to compile the plugin from source. Written for people who
clone the repository, not for players — players only need the released DLL.

## Repository layout

```
LegSeatFix/
├─ src/                     ~1670 lines, 9 files
│  ├─ PluginEntry.cpp       SKSE entry point: config, messaging, version data
│  ├─ Config.h              ini parsing, dial<->compensation math, version constants
│  ├─ Main.h / Main.cpp     core: vtable hook, polling, sampling, bone writes
│  ├─ UI.h  / UI.cpp        menu: resolves SKSEMenuFramework symbols at runtime
│  ├─ I18n.h                18 language tables
│  ├─ pch.h                 precompiled header
│  └─ BuildCompat.h         force-included: defines DLLEXPORT
├─ cmake/
│  ├─ Version.h.in          generated into build/generated/Version.h
│  └─ Version.rc.in         generated into build/generated/Version.rc
├─ extern/CommonLibSSE-NG   dependency source, unmodified (GPL-3.0 + exceptions)
├─ LegSeatFix.ini           ini template shipped with releases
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
`project(LegSeatFix VERSION x.y.z)` in `CMakeLists.txt`. CMake expands it into
`Version.h` (used by the plugin version data, log lines and menu title) and
`Version.rc` (the DLL's file properties), so those can never disagree. Bump the
number, reconfigure, rebuild — nothing else.

`vcpkg.json` carries a `version-string` as well, but that is manifest metadata
only; it never reaches the DLL. Keep it in step for tidiness.

`build/` is not tracked. A full build produces roughly 1.4 GB of object files
because CommonLibSSE-NG is compiled from source (499 translation units).

## Reading order

1. `PluginEntry.cpp` — 60 lines, shows how SKSE loads the plugin
2. `Config.h` — where every tunable comes from; `DialToCompensation` maps the
   0-100 UI dial onto the internal 0.60-1.00 range
3. `Main.cpp` — the core, four parts worth reading:
   - `RefreshRoots` / `DropNodePointers` / `ResetAll` — pointer invalidation on 3D rebuild
   - `ResampleNodes` — samples only when `!sampled`, so a compensation value is never mistaken for the original
   - `ApplyCompensation` — computes and writes the target Z
   - `Poll` — the state machine (sit / stand / rebuild / disabled)
4. `UI.cpp` — every menu symbol is resolved with `GetProcAddress`, so the
   plugin works without SKSE Menu Framework
5. `I18n.h` — plain lookup tables

Comments are in Chinese; the non-obvious API decisions are documented next to
the code (why `igCombo_Str_arr` instead of `igCombo_Str`, why `igCalcTextSize`
cannot be called through a normal `ImVec2` return convention).

## Toolchain

- Visual Studio 2022 with the C++ workload (MSVC 14.4x)
- CMake 3.21+, Ninja
- vcpkg providing `spdlog`, `fmt`, `directxtk`, `directxmath`
- CommonLibSSE-NG at `extern/CommonLibSSE-NG` (already vendored here)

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

```bat
set VCPKG=C:\dev\vcpkg
set ST=%VCPKG%\installed\x64-windows-static
cmake -S . -B build -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_PREFIX_PATH=%ST% ^
  -Dspdlog_DIR=%ST%\share\spdlog ^
  -Dfmt_DIR=%ST%\share\fmt ^
  -Ddirectxtk_DIR=%VCPKG%\packages\directxtk_x64-windows-static\share\directxtk ^
  -Ddirectxmath_DIR=%VCPKG%\packages\directxmath_x64-windows-static\share\directxmath ^
  -DBUILD_TESTS=OFF -DENABLE_SKYRIM_VR=OFF
cmake --build build -- -j 2
```

`-j 2` is intentional. Compiling CommonLibSSE-NG fully parallel occasionally
kills `cl.exe` with `0xC0000374` (heap corruption) on memory-constrained
machines; two jobs are slower but reliable.

Output: `build\LegSeatFix.dll`.

## Verifying the artifact

```bat
dumpbin /DEPENDENTS build\LegSeatFix.dll
```

The list must be `KERNEL32.dll`, `ole32.dll`, `VERSION.dll`, `USER32.dll`,
`SHELL32.dll` and nothing else. Any `spdlog.dll`, `fmt.dll`, `MSVCP140.dll` or
`VCRUNTIME140.dll` means the build will not load in game.

```bat
dumpbin /EXPORTS build\LegSeatFix.dll
```

Must show `SKSEPlugin_Load` and `SKSEPlugin_Version`. The plugin deliberately
does not export `SKSEPlugin_Query` — that export is obsolete in current SKSE.

## Installing

```
<ModOrganizer mod folder>/SKSE/Plugins/
├─ LegSeatFix.dll
└─ LegSeatFix.ini
```

SKSE loads plugins once at startup, so the game must be restarted after
replacing the DLL.

## Runtime log

```
Documents/My Games/Skyrim Special Edition/SKSE/LegSeatFix.log
```

The log is truncated on every launch — read it before restarting the game.

| Line | Meaning |
|---|---|
| `LegSeatFix 1.0.1 loaded` | plugin loaded |
| `config: ... compensation=0.96 rules=10` | ini parsed |
| `ui language: zhs` | detected UI language |
| `menu registered under LegSeatFix/General` | menu hook installed |
| `=== SIT ENTER ===` / `=== SIT EXIT ===` | sit / stand transitions |
| `apply: ... 5.0000 -> 0.0000 (comp 96%)` | value actually written |
| `restore: ... 0.0000 -> 5.0000` | value restored on standing |
| `baseline changed: ... 22.0000 -> 5.0000` | the node's standing value changed (RaceMenu preset switch, another bone mod); the old baseline is discarded and the new one adopted |
| `external write while seated: ...` | another plugin wrote the node mid-sit; this node is released until the next sit rather than fought over |
| `restore skipped: ... holds X, ours was Y` | the node no longer holds our value, so the cached original is stale and is **not** written back |
| `main 3D root changed, full reset` | 3D rebuild (equipment, load, race menu) |

## Troubleshooting

| Symptom | Cause |
|---|---|
| `couldn't load plugin ... (126)` | missing DLL dependency — see the static triplet note above |
| Plugin loaded, nothing happens when seated | no CME node had `|Z| > fMinOffset`; check `resample` lines with `bDiagnosticOnly = 1` |
| Menu missing | SKSE Menu Framework not installed, or its exports changed — the log names the missing symbol |
| Legs stay short after standing | a restore was interrupted; set `bEnabled = 0` and back to `1`, or reload the save |

## Design notes

- Node list is fixed in `Config.h` (five CME nodes, third and first person).
  Supporting a different skeleton scheme means editing that list.
- Only the player is processed; NPC bodies come from OBody BodySlide morphs,
  which carry no bone offsets.
- The plugin never reads `.jslot` files and never calls RaceMenu. It only looks
  at the resulting bone values, so ECE presets and hand-edited bones are
  corrected the same way.
