# MH4U Linux launcher (unofficial)

## Arch Linux
    sudo pacman -S --needed base-devel cmake ninja git python clang vulkan-headers vulkan-icd-loader
    # a Vulkan driver for your GPU: vulkan-radeon, vulkan-intel or nvidia-utils
    # SDL3 >= 3.4.18: `sudo pacman -S sdl3` (check `pacman -Q sdl3`), or build it from source
    # optional: xdg-desktop-portal plus a backend, or zenity, for the file dialogs

    cmake -S app_native -B build-app -G Ninja -DCMAKE_BUILD_TYPE=Release -DMH4N_DIR="$PWD/mh4n"
    cmake --build build-app --target mh4u-linux
    ./build-app/mh4u-linux

Keep the source folder: setup runs `mh4n/tools/build_game.py` from it.

## First run
1. Choose your own decrypted Base Game CIA and Update CIA (USA v1.3.0 or EUR v1.1.0, same region).
2. Press **Prepare Game**. A failure or a cancel leaves any earlier installation in use.
3. Keep both CIA files where they are: the game reads its data from them.

Data: `~/.local/share/mh4u-linux-unofficial/`. Log of the last setup: `~/.local/state/mh4u-linux-unofficial/preparation.log`.
Older installations stay under `profiles/`; delete them by hand to free space.

## Your own artwork
Put `banner.png` (wide) and/or `logo.png` in `~/.local/share/mh4u-linux-unofficial/art/`. None is shipped.
