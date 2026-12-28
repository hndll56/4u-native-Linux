# MH4U Native Linux Port — Technical Audit (`parity` branch)

**Date:** 2026-12-28  
**Branch:** `parity` (commit `ee20767`, based on `main` `f369879`)  
**Hardware audited:** Arch Linux (rolling, kernel `7.3.1-273-tkg-bore`), Intel N100 (4C/4T, 7.5 GiB RAM), Intel Alder Lake-N UHD Graphics (`Mesa 26.3.2-arch3.2`), Wayland (`niri` + XWayland `:1`), PipeWire `1.6.12`, SDL3 `3.4.22`, GCC `16.2.1`, Clang `23.1.7`.

## Architecture Overview
- **Frontend / Launcher:** `app_native/linux/` (C++20, Dear ImGui, SDL3 Renderer 3, `core/` library).
- **Recompiler & Tools:** `mh4n/tools/` (`build_game.py`, `check_game.py`, `code_mods.py`, `recomp/`).
- **Runtime & Vulkan Renderer:** `mh4n/native/` (`mh4n::all`, `mh4n::app`, `mh4n::gpu::native`, `mh4n::display_mem`, `mh4n::swapchain`).
- **Config / Data / State / Cache:** Strictly XDG (`mh4u-linux-unofficial`).

## Code Quality & Risk Findings
| Area | Status | Finding & Reference |
|---|---|---|
| Hardcoded Windows paths / `#ifdef _WIN32` in `app_native/linux/` | Clean | Zero Win32 API calls; references to "Windows" are comments explaining parity (`settings.h`, `launch.cpp`, `game_options.h`). |
| `TODO` / `FIXME` / `HACK` / `STUB` in `app_native/linux/` | Clean | Zero occurrences found in `app_native/linux/`. |
| **Post-shutdown exit hang (BUG-01)** | **Fixed (verify)** | Root cause found & fixed in `mh4n/native/src/gpu/texture/decode.cpp`: `DecodePool` had detached threads asleep on a static condition variable; destructor now stops & joins workers. Regression test: `gpu_decode_exit_test.cpp`. |
| **XWayland fallback (BUG-02)** | **By SDL3 design** | SDL3 3.4.22 prefers Wayland only when the compositor exposes `fifo-v1`; otherwise it falls back to XWayland for GPU performance. Native Wayland can be forced with `SDL_VIDEO_DRIVER=wayland`. |
| **Unimplemented SVC (BUG-03)** | **Fixed** | Luma3DS `svcInvalidateInstructionCacheRange` (`0x93`) and `svcInvalidateEntireInstructionCache` (`0x94`) accepted as no-ops in `mh4n/native/src/kernel/svc.cpp` (registers unchanged). Tested in `svc_test.cpp`. |
| **CPU-side screen presentation** | **Performance** | `NativeGpu` reports `the device shares no images (transfer formats 0 -> 2)`. Screens go through CPU readback + `SDL_UpdateTexture`, and FXAA/colour/resampling run on the window thread. |
| **Direct launch profile path trap** | **Fixed** | `ProfileOfLibrary()` (`core/heavenfall_install.{h,cpp}`) and `select_library()` (`linux_main.cpp`) now apply the same Heavenfall build selection on CLI direct launch when `--code` points inside `profiles/<id>/code/`. |
| Runtime defaults parity | Good | `SetRuntimeDefaults()` (`core/launch.cpp`) sets `MH4U_PACE=vblank`, `MH4U_LIMITER_SLEEP=1`, `MH4N_RENDER_QUEUE_SWAPS=1`, `MH4U_JOB_POLL_US=200`, `MH4N_IO_LATENCY_SCALE=25`, `MH4N_RING_MEMORY=host`. |
| `renderer_thread` default | Good | Enabled by default (`true`) in `core/settings.h`, persisted under `renderer_thread` key. |
| Save safety | Good | `core/saves.cpp` enforces symlink refusal, size checks, atomic rename swap, and crash recovery. |
| Mod / Heavenfall safety | Good | `core/heavenfall_install.cpp` & `core/file_ops.cpp` use `fsync` + rename durable writes, exclusive `flock`, and journaled activation. |

## Overall Maturity
**Beta / Playable-Boot Verified.** Automated core/session/install tests pass, real MH4U + Heavenfall boots at ~59.6 FPS with working Vulkan rendering and pipeline cache on Intel N100, and the launcher/UI/settings architecture is clean. Full interactive gameplay, exit-hang root cause, and GPU-native presentation remain open before calling the port production-ready.
