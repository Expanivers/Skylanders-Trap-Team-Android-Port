# Power and heat on the phone

Measure with `tools/power_test.ps1 -Tests 'base|','name|ENV=1'` (the phone's own current meter, save state 1, about 100 s each; off the charger).
Before (Snapdragon 8 Elite Gen 5, academy, 2x resolution, 30 fps): about 1250 mA, GPU 72 % at 610 MHz, 126 % of one core at 2.46 GHz.
Threads: game main 39 % of a core, render thread 39 %, the engine's draw thread 26 %, two job threads 6 % each. No single hot function.

| Saving | Switch to compare |
|---|---|
| Fewer loads and stores of whole pictures between memory and GPU tiles (`tile_passes`, gfx/vulkan): a clear becomes the start of the pass that follows; a draw into fewer colour targets stays in the open pass; depth that no draw changed is not written back; the same depth copy twice is made once | `WWHD_VK_TILE_PASSES=0` |
| Android is told the work of a frame, not the time between frames, which always looked like "just in time" (`perf_hint.cpp`) | `WWHD_PERF_HINT=1` |
| 60 Hz display mode at 30 and 60 fps | `WWHD_DISPLAY_60=0` |
| Calls inside libmain.so without the jump table (`-Bsymbolic`) | build |
| Game code optimized with a profile (`tools/profile_build.ps1`, `profile_run.ps1`, `gen/game.profdata`) | build |

`tools/tile_test.ps1` draws every other frame the old way and compares neighbouring pictures; `WWHD_PASS_LOG=n` lists the passes of frame n.

**Smart upscaling** (`smartUpscale`, `WWHD_SMART_UPSCALE=0`): a picture smaller than the screen is enlarged along its edges (EASU of FSR 1, one pass, gfx/vulkan/present.cpp)
instead of with the filter or FXAA. Meant for 576p, a quarter of the pixels of 1152p; at 1152p on a 1080p screen it does nothing.

## Result (27 December 2026, academy, save state 1, 30 fps, one after the other)
| | current | GPU | CPU clock |
|---|---|---|---|
| before, 1152p | 1418 and 1373 mA | 78 % at 560 MHz | 1.8 GHz |
| now, 1152p | 1076 and 1055 mA | 78 % at 445 MHz | 1.3 GHz |
| now, 576p with smart upscaling | 649 mA | 75 % at 187 MHz | 1.3 GHz |

"Before" is the new build with the three switches off, so without the gain of the profile. The display is in all of them. The meter only changes every 20 to 30 s: single
runs scatter by 100 mA and more, always repeat. `WWHD_RES_SCALE` in env.txt had no effect until this day (read too early): every run with it was 576p.
