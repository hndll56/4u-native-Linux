# Sisa Pekerjaan

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

## Diterapkan
- Tidak ada.

## Berhasil di-compile
- Tidak ada.

## Diuji dan lolos
- Tidak ada.

## Terverifikasi benchmark
- Tidak ada.

## Sebagian
- Tidak ada.

## Tidak didukung
- Tidak ada.

## Belum diuji
- Tidak ada.

## Sisa pekerjaan
- Uji main di PC asli dengan `MH4U_PERF_LOG=1 MH4U_BENCH=hasil.csv`
- Presentasi tanpa readback dan external memory
- Audit dan ukur memori GPU, pipeline, draw call, SIMD, asset loading
- Dynamic resolution (perlu perubahan runtime), HDR, SGSR1
- Penjadwalan thread: tidak diubah
- PGO dengan profil permainan
