# Monster Hunter 4 Ultimate — Real Gameplay Test Report (Linux)

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)  
**Hardware:** Intel N100 (4C/4T, 7.5 GiB RAM), Intel Alder Lake-N UHD Graphics (`Mesa 26.3.2-arch3.2`), Arch Linux, `niri` Wayland (SDL `x11`/XWayland).

> **Honesty rule:** No interactive combat/village gameplay was driven in this automated agent session. Only real-dump boot, initialization, rendering, and a prior user session log are reported as verified. Everything requiring interactive play is explicitly marked **BLOCKED**.

## Test Results Matrix
| Test ID | Scenario | Status | Evidence / Result |
|---|---|---|---|
| G-01 | Game file discovery & profile loading (`heavenfall` + `monster-hunter-4-ultimate`) | **PASS** | Both prepared profiles present under `~/.local/share/mh4u-linux-unofficial/profiles/` |
| G-02 | Real MH4U + Heavenfall Beta boot (240 frames, `native-display`, `SDL_AUDIO_DRIVER=dummy`) | **PASS (with exit bug)** | `screen updates 242`, `game time: 4058.3 ms` (~59.6 FPS), screenshot saved (`942x1145`, 40 KB: `scratch/parity_real_boot.png`) |
| G-03 | Vulkan init, shader & pipeline disk cache | **PASS** | Loaded 397 keys + 4895 KiB `driver-8086-46d1-dcd06d0130066836.bin`; 395 compiled on worker in 86 ms (0 failed, 0 renderer-thread waits) |
| G-04 | Heavenfall LayeredFS & code mod loading | **PASS** | Prior user log: `1007 files replaced, 987 created` (update RomFS), `1007 files replaced, 6 created` (base RomFS), `code mod's 1 packs match` |
| G-05 | `mh4u.ini` game options applied by hooks | **PASS** | `fps=60`, `steady=on`, `widescreen=16:10` (1.6000), `motion_blur=off`, `radial_blur=off`, `grass=off` confirmed in runtime log |
| G-06 | Real audio init (PipeWire) | **PASS** | Prior user log: `SDL audio (pipewire): 32728 Hz on 44100 Hz, 2 channels, 1024 frames/block` |
| G-07 | Shadows off toggle in renderer | **PASS** | Prior user log: `shadows off: the 128x128 shadow map at 18154f00 cleared; draws into the shadow maps are left out` |
| G-08 | Clean process exit after real MH4U + Heavenfall | **FAIL (BUG-01)** | Printed `runtime stopped, status 0, screen updates 242` and `shut down cleanly`, then hung at exit until killed at 120s |
| G-09 | Direct CLI launch with `profiles/heavenfall/code/mh4u_code_native.so` | **FAIL (Usability)** | CRC32 mismatch (`9BA89769` vs `8D83DD36`); active Heavenfall library is inside `heavenfall/builds/ea017ee981db97c0/` |
| G-10 | Extended user boot session (46.8s, 2,800 screen updates) | **PASS (with SVC error)** | Exited cleanly in user log; logged `[Error] Kernel.SVC: unimplemented svc 0x94 at 0x011611D8` |
| G-11 | Village loading, NPCs, shops, exploration | **BLOCKED** | Requires interactive human gameplay |
| G-12 | Hunting quest & combat (attacks, dodge, monsters, hit detection) | **BLOCKED** | Requires interactive human gameplay |
| G-13 | Inventory, item box, equipment changes | **BLOCKED** | Requires interactive human gameplay |
| G-14 | Save create/modify/restart/persist verification | **BLOCKED** | Requires interactive human gameplay (never mutating user's real saves unprompted) |
| G-15 | Extended stability test (30+ min gameplay) | **BLOCKED** | Requires interactive human gameplay |
| G-16 | Physical gamepad/controller gameplay | **BLOCKED** | No controller attached (`PickPad: no controller found`) |

## Screenshots & Logs
- **Real boot screenshot (`parity_real_boot.png`, 40 KB, `942x1145`):** `/home/archandall/.gemini/antigravity/brain/69e03b69-6203-4cb7-b62c-b442a85e2f6e/scratch/parity_real_boot.png`
- **Runtime log:** `~/.local/state/mh4u-linux-unofficial/mh4u-linux.log`
