# Windows vs Linux Feature Parity Matrix

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)  
**Legend:** `FULLY IMPLEMENTED AND TESTED` · `IMPLEMENTED BUT NOT TESTED` · `PARTIALLY IMPLEMENTED` · `UI ONLY` · `STUB` · `NOT IMPLEMENTED` · `NOT APPLICABLE`

## Graphics Settings
| Feature | Status | Source / Evidence |
|---|---|---|
| Internal resolution (`1x`–`4x` `--scale N`) | **FULLY IMPLEMENTED AND TESTED** | `core/launch.cpp`, user log confirmed `2x (800x480)` |
| Window / fullscreen / borderless modes | **IMPLEMENTED BUT NOT TESTED** | `linux_main.cpp` (`ApplyDisplayMode`, `SDL_GetClosestFullscreenDisplayMode`) |
| 3D resolution scaling (fractional `0.2x`–`1.0x`) | **PARTIALLY IMPLEMENTED** | CPU resample in `graphics_pipeline.cpp` (above `1x` uses fixed launch `--scale`) |
| VSync | **IMPLEMENTED BUT NOT TESTED** | `SDL_SetRenderVSync` in `linux_main.cpp` |
| Frame limiter & game FPS cap (`mh4u.ini`) | **IMPLEMENTED BUT NOT TESTED** | `core/game_options.cpp`, log confirmed `frame-rate cap 60` |
| FXAA (CPU, optimized single-pass luma) | **FULLY IMPLEMENTED AND TESTED** | `graphics_pipeline.cpp`, `mh4u-linux-core-test` |
| Upscale filters (`nearest`, `linear`, `sharp-bilinear`, `lanczos`) | **FULLY IMPLEMENTED AND TESTED** | `graphics_pipeline.cpp`, unit tested |
| Colour filter (7 controls, 3 slots) & vignette | **PARTIALLY IMPLEMENTED** | `graphics_pipeline.cpp`, `colour_filter.h`, `vignette.cpp` (slots untested) |
| Game-side filters (`bloom`, `motion_blur`, `dof`, `radial_blur`, `haze`, `dither`, `effects`, `grass`, `stereo_3d`) | **FULLY IMPLEMENTED AND TESTED** | `core/game_options.cpp`, confirmed applied in runtime log |
| Shadows & Mipmaps toggles | **FULLY IMPLEMENTED AND TESTED** | `SetShadows`/`SetMipmaps`, confirmed in runtime log |
| Low-end & Toaster presets | **FULLY IMPLEMENTED AND TESTED** | `core/settings.cpp`, `mh4u-linux-core-test` |
| Aspect ratio (`original`, `4:3`, `16:9`, `16:10`, `21:9`, `stretch`, `custom`) | **FULLY IMPLEMENTED AND TESTED** | `linux_layout.h`, unit tested + log `1.6000` |
| Single-screen mode (`MH4U_SINGLE_SCREEN` fix) | **FULLY IMPLEMENTED AND TESTED** | `core/heavenfall.cpp`, regression test in `mh4u-linux-core-test` |
| Dual-screen rendering | **NOT APPLICABLE** (by design) | Linux port intentionally renders top screen only (`single-screen-fix`) |
| GPU selection (`MH4N_VULKAN_DEVICE`) | **IMPLEMENTED BUT NOT TESTED** | `vulkan_devices.cpp`, `linux_main.cpp` (single GPU on test host) |
| Pipeline disk cache & background workers | **FULLY IMPLEMENTED AND TESTED** | Real log: 397 keys + 4895 KiB loaded, 0 stalls |
| FSR 1 / SGSR 1 / sharpness | **NOT IMPLEMENTED** | Requires GPU shader pass |
| HDR | **NOT IMPLEMENTED** | Not wired on Linux |
| Frame generation | **NOT IMPLEMENTED** | Not wired on Linux (`VK_LAYER_LSFGVK` exists externally on host) |

## Keyboard, Mouse & Controller
| Feature | Status | Source / Evidence |
|---|---|---|
| Keyboard/mouse rebind (14 buttons, multi-bind, duplicate warning) | **IMPLEMENTED BUT NOT TESTED** | `core/settings.cpp`, `linux_ui.cpp` (unit tested, manual capture untested) |
| Mouse sensitivity, vertical speed, deadzone, invert X/Y, mode | **IMPLEMENTED BUT NOT TESTED** | `core/settings.h`, `linux_main.cpp` |
| Controller button remap/off, swap sticks/triggers, invert camera, deadzones | **IMPLEMENTED BUT NOT TESTED** | `linux_events.h`, unit tested (no hardware pad) |
| Controller live test readout | **IMPLEMENTED BUT NOT TESTED** | `linux_ui.cpp` (no hardware pad) |
| PC-only binds (help, item shortcuts, town actions), circle-pad/C-stick keys | **NOT IMPLEMENTED** | Missing in `kBindings` |
| Named control profiles, gyro, button icons | **NOT IMPLEMENTED** | Missing |

## Save Management & Other Systems
| Feature | Status | Source / Evidence |
|---|---|---|
| Save backup, list, restore, export, import (atomic, symlink-safe) | **FULLY IMPLEMENTED AND TESTED** | `core/saves.cpp`, `mh4u-linux-core-test` |
| Custom save folder / emulator save detection / per-profile user dir | **NOT IMPLEMENTED** | Uses shared `<XDG_DATA_HOME>/user` |
| Heavenfall mod manager, auto-install, venv, journaled `load_order.txt` | **FULLY IMPLEMENTED AND TESTED** | `core/heavenfall*.cpp`, real LayeredFS load confirmed |
| Rebuild Code Library (`--mods` + backups) | **FULLY IMPLEMENTED AND TESTED** | `core/preparation.cpp` |
| Audio (PipeWire/PulseAudio/ALSA via SDL3) | **FULLY IMPLEMENTED AND TESTED** | Real log confirmed PipeWire `32728->44100 Hz` |
| Texture packs / HD textures | **PARTIALLY IMPLEMENTED** | Runtime supports `<user>/load/textures`, no launcher UI |
| DLC management UI | **NOT IMPLEMENTED** | Runtime logs `DLC titles: none` |
| Multiplayer / rooms UI | **NOT IMPLEMENTED** | Runtime has `net/` but no Linux launcher UI |
| Diagnostics & logging | **FULLY IMPLEMENTED AND TESTED** | `linux_ui.cpp`, `~/.local/state/mh4u-linux-unofficial/mh4u-linux.log` |

## Additional Source Checks (2026-12-28)
- Controller hot-plug events are handled in `app_native/linux/linux_events.h` (not yet tested with a physical controller).
- Vibration and gyroscope: no implementation in the Linux port.
