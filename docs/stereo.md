# Stereo rendering

The [Android build](../android/README.md) requests fixed foveation and uses Snapdragon GSR 1 below the OpenXR output size. Adaptive stereo starts at 62.5% per axis to avoid a burst of expensive frames when entering a world. The default ceiling is 100%. The PC VR build keeps its usual rendering settings unless you pass `--foveated` or `--multiview`. Both switches can be used together. The startup log reports the active path.

## What changes in the image

- **Fixed foveation** preserves the center of both eyes at the current scene scale. The [shading pattern](../src/foveation.hpp) accounts for asymmetric field angles and the directions of the two lenses. It normally requests full rate to about 23° from straight ahead, then 2 × 1 or 1 × 2, then 2 × 2 beyond about 37°. On Adreno it goes directly to 2 × 2 outside the protected region. The pattern stays fixed to the headset as you look around with your eyes.
- **Adaptive resolution** still changes the whole scene size when the GPU is overloaded. The renderer prepares a map for each scale before the first stereo pair. Each map covers both eyes, including GPUs that only accept one layer in the shading attachment.
- **Multiview** draws the geometry for both eyes into two layers of color and depth. Culling keeps anything visible to either eye. Each eye retains its own projection, atmosphere, temporal history and OpenXR image. Both modes use one queue submission per stereo pair.
- **[Snapdragon GSR 1](https://github.com/SnapdragonGameStudios/snapdragon-gsr/tree/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e/sgsr/v1)** runs after temporal AA in the mobile final pass. The [shader](../shaders/sgsr.glsl) uses green for luminance, keeps depth in history alpha and uses the VR edge threshold of 4/255. Full-precision arithmetic avoids a checkerboard seen on high-contrast edges on the original XR2. With foveation, GSR fades into bilinear filtering between 25° and 34°. Reconstruction is bypassed at 1:1. The app requests no compositor sharpening or external upscaler. [Qualcomm license](../licenses/sgsr.txt).

The [Vulkan setup](../src/shading_rate.cpp) checks for [EXT fragment density maps](https://docs.vulkan.org/samples/latest/samples/extensions/fragment_density_map/README.html) with regular, non-subsampled targets. The driver determines the actual density and tile boundaries. The other supported path uses [KHR fragment shading rate](https://docs.vulkan.org/samples/latest/samples/extensions/fragment_shading_rate/README.html) attachments. Both apply to geometry and atmosphere, leaving shadows, the separate powder volume pass, the final image and the interface alone. If neither path is available, shading stays uniform. Multiview has an independent capability check.

## PICO 4 measurements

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
