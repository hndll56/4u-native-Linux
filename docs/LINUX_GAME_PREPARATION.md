# Game preparation

## What is reused
- `fs::dump::FindNcch`: classifies each .3ds/.cci/.cxi/.cia by title id, and detects encrypted files.
- `fs::dump::PrepareGameFolder(base, update, folder)`: writes exheader.bin, code.bin, icon.bin, source.txt, info.txt.
  It checks encryption, title and region, but not the game's version. It deletes romfs.bin and update_romfs.bin in
  its target and writes non-atomically, so it is only ever given a new staging folder.
- `check_game.py`: refuses an unsupported version or region before anything is extracted or compiled.
- `build_game.py --linux`: checks the version (config/versions.json: USA v1.3.0 or EUR v1.1.0) and builds the library.

## Steps
1. profiles/.staging-<pid>-<n>/ (with a marker file)
2. check_game.py, then PrepareGameFolder into staging/game
3. build_game.py into staging/work, in its own process group (Cancel ends the compilers too)
4. the .so and .id move to staging/code, staging/work is removed, profile.ini is written
5. the folder is renamed to profiles/<id>/

On failure or cancel the staging folder is removed. At start, staging folders of processes that are gone are removed.
The dumps are only read. source.txt holds their absolute paths: moving or deleting them breaks the profile.
Paths with line breaks or trailing spaces are refused. Only the chosen folder is searched, not its subfolders.

## Rebuild Code Library
The update is checked first. The new .so and .id are copied beside the old pair, the old pair is backed up (.bak; a
failed backup stops it), and a journal (`code/.rebuild-journal`) covers the two renames. A cut replacement is undone at
the next start.

## Needs
Python 3, the repo's mh4n/tools and mh4n/config, and a C compiler (or "Download a compiler", which fetches Zig into
the staging folder, so it downloads again on every preparation). A preparation takes several GB while it runs
(estimate, not measured).

## Validation
check_game.py: a synthetic CIA through the real parser, and its decisions with stand-ins. The rebuild replacement and
recovery: unit tests with a stand-in recompiler. No real dump has been checked or prepared.
