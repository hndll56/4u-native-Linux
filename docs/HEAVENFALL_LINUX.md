# Heavenfall on the native Linux runtime

## Source of the runtime changes
`mh4n/` carries the diff of Heavenfall-Ports-recomp (d1bb242, GPL-3.0) since 4u-native 1.2.1 (498d508), applied
three-way with the Linux changes kept: recomp.json (formats 1 and 2), pack checks, object cache, fault map, HD texture
recut, screen and HUD work, scheduler and memory changes. The only conflicts were in `build_game.py`. Also taken:
`app_native/pc/zigcc.c` (a tool test compares against it) and `heavenfall/c/app_groups.h` with its licence
(`mh4n/port/src/hooks.cpp` includes it). The fork's other Android, Windows and app-side changes were not taken.
The runtime diff was compiled and tested, not reviewed line by line.

## Flow (`app_native/linux/core/heavenfall_install.cpp`)
Source (newest `vX.Y.Z` tag) -> `check_game.py --heavenfall` -> Python environment -> `python3 -m core --port` into
staging -> `build_game.py --linux` against the staged mod -> library loaded and checked -> activation.

## Compatibility
USA v1.3.0 and EUR v1.1.0 updates only, identified by the SHA-1 of the decompressed code.bin (config/versions.json);
the base game must be of the same region. Anything else stops before the mod is made or compiled.

## Python environment
`$XDG_DATA_HOME/mh4u-linux-unofficial/python-env`, made with `python -m venv` (Python 3.10+). zstandard and numpy are
installed at the release's pinned versions, or the ranges of its pyproject.toml if a pin cannot be installed. An
unfinished environment, or one of an upgraded Python, is made again. The system Python is not changed. If no
environment can be made, the system Python is used only if it already has both packages. To reset: delete the folder.
Debian and Ubuntu need the `python3-venv` package. The first run needs the internet.

## Activation and recovery
- Libraries go to a new folder under `<profile>/heavenfall/builds/`; the one in use is not removed before the new
  one is active. The game's own library in `<profile>/code/` is never touched.
- `activation.ini` is a journal written before the first live change; writing `current.ini` is the commit. After a
  crash or failed write, the next start or installation finishes or undoes it.
- A failed `load_order.txt` backup, copy or symlink stops the installation.
- One installation per profile at a time (`heavenfall/.lock`).

## When it is rebuilt
The release, options, dumps, recompiler or any code file of another code mod changes: `code.{bin,ips,bps}` (in the
mod folder or `exefs/`), `exheader.bin`, `recomp.json`, or their load order. Launch loads Heavenfall only if all
of that and the library still match; otherwise the game's own library is used. Data-only mods do not count.

Installations made by an earlier launcher build count as outdated and are rebuilt.

A hand-copied HeavenfallBeta (no marker file) is not touched automatically; "Update Heavenfall" moves it to
`_HeavenfallBeta.user-backup`. Offline, the installed release is used.

## Not verified
No game dumps, GPU or controller: the real Heavenfall CLI run, a real modded compile and gameplay are untested.
`heavenfall_install_test` uses stand-ins for the CLI, `check_game.py` and `build_game.py`.
