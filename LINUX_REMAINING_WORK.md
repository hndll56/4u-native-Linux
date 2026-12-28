# Linux Port — Prioritized Remaining Work

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)

## P0 — Critical / Stability
1. **Verify BUG-01 fix on real hardware:** Confirm quitting from both the game and launcher leaves no lingering process (fixed in `DecodePool` destructor).
2. **Interactive real gameplay verification (G-11 to G-16):** Play through village, quest combat, equipment/item box, save/reload persistence, physical controller, and a 30+ minute stability session.

## P1 — Correctness & Linux Experience
3. **Verify BUG-03 fix on real hardware:** Confirm Heavenfall logs no `unimplemented svc 0x94` error line.
4. **Native Wayland video driver:** Test `SDL_VIDEO_DRIVER=wayland` (SDL3 falls back to XWayland without `fifo-v1`).
5. **One-shot detached threads audit:** Check exit safety for one-shot detached threads (monster/weapon names, texture memory reserve).
6. **Install `pytest` in CI / dev docs** and run `mh4n/tools/tests` + run the 20 Vulkan runtime test binaries on a real Vulkan driver.

## P2 — Performance & GPU-Native Rendering
7. **Zero-copy Vulkan swapchain presentation:** Bind `SDL_Vulkan_CreateSurface` to `mh4n::swapchain::VkSwapchain` to remove CPU readback + `SDL_UpdateTexture`.
8. **GPU-native post-processing:** Move FXAA, sharp-bilinear/Lanczos, colour filter, and vignette to Vulkan shaders; add **FSR 1 / SGSR 1** and **sharpness**.
9. **Compare `MH4N_RING_MEMORY=host` vs `device`** on Intel N100 and discrete AMD/NVIDIA GPUs.

## P3 — Feature Parity
10. Remaining PC binds (help, item shortcuts, town actions, circle-pad/C-stick keys), named control profiles, gyro, button icons.
11. Custom save folder / emulator save discovery / per-profile user folders.
12. Launcher UI for HD texture packs, DLC management, shader cache clear, HDR, and multiplayer rooms.
