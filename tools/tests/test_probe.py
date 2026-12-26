"""p4u2_probe.py の、Windows に依存しない部分のテスト（python -m unittest discover tools/tests）"""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import p4u2_probe as p  # noqa: E402


class ProbeTests(unittest.TestCase):
    def test_parse_int(self):
        self.assertEqual(p.parse_int("0x1A"), 26)
        self.assertEqual(p.parse_int("-5"), -5)
        self.assertEqual(p.parse_int("1_000"), 1000)

    def test_addr_expr_and_resolve(self):
        e = p.AddrExpr.parse("$main+0x2000, 0x10, 0x8")
        self.assertEqual((e.module, e.base, e.offsets), ("$main", 0x2000, [0x10, 0x8]))
        mem = {0x140002000: (0x300000000).to_bytes(8, "little"),
               0x300000010: (0x400000000).to_bytes(8, "little")}
        read = lambda a, n: mem.get(a)
        mb = lambda name: 0x140000000 if name == "$main" else 0
        self.assertEqual(p.resolve(e, read, mb, 8), 0x400000008)
        mem[0x300000010] = (0).to_bytes(8, "little")
        self.assertIsNone(p.resolve(e, read, mb, 8))
        self.assertIsNone(p.resolve(p.AddrExpr.parse("x.dll+0x1"), read, mb, 8))
        with self.assertRaises(ValueError):
            p.AddrExpr.parse("+0x10")
        # C++ 側と同じ書き方を受けること
        self.assertEqual(p.AddrExpr.parse("P4U2.exe+0x10").module, "p4u2.exe")

    def test_scan_buffer(self):
        buf = bytearray(64)
        struct.pack_into("<i", buf, 8, 11000)
        struct.pack_into("<i", buf, 21, 11000)   # 4 の倍数でない位置は数えない
        struct.pack_into("<f", buf, 40, 1.5)
        self.assertEqual(p.scan_buffer(bytes(buf), 0x1000, "i32", 11000), [0x1008])
        self.assertEqual(p.scan_buffer(bytes(buf), 0x1000, "i32", 11000, align=1), [0x1008, 0x1015])
        self.assertEqual(p.scan_buffer(bytes(buf), 0, "f32", 1.5), [40])

    def test_keep(self):
        self.assertTrue(p.keep("eq", 1, 5, 5))
        self.assertTrue(p.keep("changed", 1, 2))
        self.assertFalse(p.keep("unchanged", 1, 2))
        self.assertTrue(p.keep("dec", 10, 9))
        self.assertFalse(p.keep("inc", None, 9))
        self.assertFalse(p.keep("eq", 1, None, 1))
        self.assertTrue(p.keep("eq", 0, 1.00001, 1.0))
        with self.assertRaises(ValueError):
            p.keep("xx", 1, 1)

    def test_describe(self):
        self.assertEqual(p.describe(0x140001234, 0x140000000, 0x10000), "$main+0x1234")
        self.assertIn("ヒープ", p.describe(0x500000000, 0x140000000, 0x10000))


if __name__ == "__main__":
    unittest.main()
