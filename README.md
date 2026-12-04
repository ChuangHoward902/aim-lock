# aim_lock

An experimental aim lock for GTA VI **story mode**, running under [ReVIctory](https://github.com/ReTerryDavis/ReVIctory) with ScriptHook VI (SHVI).

> **⬇️ Download:** **[GTA6-Trainer.zip](https://github.com/ChuangHoward902/aim-lock/releases/latest)**: the patched `victory.exe`, `aim_lock` and the ESP plugin. Looking for FOV or the steering wheel? That's [GTA6-FOV-Wheel.zip](https://github.com/ChuangHoward902/gta6-fov-wheel/releases/latest).

Hold a mouse side button and the camera locks onto a target's neck. Let go and it stops.

## Quick checklist (for people and AI assistants)

Go through these in order. Each step says how to check it and what to do if it fails. All logs are in `shvi\shvi.log` next to `shvi_core.dll`.

1. **Game build.** You run the GTA VI Xbox Series build with PE timestamp `1794606036`, in story mode.
   - Not that build: stop. The plugin checks the game code and does nothing on other builds.
2. **SHVI files.** Some folder has `shvi\shvi_core.dll` and `shvi\plugins\`, and it's **outside** the game folder (for example from [VIctoryTrainer](https://github.com/Keel62155/VIctoryTrainer)).
   - Missing: install the SHVI core first.
3. **Runtime with SHVI hosted start.** Your `victory.exe` is ReVIctory with `01-revictory-shvi-hosted-start.patch`, or the prebuilt `victory.exe` from the [aim-lock Releases](https://github.com/ChuangHoward902/aim-lock/releases).
   - Stock ReVIctory, stock VIctory or victory-amd: SHVI never loads, so replace `victory.exe` (back up the old one) or build with the patch.
4. **SHVI turned on at launch.** These environment variables are set for `victory.exe` (your launcher may set them for you):
   - `VICTORY_SCRIPTHOOK=1`
   - `VICTORY_SCRIPTHOOK_DIR=<the folder from step 2>`. It defaults to `..\scripthook` next to `victory.exe`.
   - Check: the console prints `ScriptHook VI accepted hosted startup`, and `shvi\shvi.log` gets written.
   - If it says `ScriptHook VI skipped: unsupported title timestamp`, see step 1. If it says `must be outside the game folder`, move the SHVI folder.
5. **Aim nudge.** Your `victory.exe` also has `02-revictory-aim-nudge.patch`. The release `victory.exe` has both patches.
   - Check: `shvi\shvi.log` must **not** contain `no VICTORY_AIM_NUDGE`. If it does, you need patch 02.
6. **Plugin installed.** `aim_lock.asi` and `aim_lock.ini` are in `shvi\plugins\`.
   - Check: `shvi\shvi.log` has `plugin aim_lock.asi: load returned 0` and `aim_lock: ready; hold a mouse side button to lock`.
7. **In game.** Hold a mouse side button with someone on screen. The log shows `aim_lock: target at ... m`.
   - The view turns the wrong way left/right: set `[lock] invert_x=1` in `aim_lock.ini`. Up/down is learned automatically.
   - Nobody gets locked: check `line_of_sight` (cover), `aim_downed` (wounded people) and `max_distance`.

## Features

- **Lock while held.** Works whether or not you're aiming, so aiming with right click lands on the target straight away.
- **Target choice** (`[lock] order`): nearest the crosshair, nearest, or furthest. People attacking you come first (`prefer_attackers`).
- **Line of sight.** Targets behind cover are skipped (`line_of_sight`). People lying wounded can be skipped too (`aim_downed`).
- **Tracking.** Closed-loop stick control with lead and feed-forward, so running targets stay locked. The on-target band scales with distance, so far targets still get the fine corrections they need.
- **Silent aim** (`[silent]`). While you shoot, your bullets go into the locked target.
- **No recoil** (`[recoil]`). Cancels camera shake, sets full accuracy and pulls the view back down after shots.

## Requirements (read first)

aim_lock does **not** work on a stock VIctory or ReVIctory. Everything below is needed.

| What | Why | Where |
|---|---|---|
| Your own copy of the GTA VI Xbox Series build (PE timestamp `1794606036`) | the natives and game code the plugin uses | not included |
| **ReVIctory with two patches**: `01` adds ScriptHook VI hosted start, `02` adds the aim nudge | stock ReVIctory loads no SHVI plugins, and SHVI has no way to turn the camera | [`patches/`](patches/), or the prebuilt `victory.exe` on the Releases page |
| ScriptHook VI core (`shvi_core.dll`) and a `shvi\plugins\` folder | loads the plugin | for example [VIctoryTrainer](https://github.com/Keel62155/VIctoryTrainer) |
| Story mode | | never online |

Which runtime works:

| Runtime | Works? |
|---|---|
| ReVIctory + patches 01 and 02 (or the release `victory.exe`) | ✅ |
| ReVIctory + patch 01 only | ❌ plugin loads, logs `no VICTORY_AIM_NUDGE`, does nothing |
| Stock ReVIctory, stock VIctory, victory-amd | ❌ no SHVI support, the plugin is never loaded |

Tested on one PC only: AMD Radeon RX 9070 XT, Ryzen 7 7800X3D, 64 GB, Windows 11.

## Install

**Easy way.** Download `GTA6-Trainer.zip` from [Releases](https://github.com/ChuangHoward902/aim-lock/releases). It has the patched `victory.exe`, `aim_lock.asi` and `aim_lock.ini`, plus an ESP plugin (`esp.asi`, Page Up menu).

1. Close the game.
2. Back up your `victory.exe`, then replace it with the one from the zip.
3. Copy `aim_lock.asi` and `aim_lock.ini` into `shvi\plugins\`.
4. Start the game. `shvi\shvi.log` should show `aim_lock: ready; hold a mouse side button to lock`.

**From source.** The patches are made against ReVIctory commit `631b2ed` ([ReTerryDavis/ReVIctory](https://github.com/ReTerryDavis/ReVIctory)):

```
git clone https://github.com/ReTerryDavis/ReVIctory && cd ReVIctory
git checkout 631b2ed
git am  path/to/patches/01-revictory-shvi-hosted-start.patch
git apply path/to/patches/02-revictory-aim-nudge.patch
cargo build --release -p victory
```

Then copy `aim_lock.asi` (see Build) and `aim_lock.example.ini`, renamed `aim_lock.ini`, into `shvi\plugins\`.

## Settings (`aim_lock.ini`, re-read every ~5 s)

| Key | Meaning |
|---|---|
| `[lock] key` | 0 = either side button, 1 = back (XButton1), 2 = forward (XButton2) |
| `[lock] order` | 0 = nearest the crosshair, 1 = nearest, 2 = furthest |
| `[lock] prefer_attackers` | 1 = people attacking you first |
| `[lock] line_of_sight` | 1 = skip anyone behind cover |
| `[lock] aim_downed` | 0 = skip people lying wounded |
| `[lock] aim_offset` | metres from the top of the head: 0 = head, -0.15 = neck |
| `[lock] invert_x` | 1 if the lock turns the wrong way left/right |
| `[lock] full_at_degrees`, `dead_zone`, `lead_frames`, `lead_seconds`, `turn_rate`, `integral` | tracking tuning |
| `[silent] enabled`, `cone`, `damage` | silent aim |
| `[recoil] enabled`, `pull_down` | no recoil |

Everything is logged to `shvi\shvi.log` (`aim_lock:`).

## Build

```
cmake -S . -B build-shvi -G "Visual Studio 18 2026" -A x64 -DSHVI_SDK=<path to SHVI SDK>
cmake --build build-shvi --config Release
```

Output: `build-shvi/shvi/plugins/aim_lock.asi`.

## License

The plugin is MIT. The ReVIctory patches in `patches/` are GPL-3.0-or-later, like ReVIctory.
