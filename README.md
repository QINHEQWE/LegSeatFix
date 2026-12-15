# LegSeatFix

An SKSE plugin that fixes **chair-sitting hover caused by RaceMenu preset leg-length offsets**.

If your character floats above chairs or benches while sitting — but only with certain character presets, and not when using a vanilla preset — this plugin addresses that specific cause.

---

## The Problem

RaceMenu character presets (`.jslot`) can store bone transforms in addition to face and body morphs. Many "long legs" presets add a **Z translation** to the leg nodes:

| Node | Typical Z offset |
|---|---|
| `CME Body [Body]` | +0.5 to +6.5 |
| `CME L Calf [LClf]` / `CME R Calf [RClf]` | +1.4 to +6.5 |
| `CME L Thigh [LThg]` / `CME R Thigh [RThg]` | -1.5 to +1.0 |

This shifts the leg joints upward, which reads as longer legs when standing. But Skyrim positions the character's root at the furniture's seat marker based on **vanilla leg proportions**. When the legs are effectively longer, the feet hit the floor first and the pelvis gets pushed up — the character hovers above the seat.

This is not a bug in Skyrim, RaceMenu, or the preset. It is a side effect of the preset author's styling choice, and it cannot be corrected by changing the character's height slider, because height is a uniform actor scale while these are per-bone local translations.

## Why Other Fixes Do Not Work

Several excellent plugins already correct sitting posture, but they target different root causes:

| Plugin | What it corrects | Why it does not apply here |
|---|---|---|
| **Heels Fix** | Whole-skeleton lift from `HH_OFFSET` on high-heel shoes | Only acts when high heels are equipped; this problem occurs barefoot |
| **Dynamic RM Heel Fix** | Same high-heel offset, applied dynamically | High-heel driven; also documented as incompatible with Mu Joint Fix |
| **Furniture User Size Fix** | Actors whose effective scale differs from 1.0 | Its README states that actors at scale ≥ 1.0 are left untouched by default |
| **HDT Sitting Height Fix** | Sitting height on Legendary Edition | Oldrim only |

The distinguishing factor is **which node is displaced**:

- High-heel fixes act on the `NPC` root node (a whole-body lift driven by shoe data).
- This problem lives in the `CME` leg nodes as a local `translate.z` written by the preset.

Two different mechanisms, two different fixes.

## How It Works

The plugin polls the player's sit state every 150 ms.

- **On sitting**: re-read the current `local.translate.z` of each tracked leg node, then scale it toward zero by the compensation strength (fully cancelled at 100). The value is re-confirmed on **every** sit rather than cached for the session, so a preset switched in game is picked up on the next sit.
- **While seated**: re-apply on every poll (~150 ms), in case another plugin writes to the same node.
- **On standing**: restore the sampled original values, but only if the node still holds the compensated value.

The character keeps the preset's proportions while standing, and at full compensation sits at vanilla height.

### Upper-body correction

Lowering the pelvis can pull the torso into tables. Two independent corrections are available in addition to the leg compensation:

- **Lean** (`bSpinePitch`, default on, 4.0°): rotates `CME Spine` back while seated. It changes no bone length, so the waist keeps its shape. By default it applies only on seats where the upper body can meet a table or counter — tavern benches (runtime `BenchTypeAll` keyword from Sonders Keyword Distribution, or `bench` in the model path as fallback) and bar stools (`isBarStool`). Plain chairs, work stations, the sharpening wheel, carts, beds, kneeling spots and riding keep their own pose — a back-lean there fights the pose, and with no high heels equipped there is nothing (Heels Fix) to mask it. Two comma-separated model-path fragment lists (`sSpinePitchAllow` / `sSpinePitchExclude`) refine this per furniture without rebuilding.
- **Lift** (`bSpineLift`, default off): raises `CME Spine` by a percentage (`iSpineLiftPercent`) of the pelvis drop. It restores torso height but stretches the waist, which is why it's off by default.

