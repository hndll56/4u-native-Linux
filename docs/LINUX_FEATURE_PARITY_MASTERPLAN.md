# Linux feature parity masterplan (updated 2026-12-28)

"Unit" = automated headless test. "E2E" = the built app run with the synthetic two-screen program (no game, no GPU,
dummy video driver). **Nothing has been verified in the real game.** Android-only features are out of scope.

## Graphics
| Feature | Linux | Backend | Test |
|---|---|---|---|
| Internal resolution, VSync, window modes, shadows, mipmaps | Implemented before this work | launch.cpp, linux_main.cpp | Partly unit |
| Upscale nearest / smooth / sharp / lanczos, FXAA | Implemented (CPU) | graphics_pipeline.cpp | Unit |
| Colour (7 controls), 3 colour slots, vignette | Added | colour_filter.h, vignette.cpp | Unit (slots: none) |
| Game frame rate, steady, widescreen, HUD edges/anchor/size, FOV | Added (next game start) | core/game_options.cpp, port/src/hooks.cpp | Unit + E2E: file written and read; effect in game untested |
| Game AA, bloom, motion blur, depth of field, radial blur, haze, dither, effects, grass, second 3D pass | Added (next game start) | same | same |
| Low-end and Toaster presets | Added (not Brick) | core/settings.cpp | Unit |
| GPU selection | Added | MH4N_VULKAN_DEVICE | Untested (no GPU) |
| Stats: FPS, longest frame, memory | Partial (no CPU/GPU load, temperature, size) | linux_main.cpp | Untested |
| FSR 1, SGSR 1, sharpness | **Missing** (OpenGL ES shaders; need a GPU pass) | - | - |
| HDR | **Missing** | - | - |
| Frame generation | **Missing** | - | - |
| Text outline, texture packs, shader cache clear | **Missing** | - | - |

## Keyboard, mouse, controller
| Feature | Linux | Test |
|---|---|---|
| Rebind 14 buttons with key, mouse button or wheel; several per button; duplicate warning | Added/extended | Unit (names, duplicates); capture by hand untested |
| Mouse sensitivity, up/down speed, dead zone, invert X/Y, input mode | Added (runtime's App::Config) | Settings round trip only |
| Controller button remap or off, swap sticks/triggers, invert camera, dead zones, reset | Added | Unit |
| Controller test readout (buttons, sticks, triggers, dead zone) | Added (first pad) | Untested (no pad) |
| PC-only binds (help, item shortcuts, town actions), circle pad / C-stick key rebinding | **Missing** | - |
| Named control profiles, gyro, button icons | **Missing** | - |

## Saves (Settings > Saves, shared user folder)
| Feature | Linux | Test |
|---|---|---|
| Back up, list, restore, export, import with confirmation and automatic backup | Added | Unit |
| Size checks, symlink refusal, rename swap, recovery after interruption | Added | Unit |
| Custom save folder, emulator save detection, per-profile user folders | **Missing** | - |

## Remaining work
1. Play-test the table above on real hardware. 2. FSR 1 / SGSR 1 / FXAA as GPU passes. 3. HDR, frame generation.
4. Remaining binds and profiles. 5. Vulkan renderer profiling with a real scene and validation layers.

A row is complete only once it survives a restart and has been seen working in the real game.
