# Stereo rendering

The [Android build](../android/README.md#quality-controls) defaults to uniform shading and temporal upscaling on a PICO 4 with OpenXR frame synthesis. The app supplies 36 frames per second on the tested 72 Hz headset. Native cadence starts with fixed foveation and Snapdragon GSR 1. Pause with the left stick to compare the two modes with **A** or change the shading pattern with **B**.

The PC VR build keeps its usual rendering settings unless you pass `--foveated` or `--multiview`. Both switches can be used together. The startup log reports the active path.

## Frame synthesis

The standalone [OpenXR client](../src/openxr.cpp) requests a relaxed frame interval through [XR_EXT_frame_synthesis](https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html#XR_EXT_frame_synthesis). The runtime controls the cadence. The PICO 4 on PICO OS 5.13.7 requested 376 × 376 motion and depth images for each eye alongside a 1504 × 1504 color image. Missing extension support, image sizes or formats leave the app at native cadence.

The [motion pass](../shaders/motion.frag) reconstructs each ray without scene jitter. It evaluates current minus previous normalized device coordinates at the resolved depth. Physical tracking stays in the submitted OpenXR views. The app also reports the locomotion it added to that tracking. Camera cuts reset history. Independently animated objects, transparent effects and newly uncovered surfaces can still produce artifacts in generated frames.

Looking up moves stationary landmarks down the rendered image. The PICO 4 tested here needed `motionVectorScale.y = -1` at submission to keep generated frames moving in the same direction. This adjustment affects only the compositor's vertical motion input. To compare the original sign, press **X** while paused with frame synthesis active. The guide and stats follow the head and use zero motion at the panel depth.

In an 80-frame Afterimage run, the PICO log reported `FPS=36/72`, `AppSW=on` and zero late frames in the final reporting interval. After 32 warmup pairs, the median GPU time for both eyes was **22.32 ms** and the 95th percentile was **22.72 ms**. The scene reached **1174 × 1174** per eye. These are short measurements from the causeway. Resolution and delivered cadence vary with viewpoint, clocks and temperature.

## What changes in the image

- **Fixed foveation** preserves the center of both eyes at the current scene scale. The [shading pattern](../src/foveation.hpp) accounts for asymmetric field angles and the directions of the two lenses. It normally requests full rate to about 23° from straight ahead, then 2 × 1 or 1 × 2, then 2 × 2 beyond about 37°. On Adreno it goes directly to 2 × 2 outside the protected region. The pattern stays fixed to the headset as you look around with your eyes.
- **Adaptive resolution** changes the whole scene size. With synthesis, the initial scale is 78.125% in Afterimage, 56.25% in Vespers and 71.875% elsewhere. Native cadence starts at 62.5%. The default range is 50–100% per axis. The renderer prepares maps for each scale plus a uniform map so the shading mode can change mid-session.
- **[Temporal upscaling](../shaders/reconstruct.frag)** keeps each eye's history at output resolution across scene scale changes. Sixteen jitter positions accumulate thin details. Depth and relative parallax identify newly revealed surfaces. A local color limit reduces trailing glows during translation. In Afterimage, bright filaments also use [pixel coverage](../shaders/afterimage.frag) over the opaque architecture.
- **Multiview** draws the geometry for both eyes into two layers of color and depth. Culling keeps anything visible to either eye. Each eye retains its own projection, atmosphere, temporal history and OpenXR image. Both modes use one queue submission per stereo pair.
- **[Snapdragon GSR 1](https://github.com/SnapdragonGameStudios/snapdragon-gsr/tree/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e/sgsr/v1)** enlarges the scene after temporal AA when temporal upscaling is off. The [shader](../shaders/sgsr.glsl) ramps sharpening up gradually above the 4/255 edge threshold. With foveation it transitions to filtering the larger peripheral fragments between about 17° and 26°. That peripheral filter stays active at 1:1. The app requests no compositor sharpening. [Qualcomm license](../licenses/sgsr.txt).

The [Vulkan setup](../src/shading_rate.cpp) checks for [EXT fragment density maps](https://docs.vulkan.org/samples/latest/samples/extensions/fragment_density_map/README.html) with regular, non-subsampled targets. The driver determines the actual density and tile boundaries. The other supported path uses [KHR fragment shading rate](https://docs.vulkan.org/samples/latest/samples/extensions/fragment_shading_rate/README.html) attachments. Both apply to geometry and atmosphere, leaving shadows, the separate powder volume pass, the final image and the interface alone. If neither path is available, shading stays uniform. Multiview has an independent capability check.

### Vespers on Adreno

On the PICO 4, walking up the first bank in Vespers could corrupt one eye and eventually end the OpenXR session. The kernel reported Adreno GPU hangs before the swapchain acquisition failed. An offscreen replay of both eye poses reproduced the hangs without the compositor.

The app normally attaches a full-density map in uniform mode so the player can switch profiles while paused. In Vespers, the Adreno geometry pass now omits the EXT density attachment entirely. The atmosphere can still use it. Changing worlds reuses the color and depth images and rebuilds the scene framebuffers if their attachment list changes.

The same 574 stereo pairs completed without GPU faults in both uniform and foveated mode after this change. The [USB benchmark](../android/README.md#benchmark-over-usb-with-the-display-asleep) includes a synthetic forward walk for regression testing. A perfectly level camera missed the original fault.

## Temporal stability

Run the [USB benchmark](../android/README.md#benchmark-over-usb-with-the-display-asleep) after building the APK. These commands exercise one eye pair at the Afterimage spawn. The explicit scale reproduces the 1174-pixel scene width of the adaptive app on a uniform offscreen surface.

```sh
for test in still turn pitch sway scale
do
  ./android/bench.sh --csv "captures/afterimage-$test.csv" --world afterimage --view 1 \
    --pico4 --vary-scale --scale .7805851 --frames 32 --synthesis --taau --stability "$test"
done
```

The [test](../tests/stability.hpp) freezes animation, keeps jitter active, warms up for 64 pairs and reads both eyes after reconstruction. A known rotation maps each ray back to the preceding image. The table averages the two eyes' root-mean-square luma differences in the central 20°, in levels out of 255. Smaller values mean less frame-to-frame change. Turning and pitching use about 3°/s, with twice the angular step per submitted frame at half rate. Sway oscillates by about 0.07°. The scale test changes scene size by 1/32 of the output after 16 pairs.

| PICO 4, Afterimage | Earlier foveated GSR, 752 px | Updated foveated GSR, 752 px | Uniform TAAU, 1174 px |
| --- | ---: | ---: | ---: |
| Still | 2.61 | 0.63 | 0.58 |
| Turn | 5.18 | 1.19 | 1.40 |
| Pitch | — | — | 1.42 |
| Sway | 3.08 | 0.82 | 1.15 |
| Scale change | 2.62 | 0.72 | 0.57 |

Softening an image can also lower the error. During the turn, central edge strength rose from 9.24 to 12.99 with uniform TAAU, while the fraction of central pixels changing by over 16.5 luma levels fell from 1.76% to 0.16%. The CSV also records mean absolute error and the same measures in the 26–44° ring. Use `--no-taa` without synthesis for a spatial-only control.

`--synthesis` checks motion and depth in both eyes for a cut, a stationary view, translation with yaw, and pitch in both directions. The offscreen test measures the application's images and raw Vulkan vectors before lens distortion and compositor processing. Checking generated frames and the vertical sign still requires the headset.

## Earlier PICO 4 measurements at native cadence

The PICO 4 running PICO OS 5.13.7 reported a 1504 × 1504 recommended image per eye, a 2560 × 2560 maximum and 72 Hz in the measured OpenXR session. The [USB benchmark](../android/README.md#benchmark-over-usb-with-the-display-asleep) runs the renderer on the headset’s Adreno 650 with the display asleep. It excludes tracking, compositor work, UI and frame pacing.

The comparison used a 752 × 752 scene in 1504 × 1504 images per eye. Each of the 25 viewpoints ran 32 warmup pairs followed by 64 timed pairs. Each row gives the median and maximum of the 25 per-view medians. A 72 Hz interval is 13.89 ms. The adaptive controller leaves extra time for the rest of the system.

| Renderer and options | Median GPU pair | Slowest view | Views below 13.89 ms |
| --- | ---: | ---: | ---: |
| [Earlier renderer](https://github.com/p4block/oneiric-meridian/tree/46042ff), foveation and GSR | 19.38 ms | 79.67 ms | 7/25 |
| Uniform shading and GSR | 10.72 ms | 17.39 ms | 19/25 |
| Foveation and original filter | 8.35 ms | 10.89 ms | 25/25 |
| Foveation and GSR | 9.11 ms | 11.50 ms | 25/25 |
| Foveation, GSR and multiview | 8.43 ms | 13.53 ms | 25/25 |
| Foveation and GSR with simulated motion | 9.28 ms | 12.61 ms | 25/25 |

The last five rows used [the same renderer](https://github.com/p4block/oneiric-meridian/tree/f721085). The earlier renderer ran with the same test harness and projections. Geometry culling, fewer draws, tiled wind textures, shading shortcuts in obscured areas and changes to the GSR filter all contribute to the improvement. Foveation alone improved every matched stationary view with GSR enabled.

Multiview cut the median geometry draw count from 44 to 22 and saved GPU time in 19 views. It slowed all five views of Vespers. A separate 32-pair trial passed the eye position and local ray from vertices, reducing the Vespers multiview median from 12.05 to 10.05 ms. Multiview remains opt-in.

In a short OpenXR check, The Long Quiet averaged **70.9 fps over 148 frames** and ended at 752 × 752 per eye. The 116 GPU samples after warmup had a median of 11.07 ms and a 95th percentile of 12.23 ms. This checks startup and frame delivery. Sustained performance depends on the view, clocks and temperature.

### Keeping the center sharp

Each texel in the density map covered 16 × 16 scene pixels. The driver grouped them into 384 × 368 pixel regions. A half-size viewport placed at the top left put its optical center at the intersection of four regions. Moving the viewport and map together let one region cover the center. The projection stays unchanged. Temporal reprojection tracks both the current and previous origins.

In a subsequent alignment test, a checker pattern showed full shading to **28.0° at 752 × 752**, **23.1° at 940 × 940** and **20.3° at 1080 × 1080**. These are angular radii before lens distortion. The fixed 1080 × 1080 trial with GSR and separate eyes took 10.65 ms across 25 viewpoint medians, with 23 below 13.89 ms and a slowest view of 14.66 ms. It used 32 timed pairs per view. The game still adapts the resolution as the load changes.

To repeat the two sizes with the current renderer, run the following after building the APK.

```sh
./android/bench.sh --csv captures/pico-752.csv --pico4 --vary-scale --scale .5 --frames 64 --gsr --foveated
./android/bench.sh --csv captures/pico-1080.csv --pico4 --vary-scale --scale .71875 --frames 32 --gsr --foveated
```

The `pairs` column counts valid GPU timestamp samples. A missing timestamp after the frame fence is signaled is skipped and reported. Waiting again for that timestamp could hang the driver.

## Run the PC test

The [offscreen benchmark](../tests/bench_stereo.cpp) calls the same Vulkan renderer as the headset. It supplies simulated tracking and two independent display image chains. It needs a Vulkan GPU, with no running OpenXR runtime or connected headset.

```sh
cmake -S . -B build-stereo -G Ninja -DCMAKE_BUILD_TYPE=Release -DWORLDS_MOBILE=ON
cmake --build build-stereo --target bench_stereo
mkdir -p captures/stereo
for mode in regular multiview foveated both
do
  case "$mode" in
    regular)   set -- ;;
    multiview) set -- --multiview ;;
    foveated)  set -- --foveated ;;
    both)      set -- --multiview --foveated ;;
  esac
  ./build-stereo/bench_stereo --scale 1 --frames 192 --csv "captures/stereo/$mode.csv" "$@"
done
```

By default the test sweeps all five viewpoints of every world, with 32 warmup pairs followed by 96 timed pairs per viewpoint. Add `--world painted-quarter --view 4` to isolate one. Use `--size 1504` for the output side length and `--scale 0.875` for a 1316 × 1316 scene. In a mobile build, add `--gsr` to compare against the original filter at the same reduced scale. Configure a separate build with `-DWORLDS_MOBILE=OFF` for the PC shaders and geometry.

For a separate validation run with motion, canted projections, HUD, changing viewports and image readback, try

```sh
VK_LAYER_VALIDATE_SYNC=1 ./build-stereo/bench_stereo --validate --stats --motion --vary-scale \
  --multiview --foveated --gsr --frames 8 --size 1503 --scale 1 \
  --csv captures/stereo/check.csv --capture captures/stereo/eyes
```

Unsupported requested features make the benchmark fail so a fallback cannot silently contaminate the comparison. Image capture happens after timing. Keep validation, overlays and capture off for speed tests.

## Measurements on the RX 9070 XT

These desktop results and the scaling and fidelity tests below use [revision 46042ff](https://github.com/p4block/oneiric-meridian/tree/46042ff) on RADV, Mesa 26.3.3, with a Ryzen 7 5700X3D. Both profiles ran on the same PC. The mobile profile selects the standalone geometry and shaders.

Each row summarizes four runs over 25 viewpoints, reversing mode order on alternate runs. The test used 1504 × 1504 per eye, 68.5 mm eye separation, 55° outward, 45° inward and 50° vertical half angles. The viewpoint stayed still while animation advanced 1/72 second per pair. Each entry is the median of 100 viewpoint medians, each based on 192 timed pairs. GPU time covers both eyes. CPU recording time excludes fence waits, queue submission and presentation.

| Graphics profile | Geometry | Shading | Scene draws | CPU recording | GPU pair |
| --- | --- | --- | ---: | ---: | ---: |
| Mobile | Separate | Uniform | 270 | 30.5 μs | 0.481 ms |
| Mobile | Multiview | Uniform | 143 | 26.6 μs | 0.488 ms |
| Mobile | Separate | Foveated | 270 | 30.1 μs | 0.370 ms |
| Mobile | Multiview | Foveated | 143 | 26.7 μs | 0.376 ms |
| PC | Separate | Uniform | 276 | 29.2 μs | 0.823 ms |
| PC | Multiview | Uniform | 148 | 26.3 μs | 0.835 ms |
| PC | Separate | Foveated | 276 | 29.4 μs | 0.728 ms |
| PC | Multiview | Foveated | 148 | 27.4 μs | 0.674 ms |

At full scale, foveation reduced GPU time in every matched viewpoint and run for both profiles. Multiview reliably reduced draw counts and CPU recording time. Its GPU effect varied by scene, which is why it remains opt-in.

## Scaling on the mobile profile

These runs kept the output at 1504 × 1504 per eye and used separate geometry draws. The original filter uses one bilinear read with a bias toward texel centers. The first two columns of times isolate the final pass. The last three cover the entire stereo pair.

| Scene size per eye | Original finish | GSR finish | Original total | GSR total | GSR and foveation total |
| --- | ---: | ---: | ---: | ---: | ---: |
| 752 × 752 | 0.030 ms | 0.049 ms | 0.214 ms | 0.239 ms | 0.199 ms |
| 1034 × 1034 | 0.030 ms | 0.049 ms | 0.295 ms | 0.327 ms | 0.263 ms |
| 1316 × 1316 | 0.031 ms | 0.050 ms | 0.399 ms | 0.430 ms | 0.338 ms |

The full-size foveated path took 0.370 ms on this GPU, below the original filter at 1316 × 1316. GSR costs about 0.019 ms per pair in the final pass here. The Android app has separate switches for both features so their actual costs can be measured on the headset.

## Center fidelity

A separate capture run compared the mobile profile at full size with and without foveation. It used the same 25 viewpoints and both eyes, with 32 warmup pairs and 16 additional pairs before capture. The check covered the inner 20° around the forward ray of each asymmetric projection. Of 8,134,000 pixels, 8,128,006 matched the uniform image exactly. The largest difference in any RGB channel was one level out of 255. This tests the Radeon shading pattern before headset lens distortion. Physical headset clarity and the transition between shading zones still need an on-device check.
