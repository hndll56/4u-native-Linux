# Sistem Build

Diuji di Ubuntu 24.04 dalam kontainer: 1 core, tanpa GPU fisik (Vulkan lavapipe), tanpa file game.

## Diterapkan
- scripts/build_linux.sh: build, deps, test, install, run, package, clean; LTO (lld untuk Clang), NATIVE, PGO
- Perbaikan compile Clang di mh4n/native/src/net/lobby.cpp

## Berhasil di-compile
- GCC 13; Clang 18 + LTO (lewat cmake langsung dengan flag lld)

## Diuji dan lolos
- Subperintah build, deps, package

## Terverifikasi benchmark
- Tidak ada.

## Sebagian
- Tidak ada.

## Tidak didukung
- Tidak ada.

## Belum diuji
- Subperintah test, install, run, clean lewat script; opsi lld di script; ThinLTO/PGO lewat script
- Distro selain Ubuntu

## Sisa pekerjaan
- Paket butuh glibc setara atau lebih baru dari mesin build, serta Python, CMake, dan compiler untuk menyiapkan game
