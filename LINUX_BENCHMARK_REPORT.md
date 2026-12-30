# Benchmark

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

## Diterapkan
- `MH4U_BENCH=file.csv` dan scripts/bench_summary.py (rata-rata, 1% low, simpangan)
- `MH4U_PERF_LOG=1`

## Berhasil di-compile
- Tidak ada.

## Diuji dan lolos
- bench_summary dengan data contoh

## Terverifikasi benchmark
- Biaya CPU resize lama (lihat laporan performa)

## Sebagian
- Tidak ada.

## Tidak didukung
- Tidak ada.

## Belum diuji
- Perekaman saat bermain

## Sisa pekerjaan
- FPS, frame time, CPU/GPU, RAM, loading, stutter: semuanya butuh game dan GPU asli; perbandingan 8 konfigurasi belum dilakukan
