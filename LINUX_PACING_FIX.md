# Perbaikan frame pacing (Linux)

## Yang diubah
- `steady` sekarang selalu ditulis `off` kalau belum kamu pilih. Mode ini mengunci game ke setengah FPS saat tidak kuat.
- `fps` sekarang selalu ditulis (default 60), sama dengan yang tampil di launcher.
- Frame limiter sekarang membatasi FPS game (minimum 20), bukan jeda tampilan jendela.
- Menu dalam game (Esc): Frame limiter, Game FPS, dan Steady bisa diubah langsung.
- VSync aktif di layar 59-61 Hz: refresh emulasi disamakan dengan layar.

## Belum diuji
Belum ada uji gameplay (tidak ada file game). Perubahan opsi saat game berjalan hanya dicompile, belum dijalankan.

## Cara build
    cmake -S app_native -B build-app -G Ninja -DCMAKE_BUILD_TYPE=Release -DMH4N_DIR="$PWD/mh4n"
    cmake --build build-app --target mh4u-linux
    ./build-app/mh4u-linux

# 10x, anti-aliasing, upscaling (GPU)
- 3D resolution 1x-10x (mulai ulang game). Preset ultra tetap 4.5x.
- Anti-aliasing: none, FXAA, SMAA 1x. Filter: fsr1 dan lanczos di GPU. Sharpness: CAS, atau RCAS untuk FSR 1.
- Filter, warna, dan downsample supersampling berjalan di GPU (renderer "gpu" SDL, butuh Vulkan).
  Kalau tidak tersedia, SMAA/FSR 1/CAS mati (ada pesan di log).
- Shader: app_native/linux/shaders (buat ulang: python3 generate.py, butuh glslangValidator).
- Tes: mh4u-postfx-test (lolos di lavapipe). Belum diuji di gameplay atau GPU asli.
- Belum: tampilan langsung dari GPU tanpa salinan CPU (frame masih di-readback).
