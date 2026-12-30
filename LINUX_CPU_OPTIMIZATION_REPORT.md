# Optimasi CPU

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

## Diterapkan
- Resize gambar tidak lagi di CPU bila renderer GPU aktif
- Opsi build NATIVE, LTO, PGO

## Berhasil di-compile
- Tidak ada.

## Diuji dan lolos
- LTO dengan Clang: core dan platform test lolos
- Flag PGO GCC diterima (program kecil saja)

## Terverifikasi benchmark
- Tidak ada.

## Sebagian
- Tidak ada.

## Tidak didukung
- Tidak ada.

## Belum diuji
- NATIVE, PGO pada proyek penuh, manfaat LTO

## Sisa pekerjaan
- SIMD, lock contention, job system: belum diaudit atau diukur
- PGO butuh profil dari permainan sungguhan
