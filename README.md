# Worlds

Walk or fly through five landscapes built from procedural geometry, textures and sound. The native SDL3 and Vulkan client starts fullscreen. Choose a world at launch or press **Tab** to move between them. Each world remembers your position and the elapsed scene time for the rest of the session.

| World | Launch command |
| --- | --- |
| The Long Quiet · wildflowers under suspended monoliths | `./build/worlds --world long-quiet` |
| Afterimage · a copper relay over a flooded city | `./build/worlds --world afterimage` |
| The Painted Quarter · a market street filled with drifting pigment | `./build/worlds --world painted-quarter` |
| The White Meridian · a city above the strait beneath a 1,796 m white tower | `./build/worlds --world white-meridian` |
| Vespers · a line of weathered stones under a gathering storm | `./build/worlds --world vespers` |

With no arguments, the client opens The Long Quiet. To enter Vespers on a 240 Hz display, run

```sh
./build/worlds --world vespers --target-fps 240
```

## PC VR with WiVRn or SteamVR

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
| Click right stick | Recenter height and face the current viewpoint's heading |
| Click left stick | Pause with a controls guide, or resume |
| Hold both triggers in the guide | Quit. Ctrl+C also works in the terminal |

Use `--guide` to open the controls on launch. After a system menu, let the sticks and triggers return to neutral. On Index controllers the left A and B buttons take the place of X and Y.

`--stats` shows frame rate, combined GPU time for both eyes, scene scale and speed. `--scale 0.8` caps the internal scene resolution at 80% of the runtime's recommendation on each axis. The client can lower the scale under sustained GPU load and restore it when there is headroom. The final image and guide always use the full headset render target. Omit desktop flags such as `--target-fps`, `--size` and `--fov` in VR.

If the wrong runtime starts, set `XR_RUNTIME_JSON` just for the command. Typical paths on Arch Linux are

```sh
XR_RUNTIME_JSON=/usr/share/openxr/1/openxr_wivrn.json ./build/worlds --vr
XR_RUNTIME_JSON="$HOME/.steam/steam/steamapps/common/SteamVR/steamxr_linux64.json" ./build/worlds --vr
```

## World notes

### Vespers

Start at **1** and walk up the ochre bank past the figures in black. **2** takes you to the first stone. Turn back across the plain to find the broken gate at **3**, or follow the line of stones to the mourners at **4**. Press **5** to fly above the ridge. You can land on any of the 34 stones with **F**.

The plain curves around the inside of an O’Neill cylinder. The storm hides the opposite side. To fly a full circuit, press **1**, switch to flight with **F**, rise clear of the stones and hold **D**. The ground wraps around after 30.72 km. Use the wheel and **Shift** to speed up.

### The White Meridian

**1** starts on the meadow facing the tower. **2** and **3** put you on opposite shores beside the two travelers. **4** starts on the upper avenue and **5** starts in flight above the crown. Press **L** for the straight verticals in the illustrations.

On foot, follow the silver path under the platform. Stand between the light strips on a lift car and press **E**. Walk through the tall arch and follow the cyan chevrons to the left. The express lift takes you to the observation terrace, 1,470 m above the water. Turn around on the ride to watch the city fall away. Each lift has two cars moving in opposite directions.

For a faster crossing, **F** starts flight. Hold **Shift** to boost and use the wheel to set cruising speed. You can land on the city, the terrace and both tips of the tower.

### The Painted Quarter

Follow the market street through the powder to the vaulted passage. Stairs to the right of the starting square lead to the upper loggia. Turn around at the start to find the dye basin. The number keys jump to the procession, the loggia, lantern court, the bells and a view above the kites.

## Desktop display and controls

VSync is on by default. The game follows your display's refresh rate. `--target-fps 240` sets a ceiling of 240 FPS and adjusts scene resolution between 50% and 100% as needed. F4 toggles adaptive resolution while keeping the cap. Use `--size 1600x900` for a window.

`--uncapped` removes the frame limit and requests immediate or mailbox presentation when supported. With this flag, `--target-fps` only controls adaptive resolution.

The standard first-person camera uses a centered perspective with a 65° vertical field of view. Use `--fov` to change it. For architectural framing, press **L** or start with `--architectural`. That lens shifts the frame vertically to keep towers upright as you look up. Use `--no-motion` to turn off head bob, lean and sprint FOV changes.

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

## Build on Linux

Requires a C++20 compiler, CMake, SDL3, Vulkan 1.3 with dynamic rendering and synchronization2, glslc, GLM, libpng, pkg-config and Cairo. On Arch Linux the relevant packages are `base-devel cmake ninja sdl3 vulkan-headers vulkan-icd-loader shaderc glm libpng cairo`, plus your Vulkan GPU driver. SDL prefers Wayland and PipeWire. Shaders are compiled into the binary.

For VR, install the OpenXR loader and SDK before configuring (`openxr` on Arch). CMake prints `Worlds PC VR enabled (OpenXR + Vulkan)` when detected. Without the SDK, or with `-DWORLDS_OPENXR=OFF`, the desktop client and CPU tests build independently.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## Offscreen checks

```sh
./build/worlds --world painted-quarter --size 5120x1440 --benchmark 480
./build/worlds --world painted-quarter --architectural --size 1024x2304 --capture captures/quarter.png
./build/worlds --help
```

The benchmark runs uncapped on a fixed flight without presentation or audio. The live F3 readout includes GPU times for geometry, atmosphere and final processing.

`ctest` checks asymmetric projections, tracking, snap turns and controller state without a headset. With a running headset or simulated OpenXR runtime, use `./build/worlds --vr --frames 180 --validate --stats --mute` for a short live test. One frame includes both eyes. Validation requires the Khronos Vulkan validation layer.

## Adding worlds

Each world has a generator in `src/` and an entry in `catalog()` in `src/world.cpp`. The generator provides terrain, meshes, collision shapes, sound sources and viewpoints. The first example is `src/long_quiet.cpp`. The Painted Quarter splits construction of the town in `src/painted_quarter.cpp` from the air, lighting and brush textures in `src/pigments.cpp`. The White Meridian uses finite islands, convex building footprints and moving lifts in `src/white_meridian.cpp`. Vespers pairs the tapered stones in `src/vespers.cpp` with the curved terrain in `shaders/waste.vert` and the weather in `shaders/tempest.frag`. Use `--list-worlds` to list registered worlds.
