# Standalone PICO 4 build

This branch builds a native ARM64 OpenXR app. The headset generates and renders all five worlds locally, including motion, tracking and synthesized audio. You can disconnect the USB cable after installation. Use [the Linux build](../README.md#pc-vr) for PC streaming.

This is a development build for sideloading, tested on a PICO 4 with PICO OS 5.13.7. Start with **The Long Quiet**. Performance varies by world and viewpoint.

## Build on Linux x86-64

Use a PICO 4 with [PICO OS 5.9.0 or later](https://developer.picoxr.com/blog/muz6s63x/) for Khronos loader support. The build uses CMake 3.24+, Ninja, a JDK (17 works), Bash, curl, tar, zip, unzip and sha256sum. Set `ANDROID_HOME` to your Android SDK. With the Android command-line tools on your path, install any missing components and run the script from the repository root.

```sh
git clone --branch android-native https://github.com/p4block/oneiric-meridian.git
cd oneiric-meridian
sdkmanager "platform-tools" "platforms;android-33" "build-tools;36.0.0" "ndk;28.2.13676358"
./android/build.sh
```

The script checks the hashes of GLM and the [Khronos loader AAR](https://central.sonatype.com/artifact/org.khronos.openxr/openxr_loader_for_android/1.1.65), then builds with the NDK and packages the native libraries with `aapt2`. It signs and verifies `build-android/oneiric-meridian-debug.apk`. Keep `~/.android/oneiric-meridian-debug.keystore` for future in-place updates. This is a local debug key with the standard Android development password.

Override the default NDK directory with `ANDROID_NDK_HOME`, the build-tools version with `ANDROID_BUILD_TOOLS`, or the output directory with `WORLDS_ANDROID_OUT`. The unstripped library for crash diagnosis is in `build-android/native/libworlds.so`.

## Install and play

Enable USB debugging in the headset’s developer settings, connect it via USB and accept the debugging prompt in the headset. The device should appear as `device`. The commands below target one USB device.

```sh
adb devices -l
adb -d install -r build-android/oneiric-meridian-debug.apk
adb -d shell am start -n io.github.p4block.oneiricmeridian/android.app.NativeActivity
```

Launch **Oneiric Meridian** from the headset’s app library on subsequent runs. The first launch generates the meadow and its textures.

| PICO controller | Action |
| --- | --- |
| Left stick | Walk, strafe or fly toward your gaze |
| Right stick | Snap turn or adjust altitude |
| B / A | Toggle flight / jump or use a lift |
| X / Y | Next viewpoint / next world |
| Left / right trigger | Slow down / boost |
| Left / right grip | Decrease / increase flight speed |
| Click right stick | Recenter during play or toggle the stats while paused |
| Click left stick | Pause, show the guide or resume |
| Hold both triggers in the guide | Quit |

## Performance overlay

Click the **left stick** to pause, click the **right stick** once, then click the **left stick** to resume. Repeat to hide the overlay. Clicking the right stick during play recenters your view.

**Render** is the current scene resolution in pixels per eye. **Output** is the image size submitted to OpenXR per eye. With the PICO 4’s recommended 1504 × 1504 output, the scene starts at 940 × 940 and can adapt between 752 × 752 and 1504 × 1504. The percentage is the scale along each axis. GPU time covers both eyes together.

**Fixed foveation** keeps full shading density near the center at the current scene scale. **Uniform** means the driver is shading the entire view at the same rate. **GSR** appears when Snapdragon Game Super Resolution is enlarging the scene. **1:1** means the scene already matches the output. The guide and stats always draw at output resolution.

The renderer preserves the runtime’s per-eye projections and caps the longest output axis at 1536 pixels. In The Painted Quarter the powder clouds use a separate pass at up to 128 × 128 per eye. The renderer checks cloud depth against the scene to keep nearby buildings and railings sharp.

## Test a particular scene

On a fresh launch, Android intent extras can override the initial world, viewpoint (1–5), resolution scale (0.5–1), frame limit, stats, guide and audio. Quit the current session first. This example starts at the bell tower and exits after 360 rendered stereo frames.

```sh
adb -d shell am start -n io.github.p4block.oneiricmeridian/android.app.NativeActivity \
  --es world painted-quarter --ei view 4 --ef scale 0.65 \
  --ez stats true --ez guide false --ez mute true --ei frames 360
adb -d logcat -s OneiricMeridian OpenXR-Loader AndroidRuntime
```

The `scale` extra sets the maximum scale for that launch. See the [field guide](../docs/field-guide.md) for launch IDs and viewpoints. The following switches are independent.

| Intent extra | Default | Effect |
| --- | --- | --- |
| `--ez foveated true` | On | Request hardware foveation for scene and atmosphere |
| `--ez gsr true` | On | Use [Snapdragon GSR 1](../licenses/sgsr.txt) below 100% scale |
| `--ez multiview true` | Off | Render stereo geometry in one Vulkan pass |
| `--ez adaptive false` | Adaptive on | Hold the requested scale for a timing comparison |

For a repeatable comparison, keep the same viewpoint and head pose, disable adaptive resolution and change one switch at a time. Let each run exit before starting the next. To reproduce the previous rendering settings, use `--ef scale 0.875 --ez foveated false --ez gsr false --ez multiview false`.

The startup log shows the supported rendering path, eye buffer recommendations and limits, and refresh rates when available. `GPU pair` breaks down geometry, atmosphere and final processing in milliseconds. A frame-limited run reports the median and 95th percentile GPU time for up to 8192 pairs after a 32-frame warmup. See [stereo rendering and benchmarks](../docs/stereo.md) for measurements on the PICO and PC.

## Benchmark over USB with the display asleep

After the first build, quit the game, leave USB debugging connected and run

```sh
./android/bench.sh --csv captures/uniform.csv --pico4 --vary-scale --scale .5 --frames 64 --gsr
./android/bench.sh --csv captures/foveated.csv --pico4 --vary-scale --scale .5 --frames 64 --gsr --foveated
./android/bench.sh --csv captures/both.csv --pico4 --vary-scale --scale .5 --frames 64 --gsr --foveated --multiview
```

The script builds a separate ARM64 executable, runs it in a temporary directory on the headset, pulls the results to the PC and removes the temporary files. It leaves the installed APK alone. Each run uses the real Vulkan renderer with repeatable eye poses and scene animation across all 25 viewpoints. Flags are opt-in. The output defaults to 1504 × 1504 per eye. GPU time covers both eyes, excluding the OpenXR compositor, tracking, UI and frame pacing. Use the in-app test above to check actual frame delivery.

Use `--pico4` for the measured PICO 4 frusta and `--vary-scale` to change resolution during warmup while keeping the same full-size images as the adaptive app. Timing starts at the requested scale. Omitting `--vary-scale` allocates smaller images at reduced scales, which can change how Adreno groups shading tiles.

For a quick check, add `--world long-quiet --view 1`. Add `--capture captures/eyes` for a lossless RGBA PAM file per eye and view, taken after timing. Use `--motion` for a synthetic turn with translation and canted eye projections.

## How it fits together

- [Native entry point](main.cpp) keeps the Android activity looper responsive while a worker handles world generation and OpenXR frames.
- [OpenXR](../src/openxr.cpp) initializes the Android loader with the VM and activity, then uses the shared Vulkan binding, tracking and controller actions.
- [VR loop](../src/vr_mode.cpp) handles movement, world changes, recentering and pause. Android’s software Canvas draws the [controls](painter.hpp) when they change.
- [AAudio](../src/audio.cpp) feeds the same stereo synthesizer used on Linux.

The APK uses the framework `NativeActivity`, the NDK’s native app glue and a statically linked C++ runtime. It needs no Gradle project, Java sources, desktop window system or network access.
