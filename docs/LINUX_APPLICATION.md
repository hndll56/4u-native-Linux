# Linux application (unofficial, modified version)

> The launcher screens described here were replaced: see LINUX_LAUNCHER.md.


`mh4u-linux` with no arguments opens the game list. Not yet tested with a real game.

- **Games**: the saved profiles; select one and Launch. A profile with a missing file says why.
- **Add game**: choose the folder with your dumps, Check, Prepare. Or "Add existing" for a game folder and code library
  you already have (they are referenced, not copied).
- **Settings**: renderer, internal resolution, render thread, screen layout, VSync, fullscreen, sound, volume, stick
  deadzones, keyboard keys, tools folder, compiler, folders.
- **While running**: Esc opens the game menu (screen updates/s, recent errors, Resume, Exit game). F11 fullscreen.
  The left mouse button on the bottom screen is the stylus (while the mouse is the camera, hold Left Alt).

The game is not paused while the menu is open. Closing the window ends the run.

    mh4u-linux GAME --code LIB        run a game folder directly
    --page main|add|settings, --gpu NAME, --user DIR, --frames N, --screenshot FILE

Folder dialogs need a desktop portal or zenity; without one, type the path.

## Code
linux_main.cpp (window, loop), linux_ui.* (screens), linux_session.* (runtime thread), core/ (settings, profiles,
source detection, preparation, launch arguments), linux_events.h, linux_layout.h, linux_paths.h.

## Deferred
Removing or renaming profiles, DLC and mods, save import/export, controller button remapping, pause, packaging,
desktop file and icon.
