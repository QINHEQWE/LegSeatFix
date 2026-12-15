# Runtime compatibility testing

## Short answer

Copying only `SkyrimSE.exe` into a folder is not enough. A runtime test needs:

- that exact game executable and its full `Data` directory;
- the SKSE build made for that executable;
- the matching Address Library binaries;
- the same skeleton and character preset that reproduce the seated problem;
- this plugin's DLL and INI.

The released DLL is built against CommonLibSSE-NG and Address Library. Normally
the same DLL can run on several runtimes, but every runtime still needs a real
startup and sit/stand smoke test.

## Known runtime combinations

| Skyrim runtime | Store | Matching SKSE64 | Address Library |
|---|---:|---:|---|
| 1.5.97 | Steam | 2.0.20 | 1.5.97 database |
| 1.6.640 | Steam | 2.2.3 | v7 or newer all-in-one |
| 1.6.1170 | Steam | 2.2.8 | v10 or newer all-in-one |
| 1.6.1179 | GOG | 2.2.6 GOG build | v11 or newer all-in-one |
| 1.7.104 | Steam | 2.3.1 | v13 all-in-one |

Do not mix a Steam SKSE package with a GOG executable, or the reverse. The
numbers in the executable must match the numbers in the SKSE package exactly.

## Verified results (version 1.2.7, 2026-12-15)

All three mainstream runtimes were tested on the same install by swapping the
runtime files, SKSE package and Address Library binary (one minimal load order:
`Skyrim.esm`, `Update.esm`; no other mods). Each run reached the main menu,
`dispatch message (8)` (kDataLoaded) and logged both lines below, with no crash
log and a clean exit.

| Runtime | SKSE | Address Library | Extra | Result |
|---|---:|---|---|---|
| 1.5.97 (exe 34,769,792 B) | 2.0.20 | `version-1-5-97-0.bin` | **BEES 1.3** (`BackportedESLSupport.dll`) | PASS – loaded, hook installed |
| 1.6.1170 (exe 37,157,144 B) | 2.2.8 | `versionlib-1-6-1170-0.bin` | — | PASS – loaded, hook installed |
| 1.7.104 (exe 37,910,440 B) | 2.3.1 | `versionlib-1-7-104-0.bin` | — | PASS – loaded, hook installed |

Evidence per runtime (from `skse64.log` and `LongLegSeatedFix.log`):

- `plugin ...\LongLegSeatedFix.dll (00000001 LongLegSeatedFix 01020070) loaded correctly (handle N)`
- `runtime <1.5.97.0 | 1.6.1170.0 | 1.7.104.0> / installing hooks`
- `hooked PlayerCharacter::Update vfunc 0xAD`
- `LongLegSeatedFix 1.2.7 installed (diagnostic=false) nodes=10`

Notes:

- **1.5.97 loader:** SKSE 2.0.20 only loads plugins that export both
  `SKSEPlugin_Query` and `SKSEPlugin_Load`. 1.2.7 declares the plugin with
  `SKSEPluginInfo(...)`, which exports `SKSEPlugin_Query` and a
  `SKSEPlugin_Version` layout that SKSE 2.2.8 / 2.3.1 also accept. Older builds
  (1.2.6 and earlier) lacked `SKSEPlugin_Query` and were ignored by SKSE 2.0.20
  with `does not appear to be an SKSE plugin`.
- **1.5.97 + downgraded data:** if `Data` still carries 1.7.x masters (HEDR 1.71,
  e.g. a Best-of-Both-Worlds downgrade), 1.5.97 also needs BEES 1.3
  (`BackportedESLSupport.dll`) or the game crashes before kDataLoaded. This is an
  environment requirement, independent of this plugin.
- **Test depth:** the runs above verify loading, kDataLoaded and hook
  installation at the main menu on a minimal load order (no RaceMenu / skeleton /
  preset installed, so the RaceMenu bridge is absent and the plugin logs
  `NiOverride bridge unavailable` / `SKSE Menu Framework not loaded, menu skipped`).
  Smoke-test items 4–11 below (sitting, standing, furniture, view switching,
  menu, long play) have been exercised in game on 1.6.1170 only; they still
  need a manual pass on 1.5.97 and 1.7.104 with a long-leg preset and skeleton.

## How to create a safe test installation

The safest method is to keep one complete game folder per runtime, outside the
normal Steam directory. A downgrade or depots tool can prepare the desired
executable and data files. Do not repeatedly overwrite a working installation.

Each test folder should contain:

```text
Skyrim game folder\
├─ SkyrimSE.exe                  exact runtime being tested
├─ Data\                         complete matching game data
├─ skse64_loader.exe             matching SKSE
└─ Data\SKSE\Plugins\
   ├─ address-library .bin files
   ├─ LongLegSeatedFix.dll
   └─ LongLegSeatedFix.ini
```

Use a separate mod-manager profile for each runtime. Keep the same test preset,
skeleton and furniture unless the test is specifically about changing them.

## Minimum smoke test

For every runtime, check all of these:

1. Launch through `skse64_loader.exe`, not the game executable directly.
2. The log contains `LongLegSeatedFix 1.2.7 loaded`.
3. The log contains `hooked PlayerCharacter::Update vfunc 0xAD`.
4. Sit in third person; the character no longer hovers.
5. Stand; the standing leg proportions are restored.
6. Repeat in first person and switch view while seated.
7. Use a chair, a bench and a workbench.
8. Mount and dismount with `bApplyWhileRiding` both on and off.
9. Change equipment or reload a save while seated, then stand.
10. Open the optional menu and change compensation and lean.
11. Play for at least 15 minutes, load a save, and check the log for warnings.

The log is at:

```text
Documents\My Games\Skyrim Special Edition\SKSE\LongLegSeatedFix.log
```

## What counts as compatible

A runtime is compatible only when the plugin loads, hooks Update, applies and
restores the bone values, survives seated 3D rebuilds, and produces no log errors.
“DLL appeared in the folder” or “the game started” is not enough.

Record the following for each runtime:

- game executable version;
- SKSE version and store;
- Address Library version;
- pass/fail result for every smoke-test item;
- a copy of the log.

Once a runtime passes, update this table and the README. Until then, keep it
clearly marked as untested.
