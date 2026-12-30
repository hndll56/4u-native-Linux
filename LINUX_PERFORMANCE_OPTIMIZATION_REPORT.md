# Optimasi Performa

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

## Diterapkan
- Ubah ukuran internal (skala < 1x atau custom) di GPU, `PostFx::Resize`
- Job compiler mengikuti RAM bebas saat persiapan

## Berhasil di-compile
- GCC dan Clang LTO (resize GPU)

## Diuji dan lolos
- postfx-test: hasil GPU sama dengan CPU (linear; 0.5x, 0.8x, 2x), selisih 0

## Terverifikasi benchmark
- Hanya biaya CPU lama yang diukur: 0.69 ms (0.5x), 1.94 ms (0.8x), 26.6 ms (1280x720 dari 4x), 60.2 ms (1920x1080 dari 4x)

## Sebagian
- Tidak ada.

## Tidak didukung
- Tidak ada.

## Belum diuji
- Filter nearest dan sharp-bilinear pada jalur GPU
- Waktu GPU dan FPS di game

## Sisa pekerjaan
- Profil di PC pemain untuk menentukan optimasi berikutnya
