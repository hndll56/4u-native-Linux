# Linux Vulkan Renderer & Presentation Audit

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)  
**Hardware:** Intel Alder Lake-N UHD Graphics (`0x8086:0x46d1`), Mesa `26.3.2-arch3.2`, Vulkan `1.4.363`.

## Current Architecture
1. **3D Rendering (`mh4n/native/src/gpu/native/` + `gpu/backend/core/`):**
   - Uses `plume` + `VMA` + `volk` directly on Vulkan.
   - `MH4N_VULKAN_DEVICE` allows explicit GPU selection (`app_native/linux/vulkan_devices.cpp` enumerates physical devices via `libvulkan.so.1`).
   - Runs on a dedicated renderer thread by default (`renderer_thread = true` in `core/settings.h`).
   - Runtime defaults set by `SetRuntimeDefaults()`: `MH4U_PACE=vblank`, `MH4U_LIMITER_SLEEP=1`, `MH4N_RENDER_QUEUE_SWAPS=1`, `MH4U_JOB_POLL_US=200`, `MH4N_IO_LATENCY_SCALE=25`, `MH4N_RING_MEMORY=host`.
2. **Pipeline Cache & Compilation:**
   - Disk cache stored under `<user>/cache/pipelines/driver-8086-46d1-*.bin`.
   - Real boot log: **397 keys + 4895 KiB cache loaded**, 395 compiled on 1 worker thread in **86 ms** (`0 failed`, `0` renderer-thread stalls).
3. **Screen Presentation (`mh4n/native/src/display_mem/` + `app_native/linux/graphics_pipeline.cpp`):**
   - `NativeGpu` reports: `the top screen's picture is drawn upright: the device shares no images (transfer formats 0 -> 2)`.
   - On Linux desktop, images are read back to CPU RGBA8 buffers, optionally processed on the window thread (resampling, FXAA, colour filter, vignette), uploaded with `SDL_UpdateTexture`, and presented by SDL3's `opengl` renderer.
4. **Swapchain (`mh4n/native/src/swapchain/vk_swapchain.cpp`):**
   - Separate Vulkan swapchain code exists (used by Android/headless paths); the Linux launcher does **not** bind an `SDL_Vulkan_CreateSurface` to it yet.

## Limitations & Bottlenecks
- **CPU round-trip per frame:** GPU → host readback → CPU post-processing → `SDL_UpdateTexture` → OpenGL present. High cost at `1600x960` (`4x`) with FXAA on CPU.
- **No GPU-native post-processing:** FSR 1, SGSR 1, HDR, and GPU FXAA cannot run efficiently on the current SDL3 Renderer 3 path.
- **XWayland default:** Under `niri`, SDL3 chose `video driver: x11` instead of native `wayland`.

## Feasibility of GPU-Native Presentation
Recommended incremental path (without rewriting `mh4n::gpu::native`):
1. Create the SDL3 window with `SDL_WINDOW_VULKAN` and attach `VkSurfaceKHR` via `SDL_Vulkan_CreateSurface` (supports both native Wayland and X11).
2. Present `mh4n::gpu::native`'s top-screen `VkImage` directly into `mh4n::swapchain::VkSwapchain` (zero CPU readback).
3. Move FXAA, sharp-bilinear/Lanczos, colour filter, vignette, and Dear ImGui (`imgui_impl_vulkan`) onto the same Vulkan command buffer.
4. Add FSR 1 / SGSR 1 compute/fragment passes once presentation is GPU-native.
