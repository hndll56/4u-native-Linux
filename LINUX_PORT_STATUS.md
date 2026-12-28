# Linux port status (unofficial, modified version of upstream 1.2.1; see ADDITIONAL-TERMS)

## Launcher redesign (single game)
Dashboard / Settings / About with a two-file setup wizard; see docs/LINUX_LAUNCHER.md. Tested on Xvfb with a synthetic
installation: ready dashboard, Launch click, core tests (invalid/missing files, failed setup keeps the old install).
Not tested: a successful preparation from real CIAs, real hardware, Wayland. The text below predates this change.


Test machine: Ubuntu 24.04 x86-64 container, GCC 13.3, 1 core, about 3 GB RAM, no GPU. X11 = Xvfb, Wayland =
headless Weston, Vulkan = lavapipe (software), audio = SDL dummy. No desktop, hardware or game dump.

## Phase 3: desktop application with profiles, preparation and settings. NO REAL GAME HAS BEEN RUN.

| Category | Items |
|---|---|
| Implemented and compiled | profile list, Add game, Settings, game menu; settings and profiles; source detection; preparation with progress, cancel, recovery; layouts; key rebinding; stick deadzones |
| Unit tested (mh4u-linux-core-test) | XDG paths, settings round trip and bad values, duplicate keys, deadzone, layouts, profiles, launch arguments, invalid sources, Unicode and spaces, cancel, failure, interrupted-run cleanup, permission error (run unprivileged; skipped as root) |
| Integration tested (mh4u-linux-test) | runtime start/stop twice, both screens, input and touch, virtual gamepad, audio sink opens |
| Synthetic validated by clicking through the UI (X11) | launch a saved profile, game menu, exit, launch again, settings, rebind a key, quit; synthetic dumps through real PrepareGameFolder and build_game.py up to its version check |
| Stand-in only | a successful preparation (fake recompiler script) |
| Real game not tested | preparation, recompile, launch, gameplay, saves, performance |
| Hardware not tested | GPU, sound output, controller, real Wayland/X11 desktop, HiDPI |
| Not tested | folder dialog with a portal or zenity, Windows and Android builds, Clang, Zig download, sanitizers |
| Deferred | profile removal, DLC/mods, save import/export, controller remapping, pause, packaging |
| Blocked | real-game validation: needs the player's dump and hardware |

## Preparation audit
PrepareGameFolder is reused unchanged. It does no version check, deletes romfs.bin/update_romfs.bin in its target and
writes non-atomically, so it only gets a new staging folder. See docs/LINUX_GAME_PREPARATION.md.

## Runtime interfaces (audit)
| Concern | Interface used |
|---|---|
| Start | mh4n::ParseOptions("runner") + Runtime::Boot (blocking, own thread) |
| Game folder / code | PROGRAM (folder or ELF), --code; the runtime does the dlopen |
| Attach | MH4N_REGISTER(BootStep, Phase::Started) |
| Screens | present::ScreenSink (RGBA8 pixels, shared_ptr, not copied by the sink), GPUs native-display / null-display |
| Input | input_live::LiveInput::Set / SetTouch; app::InputMapper, app::MakeSdlGamepads |
| Audio | --audio sdl (app/audio/sdl_sink.cpp) |
| Stop | Runtime::RequestExit, posted to the scheduler thread with Kernel::Post |
| Threads | SDL events and drawing on main; runtime on a second thread; one mutex for the latest pictures |

New: linux_session (lifecycle, ScreenSink), linux_events (SDL3 to App::InputEvent), linux_layout.
Upstream's mh4u-native target is a stub (--help and --version only).

## Known limitations
- Screens take the CPU path (SDL_UpdateTexture).
- Exit game waits on the window thread for the runtime to stop; a runtime that does not answer would freeze the window.
- The game is not paused while the menu is open.

## Runtime tests (89): 81 passed in the last full run (lavapipe)
No upstream build was run for comparison. The native sources differ from upstream only in vkprobe (report and test),
so these failures are inferred, not shown, to be upstream's. Only Release was built.

| Test | Cause (from reading source) |
|---|---|
| gpu_gx_test (2 cases) | Stale test: DMA engine writes zeros for unmapped source on purpose; test expects no write. Second (bounds) case appears to be the same |
| gpu_queue_test (1) | Stale test: guest pointer is now forwarded on purpose; test expects it withheld |
| input_live_test (2) | Stale test (likely): quick taps are now held for some game frames |
| gpu_compose_test (2) | Stale test: layout now uses UniformBufferDynamic |
| gpu_pipeline_test (1) | Likely lavapipe limitation: cache blobs of 32 bytes or less are not written (size not measured) |
| gpu_sampling_test (7) | Unknown (2 level-of-detail/filter cases, 5 native draw cases) |
| rooms_test | Unknown, intermittent (failed 5 of 6 repeat runs) |
| gpu_tev_test | Did not finish: SIGKILL after 190 s with 2 errors printed. Out of memory is a guess |

