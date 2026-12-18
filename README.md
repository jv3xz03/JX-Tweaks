<p align="center">
  <img src="webroot/banner.png" alt="JX Tweaks" width="100%">
</p>

# JX Tweaks

A root module for Android (KernelSU, Magisk, APatch) that tunes a game only while it is running, only where measurements show a bottleneck, and restores everything when the game exits.

Current version: **V1**. Author: Jv3xz0.

## Download

The latest downloadable release is available here:

**https://jxpanel.vercel.app/files/jx-tweaks/latest**
or
**https://jxpanel.vercel.app/modules**

Flash the downloaded zip in your root manager. Only download from this link or from builds you compiled yourself from this repository.

## Features

- Applies nothing during boot. JXDaemon starts after Android reports boot completed.
- Detects the foreground app from the top-app cgroup. Only apps you mark in the Games tab count as games.
- Measures a baseline for a marked game: frame pacing from SurfaceFlinger, per-core load and clocks, GPU load, pressure stall data, storage latency, interrupts and thread placement.
- Names the bottleneck, then tests one matching tweak at a time. A tweak stays only if frame times measurably improve. Neutral or worse results are reverted at once.
- Journals every write before it happens, checks it afterwards, and restores it on game exit, crash, restart or thermal limit. Values changed by Android or another service in the meantime are not overwritten.
- Two profiles per game: **Balanced** and **Performance**. Both apply the same tunes at game start. Performance locks minimum clocks to 100%. Balanced sets them to 60% and keeps the stock CPU governor.
- WebUI with live readings, per-game settings, an analysis view and a Success/Error log.
- Optional per-game Disable Thermal Throttling and Do Not Disturb switches.
- Optional per-game **Enable Downscaling** (0.10x to 1.00x in 0.05 steps) through Android's GameManager. Applied when the game starts, the game restarts once, restored to 1.00x when the game exits, the daemon stops, or after a crash. The device decides the accepted range (stock Android accepts 0.30x to 0.90x on Android 13 and newer; Android 12 cannot be verified and is reported unsupported). Works without Apply Tweaks.
- Optional per-game **Lock Refresh Rate**. The dropdown lists only the rates the panel reports. Held while the game runs, original settings restored afterwards. Some phones use their own refresh rate control and ignore the lock; JX Tweaks reports it when the display does not follow.
- The installer checks other root modules. A module that keeps running in the background and rewrites the same kernel settings is named with the reason. Vol Up continues and uninstalls it (removed at reboot), Vol Down continues and keeps it. With no key press the 20-second prompt times out, continues, and uninstalls the conflicting module.
- Match timeline sampling (every 2 seconds, can be turned off).

Tweak groups: CPU floor, CPU rate, top-app uclamp, GPU floor, memory reclaim, memory swap, I/O read-ahead, I/O scheduler and SoC tuning. Groups the device does not support are skipped automatically.

## Compatibility and requirements

Taken from `customize.sh`, `module.prop`, `update-binary` and the daemon source.

| Item | Requirement |
| --- | --- |
| Android | 8.0 or newer (API 26) |
| Root | KernelSU, APatch or Magisk 20.4 or newer |
| Architecture | arm64 or arm. The bundled binary in this repository is `arm64-v8a`. `armeabi-v7a` must be built from source |
| Kernel | `/proc/stat`, `/proc/meminfo` and cpufreq policies must be exposed |
| Android tools | `getprop`, `pm`, `cmd`, `dumpsys`, `settings` |
| WebUI | KernelSU or APatch manager, or a Magisk WebUI host such as MMRL or WebUI X |

SoC detection covers Qualcomm, MediaTek, Unisoc, Exynos, Tensor and Kirin. SoC-specific tuning exists for Qualcomm, MediaTek, Exynos, Tensor and Unisoc. The installer runs a compatibility check and skips unsupported optional tweaks.

This list reflects what the code supports. It does not mean every device has been tested.

## Installation

1. Download the zip from the link above.
2. Open KernelSU, APatch or Magisk and flash the zip as a module.
3. Reboot.
4. Open the module WebUI and mark your games in the **Games** tab.

The module id is `jxtweaks`. State is stored in `/data/adb/jxtweaks`. Uninstalling the module stops the daemon, restores changed values and removes that folder.

## Usage

- **Home**: live device readings and daemon status.
- **Games**: mark games, choose Balanced or Performance, and toggle per-game options.
- **Debug**: bottleneck analysis and the Success/Error log, with filter, copy and refresh.

Tweaks are restored about 8 seconds after you leave the game, so a short app switch does not reapply everything.

Defaults live in `engine/profiles/common.conf`. JXProfiler writes the active profile to `/data/adb/jxtweaks/active.conf`. Useful keys:

- `timeline=0` turns off match timeline sampling.
- `priority=0` turns off nice -20 and realtime I/O priority for the game process.
- `adaptive=1` enables measured trials. Without it, saved Max profiles load as Performance.
- `verify.allowUnverified=1` allows applying tweaks when no frame data is available.

Apps listed in `notifList.txt` (copied to `/data/adb/jxtweaks` on install) are moved to the foreground cpuset while a game runs. Background cpusets are limited to two little cores during a game.

## Warnings

- With Disable Thermal Throttling on, battery overcurrent protection is also stopped (only at 30% battery or more) and thermal zones use `step_wise`. JXDaemon applies no temperature back-off of its own below the 47 C battery cutoff, and the Android thermal status is held at none. Kernel and hardware emergency protection is not touched.
- Background apps are closed only when free memory is low for the phone's RAM size. During a game this is rechecked at most every 90 seconds, and only while memory pressure is 10% or higher.
- You are responsible for what you change on your device. See [TOS.md](TOS.md).

## Limits

- No FPS gain is promised. Tweaks stay only when measured on the device.
- Frame data comes from `SurfaceFlinger --latency`, with a `--timestats` fallback (1 ms histogram resolution) for builds where `--latency` returns no frames. Without frame data nothing is applied unless `verify.allowUnverified=1` is set.
- Write-only controls (PPM, dvfsrc, cpufreq modes, gpufreqv2) are reported as unverified, and their restore cannot be confirmed.
- FPSGO is disabled and block iostats are turned off, so storage latency detail shows as unavailable.
- GPU load shows as unavailable until a source reports a value above zero.
- IRQ affinity and thread affinity are monitored, never forced.
- The effect of the SoC controls on frame pacing is not benchmarked.
- The page cache is not dropped at game start.

## Building from source

The flashable zip contains the compiled daemon and no sources.

```sh
# PC with the Android NDK (r23 or newer)
ANDROID_NDK_HOME=/path/to/ndk sh engine/build.sh package

# On the phone in Termux (pkg install clang zip)
sh engine/build.sh native && sh engine/build.sh package

# Host tests (needs gcc, make, python3, node, zip, root for the fake uid checks)
sh engine/build.sh test
```

The output is `JXTweaks-V1.zip` in the project root.

## Project layout

```
engine/daemon      JXDaemon sources (C) and tests
engine/jxprofiler  JXProfiler shell component
engine/profiles    common, mediatek and unisoc profile values
engine/build.sh    test, build and package script
webroot            WebUI
```

## Credits

- Jv3xz0: author.

## License

JX Tweaks is licensed under the [Apache License 2.0](LICENSE). Use of the project and its downloads is also covered by the [Terms of Service](TOS.md).
