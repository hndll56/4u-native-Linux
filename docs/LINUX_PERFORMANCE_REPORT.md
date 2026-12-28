# Linux performance report (2026-12-28)

## Not measured
Average FPS, 1% low, frame time in game, GPU use, memory, loading, shader stutter and input latency. There is no game
dump or GPU here, so there is **no baseline of the game and no claimed speed-up**.

## CPU post-processing cost
Xeon 2.10 GHz, 1 core, GCC 13 -O3, synthetic pictures, mean of 20 runs, ms per frame.

| Size | Colour (new) | Old grade | FXAA balanced, smooth picture | FXAA balanced, noise (worst case) |
|---|---|---|---|---|
| 400x240 | 0.4-0.5 | 0.15-0.17 | 0.9 | 11.5 |
| 800x480 | 1.8-3.3 | 0.6-1.0 | 6.6 | 46.6 |
| 1600x960 | 6.9-7.3 | 2.5 | 16.8 | 252 |

A 60 FPS frame is 16.7 ms. A real game picture should fall between the two FXAA columns. This runs on the window
thread.

## Optimization made: FXAA
Each pixel's brightness is now computed once instead of five times. Output is byte-identical to the old code on the
test pictures at all three quality levels. FXAA balanced, ms per frame, same machine and run:

| Size | Smooth before | after | Noise before | after |
|---|---|---|---|---|
| 400x240 | 0.86 | 0.26 | 11.3 | 10.2 |
| 800x480 | 3.67 | 1.24 | 45.8 | 41.2 |
| 1600x960 | 15.1 | 5.25 | 184 | 166 |

(This run's "before" numbers differ from the table above, which used another harness; compare within one table.)

## Remaining bottlenecks
FXAA on detailed pictures, the CPU round trip of screens, and Lanczos (not measured). The Vulkan renderer was not
changed, profiled or run under validation layers.
