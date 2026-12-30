# Rendering Vulkan

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

Jalur tampilan masih: render Vulkan -> readback ke CPU -> upload tekstur SDL -> pass GPU SDL (Vulkan) -> layar. Bukan OpenGL seperti audit lama.

## Diterapkan
- Resize internal dipindah ke pass GPU

## Berhasil di-compile
- Tidak ada.

## Diuji dan lolos
- postfx-test lolos; launcher tampil di X11 virtual dan Weston (Wayland)

## Terverifikasi benchmark
- Tidak ada.

## Sebagian
- Post-processing GPU (FXAA, SMAA, FSR1, Lanczos, CAS, warna) sudah ada sebelumnya dan dipertahankan

## Tidak didukung
- SGSR1 tidak ditambahkan

## Belum diuji
- GPU asli

## Sisa pekerjaan
- Presentasi tanpa readback: renderer SDL GPU memakai perangkat Vulkan sendiri, jadi bagian tampilan harus dirombak
- Optimasi pipeline, descriptor, draw call: belum diaudit atau diukur
