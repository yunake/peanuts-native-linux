"""Synthetic PFS0 and NCZ fixtures, no console keys or game files."""
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

import zstandard as zstd

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scripts.reblock_nsz import BLOCK, HEAD, reblock


def image(data, stream):
    names = b"test.ncz\0plain.nca\0"
    header = bytes(HEAD) + struct.pack("<8sQ", b"NCZSECTN", 1)
    entry = header + struct.pack("<QQQ40x", HEAD, len(data), 1) + stream
    return (struct.pack("<4sII4x", b"PFS0", 2, len(names)) +
            struct.pack("<QQI4x", 0, len(entry), 0) +
            struct.pack("<QQI4x", len(entry), 4, 9) +
            names + entry + b"tail")


class Reblock(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.src = Path(tmp.name) / "original.nsz"
        self.out = Path(tmp.name) / "converted.nsz"
        self.data = bytes(BLOCK) + os.urandom(BLOCK) + b"last bytes"
        self.stream = zstd.ZstdCompressor(write_checksum=True).compress(self.data)
        self.src.write_bytes(image(self.data, self.stream))

    def test_conversion(self):
        reblock(self.src, self.out)
        self.assertEqual(self.src.read_bytes(), image(self.data, self.stream))
        out = self.out.read_bytes()
        off = out.index(b"NCZBLOCK")
        self.assertEqual(struct.unpack_from("<BBBBIQ", out, off + 8), (2, 1, 0, 20, 3, len(self.data)))
        pos = off + 36
        for i, size in enumerate(struct.unpack_from("<3I", out, off + 24)):
            expected = self.data[i * BLOCK:(i + 1) * BLOCK]
            chunk = out[pos:pos + size]
            if size < len(expected):
                chunk = zstd.ZstdDecompressor().decompress(chunk)
            self.assertEqual(chunk, expected)
            pos += size
        self.assertEqual(pos, 64 + len(b"test.ncz\0plain.nca\0") + struct.unpack_from("<Q", out, 40)[0])
        self.assertEqual(out[pos:], b"tail")
        again = self.out.with_suffix(".second.nsz")
        reblock(self.out, again)
        self.assertEqual(again.read_bytes(), out)

    def test_refuse_overwrite(self):
        self.out.write_bytes(b"existing")
        with self.assertRaises(FileExistsError):
            reblock(self.src, self.out)
        self.assertEqual(self.out.read_bytes(), b"existing")

    def test_invalid(self):
        for data in (b"wrong", self.src.read_bytes()[:-1], image(self.data, self.stream[:-1]),
                     image(self.data, self.stream + b"extra"), image(b"short", self.stream)):
            self.src.write_bytes(data)
            with self.assertRaises(ValueError):
                reblock(self.src, self.out)
            self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