Both are applied only while seated and are restored on standing. Their baseline is the last standing pose, sampled continuously while standing; if the 3D tree is rebuilt while seated, the upper-body correction pauses until the next sit instead of treating a seated pose as the original. They are exposed in the menu when the SKSE Menu Framework is present.

### Scope: what it does, and does not, touch

| Situation | Handled | Why |
|---|---|---|
| Chairs, benches, stools, thrones | yes | `IsSitting()` — these are the only places where leg length decides seat height |
| Beds and lying poses | no need | `IsSleeping`; a lying body is not carried by its legs, so the offset never lifts the pelvis |
| Anvil, grindstone, enchanting table | yes | the engine classifies workbenches as furniture, so `IsSitting()` is true while using them and the same compensation applies. Confirmed in-game. |
| Riding | on in the shipped ini | pelvis is pinned to the saddle node, so there is no floating to correct, only longer dangling shins. Set `bApplyWhileRiding = 0` to leave the legs untouched while mounted |

### Safety

- **3D rebuild detection**: the plugin checks both 3D root pointers and individual node pointers. Cached node pointers are dropped every poll and re-resolved only in the same tick as the write. A same-address rebuild is therefore detected when the resolved child node changes.
- **Rebuild while seated**: existing standing leg values are preserved and checked against the new nodes. A matching original or owned compensated value continues normally; an unrecognised value releases the node until the next sit. The upper-body correction pauses until a new standing baseline is available.
- **Never writes back a leg value it does not own**: on standing, a leg node's original is restored only if the node still holds the compensated value. If something else changed it in the meantime — a preset switch, another bone mod — the node is left alone and the baseline is re-read on the next sit. This is what stops a stale cached value from being written over a freshly loaded preset.
- **Backs off on a third value**: while seated, a value matching the standing original may be the engine rewriting the node; a value matching our own target belongs to the plugin. Any other value is treated as an external conflict, and that node is released until the next sit. A writer that always uses exactly the standing original cannot be distinguished from the engine reset and may be re-applied.
- **Spine is shared with animation**: the upper-body lean/lift writes `CME Spine` after the game's Update, so it wins for that frame. Another mod or animation that writes the same node afterwards wins instead; nothing is written to the save. The plugin cannot distinguish an animation write from another mod, so it does not use the leg conflict state machine for the spine.
- **No save data**: nothing is written to your save. All changes are to runtime node transforms only.

## Requirements

