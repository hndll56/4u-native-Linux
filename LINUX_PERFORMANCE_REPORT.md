# Linux Performance Report (Real Hardware + Synthetic)

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)  
**Hardware:** Arch Linux rolling, Intel N100 (4C/4T, 7.5 GiB RAM), Intel Alder Lake-N UHD Graphics (`Mesa 26.3.2-arch3.2`), Vulkan `1.4.363`.

## Real MH4U + Heavenfall Measurements (Boot / Init Only)
| Metric | Value | Source |
|---|---|---|
| 240-frame boot (`parity` build, `renderer_thread=true`, dummy audio) | **242 screen updates in 4058.3 ms (~59.6 FPS)** | Live run log |
| Pipeline cache load & worker compile | **397 keys + 4895 KiB loaded; 395 built in 86 ms (0 failed, 0 stalls)** | Live run log |
| Pipeline cache save at exit | **397 keys, 4895 KiB in 34 ms** | Live run log |
| Resident memory (renderer init) | **275 MB RSS** (own 148 MB, files 127 MB); GPU allocator 140 MB in 6 blocks | Live run log |
| Texture decode (1024x1024 fmt 11) | **8.996 ms** (single cold decode) | Live run log |
| Prior user 46.8s session (PipeWire, `2x` 800x480, shadows off) | **2800 screen updates in 46805.9 ms (~59.8 FPS)** | `~/.local/state/mh4u-linux-unofficial/mh4u-linux.log` |

## Blocked Gameplay Benchmarks
Village, hunting areas, combat, monster encounters, area transitions, 1% low FPS, VRAM peak, and input latency during active gameplay are **BLOCKED** (requires interactive human gameplay session).

## CPU Post-Processing Benchmarks (from `docs/LINUX_PERFORMANCE_REPORT.md`)
Measured on Xeon 2.10 GHz (1 core, GCC 13 `-O3`, synthetic images, ms/frame):
| Size | FXAA Balanced (smooth: before → after) | FXAA Balanced (noise: before → after) |
|---|---|---|
| `400x240` | `0.86` → **`0.26 ms`** | `11.3` → **`10.2 ms`** |
| `800x480` | `3.67` → **`1.24 ms`** | `45.8` → **`41.2 ms`** |
| `1600x960` | `15.1` → **`5.25 ms`** | `184` → **`166 ms`** |

## Key Bottlenecks
1. CPU readback + `SDL_UpdateTexture` round-trip per frame (no zero-copy Vulkan swapchain present).
2. CPU-side FXAA and Lanczos on the window thread (can exceed 16.7 ms at `4x`).
3. Cold texture decoding spikes (e.g., ~9 ms for a 1024x1024 texture).
