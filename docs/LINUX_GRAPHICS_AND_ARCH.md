# MH4U Linux Port — Graphics Pipeline & Arch Linux Packaging

## Graphics Implementation

Every setting exposed in the Graphics and Advanced Graphics pages connects to real rendering/presentation code:

1. **Internal Render Scale (`0.2x` to `4.0x`, step `0.1x`)**
   - `app_native/linux/core/graphics_config.h`: overflow-safe clamping, `0.1x` snapping, max-texture-size guard, VRAM/load warnings.
   - `mh4n/native/src/gpu/native/native_gpu.cpp`: receives integer supersample factor `--scale N` (`ceil(render_scale)`, clamped `1..4`) so Morton-tiled 8x8 guest writeback (`readback.comp`) stays exact and crash-free.
   - `app_native/linux/graphics_pipeline.{h,cpp}`: allocates and updates real internal render target buffers at exact calculated dimensions (e.g., `0.2x` = `80x48`, `0.5x` = `200x120`, `1.0x` = `400x240`, `1.5x` = `600x360`, `2.0x` = `800x480`, `3.0x` = `1200x720`, `4.0x` = `1600x960` for top screen).
2. **Shadows Toggle**
   - Wired directly to `mh4n::gpu::native::SetShadows(bool)` (live toggleable from the Esc Guild Menu) and `--shadows on|off` at launch. Disabling skips shadow-write draws and clears shadow lookups.
3. **Anti-Aliasing (`FXAA`)**
   - `ApplyFxaaRgba()` implements real luminance-based FXAA with Fast/Balanced/High quality thresholds on the internal render target before presentation.
   - MSAA/TAA are intentionally not exposed because the 3DS tiled PICA rasterizer path does not support them.
4. **Aspect Ratio & Viewport**
   - `app_native/linux/linux_layout.h`: `original`, `4:3`, `16:9`, `16:10`, `21:9`, `stretch`, and `custom` aspect ratios with proper letterboxing/pillarboxing and `SDL_SetRenderClipRect`.
5. **Scaling Filters**
   - `nearest`, `linear`, `sharp-bilinear` (sub-texel boundary clamp), and `lanczos` (separable 2-lobe windowed sinc resampling).
6. **Color Grading / Post-Processing**
   - 256-entry LUT for brightness, contrast, and gamma (`ApplyColorGradeRgba`).
7. **VSync, Frame Limiter & Pacing**
   - `SDL_SetRenderVSync`, nanosecond-precision frame limiter (`FrameLimitIntervalNs`), and `balanced` / `low-latency` / `power-saver` pacing.
8. **Hardware Diagnostics**
   - Queries SDL3 renderer name, video driver (Wayland/X11), audio driver (PipeWire/PulseAudio/ALSA), max texture size, display mode/refresh rate, and HiDPI content scale.

## Arch Linux Build & Install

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
./build-app/mh4u-linux-core-test
SDL_AUDIO_DRIVER=dummy ./build-app/mh4u-linux-test native-display

sudo cmake --install build-app --prefix /usr/local
```

Installed files:
- `/usr/local/bin/mh4u-linux`
- `/usr/local/share/applications/org.mh4u.linux.unofficial.desktop`
- `/usr/local/share/icons/hicolor/scalable/apps/org.mh4u.linux.unofficial.svg`

### Known Limitations
- No real game dump or dedicated GPU hardware was tested in this environment.
- Shadow resolution and shadow filtering remain fixed at 1x to preserve PICA shadow-map texel addressing.
- MSAA and TAA are not available on the current 3DS tiled rasterizer backend.
- `native-display` screens transfer via CPU (`SDL_UpdateTexture`); zero-copy Vulkan/DMABUF interop is future work.
