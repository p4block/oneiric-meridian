# Oneiric Meridian

**Android branch** · [Build and install on PICO 4](android/README.md) · [Stable Linux and PC VR version](https://github.com/p4block/oneiric-meridian/tree/main)

On PICO 4, the standalone build can render at 36 fps and use OpenXR frame synthesis for a 72 Hz display. Click the left stick for [quality controls](android/README.md#quality-controls) and live performance stats.

Walk beneath a suspended city, fly through a cloud of pigment, or follow a line of stones around the inside of a cylinder.

[![The Long Quiet — a lone figure in a field of yellow flowers beneath colossal hanging pillars](docs/screenshots/long-quiet.jpg)](docs/screenshots/long-quiet.jpg)

**The Long Quiet** · [Build on Linux](#build-on-linux) · [Desktop controls](#desktop-controls) · [PC VR](#pc-vr) · [Field guide](docs/field-guide.md)

Five explorable worlds, each with its own architecture, weather and sound. The C++ generators build the landscapes from seeds, Vulkan shaders give each place its light and texture, and the audio engine synthesizes the sound as you move. All ten screenshots in the README and field guide were captured in the engine.

| [![A copper relay beside an eclipse over a flooded district](docs/screenshots/afterimage.jpg)](docs/screenshots/afterimage.jpg) | [![A market street with plumes of red, blue and yellow powder](docs/screenshots/painted-quarter.jpg)](docs/screenshots/painted-quarter.jpg) |
| :--- | :--- |
| **Afterimage** · `afterimage` | **The Painted Quarter** · `painted-quarter` |
| [![A traveler looking over a turquoise strait at a white tower on a raised city](docs/screenshots/white-meridian.jpg)](docs/screenshots/white-meridian.jpg) | [![A procession of enormous weathered stones under a green storm](docs/screenshots/vespers.jpg)](docs/screenshots/vespers.jpg) |
| **The White Meridian** · `white-meridian` | **Vespers** · `vespers` |

## Build on Linux

You’ll need a C++20 compiler with `std::format`, CMake 3.24+, Ninja, SDL 3.2+, GLM, libpng, pkg-config, Cairo, `glslc` and a Vulkan 1.1 or newer driver. SDL prefers Wayland and PipeWire. The shaders are compiled into the executable.

On Arch Linux, install your GPU driver and the following packages. The last package adds optional PC VR support.

```sh
sudo pacman -S --needed base-devel git cmake ninja sdl3 vulkan-headers vulkan-icd-loader shaderc glm libpng cairo openxr
```

```sh
git clone https://github.com/p4block/oneiric-meridian.git
cd oneiric-meridian
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/worlds
```

You start in **The Long Quiet**. Move with **WASD**, look with the mouse, press **F** to fly and **Tab** to change worlds. Each world remembers your position and its scene time until you quit. **1–5** take you to five viewpoints in each world. The [illustrated field guide](docs/field-guide.md) has all 25, including directions to the tower lifts.

```sh
./build/worlds --world vespers --target-fps 240
./build/worlds --world afterimage --view 5 --size 1600x900
./build/worlds --list-worlds
```

## Desktop controls

| Input | Action |
| --- | --- |
| Tab, Shift+Tab | Next or previous world |
| Mouse, WASD | Look and move |
| F | Switch between walking and flying |
| Space, Ctrl | Jump or rise, descend |
| E | Ride the lift underfoot in The White Meridian |
| Shift, Alt | Boost, slow down |
| Wheel | Change flight speed |
| Hold right mouse | Focus |
| 1–5, R | Visit a viewpoint, return to the start |
| L | Switch between first-person and architectural lenses |
| Esc or F1 | Pause and release the mouse, view controls |
| F3, F4 | Show timings, toggle adaptive resolution |
| Minus, plus | Adjust scene resolution |
| B, T, M | Toggle camera sway, temporal AA, sound |
| F11, F12 | Toggle fullscreen, save a PNG under captures/ |
| Ctrl+Q | Quit |

VSync is on by default. The game follows your display's refresh rate. `--target-fps 240` sets a ceiling of 240 FPS and adjusts scene resolution between 50% and 100% as needed. F4 toggles adaptive resolution while keeping the cap. Use `--size 1600x900` for a window.

`--uncapped` removes the frame limit and requests immediate or mailbox presentation when supported. With this flag, `--target-fps` only controls adaptive resolution.

The standard first-person camera uses a centered perspective with a 65° vertical field of view. Use `--fov` to change it. For architectural framing, press **L** or start with `--architectural`. That lens shifts the frame vertically to keep towers upright as you look up. Use `--no-motion` to turn off head bob, lean and sprint FOV changes.

## PC VR

Install the OpenXR SDK and loader before configuring. Look for `Worlds PC VR enabled (OpenXR + Vulkan)` in the CMake output. If the loader is missing, or you pass `-DWORLDS_OPENXR=OFF`, the desktop client and CPU tests build independently.

Connect your PICO 4 to [WiVRn](https://github.com/WiVRn/WiVRn) on the PC, or start a SteamVR headset session with SteamVR selected as the OpenXR runtime. Face forward at a comfortable seated or standing height. From the project directory, run

```sh
./build/worlds --vr --world long-quiet
```

The PC renders both eyes. The headset supplies tracking, lens projections, resolution and frame pacing. VR opens directly in the headset with no desktop window. The first tracked pose sets your height and facing. Physical steps, head turns and crouches are tracked in metres. Head bob, artificial roll and sprint zoom stay off.

Press **B** to fly, then push the **left stick** forward and look where you want to go. Tilt your head up to climb or down to dive. Pull back to reverse. Walking and strafing stay level.

| PICO 4 or Touch input | Action |
| --- | --- |
| Left stick | Walk, fly where you look, or strafe sideways |
| Right stick left / right | Turn 30° at a time. Return to center to turn again |
| Right stick up / down | Rise or descend independently of where you look |
| A / B | Jump or ride a lift / toggle flight |
| X / Y | Next viewpoint / next world. Returning restores your position |
| Left / right trigger | Slow down / boost |
| Left / right grip | Decrease / increase flight speed |
| Click right stick | Recenter height and facing during play or toggle stats while paused |
| Click left stick | Pause with a controls guide, or resume |
| Hold both triggers in the guide | Quit. Ctrl+C also works in the terminal |

Use `--guide` to open the controls on launch. After a system menu, let the sticks and triggers return to neutral. On Index controllers the left A and B buttons take the place of X and Y.

`--stats` shows frame rate, combined GPU time for both eyes, scene scale, speed and the render and output dimensions per eye. `--scale 0.8` caps the internal scene resolution at 80% of the runtime's recommendation on each axis. The client can lower the scale under sustained GPU load and restore it when there is headroom. The final image and guide always use the full headset render target. Omit desktop flags such as `--target-fps`, `--size` and `--fov` in VR.

On this branch, try `--vr --foveated --stats` to concentrate shading near the center of the lenses. Add `--multiview` to submit geometry for both eyes together. These are independent options on PC. The renderer logs which features the GPU accepted. See [stereo rendering and benchmarks](docs/stereo.md) for the offscreen test and Android defaults.

If the wrong runtime starts, set `XR_RUNTIME_JSON` just for the command. Typical paths on Arch Linux are

```sh
XR_RUNTIME_JSON=/usr/share/openxr/1/openxr_wivrn.json ./build/worlds --vr
XR_RUNTIME_JSON="$HOME/.steam/steam/steamapps/common/SteamVR/steamxr_linux64.json" ./build/worlds --vr
```

## Screenshots and testing

**F12** saves a clean PNG under `captures/`. To reproduce the opening shot or render a portrait without opening a window, use the offscreen renderer. It still needs a Vulkan device.

```sh
./build/worlds --world long-quiet --architectural --fov 56 --size 2560x1120 \
  --scale 1.25 --frames 24 --capture captures/meadow.png
./build/worlds --world painted-quarter --architectural --size 1024x2304 --capture captures/quarter.png
```

```sh
ctest --test-dir build --output-on-failure
./build/worlds --world painted-quarter --size 5120x1440 --benchmark 480
./build/worlds --help
```

The benchmark runs uncapped on a fixed flight without presentation or audio. The live F3 readout includes GPU times for geometry, atmosphere and final processing.

`ctest` checks asymmetric projections, tracking, snap turns and controller state without a headset. With a running headset or simulated OpenXR runtime, use `./build/worlds --vr --frames 180 --validate --stats --mute` for a short live test. One frame includes both eyes. Validation requires the Khronos Vulkan validation layer.

## Adding a world

Start with [the meadow generator](src/long_quiet.cpp). A generator supplies terrain, meshes, collision shapes, sound sources and viewpoints. Register it with a stable ID and seed in [`catalog()`](src/world.cpp) and add its source to [the build](CMakeLists.txt). The [field guide](docs/field-guide.md) links to the code behind each world.
