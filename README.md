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

## Requirements

- ReVIctory built with [`patches/revictory-aim-nudge.patch`](patches/revictory-aim-nudge.patch), based on ReVIctory commit `736c5b53a78ac2cbf005cf0fea34e1413a558850`. SHVI has no native that turns the gameplay camera, so the patch lets a plugin add a push to the right stick (env var `VICTORY_AIM_NUDGE`). Without the patch, the plugin logs `no VICTORY_AIM_NUDGE` and does nothing.
- ScriptHook VI (`shvi_core.dll` and a `shvi\plugins` folder).

## Install

1. Apply the patch to ReVIctory and build it: `git apply revictory-aim-nudge.patch`, then `cargo build --release -p victory`. Alternatively, use the patched `victory.exe` from the Releases page.
2. Copy `aim_lock.asi` into `shvi\plugins`.
3. Copy `aim_lock.example.ini` there too, renamed to `aim_lock.ini`.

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

The plugin is MIT. The ReVIctory patch is GPL-3.0-or-later, like ReVIctory.
