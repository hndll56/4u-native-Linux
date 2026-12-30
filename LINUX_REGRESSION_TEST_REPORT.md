# Uji Regresi

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

| Tes | Hasil |
|---|---|
| Runtime ctest | 94 dari 98 lolos |
| Gagal | gpu_compose, gpu_pipeline, gpu_sampling |
| Dihentikan (timeout) | gpu_tev |
| rooms, hubs, netsync (multiplayer) | lolos |
| Tools Python (pytest) | 137 lolos, 1 dilewati |
| core, platform, postfx, sesi native-display, heavenfall install dan repo | lolos |

Empat tes GPU tadi jalan di lavapipe. Kode GPU runtime tidak diubah, tetapi tes itu tidak dijalankan pada source asli, jadi penyebabnya belum dipastikan. Tes runtime dan Python berjalan sebelum perubahan kecil pada script build.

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
- Gameplay, kamera, controller, audio, save/load, multiplayer sungguhan

## Sisa pekerjaan
- Jalankan gpu_compose, gpu_pipeline, gpu_sampling, gpu_tev di GPU asli
