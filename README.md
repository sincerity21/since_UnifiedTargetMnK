# UnifiedTargetMnK (`since_UnifiedTargetMnK`) — Unified Tap/Hold Target Key for Ace Combat 7 (Mouse & Keyboard)

Self-contained Win64 C++ runtime mod (with thin UE4SS v3 Lua shim) for *Ace Combat 7: Skies Unknown* supporting **any Post-Top Gun build** (May 2022 `TimeDateStamp = 0x625D5729` onward, with instant fast-path on the November 2022 Steam build: `TimeDateStamp = 0x6362748E`, `SizeOfImage = 0x0441A000`, PDB GUID `BFEE1AE9FC774087834E9CCE6D7D07CA-1`).

**UnifiedTargetMnK v1.3.0** combines **Change Target (tap)** and **Highlight / Track Target (hold)** onto a **single Mouse & Keyboard key** — matching gamepad `Y`/`Triangle`, *Ace Combat 6*, and *Ace Combat 8* behavior:

- **Tap (`< HoldThreshold`):** Switches target; camera stays forward.
- **Hold (`>= HoldThreshold`):** Focuses/tracks the current target while held; releasing does **not** switch target.
- **4 hooks total** (`0x00420170`, `0x00600210`, `0x00822A10`, `0x00A863F0`), strict two-phase W^X trampoline pool, static CRT (`/MT`), imports **only `KERNEL32.dll`**, and drains in-flight hook calls cleanly on unload.
- **Zero overlap** with `TrueOrdnance`, `UniversalPSM`, `RuntimeAudioLoader`, `SkipIntro`, `VrHmcs`, or `PlaneDisabler`.

---

## Features

- **Uses AC7's native tap-vs-hold pipeline:** On gamepad, AC7 already binds `Gamepad_FaceButton_Top` to both `INP_TrackTarget` (Action) and `INP_CameraTrackTarget` (Axis, `Scale = 1.0`). Mirroring the M&K **Change Target** key onto `INP_CameraTrackTarget` reuses AC7's own `UTargetSelectionComponent::SwitchTarget` (`0x004C90B0`) and `UCameraFocusTargetComponent` (`0x00420170`) pipeline with zero gamepad-vs-M&K branching.
- **Fixes AC7's mouse double-click drop bug (`FixMouseDoubleClickDrop = 1`):** AC7 creates its window with `CS_DBLCLKS`, locks the cursor in flight, and registers `[FWindowsApplication+0x350]` → `CKM::SetMouseButton` (`0x02176AE0`), but `FWindowsApplication::ProcessDeferredMessage` (`0x00A863F0`) omits it on `WM_*BUTTONDBLCLK` (`0x0203`/`0x0206`/`0x0209`/`0x020D`). Without this fix, rapidly tapping and immediately holding a mouse button drops presses inside Windows' double-click window (~500 ms). The fix preserves Slate `OnMouseDoubleClick` events for menus while restoring the missed button-down callback.
- **Follows your in-game keybinds automatically:** Bind **Change Target** normally in AC7's *Options → Key Assign* (keyboard, mouse, primary and/or secondary). Rebinding updates **instantly**, even mid-mission.
- **Clean save file:** Never writes duplicate keys into `ACE7Save.sav`; uninstalling (or setting `Enabled = 0`) cleanly restores vanilla separate bindings.
- **Synchronized custom hold delay:** Leaves stock thresholds untouched by default (`HoldThresholdSeconds = 0`: `0.25s` focus lock-on / `0.50s` switch-cancel), or applies a single threshold (`0.05..2.00s`) to **both** `SelectTargetTimeLimit` (`+0x1E0`) and `UCameraFocusTargetComponent`'s hardcoded `0.25s` gate (`0x004202BC`), reloadable live mid-mission.
- **Optional backup highlight key:** Toggle `KeepSeparateTrackKey` (`1` = keep your separate Track Target key as a backup, `0` = ignore it).

---

## Requirements

