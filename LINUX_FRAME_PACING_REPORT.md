# Frame Pacing

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

## Diterapkan
- VBlank mengikuti vsync layar: eksperimental, default mati, `MH4U_VBLANK_LOCK=on` atau mikrodetik

## Berhasil di-compile
- Tidak ada.

## Diuji dan lolos
- Logika di platform-test

## Terverifikasi benchmark
- Tidak ada.

## Sebagian
- Tidak ada.

## Tidak didukung
- Tidak ada.

## Belum diuji
- Layar asli, Wayland, X11, VRR
- Apakah present SDL menunggu vsync di driver asli

## Sisa pekerjaan
- Dynamic resolution: skala render 3D hanya berubah saat game dimulai ulang
- HDR: hanya SDR
