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
| **Post-shutdown exit hang (BUG-01)** | **Critical** | After printing `shut down cleanly` and saving pipeline cache on a real MH4U + Heavenfall 240-frame run, `mh4u-linux` remained alive (1.9% CPU, 178 MB RSS) until killed at 120s. Likely static destructor or `dlclose`/SDL teardown interaction with the 177 MB recompiled `.so`. |
| **XWayland fallback (BUG-02)** | **Medium** | Under `niri` (`XDG_SESSION_TYPE=wayland`), SDL3 initialized `video driver: x11` by default rather than native `wayland`, despite `VK_KHR_wayland_surface` being available. |
| **Unimplemented SVC (BUG-03)** | **Medium** | User's 46.8s session logged `[Error] Kernel.SVC: unimplemented svc 0x94 at 0x011611D8` (from Heavenfall/game runtime log). |
| **CPU-side screen presentation** | **Performance** | `NativeGpu` reports `the device shares no images (transfer formats 0 -> 2)`. Screens go through CPU readback + `SDL_UpdateTexture`, and FXAA/colour/resampling run on the window thread. |
| **Direct launch profile path trap** | **Usability** | `profiles/heavenfall/code/mh4u_code_native.so` holds a different CRC32 (`8D83DD36`) than the active Heavenfall build (`profiles/heavenfall/heavenfall/builds/ea017ee981db97c0/mh4u_code_native.so`, `9BA89769`). Launcher resolves it automatically; manual CLI runs hit a mismatch if pointing at `code/`. |
| Runtime defaults parity | Good | `SetRuntimeDefaults()` (`core/launch.cpp`) sets `MH4U_PACE=vblank`, `MH4U_LIMITER_SLEEP=1`, `MH4N_RENDER_QUEUE_SWAPS=1`, `MH4U_JOB_POLL_US=200`, `MH4N_IO_LATENCY_SCALE=25`, `MH4N_RING_MEMORY=host`. |
| `renderer_thread` default | Good | Enabled by default (`true`) in `core/settings.h`, persisted under `renderer_thread` key. |
| Save safety | Good | `core/saves.cpp` enforces symlink refusal, size checks, atomic rename swap, and crash recovery. |
| Mod / Heavenfall safety | Good | `core/heavenfall_install.cpp` & `core/file_ops.cpp` use `fsync` + rename durable writes, exclusive `flock`, and journaled activation. |

## Overall Maturity
**Beta / Playable-Boot Verified.** Automated core/session/install tests pass, real MH4U + Heavenfall boots at ~59.6 FPS with working Vulkan rendering and pipeline cache on Intel N100, and the launcher/UI/settings architecture is clean. Full interactive gameplay, exit-hang root cause, and GPU-native presentation remain open before calling the port production-ready.
