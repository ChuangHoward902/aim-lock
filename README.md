# aim_lock

An experimental aim lock for GTA VI **story mode**, running under [ReVIctory](https://github.com/ReTerryDavis/ReVIctory) with ScriptHook VI (SHVI).

Hold a mouse side button and the camera locks onto a target's neck. Let go and it stops.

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

**Easy way.** Download the zip from Releases. It has the patched `victory.exe`, `aim_lock.asi` and `aim_lock.ini`.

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
