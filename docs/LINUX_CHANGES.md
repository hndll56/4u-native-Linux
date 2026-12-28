# Linux changes, 2026-12-27

Base: branch `heavenfall`, commit 6f3ace8.

## Changes
| Area | Change |
|---|---|
| Game compatibility | `mh4n/tools/check_game.py` checks region, version and executable SHA-1 before preparation, rebuild and Heavenfall install. |
| Build cache | All code files of all code mods are fingerprinted (BPS was missing); launch detects changes in other mods. |
| Installer | Journaled activation with recovery, mandatory backups, checked filesystem operations, no removal of the library in use. |
| Rebuild Code Library | Library and id are replaced as a pair, with backup and recovery. |
| Dependencies | Private venv (`core/python_env.cpp`). |
| Runtime | Merge of Heavenfall-Ports-recomp's `mh4n/` changes (docs/HEAVENFALL_LINUX.md). |

## Build (Arch Linux)
    sudo pacman -S --needed base-devel cmake ninja clang python git sdl3 vulkan-headers vulkan-icd-loader
    cmake -S app_native -B build-app -G Ninja -DCMAKE_BUILD_TYPE=Release -DMH4N_DIR="$PWD/mh4n"
    cmake --build build-app
    ./build-app/mh4u-linux

SDL3 3.4.18 or newer is required. The game code library is compiled by the launcher from your dumps.

## Tests
    ./build-app/mh4u-linux-core-test
    SDL_AUDIO_DRIVER=dummy ./build-app/mh4u-linux-test native-display
    ./build-app/mh4u-heavenfall-install-test "$(mktemp -d)"     # needs zstandard in the system Python
    ./build-app/mh4u-heavenfall-repo-test "$(mktemp -d)"        # network
    ./build-app/mh4u-python-env-test "$(mktemp -d)" <Heavenfall>/requirements.txt   # network
    python3 -m pytest mh4n/tools/tests
    cmake -S mh4n/native -B build-rt -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build-rt
    ctest --test-dir build-rt

Results on Ubuntu 24.04, GCC 13, SDL 3.4.22, Mesa software Vulkan installed, no GPU:

| Test | Result |
|---|---|
| Application build | passed |
| core, Heavenfall install, Heavenfall repo (v0.5.0), python env | passed |
| session, native-display | passed |
| mh4n/tools/tests | 137 passed, 1 skipped |
| runtime ctest (97) | 89 passed, 8 failed |

Failed: gpu_compose, gpu_gx, gpu_pipeline, gpu_queue, gpu_sampling, gpu_tev (killed), input_live, rooms. The same
names are listed as failing before this work in LINUX_PORT_STATUS.md. The baseline was not run again and cases were
not compared, so a new failure inside these tests is not ruled out.

The failed-write test limits the file size (RLIMIT_FSIZE); no disk was actually filled.

## Compatibility status
| Item | Status |
|---|---|
| USA v1.3.0, EUR v1.1.0 updates | accepted by the checker; synthetic data only |
| Other versions and regions | refused |
| Heavenfall v0.5.0 | source download verified; real mod build not run |
| Gameplay | **not tested** |

## Open problems
1. No run with real dumps: preparation, Heavenfall CLI, modded compile, gameplay.
2. No real GPU, controller or manual UI test.
3. The merged runtime diff was not reviewed line by line.
4. The 8 failing runtime tests.
5. The rebuild of the game's own library has no real crash test (the recovery is tested on a constructed state).
6. When Heavenfall is outdated, launch falls back to the game's own library; code mods changed since that library was
   built still need "Rebuild Code Library".
7. Android and Windows were not built.

## Upgrade notes
Existing Heavenfall installations are rebuilt. Rebuild the game's code library too: the runtime changed.

## Single screen only, resolution settings
- Fixed: with Heavenfall active the launcher also turned the port's own single screen on (MH4U_SINGLE_SCREEN=1), so
  menus were moved twice. It is now "off" with the mod and "1" without it (regression test in linux_core_test).
- The Linux app shows the top screen only: screen layout choice and F9 removed, the bottom picture is not uploaded or
  drawn (the runtime still renders it). Heavenfall is always built with single screen.
- "Screen Resolution" (window / full screen size) and "Internal Resolution" (--scale 1x-4x, applied at game start) are
  separate settings, in the launcher and in Settings.

## 3D resolution, FPS counter and settings audit (2026-12-28)

- "Internal resolution" is now "3D resolution", a 0-100 % slider: 1x (400x240) to 4.5x (1800x1080) in eighths.
- The fraction reaches the renderer (`--scale 2.5`); before, it was rounded up to 3x.
- FPS counts distinct game pictures (capped by the game's frame counter), not window presents. "worst" is the longest
  gap between two pictures in the last 0.5 s.
- The window no longer redraws an unchanged picture (10 Hz at least, for the overlay).
- `sharp-bilinear` uses SDL_SCALEMODE_PIXELART (before, it did nothing at 1x and above); `lanczos` resamples to the
  size on screen (CPU, heavy).
- Presets turn off glow, far blur and dither; Performance and Quality also the game's anti-aliasing.
- Game option rows show the defaults of mh4n's mh4u.ini template.
- Not measured: FPS on real hardware with the game, and rendering at fractional scales on a real GPU.
