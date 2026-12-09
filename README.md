# UnifiedTargetMnK (`since_UnifiedTargetMnK`)

A lightweight native Win64 C++ mod (with a thin UE4SS v3 Lua shim) for *Ace Combat 7: Skies Unknown* (Steam build `2022-11-02T13:45:50Z`, PDB GUID `BFEE1AE9FC774087834E9CCE6D7D07CA-1`) that **combines Change Target (tap) and Highlight / Track Target (hold) onto a single Mouse & Keyboard key** — matching gamepad `Y`/`Triangle`, *Ace Combat 6*, and *Ace Combat 8* behavior.

- **Tap (`< HoldThreshold`):** Switches target; camera stays forward.
- **Hold (`>= HoldThreshold`):** Focuses/tracks the current target while held; releasing does **not** switch target.

## Features

- **Uses AC7's native tap-vs-hold pipeline:** On gamepad, AC7 already binds `Gamepad_FaceButton_Top` to both `INP_TrackTarget` (Action) and `INP_CameraTrackTarget` (Axis, `Scale = 1.0`). Mirroring the M&K **Change Target** key onto `INP_CameraTrackTarget` reuses the exact same `UTargetSelectionComponent::SwitchTarget` (`0x004C90B0`) and `UCameraFocusTargetComponent` (`0x00420170`) pipeline with zero gamepad-vs-M&K branching.
- **Fixes AC7's mouse double-click drop bug (`FixMouseDoubleClickDrop = 1`):** AC7 creates its window with `CS_DBLCLKS`, locks the cursor in flight, and registers a custom mouse-button callback (`[FWindowsApplication+0x350]` → `CKM::SetMouseButton` @ `0x02176AE0`), but `FWindowsApplication::ProcessDeferredMessage` (`0x00A863F0`) invokes it only on `WM_*BUTTONDOWN`/`WM_*BUTTONUP` and **omits it on `WM_*BUTTONDBLCLK` (`0x0203`/`0x0206`/`0x0209`/`0x020D`)**. Without this fix, rapidly tapping a mouse button (e.g. Right Mouse Button) and immediately holding to highlight drops the press whenever it lands within Windows' double-click window (~500 ms). The fix preserves normal Slate `OnMouseDoubleClick` events for menus while restoring the missed button-down callback.
- **Follows your in-game keybinds automatically:** Just bind **Change Target** normally in AC7's *Options → Key Assign* (e.g. Right Mouse Button, `Tab`, `Q`, mouse buttons, keyboard keys, or mixed primary + secondary). Updates **instantly** when you confirm in Options — even mid-mission.
- **Clean save file:** Never writes duplicate keys into `ACE7Save.sav`; uninstalling cleanly restores vanilla separate bindings.
- **Synchronized custom hold delay:** Leaves AC7's stock thresholds untouched by default (`HoldThresholdSeconds = 0`: `0.25s` focus lock-on / `0.50s` switch-cancel), or lets you set a single threshold (e.g. `0.20`s or `0.25`s) applied to **both** `SelectTargetTimeLimit` (`+0x1E0`) and `UCameraFocusTargetComponent`'s hardcoded `0.25s` gate (`0x004202BC`), reloadable live mid-mission.
- **Keep or disable the separate Track Target key:** Toggle `KeepSeparateTrackKey` (`1` = keep e.g. `Mouse5` working as a backup, `0` = ignore it).
- **Minimal, zero-overlap footprint:** **4** verified hooks (`0x00420170`, `0x00600210`, `0x00822A10`, `0x00A863F0`), strict W^X trampoline pool (never `RWX`), zero overlap with `TrueOrdnance`, `AutoSpw`, `CustomSPW`, or `PlaneDisabler`, static CRT (`/MT`), imports **only `KERNEL32.dll`**, live readable `UnifiedTargetMnK.log` (`_SH_DENYWR`).

## Requirements