Fixed (compile error): vkprobe report and test lacked clip_distance, driver_version, driver_info.

## Files changed (against upstream)
- app_native/CMakeLists.txt, app_native/linux/** (new)
- mh4n/tools/build_game.py, mh4n/tools/tests/{test_linux_library.py,make_linux_screen_program.py}
- mh4n/native/src/vkprobe/rhi_report.cpp, mh4n/native/tests/vkprobe_test.cpp
- docs/LINUX_{APPLICATION,GAME_PREPARATION,CONFIGURATION}.md, LINUX_PORT_STATUS.md

## Build and test (from the repo root)
    cmake -S app_native -B build-app -G Ninja -DCMAKE_BUILD_TYPE=Release -DMH4N_DIR=$PWD/mh4n -DCMAKE_PREFIX_PATH=<SDL3 >= 3.4.18>
    cmake --build build-app --target mh4u-linux mh4u-linux-test mh4u-linux-core-test
    ./build-app/mh4u-linux-core-test
    SDL_AUDIO_DRIVER=dummy ./build-app/mh4u-linux-test native-display
    python3 mh4n/tools/tests/test_linux_library.py
    ./build-app/mh4u-linux

Synthetic profile: run make_linux_screen_program.py /tmp/scr, then Add existing with /tmp/scr/game and
/tmp/scr/src/linux/mh4u_code_native.so.

## Next
1. A real dump: Add game, Prepare, Launch; send preparation.log and mh4u-linux.log (no game files)
2. Fix what that shows
3. Sanitizer run; remaining runtime test failures; presentation (Vulkan vs GL FD interop); packaging

## Heavenfall integration and hardening (2026-12-27)
See docs/LINUX_CHANGES.md (changes, test results, open problems) and docs/HEAVENFALL_LINUX.md. No game files used.

## Comprehensive Audit & Real-Hardware Boot Validation (2026-12-28, `parity` branch)
Audited on Arch Linux (Intel N100 / Mesa 26.3.2 / `niri` Wayland + XWayland / PipeWire 1.6.12 / SDL3 3.4.22).
Real MH4U + Heavenfall Beta booted cleanly (`242` screen updates in `4058.3 ms`, ~59.6 FPS; pipeline cache 397 keys + 4895 KiB loaded, 0 failed), and prior user session ran `46.8 s` (`2800` updates) with PipeWire audio.
Open issues found: **post-shutdown exit hang (BUG-01)**, SDL3 selecting `x11` over native `wayland` (BUG-02), and `unimplemented svc 0x94 at 0x011611D8` (BUG-03). Interactive village/combat/save-persistence gameplay remains **BLOCKED** pending human play-testing.
Full reports: `LINUX_PORT_AUDIT.md`, `LINUX_TEST_RESULTS.md`, `LINUX_GAMEPLAY_TEST_REPORT.md`, `LINUX_FEATURE_PARITY.md`, `LINUX_VULKAN_AUDIT.md`, `LINUX_PERFORMANCE_REPORT.md`, `LINUX_COMPATIBILITY.md`, `LINUX_REMAINING_WORK.md`.

## Fixes Merged to `main` (2026-12-28, `linux-port-fixes.patch`)
- **BUG-01 (exit hang):** `DecodePool` destructor now stops and joins worker threads (`mh4n/native/src/gpu/texture/decode.cpp`, `tests/gpu_decode_exit_test.cpp`).
- **BUG-03 (SVC 0x93/0x94):** Luma3DS instruction-cache invalidations accepted as no-ops (`mh4n/native/src/kernel/svc.cpp`, `tests/svc_test.cpp`).
- **CLI library selection:** `ProfileOfLibrary()` ensures direct CLI launches choose the verified Heavenfall build (`core/heavenfall_install.{h,cpp}`, `linux_main.cpp`).
- **Room kick/ban/close race:** switched to `enet_peer_disconnect_later` (`mh4n/native/src/net/room_server.cpp`).
- **Outdated tests updated:** `gpu_gx_test.cpp`, `gpu_queue_test.cpp`, `input_live_test.cpp`.
- Details: `LINUX_IMPLEMENTATION_LOG.md`.

## Parity work (2026-12-28)
See docs/LINUX_FEATURE_PARITY_MASTERPLAN.md and docs/LINUX_PERFORMANCE_REPORT.md.
- Added: game options (mh4u.ini), colour and vignette, low-end presets, GPU choice, controller remap and test,
  mouse settings, mouse-button binding, Saves tab; faster FXAA.
- Passed headless: mh4u-linux-core-test, mh4u-linux-test native-display, a direct run with the synthetic program in
  which the runtime read the written mh4u.ini.
- Not tested: a real game, a GPU, a controller, Wayland/X11, clicking through the new controls.
- Not done: FSR 1, SGSR 1, HDR, frame generation, PC-only binds, control profiles, custom save folder.
- Windows and Android sources are unchanged; neither was built.
