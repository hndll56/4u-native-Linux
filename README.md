# MH4U Native Linux Port — Guild Edition

> **Unofficial native Linux port of Monster Hunter 4 Ultimate** (modified fork of upstream MH4U for Android & PC by Khorne).  
> No emulator, Wine, or Proton required: game code is recompiled ahead of time to native **x86-64 Linux** code and runs directly on the `mh4n` runtime with **SDL3 + Vulkan**.

**This repository contains no game code, ROMs, keys, or copyrighted artwork.** You must provide your own decrypted base game and compatible update (`.cia`):

| Region | Required Update |
|---|---|
| **USA** | v1.3.0 (often labeled `Update v1.1 (USA)`) |
| **EUR** | v1.1.0 |

---

## Download (Prebuilt — No Compile Required)

Grab the ready-to-run **x86-64 Linux** release from GitHub Releases (includes bundled `libSDL3.so.0` `3.4.22`, `mh4n/tools`, `mh4n/config`, desktop entry, and SVG icon):

- **Latest Release (`v0.5.0`):** https://github.com/hndll56/4u-native-Linux/releases/tag/v0.5.0

```bash
tar -xzf mh4u-linux-v0.5.0-x86_64.tar.gz
cd mh4u-linux-v0.5.0-x86_64
sha256sum -c mh4u-linux-v0.5.0-x86_64.tar.gz.sha256  # optional checksum check
./run.sh       # run portably
./install.sh   # optional: install to ~/.local & application menu
```

Runtime requirements for the prebuilt package: x86-64 Linux, working Vulkan driver (Mesa/RADV/ANV/NVIDIA), plus `python3` and `clang` (or `gcc`) for compiling your game code library on first setup.

---

## Build from Source (Arch Linux)

```bash
# 1. Install dependencies (SDL3 >= 3.4.18 required)
sudo pacman -S --needed base-devel cmake ninja clang python git sdl3 vulkan-headers vulkan-icd-loader

# 2. Configure & build
cmake -S app_native -B build-app -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMH4N_DIR="$PWD/mh4n"

cmake --build build-app --target mh4u-linux mh4u-linux-core-test mh4u-linux-test \
  mh4u-heavenfall-install-test mh4u-heavenfall-repo-test mh4u-python-env-test

# 3. Launch the app
./build-app/mh4u-linux
```

Optional system-wide install (binary + `.desktop` entry + SVG icon):
```bash
sudo cmake --install build-app --prefix /usr/local
```

### First-Time Setup Inside the Launcher
1. Open `./build-app/mh4u-linux`.
2. Go to **Add / Prepare Game** and select your decrypted MH4U base game (`.3ds`/`.cci`/`.cxi`) and update (`.cia`).
3. `mh4n/tools/check_game.py` validates region, version, and SHA-1 before compiling `mh4u_code_native.so`.
4. To play with **Heavenfall Mod Beta**, open the **Heavenfall** page — the launcher can download the latest release, set up a private Python venv, build the mod, and compile the matching code library automatically.
5. Click **LAUNCH HUNT**. Press **`Esc`** in-game for the Guild Menu, **`F11`** for fullscreen.

---

## What's New in This Linux Version

### Single-Screen Architecture (Fixed & Unified)
- The Linux port renders the **top gameplay screen only** (`ScreenMode::Single`), keeping menus accessible without a secondary touch window.
- Fixed double-moved menus: `MH4U_SINGLE_SCREEN` is now automatically set to `"off"` when Heavenfall's code mod is active (since Heavenfall handles menu relocation itself) and `"1"` when running without it.
- Separated **Screen Resolution** (window / fullscreen display mode via `SDL_GetClosestFullscreenDisplayMode`) from **3D Resolution** (`0–100%` slider mapping to `1x`–`4.5x` in `1/8` steps via native `--scale`, applied at game start).
- Removed the redundant `F9` screen-swap path and bottom-screen texture uploads to reduce overhead.

