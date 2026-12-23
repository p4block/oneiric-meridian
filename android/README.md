# Standalone PICO 4 build

This branch builds a native ARM64 OpenXR app. The headset generates and renders all five worlds locally, including motion, tracking and synthesized audio. You can disconnect the USB cable after installation. Use [the Linux build](../README.md#pc-vr) for PC streaming.

This is a development build for sideloading. Start with **The Long Quiet**. Performance on the headset needs to be measured there, especially in the Painted Quarter and Vespers.

## Build on Linux x86-64

Use a PICO 4 with [PICO OS 5.9.0 or later](https://developer.picoxr.com/blog/muz6s63x/) for Khronos loader support. The build uses CMake 3.24+, Ninja, a JDK (17 works), Bash, curl, tar, zip, unzip and sha256sum. Set `ANDROID_HOME` to your Android SDK. With the Android command-line tools on your path, install any missing components and run the script from the repository root.

```sh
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

## Test a particular scene

On a fresh launch, Android intent extras can override the initial world, viewpoint (1–5), resolution scale (0.5–1), frame limit, stats, guide and audio. Quit the current session first. This example starts at the bell tower and exits after 360 rendered stereo frames.

```sh
adb -d shell am start -n io.github.p4block.oneiricmeridian/android.app.NativeActivity \
  --es world painted-quarter --ei view 4 --ef scale 0.65 \
  --ez stats true --ez guide false --ez mute true --ei frames 360
adb -d logcat -s OneiricMeridian OpenXR-Loader AndroidRuntime
```

The renderer preserves the runtime’s per-eye projections. It caps the longest swapchain axis at 1,536 pixels and starts scene rendering at 87.5% per axis. GPU timestamps from both eyes drive adaptive resolution. The stats panel shows **Render** (the current scene dimensions) and **Output** (the submitted image dimensions), both in pixels per eye. The controller guide is drawn at the output resolution. See the [field guide](../docs/field-guide.md) for all launch IDs and viewpoints.

## How it fits together

- [Native entry point](main.cpp) keeps the Android activity looper responsive while a worker handles world generation and OpenXR frames.
- [OpenXR](../src/openxr.cpp) initializes the Android loader with the VM and activity, then uses the shared Vulkan binding, tracking and controller actions.
- [VR loop](../src/vr_mode.cpp) handles movement, world changes, recentering and pause. Android’s software Canvas draws the [controls](painter.hpp) when they change.
- [AAudio](../src/audio.cpp) feeds the same stereo synthesizer used on Linux.

The APK uses the framework `NativeActivity`, the NDK’s native app glue and a statically linked C++ runtime. It needs no Gradle project, Java sources, desktop window system or network access.
