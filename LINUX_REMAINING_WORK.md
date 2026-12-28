# Linux Port — Prioritized Remaining Work

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)

## P0 — Critical / Stability
1. **Fix post-shutdown exit hang (BUG-01):** Investigate why `mh4u-linux` stayed alive after printing `shut down cleanly` on a real MH4U + Heavenfall run (check static destructors, `dlclose` order of `mh4u_code_native.so`, SDL3/Vulkan teardown, and `pthread` join).
2. **Interactive real gameplay verification (G-11 to G-16):** Play through village, quest combat, equipment/item box, save/reload persistence, physical controller, and a 30+ minute stability session.

## P1 — Correctness & Linux Experience
3. **Investigate `unimplemented svc 0x94 at 0x011611D8` (BUG-03):** Confirm whether this SVC is called by Heavenfall or base MH4U and implement/stub safely if needed.
4. **Native Wayland video driver default (BUG-02):** Test and enable `SDL_VIDEODRIVER=wayland` (with fallback to `x11`) so `niri`/Sway/Hyprland/GNOME/KDE run without XWayland overhead.
5. **Direct CLI profile library hint:** When `--code` mismatches inside `profiles/<id>/code/` while a verified Heavenfall build exists under `heavenfall/builds/`, log the exact matching path.
6. **Install `pytest` in CI / dev docs** and run `mh4n/tools/tests` + re-evaluate the 8 failing `mh4n/native` tests (`gpu_sampling`, `rooms`, `gpu_tev` in particular).

## P2 — Performance & GPU-Native Rendering
7. **Zero-copy Vulkan swapchain presentation:** Bind `SDL_Vulkan_CreateSurface` to `mh4n::swapchain::VkSwapchain` to remove CPU readback + `SDL_UpdateTexture`.
8. **GPU-native post-processing:** Move FXAA, sharp-bilinear/Lanczos, colour filter, and vignette to Vulkan shaders; add **FSR 1 / SGSR 1** and **sharpness**.
9. **Compare `MH4N_RING_MEMORY=host` vs `device`** on Intel N100 and discrete AMD/NVIDIA GPUs.

## P3 — Feature Parity
10. Remaining PC binds (help, item shortcuts, town actions, circle-pad/C-stick keys), named control profiles, gyro, button icons.
11. Custom save folder / emulator save discovery / per-profile user folders.
12. Launcher UI for HD texture packs, DLC management, shader cache clear, HDR, and multiplayer rooms.
