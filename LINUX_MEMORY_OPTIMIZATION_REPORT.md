# Memori dan Aset

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

Runtime sudah memakai pool buffer frame (display_mem) dan tidak diubah.

## Diterapkan
- Job compiler dibatasi oleh memori bebas
- Monitor RAM tersedia, memory pressure, VRAM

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
- VMA, ring host vs device (`MH4N_RING_MEMORY`), asset loading, kompresi tekstur: belum diaudit atau diukur
