# 4u-native Linux port (Phase 3 patch)

This source tree is based on upstream 1.2.1 with the supplied `linux-port-step4.patch` applied to a clean upstream base.

## Arch Linux build prerequisites

Install the common build dependencies (the exact package set may vary with the repository's current CMake requirements):

```fish
sudo pacman -S --needed base-devel cmake ninja git python sdl3 vulkan-headers vulkan-icd-loader
```

Ensure SDL3 development files are installed and discoverable by CMake. The project requests SDL3 >= 3.4.18; if the repository package is older, build/install a compatible SDL3 release and point `CMAKE_PREFIX_PATH` to its prefix.

From the repository root:

```fish
cmake -S app_native -B build-app -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DMH4N_DIR="$PWD/mh4n" \
  -DCMAKE_PREFIX_PATH=/usr
cmake --build build-app --target mh4u-linux mh4u-linux-test mh4u-linux-core-test
```

Run tests:

```fish
./build-app/mh4u-linux-core-test
SDL_AUDIODRIVER=dummy ./build-app/mh4u-linux-test native-display
python3 mh4n/tools/tests/test_linux_library.py
```

Run the application:

```fish
./build-app/mh4u-linux
```

## Important validation boundary

The patch author reports Phase 3 implementation and synthetic tests. This packaged source has **not** been compiled in this environment. A successful build does not establish that a real MH4U dump can be prepared or played. Real game, physical GPU, audio output, controllers, and a normal desktop Wayland/X11 session remain separate acceptance tests.

## Applying the patch yourself

This archive already contains the patch's source changes. Do not apply `linux-port-step4.patch` again on top of this tree. If applying to a separate clean upstream checkout, use:

```bash
git apply --check /path/to/linux-port-step4.patch
git apply /path/to/linux-port-step4.patch
```
