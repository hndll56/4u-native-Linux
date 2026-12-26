#!/usr/bin/env python3
"""A tiny ARM program for trying mh4u-linux without game data: it paints the top screen red and the bottom screen green,
then sleeps for ever. Writes program.elf, the same program as a game folder (game/) and, through the recompiler and
the --linux build, its code library.

    python3 mh4n/tools/tests/make_linux_screen_program.py OUTPUT_FOLDER [--cc gcc]
"""
import argparse
import os
import struct
import sys
import types

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, TOOLS)

import build_game  # noqa: E402
import recompile  # noqa: E402
from recomp import build as rbuild  # noqa: E402
from recomp.analysis import Image  # noqa: E402

BASE = 0x00100000
# The framebuffers the display shows before a program sets any (virtual addresses of VRAM).
TOP, BOTTOM = 0x1F000000 + 0x1E6000, 0x1F000000 + 0x48F000


def program() -> bytes:
    words, literals = [], []

    def ldr(reg, value):
        literals.append((len(words), value))
        words.append(0xE59F0000 | (reg << 12))

    def branch(base, target):
        words.append(base | ((target - len(words) - 2) & 0xFFFFFF))

    def fill(address, size, colour):  # colour: (b, g, r); 12 bytes are four pixels
        pattern = bytes(colour) * 4
        ldr(0, address)
        for reg, value in zip((3, 4, 5), struct.unpack("<3I", pattern)):
            ldr(reg, value)
        ldr(2, size // 12)
        loop = len(words)
        words.append(0xE8A00038)  # stmia r0!, {r3, r4, r5}
        words.append(0xE2522001)  # subs r2, r2, #1
        branch(0x1A000000, loop)  # bne loop

    fill(TOP, 400 * 240 * 3, (0, 0, 255))
    fill(BOTTOM, 320 * 240 * 3, (0, 255, 0))
    sleep = len(words)
    ldr(0, 16_000_000)        # ns, low word
    words.append(0xE3A01000)  # mov r1, #0
    words.append(0xEF00000A)  # svc SleepThread
    branch(0xEA000000, sleep)
    for at, value in literals:
        words[at] |= 4 * (len(words) - at - 2)
        words.append(value)
    return struct.pack(f"<{len(words)}I", *words)


def elf(code: bytes) -> bytes:
    header = b"\x7fELF\x01\x01\x01" + bytes(9)
    header += struct.pack("<HHIIIIIHHHHHH", 2, 40, 1, BASE, 52, 0, 0, 52, 32, 1, 0, 0, 0)
    segment = struct.pack("<8I", 1, 84, BASE, BASE, len(code), len(code), 5, 0x1000)
    return header + segment + code


def write_game_folder(folder: str, code: bytes) -> None:
    """The same program as a game folder (a made-up exheader.bin and code.bin), for a profile."""
    os.makedirs(folder, exist_ok=True)
    exheader = bytearray(0x800)
    exheader[0:8] = b"SYNTH\0\0\0"
    for at, address, pages, size in ((0x10, BASE, 1, len(code)), (0x20, BASE + 0x1000, 0, 0), (0x30, BASE + 0x1000, 0, 0)):
        struct.pack_into("<III", exheader, at, address, pages, size)
    struct.pack_into("<I", exheader, 0x1C, 0x4000)                 # stack
    struct.pack_into("<Q", exheader, 0x200, 0x0004000000DEAD00)    # a program id of no real title
    exheader[0x20F] = 0x30                                         # main thread priority
    with open(os.path.join(folder, "exheader.bin"), "wb") as f:
        f.write(exheader)
    with open(os.path.join(folder, "code.bin"), "wb") as f:
        f.write(code.ljust(0x1000, b"\0"))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("out")
    ap.add_argument("--cc", default="gcc")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    code = program()
    with open(os.path.join(a.out, "program.elf"), "wb") as f:
        f.write(elf(code))
    write_game_folder(os.path.join(a.out, "game"), code)
    src = os.path.join(a.out, "src")
    recompile.recompile(Image(code, BASE, len(code)), {BASE: "arm"}, src, log=lambda *_: None)
    args = types.SimpleNamespace(out=a.out, fetch_compiler=False, cc=a.cc, android=False, pc=False, linux=True,
                                 native=True, deterministic=False, opt="O1", jobs=1)
    build_game.compile_library(args, src, 0, rbuild.native_defines(True, False))


if __name__ == "__main__":
    main()
