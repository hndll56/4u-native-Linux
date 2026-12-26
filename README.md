# MH4U Native Linux Port — Guild Edition

> **Unofficial native Linux port** of **Monster Hunter 4 Ultimate** (modified fork of upstream MH4U for Android & PC by Khorne).  
> No emulator or Wine/Proton required: game code is recompiled ahead of time to native x86-64 Linux code and runs on the `mh4n` runtime with SDL3 + Vulkan.

**This repository contains no game code, ROMs, keys, or copyrighted artwork.** You must provide your own decrypted copy of Monster Hunter 4 Ultimate and its 1.1 update.

---

## What Was Developed in This Linux Version

Compared to upstream (Android & Windows PC focused), this fork introduces a **first-class native Linux desktop application** (`app_native/linux/`) featuring:

1. **MH4U Guild-Themed Desktop UI (`mh4u_theme.{h,cpp}`, `linux_ui.{h,cpp}`)**
   - Dark wood/espresso leather, warm parchment, and antique gold palette inspired by Monster Hunter 4 Ultimate.
   - Original procedurally drawn vector Guild crest, ornamental dividers, banners, and status badges (zero copyrighted assets bundled).
   - **Dashboard**: active profile banner, **LAUNCH HUNT**, last played, total playtime, graphics preset summary, system driver diagnostics, and quick-switch.
   - **Game Library**: search, filter (`All` / `Ready` / `Favorites` / `Issues`), add/prepare, edit metadata (`region`, `version`, `description`, `notes`, `favorite`), validate source files, and remove profiles.
   - **In-Game Guild Menu (`Esc`)**: live toggles during gameplay for **Shadows**, **Mipmaps**, **FXAA**, **Render Scale**, **Aspect Ratio**, and **Scaling Filter**, plus FPS/frame time and session timer.
   - **11-Section Settings UI** with staged `Apply` / `Cancel` / `Reset to Default` / `Restore Recommended`:
     1. General · 2. Graphics · 3. Advanced Graphics · 4. Audio · 5. Input · 6. Controller · 7. Performance · 8. Linux Integration · 9. Mods (Heavenfall) · 10. Diagnostics · 11. About

2. **Real Graphics Pipeline & Advanced Settings (`graphics_config.h`, `graphics_pipeline.{h,cpp}`)**
   - **Internal Render Scale `0.2x`–`4.0x` (`0.1x` step)**: overflow-safe target sizing (e.g. `0.2x` = `80x48`, `1.0x` = `400x240`, `2.0x` = `800x480`, `4.0x` = `1600x960` top screen), GPU max texture size clamping, VRAM/load warnings, and clean mapping onto `mh4n`'s integer supersample `--scale N`.
   - **Shadow Toggle**: wired directly to the native renderer (`--shadows on|off` and live `SetShadows(bool)`).
   - **Anti-Aliasing (`FXAA`)**: real luminance-based FXAA pass (`Fast` / `Balanced` / `High`) on the internal render target. *(MSAA/TAA are intentionally omitted as the PICA tiled rasterizer path does not support them.)*
   - **Scaling Filters**: `nearest`, `linear`, `sharp-bilinear`, and separable `lanczos` (2-lobe windowed sinc).
   - **Aspect Ratio & Viewport**: `original`, `4:3`, `16:9`, `16:10`, `21:9`, `stretch`, and `custom` with proper letterboxing/pillarboxing and `SDL_SetRenderClipRect`.
   - **Color Grading / Post-Processing**: 256-entry LUT for brightness, contrast, and gamma.
   - **Display Modes, VSync & Frame Pacing**: `windowed`, `fullscreen` (`F11`), `borderless`, VSync, nanosecond-precision frame limiter, `balanced` / `low-latency` / `power-saver` pacing, and optional FPS HUD overlay.
   - **Graphics Presets**: `Performance`, `Balanced` (Recommended), `Quality`, `Ultra`, and `Custom`.
   - **Persistent v2 Config**: backward-compatible migration from legacy `scale` in `settings.ini`.

3. **Heavenfall Mod Beta Native Linux Integration (`core/heavenfall.{h,cpp}`)**
   - Auto-detection of extracted Heavenfall folder, ZIP archive, `.hfpatch` files, and installed mod in `<user>/load/mods/HeavenfallBeta`.
   - Binary `HFPS` v1–v5 header parser (`region`, `variant`, `mod_version`, delta `base_name`).
   - **Single-Screen Mode** (`ScreenMode::Single`): renders only the top gameplay screen across all aspect ratios, render scales, and scaling filters, while setting `MH4U_SINGLE_SCREEN=1` for `Port::OneScreen`.
   - Safe `load_order.txt` management with automatic one-time backup (`load_order.txt.heavenfall.bak`), atomic writes, and **Restore Backup**.
   - Separate XDG persistence (`heavenfall.ini`) for HUD scale (`50%`–`100%`), core modules, QoL controls, and built-in cheats.

4. **Native Linux Integration & Packaging**
   - Full **XDG Base Directory** support (`XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_CACHE_HOME`, `XDG_STATE_HOME`) under `mh4u-linux-unofficial`.
   - **SDL3** video/audio/gamepad integration (Wayland & X11 friendly, HiDPI aware, PipeWire/PulseAudio/ALSA audio, controller hotplug, stick deadzones & sensitivity, keyboard rebinding with duplicate detection).
   - **CMake install target** installing `bin/mh4u-linux`, freedesktop `.desktop` entry, and scalable SVG icon (`org.mh4u.linux.unofficial`).

