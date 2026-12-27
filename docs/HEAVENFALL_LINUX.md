# Heavenfall on the native Linux runtime

## recomp.json support
`mh4n/tools` carries the implementation of Heavenfall-Ports-recomp (commit d1bb242, GPL-3.0), merged three ways
over 4u-native 1.2.1 (498d508) with the Linux changes kept. The two conflicts were in `build_game.py`.

- `code_mods.load_manifest`: formats 1 and 2; title, code SHA-1, ranges inside the exheader's extension, entry
  alignment and mode; packs: path inside `romfs/`, SHA-1, whole pages in the heap, no overlap.
- `analysis.py`, `recompile.py`: the extension and each pack are recompiled at their own addresses.
- The library exports `rc_ext_*` (already checked by the runtime) and `rc_pack_*`, checked before the game runs by
  `native/src/services/fs/pack_check.cpp` (taken from the same commit).
- `recomp/objcache.py`, `units.py`: compiled objects are reused by content, compiler and flags.

Not taken: the fork's Android and Windows builder scripts and its other runtime changes (fault map, HD texture
recut, screen and HUD work, scheduler and memory changes). Whether v0.5.0 needs any of those to play correctly is
unknown until it is run with game files.

## Flow (`app_native/linux/core/heavenfall_install.cpp`)
Source (newest `vX.Y.Z` tag) -> zstandard check -> `python3 -m core --port` into staging -> `build_game.py --linux`
against the staged mod -> the library is loaded and checked -> mod and `current.ini` switched.

- The game's own library in `<profile>/code/` is never replaced. Heavenfall's is in `<profile>/heavenfall/builds/`.
- Nothing is rebuilt at launch. A rebuild happens when the release, options, dumps, recompiler or other code mods
  change. The object cache (`$XDG_CACHE_HOME/.../objects`) limits it to changed units; how many units a real
  Heavenfall build shares with the unmodded game has not been measured.
- A failure before activation changes nothing. A failure during it restores the previous mod.
- Launch loads the mod only if the mod's code, exheader, recomp.json and the library match what was verified.
- A hand-copied HeavenfallBeta (no marker file) is not touched automatically. "Update Heavenfall" moves it to
  `_HeavenfallBeta.user-backup` and installs over it.
- Offline: the installed release is used.

## Heavenfall menu
The launcher has a Heavenfall page. It opens after the first installation. Options are saved once a build with them
is installed; changed options rebuild the Heavenfall library.

## Not verified
No game dumps, GPU or controller were available: the real Heavenfall CLI run, the compile of a real modded game and
gameplay are untested. `heavenfall_install_test` uses stand-ins for the CLI and `build_game.py`. The runtime change
(`pack_check.cpp`) was built on Linux only, not for Android or Windows. The fork's tests of its Android builder
were not taken over.
