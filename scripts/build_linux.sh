#!/usr/bin/env bash
# Builds the Linux launcher (mh4u-linux). Adapted from the earlier Linux port's script.
#   bash scripts/build_linux.sh [build|deps|test|install|run|package|clean]
#   package: build/mh4u-linux-<arch>.tar.gz and .sha256; BUNDLE_SDL=<libSDL3.so.0> puts that SDL3 inside
# Environment (optional): CC CXX JOBS TYPE (Release) BUILD (build/linux) PREFIX (/usr/local) DESTDIR
#   SDL3_DIR (folder with SDL3Config.cmake)   LTO=1   NATIVE=1 (-march=native: this PC only)
#   PGO=gen, play, then PGO=use (GCC, or Clang after llvm-profdata merge -o build/pgo/default.profdata build/pgo)
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
B=${BUILD:-$ROOT/build/linux}
TESTS=(mh4u-linux-core-test mh4u-linux-test mh4u-platform-test mh4u-postfx-test)

deps() {
    local id=""
    [ -r /etc/os-release ] && id=$(. /etc/os-release; echo "${ID:-} ${ID_LIKE:-}")
    case " $id " in
    *" debian "*|*" ubuntu "*) echo "sudo apt install build-essential cmake ninja-build pkg-config python3 libgl-dev libvulkan1 libcurl4-openssl-dev libsdl3-dev" ;;
    *" fedora "*) echo "sudo dnf install gcc-c++ cmake ninja-build python3 mesa-libGL-devel vulkan-loader libcurl-devel SDL3-devel" ;;
    *" arch "*) echo "sudo pacman -S --needed base-devel cmake ninja python vulkan-icd-loader curl sdl3" ;;
    *) echo "Install a C++20 compiler, CMake 3.25+, Ninja, Python 3.10+, OpenGL headers, the Vulkan loader and SDL3 3.4.18+." ;;
    esac
    echo "If your distribution's SDL3 is older than 3.4.18, build SDL3 from its release and set SDL3_DIR (scripts/build_sdl3.sh is Android only)."
}

configure() {
    command -v cmake >/dev/null || { echo "cmake not found" >&2; deps >&2; exit 1; }
    local flags="" args=(-S "$ROOT/app_native" -B "$B" -DMH4N_DIR="$ROOT/mh4n" -DCMAKE_BUILD_TYPE="${TYPE:-Release}"
                         -DCMAKE_INSTALL_PREFIX="${PREFIX:-/usr/local}")
    command -v ninja >/dev/null && [ ! -f "$B/CMakeCache.txt" ] && args+=(-G Ninja)
    [ -n "${SDL3_DIR:-}" ] && args+=(-DSDL3_DIR="$SDL3_DIR")
    [ "${NATIVE:-0}" = 1 ] && flags+=" -march=native"
    case "${PGO:-}" in
    gen) flags+=" -fprofile-generate=$ROOT/build/pgo" ;;
    use) if "${CXX:-c++}" --version | grep -qi clang; then flags+=" -fprofile-use=$ROOT/build/pgo/default.profdata"
         else flags+=" -fprofile-use=$ROOT/build/pgo -fprofile-partial-training -Wno-missing-profile"; fi ;;
    "") ;;
    *) echo "PGO must be gen or use" >&2; exit 1 ;;
    esac
    local link="$flags"
    if [ "${LTO:-0}" = 1 ] && "${CXX:-c++}" --version | grep -qi clang && command -v ld.lld >/dev/null; then
        link+=" -fuse-ld=lld"  # Clang's LTO objects: lld reads them without a linker plugin
    fi
    args+=(-DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" -DCMAKE_EXE_LINKER_FLAGS="$link")
    args+=(-DCMAKE_INTERPROCEDURAL_OPTIMIZATION="$([ "${LTO:-0}" = 1 ] && echo ON || echo OFF)")
    cmake "${args[@]}"
}

build() { configure; cmake --build "$B" --parallel "${JOBS:-$(nproc)}" --target mh4u-linux "$@"; }

case "${1:-build}" in
deps) deps ;;
build) build; echo "Built: $B/mh4u-linux" ;;
test) build "${TESTS[@]}"
      "$B/mh4u-linux-core-test"; "$B/mh4u-platform-test"
      SDL_AUDIO_DRIVER=dummy "$B/mh4u-linux-test" native-display
      "$B/mh4u-postfx-test" ;;  # needs a display and Vulkan
install) build; cmake --install "$B" ;;  # DESTDIR is read by cmake; run with sudo if PREFIX needs it
run) build; exec "$B/mh4u-linux" ;;
package)
      build
      stage="$ROOT/build/package/mh4u-linux"
      rm -rf "$stage"
      DESTDIR= cmake --install "$B" --prefix "$stage" >/dev/null
      if [ -n "${BUNDLE_SDL:-}" ]; then mkdir -p "$stage/lib"; cp -L "$BUNDLE_SDL" "$stage/lib/libSDL3.so.0"; fi
      out="$ROOT/build/mh4u-linux-$(uname -m).tar.gz"
      tar -C "$ROOT/build/package" -czf "$out" mh4u-linux
      (cd "$ROOT/build" && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
      echo "Packed: $out (needs this machine's glibc or newer; run mh4u-linux/bin/mh4u-linux)" ;;
clean) rm -rf "$B" "$ROOT/build/pgo" ;;
*) echo "usage: $0 [build|deps|test|install|run|package|clean]" >&2; exit 2 ;;
esac