### Heavenfall Mod Beta Integration
- **Automatic install & update** (`core/heavenfall_install.{h,cpp}`, `core/heavenfall_repo.{h,cpp}`): fetches the latest Heavenfall release, tracks source commits, and manages a private Python virtual environment (`core/python_env.{h,cpp}`).
- **Journaled activation & crash recovery**: safe `load_order.txt` updates with mandatory backups (`load_order.txt.heavenfall.bak`), atomic durable writes (`core/file_ops.{h,cpp}`), and never deletes the active library in use.
- **One-click Rebuild Code Library**: rebuilds `mh4u_code_native.{so,id}` with `--mods` fingerprinting (covering `code.bin`, `code.ips`, `code.bps`, `exheader.bin`, and `recomp.json`) and automatic `.bak` backups.
- **HFPS v1–v5 inspector** (`core/heavenfall.{h,cpp}`): detects region, variant (`HUD50`–`HUD90`, `TwoScreens`, `Base`), mod version, and delta base name.
- **Persistent per-mod config** in `~/.config/mh4u-linux-unofficial/heavenfall.ini` for HUD scale, core modules, QoL controls, and cheats.

### MH4U Guild-Themed UI (`mh4u_theme.{h,cpp}`, `linux_ui.{h,cpp}`)
- Espresso leather, warm parchment, and antique gold palette with original procedural vector Guild crest, banners, and ornamental dividers (no copyrighted assets bundled).
- Dedicated **Launcher**, **Game Library**, **Add / Prepare Game**, **Heavenfall**, and **Settings** screens with staged `Apply` / `Cancel` / `Reset to Default` / `Restore Recommended`.
- In-game **Guild Menu (`Esc`)** with live toggles for **Shadows**, **Mipmaps**, **FXAA**, **Aspect Ratio**, and **Scaling Filter**, plus FPS/frame time and session timer.

### Real Graphics Pipeline & Game Options (`graphics_config.h`, `graphics_pipeline.{h,cpp}`, `core/game_options.{h,cpp}`)
- **3D Resolution** (`0–100%` slider: `1x` `400x240` to `4.5x` `1800x1080` in `1/8` steps, passed directly as fractional `--scale` to the native renderer) and **Screen Resolution** (`Auto`, `1280x720`, `1280x800`, `1366x768`, `1600x900`, `1920x1080`, `2560x1440`, `3840x2160`).
- **GPU Selection** (`vulkan_devices.{h,cpp}`): pick a specific Vulkan device via `MH4N_VULKAN_DEVICE`.
- **Render Thread & Runtime Defaults** (`core/launch.{h,cpp}`): dedicated renderer thread is now **on by default** (saved as `renderer_thread`), with upstream Windows defaults applied unless overridden by env vars (`MH4U_PACE=vblank`, `MH4U_LIMITER_SLEEP=1`, `MH4N_RENDER_QUEUE_SWAPS=1`, `MH4U_JOB_POLL_US=200`, `MH4N_IO_LATENCY_SCALE=25`, `MH4N_RING_MEMORY=host`).
- **Shadows & Mipmaps**: wired directly to the native renderer (`--shadows`, `--mipmaps`, live `SetShadows` / `SetMipmaps`).
- **Anti-Aliasing (`FXAA`)**: optimized luminance-based edge smoothing (`Fast` / `Balanced` / `High`, computing luma once per pixel). *(MSAA/TAA are omitted because the PICA tiled rasterizer does not support them.)*
- **Scaling Filters**: `nearest`, `linear`, GPU `sharp-bilinear` (`SDL_SCALEMODE_PIXELART`), and CPU separable `lanczos` (resamples to screen size).
- **Aspect Ratio**: `original`, `4:3`, `16:9`, `16:10`, `21:9`, `stretch`, and `custom` with letterboxing/pillarboxing and `SDL_SetRenderClipRect`.
- **Colour & Vignette**: 7-control colour filter, 3 colour slots, and vignette post-processing (`colour_filter.h`, `vignette.cpp`).
- **Game-side options (`mh4u.ini`)**: frame rate limit, steady frame rate, widescreen, HUD edges/anchor/size, FOV, game AA, bloom, motion blur, depth of field, radial blur, haze, dither, effects, grass, and second 3D pass.
- **Presets**: `Low-end` and `Toaster` presets alongside `Performance`, `Balanced`, `Quality`, `Ultra`, and `Custom`.
- **Display & Pacing**: `windowed`, `fullscreen`, `borderless`, VSync, display limiter, pacing modes (`balanced` / `low-latency` / `power-saver`), skips redrawing unchanged pictures (10 Hz minimum for overlay), and optional FPS overlay showing **distinct game pictures FPS** (capped by `DisplayFrame::game_frame`), worst frame gap, Game loop rate, and RSS memory.

