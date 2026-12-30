# Integrasi Linux

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

| Fitur | Port lama | Versi ber-launcher sebelumnya | Tindakan |
|---|---|---|---|
| XDG, proses, save, profil | ada | ada | dipertahankan |
| Crash handler | ada | tidak ada | dipindahkan |
| Monitoring | ada | FPS dan RSS | dipindahkan |
| VSync fase | ada | tidak ada | dipindahkan (default mati) |
| Builder: cek disk, job sesuai RAM | ada | tidak ada | ditambahkan |
| Script build | ada | tidak ada untuk Linux | dibuat |
| External memory fd | ada (OpenGL) | tidak ada | tidak dipindahkan |
| HDR | stub | tidak ada | tidak dipindahkan |

## Diterapkan
- linux/crash_handler, sys_monitor, display_sync
- Cek ruang disk sebelum persiapan game; `--jobs-by-memory`
- Lokasi tools: `MH4U_TOOLS_DIR`, lalu folder install, lalu source
- Metadata AppStream, install lisensi, paket tar.gz

## Berhasil di-compile
- GCC 13 (Release); Clang 18 dengan LTO

## Diuji dan lolos
- mh4u-linux-core-test (termasuk lokasi tools dan cek disk), mh4u-platform-test
- Paket diekstrak ke folder lain dan launcher berjalan; `--print-id` sama dengan source

## Terverifikasi benchmark
- Tidak ada.

## Sebagian
- Tidak ada.

## Tidak didukung
- Tidak ada.

## Belum diuji
- Persiapan game sungguhan (juga dari paket)
- Crash saat bermain
- Angka GPU dan NVML di hardware asli

## Sisa pekerjaan
- appstreamcli memberi peringatan: URL homepage dan info developer belum diisi