- *Ace Combat 7: Skies Unknown* (any Post-Top Gun build from May 2022 `TimeDateStamp = 0x625D5729` onward, including the latest November 2022 build `0x6362748E` / `SizeOfImage = 0x0441A000`; verified via 64-bit PE header + hook-prologue / dynamic resolver checks, with zero DRM/Steam checks).
- [Unreal Engine 4 Scripting System (UE4SS)](https://www.nexusmods.com/acecombat7skiesunknown/mods/2474) by **kosnag, glgen & Rythus** (uploaded by **kosnagspb**)

---

## Installation (UE4SS v3)

> **Upgrading from v1.1.x or earlier:** Replace **`UnifiedTargetMnK.ini`** along with `UnifiedTargetMnK.dll` and `Scripts\main.lua` (`VerboseLogging` was renamed to `VerboseLog` in v1.2.0; older INIs log a reminder warning).

1. Build from source (or extract a release archive) and copy `UnifiedTargetMnK\` into your game's UE4SS `Mods` folder:
   ```text
   <SteamLibrary>\steamapps\common\ACE COMBAT 7\ue4ss\Mods\UnifiedTargetMnK\
     enabled.txt
     UnifiedTargetMnK.dll
     UnifiedTargetMnK.ini
     Scripts\
       main.lua
   ```
   *(Keep your existing `dwmapi.dll` untouched.)*
2. In AC7's **Options → Key Assign**, bind **Change Target** to your preferred key (e.g. Right Mouse Button). Leave **Track Target** unbound or on a backup key (see `KeepSeparateTrackKey`).
3. Launch the game and inspect `ue4ss\Mods\UnifiedTargetMnK\UnifiedTargetMnK.log` (opened with `_SH_DENYWR` shared read access):
   - Expect `Installed 4 hooks` and `=== UnifiedTargetMnK v1.3.0 active (tap Change Target = switch, hold = highlight/track) ===`.

---

## Configuration (`UnifiedTargetMnK.ini`)

```ini
[General]

; --- Keybind Mirroring & Bug Fix ---
Enabled                 = 1    ; Master toggle (1 = unified tap/hold active, 0 = vanilla separate keys)
KeepSeparateTrackKey    = 1    ; 1 = keep separate Track Target key as backup; 0 = only Change Target key tracks
IncludeSecondaryKey     = 1    ; 1 = mirror both primary & secondary Change Target keys; 0 = primary only
FixMouseDoubleClickDrop = 1    ; 1 = fix AC7 dropping rapid WM_*BUTTONDBLCLK mouse presses & click-holds

; --- Hold Timing ---
HoldThresholdSeconds    = 0    ; Custom tap-vs-hold threshold in seconds (0 = stock 0.25s / 0.50s; 0.05..2.00)

; --- Diagnostics ---
VerboseLog              = 1    ; Write mirrored keybind details and stock hold threshold to UnifiedTargetMnK.log
```

### Console Commands (UE4SS Console)

| Command | Description |
| --- | --- |
| `unifiedtarget_reload` | Reload `UnifiedTargetMnK.ini` and rebuild M&K keybindings live (also updates/restores `HoldThresholdSeconds`). |
| `unifiedtarget_status` | Write active hook count, mirrored `SwitchTarget`/`TrackTarget` key names, recovered `WM_*BUTTONDBLCLK` count, and observed stock hold threshold to `UnifiedTargetMnK.log`. |

---

## How It Works

| Target | RVA | Prologue | Role |
| --- | --- | --- | --- |
| `Options_BindKeys` | `0x00600210` | `15` B (RIP-independent) | When binding slot `0x12` (`INP_CameraTrackTarget`), mirrors `FOptionsSaveData::SwitchTargetKey` (`+0x23`) and optional `SwitchTargetKey2` (`+0x50`) through AC7's own `BindKeys` routine with full `FKey` / `TSharedPtr<FKeyDetails>` refcounting. |
| `APlayerPlane_OnTrackPressed` | `0x00822A10` | `32` B (full leaf check) | Captures stock `UTargetSelectionComponent::SelectTargetTimeLimit` (`+0x1E0`, observed `0.500s`) before optionally applying or restoring `HoldThresholdSeconds`, then resets `HoldTimer` (`+0x360 = 0.0f`). |
| `FWindowsApplication::ProcessDeferredMessage` | `0x00A863F0` | `16` B (RIP-independent) | After calling the original handler (preserving Slate `OnMouseDoubleClick`), invokes `[this+0x350]` (`CustomMouseButtonDelegate` → `CKM::SetMouseButton(btn, true)`) for accepted `WM_{L,R,M,X}BUTTONDBLCLK` messages that AC7's `0x00A86CBB` branch omitted. |
| `UCameraFocusTargetComponent::TickComponent` | `0x00420170` | `19` B (RIP-independent) | Applies live-reloaded `HoldThresholdSeconds` to `SelectTargetTimeLimit` and drives `focusHoldTimer` (`+0x10C`) so standard 3rd-person (`0x0041F27D`), Cockpit/HUD (`0x00424EFB` / `0x0042498A`), and FOV zoom (`0x004270B9`) honor custom hold thresholds instead of the hardcoded `0.25s` constant at `0x004202BC`. |

- Base camera `UpdateTrackTarget` (`0x00421110`, fallback path invoked from `0x00424D87`) reads `SelectTargetTimeLimit` (`+0x1E0`) directly, which is kept synchronized by hooks #2 and #4.
- Leaves controller and HOTAS bindings completely untouched.

---

## Building from Source

Requires MSVC 14.0 (VS 2015) x64 `cl.exe` and Windows 10 SDK (`10.0.22621.0`). Compiles the Post-Top Gun version-safe DLL (`/DAC7_ENABLE_PORTABLE /O2 /MT /W4 /WX`, zero warnings, static CRT, imports **only `KERNEL32.dll`**), stages `dist\UnifiedTargetMnK\`, and runs the offline test suite (`tests\test_core.cpp`):

```bat
build.bat
```

Developers can optionally pass a path to their own locally dumped November 2022 `Ace7Game.exe` memory image (`build.bat <path>`) to run offline PE identity, hook-prologue, and forced portable-parity checks.

### Exports (`src/UnifiedTargetMnK.def`)
- `luaopen_UnifiedTargetMnK(void*)` / `lua_UnifiedTargetMnK_Sync(void*)` / `lua_UnifiedTargetMnK_Reload(void*)` / `lua_UnifiedTargetMnK_Status(void*)` — ABI-neutral Lua entry points.
- `UnifiedTargetMnK_Init()` / `UnifiedTargetMnK_Shutdown()` / `UnifiedTargetMnK_Sync()` / `UnifiedTargetMnK_Reload()` / `UnifiedTargetMnK_GetStatus()` — native C exports.

---

## AI Usage & Collaboration

Developed collaboratively by **Fawwaz Shahrom (`sincerity21` / `sincerity2103`)** with **Antigravity (Google DeepMind)** (clean-room engine analysis of AC7's input binding and target-focus pipelines, native C++ detour implementation, thin UE4SS Lua shim, offline tests, and documentation). **v1.1.1** temporarily removed the executable identity gate with **Grok 4.7 (SpaceXAI)**; **v1.2.0** standardized `UnifiedTargetMnK.ini` (`VerboseLog`), verified build compatibility via Nov 2022 PE header + prologue checks (zero DRM/Steam checks), and hardened shutdown hook draining. Grok does not have a GitHub user account, so that work is attributed here and via a `Co-Authored-By:` trailer in git history.

## Credits & Acknowledgments
- **sincerity21 / sincerity2103 (Fawwaz Shahrom)** — Author / Maintainer.
- **Antigravity (Google DeepMind)** — AI collaborator.
- **Grok 4.7 (SpaceXAI)** — AI collaborator (v1.1.1).
- **kosnag, glgen & Rythus** (uploaded by **kosnagspb**) — [Unreal Engine 4 Scripting System (UE4SS)](https://www.nexusmods.com/acecombat7skiesunknown/mods/2474) for Ace Combat 7.
- **RE-UE4SS Contributors** — Upstream [RE-UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) scripting framework.

## Disclaimer & License

This is an unofficial, fan-made community mod containing **no game assets, executables, memory dumps, or decryption keys**. *Ace Combat 7: Skies Unknown* is a trademark of Bandai Namco Entertainment Inc. / Project Aces.

Licensed under the [MIT + No Capture License (MITNC-1.1)](LICENSE) (`LicenseRef-MITNC-1.1`, [the-shop/mitnc](https://github.com/the-shop/mitnc)).