### Input, Controller & Save Management (`linux_events.h`, `core/saves.{h,cpp}`)
- **Keyboard & Mouse**: rebind 14 buttons with key, mouse button, or wheel (multiple per button, duplicate warnings), plus mouse sensitivity, up/down speed, dead zone, invert X/Y, and input mode.
- **Controller**: button remap/disable, swap sticks/triggers, invert camera, dead zones, reset, and live controller test readout.
- **Saves (`Settings → Saves`)**: back up, list, restore, export, and import saves with confirmation, automatic backup, size checks, symlink refusal, rename swap, and crash-interruption recovery.

### Native Linux & Desktop Integration
- Strict **XDG Base Directory** layout (`mh4u-linux-unofficial`).
- **SDL3** Wayland & X11 support, HiDPI scaling, PipeWire/PulseAudio/ALSA audio, gamepad hotplug, stick deadzones/sensitivity, and keyboard rebinding with duplicate detection.
- Includes `.desktop` file and scalable SVG icon (`org.mh4u.linux.unofficial`).

---

## Feature Status

| Area | Status | Notes |
|---|---|---|
| Single-Screen Mode & `MH4U_SINGLE_SCREEN` fix | Done | Regression-tested in `mh4u-linux-core-test` |
| Separated Screen & Internal Resolution (`1x`–`4x`) | Done | Fullscreen uses closest display mode |
| MH4U Guild UI & 11-tab Settings | Done | Original procedural vector theme |
| Shadows, Mipmaps, FXAA (optimized), Filters | Done | Live toggles in Guild Menu (`Esc`) |
| Colour (7 controls), 3 slots, Vignette, Game options (`mh4u.ini`) | Done | Unit + E2E file read/write tested |
| Input, Mouse tuning, Controller remap & test readout | Done | Unit tested (hardware pad untested) |
| Save backup / restore / export / import | Done | Symlink refusal & atomic swap unit tested |
| GPU selection (`MH4N_VULKAN_DEVICE`) | Done | Untested without physical multi-GPU |
| Heavenfall Auto-Install, Update & Venv | Done | Synthetic & network repo tests passed |
| Rebuild Code Library & `check_game.py` validation | Done | Fingerprints all code mod files + backups |
| XDG, SDL3 Audio/Gamepad, Desktop Entry & Icon | Done | CMake install target verified |
| FSR 1 / SGSR 1, HDR, Frame Generation, GPU-side FXAA | Planned | Currently CPU post-processing |
| Real-dump & dedicated GPU gameplay validation | Pending | Automated tests use synthetic data / dummy audio |

> **Upgrade note:** Because the `mh4n/` runtime was updated in the Heavenfall fixes patch, rebuild both your game's `mh4u_code_native.so` (**Rebuild Code Library**) and any existing Heavenfall installation after pulling the latest `main`.

---

## Running Tests

```bash
# Fast unit & integration tests (no network)
./build-app/mh4u-linux-core-test
SDL_AUDIO_DRIVER=dummy ./build-app/mh4u-linux-test native-display
./build-app/mh4u-heavenfall-install-test "$(mktemp -d)"

# Network tests
./build-app/mh4u-heavenfall-repo-test "$(mktemp -d)"
./build-app/mh4u-python-env-test "$(mktemp -d)" /path/to/Heavenfall/requirements.txt

# Python tooling tests
python3 -m pytest mh4n/tools/tests
```

---

## CLI Flags & Shortcuts

| Flag / Key | Purpose |
|---|---|
| `--page dashboard\|library\|add\|settings\|advanced\|heavenfall` | Open directly to a specific page |
| `--gpu native-display\|null-display` | Override rendering backend |
| `--frames N --screenshot out.png` | Capture a screenshot after `N` frames and exit |
| `F11` | Toggle fullscreen |
| `Esc` | Open / close in-game Guild Menu |