- Skyrim Special Edition or Anniversary Edition
- [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [RaceMenu](https://www.nexusmods.com/skyrimspecialedition/mods/19080) — **not** a code dependency: the plugin never calls RaceMenu and never reads `.jslot` files. It is listed because the offsets it corrects come from RaceMenu body presets. Presets from ECE, or bones edited by hand, are corrected the same way. When RaceMenu is present, the upper-body corrections go through NiOverride and compose with other writers (Heels Fix etc.).
- Sonders Keyword Distribution (KID) — optional: tags benches with the runtime `BenchTypeAll` keyword. Without it, bench detection falls back to the model file name.
- A skeleton that includes the `CME` nodes — XPMSSE ships them (135, in both the third-person and `_1stperson` skeletons). CBBE 3BA is **not** a skeleton: it is a body mesh that lists XPMSSE v4.61+ as a hard requirement. Install XPMSSE; 3BA is optional on top of it.

## Installation

Install with your mod manager. There is no ESP to enable — this plugin has no ESP, no scripts, and no records.

### Upgrading from 1.0.x

Delete `Data/SKSE/Plugins/LegSeatFix.dll` and `LegSeatFix.ini` before installing 1.1.x. The plugin is now `LongLegSeatedFix.dll`; SKSE would otherwise load both DLLs and both would hook `PlayerCharacter::Update` and write the same nodes. The plugin logs a warning if it finds the old DLL.

## Building from source

Requires Visual Studio 2022 (MSVC 14.4x), CMake 3.21+ (Visual Studio 2022 generator or Ninja), and a vcpkg tree providing `spdlog`, `fmt`, `directxtk`, `directxmath`. CommonLibSSE-NG is vendored at `extern/CommonLibSSE-NG`.

Two rules that decide whether the DLL loads at all:

1. all four dependencies must come from the **static** triplet (`x64-windows-static`) — the dynamic triplet links `spdlog.dll` / `fmt.dll`, which the game does not ship (SKSE error 126)
2. the CRT must stay static (`/MT`, set in `CMakeLists.txt`)

Full instructions, artifact verification and troubleshooting: **[BUILDING.md](BUILDING.md)**.

One Address Library build can normally run on several game versions, but it still
needs a smoke test on each runtime because vtable slots and actor layouts can change.
The test matrix and matching SKSE builds are documented in
**[COMPATIBILITY.md](COMPATIBILITY.md)**.

## Configuration

`Data/SKSE/Plugins/LongLegSeatedFix.ini`:

```ini
[General]
; 1 = on, 0 = off
bEnabled = 1

; 0-100. 100 = fully cancel (sits lowest), 0 = no compensation (sits highest)
iCompensation = 65

; 1 = also compensate while mounted
bApplyWhileRiding = 1

; lower body: cancel the CME leg-bone Z offset so the pelvis lands on the seat
bCompensateLowerBody = 1

; upper body, two independent corrections:
; lift CME Spine by the pelvis drop (solves table clipping, lengthens the waist)
bSpineLift = 0
iSpineLiftPercent = 0
; lean the torso back while seated (no bone length change)
bSpinePitch = 1
; 1 = lean only on plain seat furniture; other poses (and riding) are excluded
bSpinePitchSeatsOnly = 1
; comma-separated model-path (NIF name) fragments, no rebuild needed
sSpinePitchAllow =
sSpinePitchExclude =
fSpinePitchDegrees = 4.0

; auto = follow Windows language; or en/zhs/zht/ja/ko/de/fr/it/es/pl/ru/ptbr/pt/hu/tr/uk/ar
sLanguage = auto

; troubleshooting only: 1 = log, do not modify
bDiagnosticOnly = 0

; rarely needed. Re-apply cannot be faster than uCheckIntervalMs.
uCheckIntervalMs = 150
uReapplyIntervalMs = 100
fMinOffset = 0.10
```

Logs are written to `Documents/My Games/Skyrim Special Edition/SKSE/LongLegSeatedFix.log`.

### In-game menu (optional)

If [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352) is installed, a **LongLegSeatedFix → General** page appears in the Mod Control Panel with:

- Enable / disable the plugin
- Lower-body compensation toggle
- Compensation strength slider (0-100; 0 = no compensation, 100 = fully cancel)
- Upper-body lift toggle and lift strength
- Upper-body lean toggle and lean angle
- "Apply while riding" toggle
- Language dropdown, defaulting to auto-detect

Diagnostic mode is deliberately **not** exposed in the menu — a user who ticks it would see the plugin "stop working" and report a bug. Set `bDiagnosticOnly = 1` in the ini when troubleshooting. Toggling **Enabled** off performs the same restore as the old "Restore leg length now" button, so that button was removed.

Changes apply immediately and are written back to the ini.

The menu symbols are resolved at runtime, so the framework is **not** a hard requirement — without it the plugin runs normally and the menu is simply absent.

## Language

The menu follows the **Windows UI language**, not the game language — most players run an English copy of Skyrim on a non-English Windows, so the system setting is the reliable signal. Detection uses `GetUserDefaultUILanguage()`, with Simplified/Traditional Chinese separated by sub-language.

Included: English, 简体中文, 繁體中文, 日本語, 한국어, Deutsch, Français, Italiano, Español, Polski, Русский, Português (BR), Português (PT), Magyar, Türkçe, Українська, العربية. Unsupported system languages fall back to English.

The menu font carries Latin and CJK glyphs only, so Korean, Russian, Ukrainian and Arabic render as `???`. Those entries carry a short code in the dropdown (`한국어 (KO)`, `Русский (RU)`, `Українська (UA)`, `العربية (AR)`) so they stay identifiable. Selecting such a language switches the ini value and keeps it; the menu text itself will show `???` until a font containing those glyphs is loaded.

Override with `sLanguage` in the ini, or with the language dropdown inside the menu — both default to auto-detect.

## Compatibility

**Compatible with Mu Joint Fix.** Mu Joint Fix ships with `FurnitureDisable = true`, meaning it deliberately stands down while the actor uses furniture — exactly the window this plugin covers. It also operates on its own `MJF`-prefixed virtual node copies rather than the original `CME` nodes.

**Compatible with Heels Fix.** It acts on the `NPC` root; this plugin acts on `CME` leg nodes. With RaceMenu installed, the upper-body corrections go through NiOverride (own key `LongLegSeatedFix`) and compose with every other NiOverride writer — Heels Fix's seated lean keeps working, and this plugin's lean/lift stack on top of it instead of overwriting it.

**Compatible with camera, animation, and physics plugins.** These do not write to the leg node translations.

**Upper-body correction and other spine writers.** With RaceMenu installed, the lean/lift is written as NiOverride transform overrides, the same composition layer RaceMenu presets and Heels Fix use: position overrides add across keys, rotation overrides multiply, and NiOverride re-applies the composed result on its own — no per-frame writes, no load-order dependence. Without RaceMenu the plugin falls back to direct node writes after the game's Update; in that mode another mod writing `CME Spine` directly still conflicts (last write wins), and `bSpinePitch = 0` is the only remedy.

**Transform overrides and save games.** NiOverride persists transform overrides in the save. If you save while seated and load that save while standing, the plugin removes its spine overrides automatically on entering the game (logged as `spine overrides purged from NiOverride`).

**One theoretical conflict**: another plugin that hooks `PlayerCharacter::Update` vtable slot `0x0AD` using a raw pointer overwrite (rather than the standard chained `write_vfunc`) would displace this plugin's hook. Standard CommonLibSSE-NG hooks chain correctly.

## Known Limitations

- **Player only.** NPCs are not processed. NPC bodies are typically assigned through BodySlide XML presets, which contain mesh morph sliders rather than bone transforms — the problem this plugin corrects generally does not exist on NPCs.
- **Node list is fixed** to the five `CME` leg nodes listed above. A preset that stores its leg offset on a different node would not be corrected.
- **Upper-body correction pauses after a mid-sit 3D rebuild** on the fallback (no-RaceMenu) path only. The NiOverride path survives rebuilds, because the overrides are keyed by form ID and NiOverride replays them onto the rebuilt skeleton.
- **Runtime coverage.** Version 1.2.7 passed a load / hook-installation smoke test on Skyrim SE 1.5.97 (SKSE 2.0.20), Skyrim AE 1.6.1170 (SKSE 2.2.8) and Skyrim AE 1.7.104 (SKSE 2.3.1) on 2026-12-15; see [COMPATIBILITY.md](COMPATIBILITY.md). In-game sit/stand behaviour has been verified on 1.6.1170 only so far.

## Credits

- **CommonLibSSE-NG** — the C++ framework this plugin is built on (GPL-3.0-or-later with Modding and Linking exceptions).
- **SKSE team** — the script extender framework.
- **expired6978** — RaceMenu, and the runtime node transform interfaces.
- **Acro748** — Mu Joint Fix, whose furniture-aware behaviour made coexistence straightforward.

## License

Copyright (C) 2026 QINHEQWE.

This mod is free software: you can redistribute it and/or modify it under the terms of
the GNU General Public License as published by the Free Software Foundation, either
version 3 of the License, or (at your option) any later version. It is distributed in
the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. The full, unmodified
GPL-3.0 text is in `LICENSE.txt` and at <https://www.gnu.org/licenses/gpl-3.0.txt>.

Full corresponding source code for the released builds:
<https://github.com/QINHEQWE/LegSeatFix>.

This plugin links CommonLibSSE-NG statically. That library is GPL-3.0-or-later with
Modding and Linking exceptions (`extern/CommonLibSSE-NG/EXCEPTIONS.md`); its complete
source and license files are kept in the repository. GPL-3.0-or-later is a deliberate
choice for this mod itself, and any redistribution must keep the same terms.
