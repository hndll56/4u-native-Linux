# Linux Compatibility Matrix

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)

## Tested on Real Hardware
| Component | Version / Config | Status | Notes |
|---|---|---|---|
| **Arch Linux** | Rolling, kernel `7.3.1-273-tkg-bore` x86_64 | **Tested — PASS** | Builds & boots real MH4U + Heavenfall |
| **Intel N100 / UHD Graphics (ADL-N)** | `Mesa 26.3.2-arch3.2`, Vulkan `1.4.363` | **Tested — PASS** | ~59.6 FPS boot, 397 pipeline keys cached |
| **Wayland (`niri`) via XWayland** | `WAYLAND_DISPLAY=wayland-1`, `DISPLAY=:1` | **Tested — PASS (X11)** | SDL3 defaulted to `video driver: x11` instead of native `wayland` |
| **PipeWire** | `1.6.12` (PulseAudio compat, analog sink) | **Tested — PASS** | `32728 Hz -> 44100 Hz`, 2ch, 1024 frames |
| **SDL3** | `3.4.22` | **Tested — PASS** | Bundled in `v0.5.0` release tarball |
| **GCC / Clang / CMake / Ninja** | GCC `16.2.1`, Clang `23.1.7`, CMake `4.5.1`, Ninja `1.13.2` | **Tested — PASS** | Release build clean (0 errors) |
| **llvmpipe (CPU Vulkan)** | Mesa `26.3.2` (LLVM `23.1.7`) | **Enumerated** | Visible as `GPU1` in `vulkaninfo` |

## Not Tested on Hardware
| Component | Status |
|---|---|
| Native Wayland (`SDL_VIDEODRIVER=wayland`) | **Untested** |
| AMD RADV GPUs | **Untested** |
| NVIDIA proprietary drivers | **Untested** |
| Intel Arc / Xe GPUs | **Untested** |
| Pure ALSA (without PipeWire/PulseAudio) | **Untested** |
| Physical gamepads (Xbox, DualSense, Switch Pro, 8BitDo) | **Untested** (none connected) |
| Steam Deck / SteamOS / Fedora / Ubuntu desktop GPUs | **Untested** |
| External Vulkan layers (`VK_LAYER_LSFGVK_frame_generation_x86`, gamescope) | **Untested** (present on host) |

## Why XWayland Is Used
SDL3 prefers Wayland only if the compositor offers the `fifo-v1` protocol; otherwise it falls back to XWayland for GPU performance (`SDL_waylandvideo.c`, SDL 3.4.22). To try native Wayland explicitly: `SDL_VIDEO_DRIVER=wayland ./build-app/mh4u-linux`. Check the log's `video driver:` line to confirm which backend was used.