---

## XDG Directories

| Purpose | Path |
|---|---|
| Config (`settings.ini`, `heavenfall.ini`) | `~/.config/mh4u-linux-unofficial/` |
| Profiles, Saves & Mods | `~/.local/share/mh4u-linux-unofficial/` |
| Logs (`mh4u-linux.log`, `preparation.log`) | `~/.local/state/mh4u-linux-unofficial/` |
| Cache | `~/.cache/mh4u-linux-unofficial/` |

---

## Documentation

- [LINUX_FULL_REPORT.md](LINUX_FULL_REPORT.md) — **all audit, test, parity, Vulkan & performance reports combined in one document**
- [LINUX_IMPLEMENTATION_LOG.md](LINUX_IMPLEMENTATION_LOG.md) — root-cause fix log (exit hang, SVC 0x93/0x94, CLI library selection, room kick race)
- [LINUX_PORT_AUDIT.md](LINUX_PORT_AUDIT.md) — comprehensive technical audit
- [LINUX_TEST_RESULTS.md](LINUX_TEST_RESULTS.md) — build & automated test results
- [LINUX_GAMEPLAY_TEST_REPORT.md](LINUX_GAMEPLAY_TEST_REPORT.md) — real MH4U boot & blocked gameplay checks
- [LINUX_FEATURE_PARITY.md](LINUX_FEATURE_PARITY.md) — Windows vs Linux feature parity matrix
- [LINUX_VULKAN_AUDIT.md](LINUX_VULKAN_AUDIT.md) — Vulkan renderer & GPU presentation assessment
- [LINUX_PERFORMANCE_REPORT.md](LINUX_PERFORMANCE_REPORT.md) — hardware boot & CPU post-processing benchmarks
- [LINUX_COMPATIBILITY.md](LINUX_COMPATIBILITY.md) — tested vs untested Linux distros, GPUs & drivers
- [LINUX_REMAINING_WORK.md](LINUX_REMAINING_WORK.md) — prioritized roadmap (P0–P3)
- [docs/LINUX_FEATURE_PARITY_MASTERPLAN.md](docs/LINUX_FEATURE_PARITY_MASTERPLAN.md) — feature parity masterplan
- [docs/LINUX_PERFORMANCE_REPORT.md](docs/LINUX_PERFORMANCE_REPORT.md) — CPU post-processing & FXAA optimization benchmarks
- [docs/LINUX_CHANGES.md](docs/LINUX_CHANGES.md) — latest changes, test results & open problems
- [docs/HEAVENFALL_LINUX.md](docs/HEAVENFALL_LINUX.md) — Heavenfall integration details
- [docs/LINUX_GRAPHICS_AND_ARCH.md](docs/LINUX_GRAPHICS_AND_ARCH.md) — graphics pipeline & Arch Linux packaging
- [docs/LINUX_GAME_PREPARATION.md](docs/LINUX_GAME_PREPARATION.md) — game preparation & compatibility checks
- [docs/LINUX_APPLICATION.md](docs/LINUX_APPLICATION.md) — desktop application notes
- [docs/LINUX_CONFIGURATION.md](docs/LINUX_CONFIGURATION.md) — configuration reference
- [docs/LINUX_LAUNCHER.md](docs/LINUX_LAUNCHER.md) — launcher redesign notes
- [LINUX_PORT_STATUS.md](LINUX_PORT_STATUS.md) — earlier port status & upstream test notes
- [README.es.md](README.es.md) — original upstream Spanish README

---

## Credits & License

- Original **MH4U for Android and PC** by **Khorne** — see [LICENSE](LICENSE), [ADDITIONAL-TERMS](ADDITIONAL-TERMS), and [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES).
- **Heavenfall Beta** by popzol and BlitzWOLF (GPL-3.0).
- Developed with assistance from **Claude Sonnet 5.6**, **Gemini Helium**, **Gemini Hydrogen**, and **ChatGPT 6 Luna**.
- This repository is an unofficial modified Linux fork. Back up your saves before testing.
