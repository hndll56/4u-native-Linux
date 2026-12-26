#!/usr/bin/env python3
"""The desktop Linux code library, end to end without game data: hand-written ARM code goes through the real recompiler
and build_game.py's compile step, and a small C host loads the .so with dlopen and runs it.

    python3 mh4n/tools/tests/test_linux_library.py
"""
import os
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
import types
import unittest

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, TOOLS)

import build_game  # noqa: E402
import recompile  # noqa: E402
from recomp import build as rbuild  # noqa: E402
from recomp.analysis import Image  # noqa: E402

BASE = 0x00100000
ADD = [0xE0800001, 0xE12FFF1E]  # add r0, r0, r1; bx lr
SUM = [0xE3A01000, 0xE0811000, 0xE2500001, 0x1AFFFFFC, 0xE1A00001, 0xE12FFF1E]  # r0 = 1 + 2 + ... + r0

HOST_C = r"""
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include "recomp.h"
static int failed;
static void call(RCtx *c, u32 t) { (void)c; (void)t; failed = 1; }
static void svc(RCtx *c, u32 i, u32 n) { (void)c; (void)i; (void)n; failed = 1; }
static void trap(RCtx *c, u32 p, u32 k) { (void)c; (void)p; (void)k; failed = 1; }
static void bad(RCtx *c, u32 g, u32 e) { (void)c; (void)g; (void)e; failed = 1; }
static void budget(RCtx *c) { (void)c; }
int main(int argc, char **argv) {
    void *lib = dlopen(argv[argc - 1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    const u32 *mode = (const u32 *)dlsym(lib, "rc_build_mode");
    int (*init)(const RHost *, RCodeInfo *) = (int (*)(const RHost *, RCodeInfo *))dlsym(lib, "rc_code_init");
    if (!mode || !init || dlsym(lib, "rc_call")) { fprintf(stderr, "wrong exports\n"); return 1; }
    static volatile u32 preempt;
    RHost h = {0};
    h.version = RC_HOST_VERSION; h.ctx_size = sizeof(RCtx);
    h.call = call; h.svc = svc; h.trap = trap; h.bad_return = bad; h.budget = budget; h.preempt_flag = &preempt;
    RCodeInfo info;
    if (!init(&h, &info) || info.count != 2) { fprintf(stderr, "rc_code_init failed\n"); return 1; }
    RCtx c;
    memset(&c, 0, sizeof c);
    c.budget = 1000000; c.r[14] = 0xFFFF0000u; c.r[0] = 40; c.r[1] = 2;
    info.table[0].fn(&c);
    u32 sum = c.r[0];
    c.r[14] = 0xFFFF0000u; c.r[0] = 100;
    info.table[1].fn(&c);
    printf("%u %u %u %d\n", *mode, sum, c.r[0], failed);
    return 0;
}
"""


@unittest.skipUnless(sys.platform.startswith("linux") and platform.machine() == "x86_64", "Linux x86-64 only")
class LinuxLibraryTest(unittest.TestCase):
    def build_and_run(self, deterministic, cc):
        with tempfile.TemporaryDirectory() as tmp:
            words = ADD + SUM
            code = struct.pack(f"<{len(words)}I", *words)
            out = os.path.join(tmp, "game")
            img = Image(code, BASE, len(code))
            recompile.recompile(img, {BASE: "arm", BASE + 4 * len(ADD): "arm"}, out, log=lambda *_: None)
            args = types.SimpleNamespace(out=tmp, fetch_compiler=False, cc=cc, android=False, pc=False, linux=True,
                                         native=True, deterministic=deterministic, opt="O1", jobs=1)
            lib, name = build_game.compile_library(args, out, 0, rbuild.native_defines(True, deterministic))
            self.assertEqual(name, build_game.linux_library_name(deterministic))
            self.assertEqual(build_game.linux_library_problems(lib), [])
            with open(build_game.id_path(lib)) as f:
                self.assertEqual(f.read().strip(), build_game.code_library_id(True, deterministic, linux=True))
            host_c, host = os.path.join(tmp, "host.c"), os.path.join(tmp, "host")
            with open(host_c, "w") as f:
                f.write(HOST_C)
            subprocess.run([cc, "-DRC_NATIVE", f"-I{rbuild.RUNTIME}", host_c, "-o", host, "-ldl"], check=True)
            r = subprocess.run([host, lib], capture_output=True, text=True, check=True)
            self.assertEqual(r.stdout.split(), ["2" if deterministic else "1", "42", "5050", "0"])

    def test_compilers(self):
        compilers = [c for c in ("gcc", "clang") if shutil.which(c)]
        self.assertTrue(compilers, "no C compiler")
        for cc in compilers:
            for deterministic in (False, True):
                with self.subTest(cc=cc, deterministic=deterministic):
                    self.build_and_run(deterministic, cc)

    def test_ids_are_its_own(self):
        linux = build_game.code_library_id(True, linux=True)
        self.assertNotEqual(linux, build_game.code_library_id(True))
        self.assertNotEqual(linux, build_game.code_library_id(True, pc=True))


if __name__ == "__main__":
    unittest.main()
