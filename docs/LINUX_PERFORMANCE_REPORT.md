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

## Remaining bottlenecks (launcher side)
FXAA on detailed pictures, the CPU round trip of screens, and Lanczos (not measured). See below for the Vulkan renderer. It was not
profiled with a real scene.

## Vulkan renderer (2026-12-28)
**What changed:** Linux now runs the renderer on its own thread by default, as Windows and Android do (it was off and
had no control; saved under a new key `renderer_thread`), with a switch in Settings > Graphics. It also sets the
Windows app's GPU-independent runtime defaults: `MH4U_PACE=vblank`, `MH4U_LIMITER_SLEEP=1`,
`MH4N_RENDER_QUEUE_SWAPS=1`, `MH4U_JOB_POLL_US=200`, `MH4N_IO_LATENCY_SCALE=25`. Environment values win.

**Speed:** not measured. There is no game workload or GPU here. Trade-off of the render thread: the picture may be up
to the queued frames (2) behind the input. Compare with it off.

**Already in place:** the pipeline disk cache (`<user>/cache/pipelines`) and background pipeline builds.

**Validation** (llvmpipe, Khronos layer with synchronization checks): the synthetic-program session with the render
thread off and on, and the app itself, reported no messages. This is a trivial workload.

**mh4n GPU tests on llvmpipe (mh4n sources unchanged):** most pass; gpu_pipeline_test, gpu_queue_test (1 of 30 cases,
a guest-memory guard check), gpu_sampling_test and gpu_compose_test fail; gpu_tev_test was killed after 172 s; some
report validation warnings from the test shaders. Causes not investigated.

**Ring memory:** `MH4N_RING_MEMORY=host` is now set too, as on Windows. Upstream's note (pc_main.cpp, discrete card,
Windows): one town scene went from 277-298 to 293-315 FPS with about 10 % more GPU time. Not measured on Linux; a
GPU-bound setup could lose. Compare with `MH4N_RING_MEMORY=device ./mh4u-linux`.

**Not done:** no change to the renderer's own code.
