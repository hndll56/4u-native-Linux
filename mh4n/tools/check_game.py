#!/usr/bin/env python3
"""Refuses, before anything is extracted or built, dumps the port (or Heavenfall) cannot use.

The identity of an executable is the SHA-1 of its decompressed code.bin (config/versions.json). Reads the dumps only.

    python3 tools/check_game.py --dump UPDATE.cia [--base GAME.3ds] [--heavenfall]
"""
from __future__ import annotations

import argparse
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import codebin2elf  # noqa: E402
import exheader as exh  # noqa: E402
import extract_ncch  # noqa: E402
import game_version  # noqa: E402

# what Heavenfall's --port mode supports (core/app/cli.py)
HEAVENFALL_VERSIONS = ("usa_v130", "eur_v110")
TITLES = (0x00126300, 0x00126100)
GAME_HIGH, UPDATE_HIGH = 0x00040000, 0x0004000E


class Incompatible(ValueError):
    pass


def program_id(path: str) -> int:
    with open(path, "rb") as f:
        kind = extract_ncch.detect(f)
        if kind == "ncsd":
            base = extract_ncch.ncsd_partition0(f)[0]
        elif kind == "cia":
            content = extract_ncch.cia_content0(f)
            if content.encrypted:
                raise Incompatible(f"{os.path.basename(path)} is encrypted: use a decrypted copy of your own")
            base = content.offset
        else:
            base = 0
        ncch = extract_ncch.parse_ncch(f, base)
    if not ncch.no_crypto:
        raise Incompatible(f"{os.path.basename(path)} is encrypted: use a decrypted copy of your own")
    return ncch.program_id


def check(update: str, base: str | None = None, heavenfall: bool = False, versions_path: str | None = None) -> dict:
    """The update's version entry, or Incompatible saying why not."""
    versions = game_version.load_versions(versions_path)
    runs = ", ".join(v["name"] for v in versions if game_version.buildable(v) and not v.get("mod_base_only"))
    uid = program_id(update)
    if uid >> 32 != UPDATE_HIGH or uid & 0xFFFFFFFF not in TITLES:
        raise Incompatible(f"the update file is not a Monster Hunter 4 Ultimate update (title {uid:016X})")
    if base:
        bid = program_id(base)
        if bid >> 32 != GAME_HIGH or bid & 0xFFFFFFFF not in TITLES:
            raise Incompatible(f"the game file is not Monster Hunter 4 Ultimate (title {bid:016X})")
        if bid & 0xFFFFFFFF != uid & 0xFFFFFFFF:
            raise Incompatible("the game and the update are of different regions")
    with tempfile.TemporaryDirectory(prefix="mh4u-check-") as tmp:
        extract_ncch.extract(update, tmp)
        with open(os.path.join(tmp, "exheader.bin"), "rb") as f:
            header = exh.parse(f.read())
        with open(os.path.join(tmp, "code.bin"), "rb") as f:
            code = codebin2elf.load_code(header, f.read())
    version = game_version.by_code(code, versions)
    if version is None:
        raise Incompatible(f"this update's executable is not a known one (another version, modified or damaged). "
                           f"Supported: {runs}")
    if (not game_version.buildable(version) or version.get("mod_base_only")
            or int(version.get("update_title_id", "0"), 16) != uid):
        raise Incompatible(f"{version['name']} cannot be built. Supported: {runs}")
    if heavenfall and version["key"] not in HEAVENFALL_VERSIONS:
        raise Incompatible(f"Heavenfall does not support {version['name']}")
    return version


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--dump", required=True, help="the update .cia")
    ap.add_argument("--base", help="the game's dump")
    ap.add_argument("--heavenfall", action="store_true")
    args = ap.parse_args(argv)
    try:
        version = check(args.dump, args.base, args.heavenfall)
    except (Incompatible, ValueError, OSError) as error:
        print(f"Incompatible game files: {error}", file=sys.stderr)
        return 1
    print(f"compatible: {version['name']} ({version['key']})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