- *Ace Combat 7: Skies Unknown*. Hook bytes were verified on Steam `2022-11-02` (`TimeDateStamp = 0x6362748E`). Any executable with those same bytes at the hook sites is accepted, including DRM-free builds.
- **UE4SS v3** for AC7 (e.g. Nexus Mods #2474)

## Installation

1. Build from source with `build.bat` (or grab the staged `dist\UnifiedTargetMnK\` folder) and copy it into your AC7 installation:
   ```text
   <SteamLibrary>\steamapps\common\ACE COMBAT 7\ue4ss\Mods\UnifiedTargetMnK\
     enabled.txt
     UnifiedTargetMnK.dll
     UnifiedTargetMnK.ini
     Scripts\
       main.lua
   ```
2. In AC7's **Options → Key Assign**, bind **Change Target** to your preferred key (e.g. Right Mouse Button). Leave **Track Target** unbound or on a backup key (see `KeepSeparateTrackKey`).
3. Verify `UnifiedTargetMnK.log` shows `Installed 4 hooks` and `BindKeys[Mouse]` / `BindKeys[Keyboard]` mirroring your Change Target key onto `INP_CameraTrackTarget`.

## Configuration (`UnifiedTargetMnK.ini`)

```ini
[General]
; Master toggle (1 = unified tap/hold active, 0 = vanilla separate keys).
Enabled = 1

; 1 = keep your separate Options -> Track Target key working as an extra hold-to-track key.
; 0 = ignore the separate Track Target key (only your Change Target key highlights targets).
KeepSeparateTrackKey = 1

; 1 = mirror both primary and secondary Change Target keybinds.
; 0 = mirror only the primary Change Target keybind (secondary stays tap-to-switch only).
IncludeSecondaryKey = 1

; 1 = fix AC7's engine bug that drops CKM mouse button presses on WM_*BUTTONDBLCLK
;     (rapidly tapping a mouse button and holding within Windows' double-click window
;     otherwise ignores every 2nd click and misses hold-to-highlight).
; 0 = keep vanilla AC7 double-click behavior.
FixMouseDoubleClickDrop = 1

; Optional tap-vs-hold threshold override in seconds.
; Synchronizes BOTH SwitchTarget release-cancel (SelectTargetTimeLimit, stock 0.50s)
; AND standard 3rd-person/Cockpit/HUD focus-camera lock-on (hardcoded stock 0.25s).
; 0 = keep AC7's stock thresholds (0.25s focus / 0.50s switch). Recommended: 0.15 to 0.30 (clamped 0.05..2.00).
HoldThresholdSeconds = 0

; 1 = log mirrored keybind details and stock hold threshold to UnifiedTargetMnK.log.
VerboseLogging = 1
```

## Console Commands

| Command | Description |
| --- | --- |
| `unifiedtarget_reload` | Reload `UnifiedTargetMnK.ini` and rebuild M&K keybindings live (also updates/restores `HoldThresholdSeconds`). |
| `unifiedtarget_status` | Write active hook count, mirrored `SwitchTarget`/`TrackTarget` key names, recovered `WM_*BUTTONDBLCLK` count, and observed stock hold threshold to `UnifiedTargetMnK.log`. |

## Technical Notes

| Hook | RVA | Size | Role |
| --- | --- | --- | --- |
| `Options_BindKeys` | `0x00600210` | `15` B (RIP-independent) | When binding slot `0x12` (`INP_CameraTrackTarget`), mirrors `FOptionsSaveData::SwitchTargetKey` (`+0x23`) and optional `SwitchTargetKey2` (`+0x50`) through AC7's own `BindKeys` routine with full `FKey` / `TSharedPtr<FKeyDetails>` refcounting. |
| `APlayerPlane_OnTrackPressed` | `0x00822A10` | `32` B (full leaf check) | Captures stock `UTargetSelectionComponent::SelectTargetTimeLimit` (`+0x1E0`, observed `0.500s`) before optionally applying or restoring `HoldThresholdSeconds`, then resets `HoldTimer` (`+0x360 = 0.0f`). |
| `WinApp_ProcessDeferredMessage` | `0x00A863F0` | `16` B (RIP-independent) | After calling the original handler (preserving Slate `OnMouseDoubleClick`), invokes `[this+0x350]` (`CustomMouseButtonDelegate` → `CKM::SetMouseButton(btn, true)`) for accepted `WM_{L,R,M,X}BUTTONDBLCLK` messages that AC7's `0x00A86CBB` branch omitted. |
| `UCameraFocusTarget_Tick` | `0x00420170` | `19` B (RIP-independent) | Applies live-reloaded `HoldThresholdSeconds` to `SelectTargetTimeLimit` and drives `focusHoldTimer` (`+0x10C`) so standard 3rd-person (`0x0041F27D`), Cockpit/HUD (`0x00424EFB` / `0x0042498A`), and FOV zoom (`0x004270B9`) honor custom hold thresholds instead of the hardcoded `0.25s` constant at `0x004202BC`. |

- Base camera `UpdateTrackTarget` (`0x00421110`, fallback path invoked from `0x00424D87`) reads `SelectTargetTimeLimit` (`+0x1E0`) directly, which is already kept synchronized by hooks #2 and #4.
- Zero integrity checksums cover `UInputSettings`, `ActionMappings`, `AxisMappings`, `FWindowsApplication`, or `UCameraFocusTargetComponent`.

## Building from Source

Requires MSVC x64 `cl.exe` (VS 2015 / `v140` default path in `build.bat`) and Windows 10 SDK (tested with `10.0.22621.0`). Compiles with `/O2 /MT /W4 /WX` (imports only `KERNEL32.dll`), stages `dist\UnifiedTargetMnK\`, and runs `tests\test_core.cpp`.

```bat
build.bat
```

Pass a local unpacked reference image path (or set `AC7_IMAGE_BIN`) to also verify PE GUID, timestamp, `SizeOfImage`, and exact hook bytes:

```bat
build.bat path\to\reference_image.bin
```

## AI Usage & Collaboration

Developed collaboratively by **Fawwaz Shahrom (sincerity21)** with assistance from **Antigravity (Google DeepMind)** (clean-room engine analysis of AC7's input binding and target-focus pipelines, native C++ detour implementation, thin UE4SS Lua shim, offline tests, and documentation). **v1.1.1** removed the Steam executable identity gate with **Grok 4.7 (SpaceXAI)**. Grok does not have a GitHub user account, so that work is attributed here and via a `Co-Authored-By:` trailer.

## Credits

- **Grok 4.7 (SpaceXAI)** — AI collaborator (v1.1.1: drop the executable identity gate and ship the release).
- **RE-UE4SS** — Unreal Engine 4/5 Scripting System
- **kosnag / glgen / Rythus** — UE4SS build for Ace Combat 7 (Nexus Mods #2474)

## License

Released under the [MIT License](LICENSE).
