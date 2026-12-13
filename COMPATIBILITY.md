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
| 1.6.1170 | Steam | 2.2.6 | v10 or newer all-in-one |
| 1.6.1179 | GOG | 2.2.6 GOG build | v11 or newer all-in-one |
| 1.7.104 | Steam | 2.3.1 | v13 all-in-one |

Do not mix a Steam SKSE package with a GOG executable, or the reverse. The
numbers in the executable must match the numbers in the SKSE package exactly.

The current release has only been verified on Steam 1.6.1170. The other rows are
support targets, not claims of completed testing.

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
2. The log contains `LongLegSeatedFix 1.2.0 loaded`.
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
