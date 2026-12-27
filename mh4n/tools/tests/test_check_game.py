"""check_game.py with synthetic data (no game files): dump reading is replaced, the decisions are real."""
import hashlib, json, os, struct, sys, tempfile, unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import check_game  # noqa: E402

CODE = b"synthetic code"
UPDATE_US, GAME_US, GAME_EU = 0x0004000E00126300, 0x0004000000126300, 0x0004000000126100


class CheckGame(unittest.TestCase):
    def run_check(self, ids, code=CODE, heavenfall=False, base="base", key="usa_v130"):
        def extract(path, out, with_romfs=False):
            for name, data in (("exheader.bin", b"x"), ("code.bin", code)):
                with open(os.path.join(out, name), "wb") as f:
                    f.write(data)
        with tempfile.TemporaryDirectory() as tmp:
            table = os.path.join(tmp, "v.json")
            with open(table, "w") as f:
                json.dump({"versions": [{"key": key, "name": "T", "target": True, "update_title_id": f"{UPDATE_US:016X}",
                                         "code_sha1": hashlib.sha1(CODE).hexdigest()}]}, f)
            with mock.patch.object(check_game, "program_id", lambda p: ids[p]), \
                    mock.patch.object(check_game.extract_ncch, "extract", extract), \
                    mock.patch.object(check_game.exh, "parse", lambda b: None), \
                    mock.patch.object(check_game.codebin2elf, "load_code", lambda h, raw: raw):
                return check_game.check("update", base, heavenfall, table)

    def refused(self, text, *a, **k):
        with self.assertRaisesRegex(check_game.Incompatible, text):
            self.run_check(*a, **k)

    def test_supported_pair(self):
        self.assertEqual(self.run_check({"update": UPDATE_US, "base": GAME_US}, heavenfall=True)["key"], "usa_v130")

    def test_refusals(self):
        good = {"update": UPDATE_US, "base": GAME_US}
        self.refused("different regions", {"update": UPDATE_US, "base": GAME_EU})
        self.refused("not a Monster Hunter", {"update": GAME_US, "base": GAME_US})
        self.refused("not a known", good, code=b"modified")
        self.refused("Heavenfall does not support", good, heavenfall=True, key="other")

    def test_synthetic_cia_through_the_real_parser(self):
        with tempfile.TemporaryDirectory() as tmp:
            update = os.path.join(tmp, "update.cia")
            table = os.path.join(tmp, "v.json")
            with open(update, "wb") as f:
                f.write(synthetic_cia(UPDATE_US, CODE.ljust(0x200, b"\0")))
            with open(table, "w") as f:
                json.dump({"versions": [{"key": "usa_v130", "name": "T", "target": True,
                                         "update_title_id": f"{UPDATE_US:016X}",
                                         "code_sha1": hashlib.sha1(CODE.ljust(0x200, b"\0")).hexdigest()}]}, f)
            self.assertEqual(check_game.check(update, versions_path=table)["key"], "usa_v130")
            with self.assertRaisesRegex(check_game.Incompatible, "not a known"):
                check_game.check(update)  # against the real table


def synthetic_cia(title: int, code: bytes) -> bytes:
    exheader = bytearray(0x800)  # .code stored uncompressed (flag 0)
    exefs = bytearray(0x200)
    struct.pack_into("<8sII", exefs, 0, b".code", 0, len(code))
    exefs += code
    ncch = bytearray(0x200)
    ncch[0x100:0x104] = b"NCCH"
    struct.pack_into("<Q", ncch, 0x118, title)
    struct.pack_into("<I", ncch, 0x180, 0x400)
    ncch[0x188 + 7] = 0x04  # no crypto
    struct.pack_into("<II", ncch, 0x1A0, (0x200 + 0x800) // 0x200, (len(exefs) + 0x1FF) // 0x200)
    content = bytes(ncch + exheader + exefs.ljust((len(exefs) + 0x1FF) // 0x200 * 0x200, b"\0"))
    th = 4 + 0x13C
    tmd = bytearray(th + 0xC4 + 0x24 * 64 + 0x30)
    struct.pack_into(">I", tmd, 0, 0x10004)
    struct.pack_into(">Q", tmd, th + 0x4C, title)
    struct.pack_into(">H", tmd, th + 0x9E, 1)
    struct.pack_into(">IHHQ", tmd, th + 0xC4 + 0x24 * 64, 0, 0, 0, len(content))
    header = struct.pack("<IHHIIIIQ", 0x2020, 0, 0, 0, 0, len(tmd), 0, len(content)).ljust(0x2040, b"\0")
    return header + bytes(tmd).ljust((len(tmd) + 63) // 64 * 64, b"\0") + content


if __name__ == "__main__":
    unittest.main()