---

## Feature Summary

| Category | Status | Notes |
|---|---|---|
| MH4U Guild UI (Dashboard, Library, Launch, 11 Settings Tabs) | Implemented | Original vector theme, X11/OpenGL verified |
| Render Scale (`0.2x`–`4.0x`, step `0.1x`) | Implemented | Real internal buffer resizing + native `--scale N` |
| Shadows & Mipmaps Live Toggle | Implemented | Wired to `SetShadows` / `SetMipmaps` |
| FXAA (`Fast` / `Balanced` / `High`) | Implemented | Luminance-based edge smoothing |
| Scaling Filters (`nearest`, `linear`, `sharp-bilinear`, `lanczos`) | Implemented | Real resampling pipeline |
| Aspect Ratio (`original`, `4:3`, `16:9`, `16:10`, `21:9`, `stretch`, `custom`) | Implemented | Letterbox/pillarbox + clip rect |
| Color Grading (Brightness / Contrast / Gamma) | Implemented | 256-entry LUT |
| VSync, Frame Limiter, Frame Pacing, Display Modes | Implemented | Windowed / Fullscreen / Borderless |
| Heavenfall Mod Beta Manager + Single-Screen Mode | Implemented | HFPS v1–v5 parser, `load_order.txt` backup/restore |
| XDG Filesystem, SDL3 Audio/Gamepad, Desktop Entry & Icon | Implemented | CMake install ready |
| Auto-run Heavenfall Python builder inside GUI | Planned | Currently run via CLI once, then toggle in UI |
| Zero-copy Vulkan/DMABUF screen presentation | Planned | Currently transfers screens via `SDL_UpdateTexture` |
| Real game dump & dedicated GPU runtime validation | Pending user test | Automated tests ran with synthetic data / dummy audio |

---

## Build & Install (Arch Linux)

### Dependencies
```bash
sudo pacman -S --needed base-devel cmake ninja python git sdl3 vulkan-headers vulkan-icd-loader
```

### Configure, Build, Test & Install
```bash
cmake -S app_native -B build-app -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMH4N_DIR="$PWD/mh4n"

cmake --build build-app --target mh4u-linux mh4u-linux-core-test mh4u-linux-test

# Run automated tests
./build-app/mh4u-linux-core-test
SDL_AUDIO_DRIVER=dummy ./build-app/mh4u-linux-test native-display

# Optional system install (binary + .desktop + SVG icon)
sudo cmake --install build-app --prefix /usr/local
```

### Run
```bash
./build-app/mh4u-linux
```
Useful CLI flags:
- `--page dashboard|library|add|settings|advanced|heavenfall`
- `--gpu native-display|null-display`
- `--frames N --screenshot out.png`
- Shortcuts: `F11` toggles fullscreen, `Esc` opens the in-game Guild Menu.

---

## Enabling Heavenfall Mod Beta

1. **Extract** `4u-heavenfall-mod-beta-main.zip`:
   ```bash
   unzip 4u-heavenfall-mod-beta-main.zip -d ~/mh4u-mods/
   ```
2. **Build the mod folder once** using your own decrypted MH4U `.3ds` and its 1.1 update `.cia`:
   ```bash
   cd ~/mh4u-mods/4u-heavenfall-mod-beta-main
   python3 -m core \
     --rom "/path/to/MH4U.3ds" \
     --code "/path/to/MH4U_Update_v1.1.cia" \
     --out ~/.local/share/mh4u-linux-unofficial/user/load/mods/HeavenfallBeta \
     --port --single-screen --hud-scale 70
   ```
   *(If Heavenfall modifies `exefs/code.bin` / `exheader.bin`, rebuild your game code library `.so` with `mh4n/tools/build_game.py --mods` so the runtime accepts it.)*
3. **Enable in the UI**: open `./build-app/mh4u-linux --page heavenfall`, click **Enable in load_order.txt**, ensure **Enable Heavenfall Mod Integration** and **Single-Screen Mode** are checked, then click **Save Heavenfall Config**.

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

- [docs/LINUX_GRAPHICS_AND_ARCH.md](docs/LINUX_GRAPHICS_AND_ARCH.md) — graphics pipeline details & Arch Linux packaging
- [docs/LINUX_APPLICATION.md](docs/LINUX_APPLICATION.md) — desktop app notes
- [docs/LINUX_CONFIGURATION.md](docs/LINUX_CONFIGURATION.md) — configuration reference
- [docs/LINUX_GAME_PREPARATION.md](docs/LINUX_GAME_PREPARATION.md) — game preparation details
- [LINUX_PORT_STATUS.md](LINUX_PORT_STATUS.md) — earlier port status & upstream test notes
- [README.es.md](README.es.md) — original upstream Spanish README

---

## Credits & License

- Original **MH4U for Android and PC** by **Khorne** (see [LICENSE](LICENSE), [ADDITIONAL-TERMS](ADDITIONAL-TERMS), and [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES)).
- **Heavenfall Beta** by popzol and BlitzWOLF (GPL-3.0).
- This repository is an unofficial modified Linux fork. Back up your saves before testing.
