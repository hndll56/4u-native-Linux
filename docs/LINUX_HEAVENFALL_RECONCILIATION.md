# Source reconciliation and Heavenfall status (2026-12-27)

> Historical. Superseded by [HEAVENFALL_LINUX.md](HEAVENFALL_LINUX.md) and [LINUX_CHANGES.md](LINUX_CHANGES.md).

## Sources
| Source | Commit |
|---|---|
| Supplied archive | identical (diff -rq) to 4u-native-Linux `feat/launcher-redesign` 8713ac22021f384ab5d38018be61b9ec19739941 |
| 4u-native-Linux `main` | 243a0d8e0703c355d7615f285e384f4fd8bf1435 (one commit behind that branch) |
| Heavenfall `main` | 2eb55a1e82d06851a33b1f72bb4670f09649ba30 |
| Heavenfall selected: tag v0.5.0 | 6dac85b7d8a99285a49a3bd7c2dd8bee853dc196 |
| Heavenfall-Ports-recomp (reference only) `main` | d1bb242c500b4ca1cd9b0926500d8f5e91a8dcf2 |

No merge conflicts: the feature branch is the base.

## How Heavenfall reaches a recompiled game
- The documented "PC port" is a separate Windows program (Heavenfall-Ports-recomp), not this runtime.
- The upstream CLI has a Linux-capable route:
  `python3 -m core --rom <base> --code <1.1 update> --port --out <user>/load/mods/HeavenfallBeta`
  (needs the `zstandard` Python package).
- The result carries `recomp.json`, naming code placed past the game's data. Ports-recomp's `mh4n/tools/code_mods.py`
  reads it; this repository's recompiler does not. **Until that support is ported, Heavenfall cannot work here.**
- The code change also means the code library must be recompiled once per installed Heavenfall code version.

## Changed in this delivery
- `core/heavenfall_repo.{h,cpp}`: tagged-release download, verification, update, offline detection.
- `core/heavenfall.cpp`: pass `--code`, which `--port` requires.
- `tests/heavenfall_repo_test.cpp` (real network): passed, 0 failures, compiled directly with g++.

## Not done / not verified
- The manager is not wired into the UI or first launch. Nothing builds or enables the mod automatically.
- The full CMake build and existing tests were not run (SDL3 was not installed here).
- No game files, GPU or controller: no mod build and no game launch were tried.
