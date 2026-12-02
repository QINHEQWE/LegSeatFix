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

The character keeps the preset's proportions while standing, and sits at vanilla height.

### Scope: what it does, and does not, touch

| Situation | Handled | Why |
|---|---|---|
| Chairs, benches, stools, thrones | yes | `IsSitting()` — these are the only places where leg length decides seat height |
| Beds and lying poses | no need | `IsSleeping`; a lying body is not carried by its legs, so the offset never lifts the pelvis |
| Anvil, grindstone, enchanting table | yes | the engine classifies workbenches as furniture, so `IsSitting()` is true while using them and the same compensation applies. Confirmed in-game. |
| Riding | off by default | pelvis is pinned to the saddle node, so there is no floating to correct, only longer dangling shins. `bApplyWhileRiding = 1` shortens the legs anyway |

### Safety

- **3D rebuild detection**: the plugin caches the root of the character's 3D tree. If the tree is rebuilt (equipment change, save load, race menu, cell transition), all cached node pointers are invalidated and re-resolved. This prevents writes to freed memory.
- **Re-sample on rebuild while seated**: if the 3D tree is rebuilt mid-sit, the plugin re-samples and re-zeroes, so the fix does not silently stop working after loading a save while seated.
- **Never writes back a value it does not own**: on standing, the original is restored only if the node still holds the compensated value. If something else changed it in the meantime — a preset switch, another bone mod — the node is left alone and the baseline is re-read on the next sit. This is what stops a stale cached value from being written over a freshly loaded preset.
- **Backs off on conflict**: if another plugin writes the same node while you are seated, the plugin stops managing that node for the rest of the sit instead of fighting it. A value written by someone else may itself be a compensated one, so adopting it would corrupt the baseline; and overwriting it would leave a stale value to restore later. The baseline is only ever read from the standing pose.
- **No save data**: nothing is written to your save. All changes are to runtime node transforms only.

## Requirements

- Skyrim Special Edition or Anniversary Edition
- [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [RaceMenu](https://www.nexusmods.com/skyrimspecialedition/mods/19080) — **not** a code dependency: the plugin never calls RaceMenu and never reads `.jslot` files. It is listed because the offsets it corrects come from RaceMenu body presets. Presets from ECE, or bones edited by hand, are corrected the same way.
- A skeleton that includes the `CME` nodes — XPMSSE ships them (135, in both the third-person and `_1stperson` skeletons). CBBE 3BA is **not** a skeleton: it is a body mesh that lists XPMSSE v4.61+ as a hard requirement. Install XPMSSE; 3BA is optional on top of it.

## Installation

Install with your mod manager. There is no ESP to enable — this plugin has no ESP, no scripts, and no records.

## Building from source

Requires Visual Studio 2022 (MSVC 14.4x), CMake 3.21+, Ninja, and a vcpkg tree providing `spdlog`, `fmt`, `directxtk`, `directxmath`. CommonLibSSE-NG is vendored at `extern/CommonLibSSE-NG`.

Two rules that decide whether the DLL loads at all:

1. all four dependencies must come from the **static** triplet (`x64-windows-static`) — the dynamic triplet links `spdlog.dll` / `fmt.dll`, which the game does not ship (SKSE error 126)
2. the CRT must stay static (`/MT`, set in `CMakeLists.txt`)

Full instructions, artifact verification and troubleshooting: **[BUILDING.md](BUILDING.md)**.

## Configuration

`Data/SKSE/Plugins/LegSeatFix.ini`:

```ini
[General]
; 1 = on, 0 = off
bEnabled = 1

; 0-100. 100 = fully cancel (sits lowest), 0 = cancel 60% only
iCompensation = 100

; 1 = also compensate while mounted
bApplyWhileRiding = 0

; auto = follow Windows language; or en/zhs/zht/ja/ko/de/fr/it/es/pl/ru/ptbr/pt/hu/tr/uk/ar
sLanguage = auto

; troubleshooting only: 1 = log, do not modify
bDiagnosticOnly = 0

; rarely needed. Re-apply cannot be faster than uCheckIntervalMs.
uCheckIntervalMs = 150
uReapplyIntervalMs = 100
fMinOffset = 0.10
```

Logs are written to `Documents/My Games/Skyrim Special Edition/SKSE/LegSeatFix.log`.

### In-game menu (optional)

If [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352) is installed, a **LegSeatFix → General** page appears in the Mod Control Panel with:

- Enable / disable the plugin
- Compensation strength slider (0-100, mapped onto 60-100% cancellation; 100 = fully cancel)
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

**Compatible with Heels Fix.** It acts on the `NPC` root; this plugin acts on `CME` leg nodes.

**Compatible with camera, animation, and physics plugins.** These do not write to the leg node translations.

**One theoretical conflict**: another plugin that hooks `PlayerCharacter::Update` vtable slot `0x0AD` using a raw pointer overwrite (rather than the standard chained `write_vfunc`) would displace this plugin's hook. Standard CommonLibSSE-NG hooks chain correctly.

## Known Limitations

- **Player only.** NPCs are not processed. NPC bodies are typically assigned through BodySlide XML presets, which contain mesh morph sliders rather than bone transforms — the problem this plugin corrects generally does not exist on NPCs.
- **Node list is fixed** to the five `CME` leg nodes listed above. A preset that stores its leg offset on a different node would not be corrected.
- **Tested on Skyrim AE 1.6.1170 only.** The build uses Address Library, so it should load on other runtimes, but those have not been verified.

## Credits

- **CommonLibSSE-NG** — the C++ framework this plugin is built on (GPL-3.0-or-later with Modding and Linking exceptions).
- **SKSE team** — the script extender framework.
- **expired6978** — RaceMenu, and the runtime node transform interfaces.
- **Acro748** — Mu Joint Fix, whose furniture-aware behaviour made coexistence straightforward.

## License

GPL-3.0-or-later. See `LICENSE` for the full text.

This plugin links CommonLibSSE-NG statically. That library is GPL-3.0-or-later **with
Modding and Linking exceptions** (`extern/CommonLibSSE-NG/EXCEPTIONS.md`), and those
exceptions state that linking it does not by itself place this plugin under the GPL.
GPL-3.0-or-later is a deliberate choice here rather than an obligation; the full source
is published to match it, and any redistribution must keep the same terms.
