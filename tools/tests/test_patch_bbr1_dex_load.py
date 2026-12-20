import hashlib
import importlib.util
import pathlib
import struct
import unittest
import zlib

SCRIPT = pathlib.Path(__file__).parents[1] / "patch_bbr1_dex_load.py"
SPEC = importlib.util.spec_from_file_location("patch_bbr1_dex_load", SCRIPT)
PATCHER = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(PATCHER)


def make_dex(strings: list[bytes]) -> bytes:
    header = bytearray(112)
    header[:8] = b"dex\n035\0"
    struct.pack_into("<I", header, 32, 112)  # file_size
    struct.pack_into("<I", header, 36, 112)  # header_size
    struct.pack_into("<I", header, 40, 0x12345678)  # endian_tag
    string_ids_off = len(header)
    struct.pack_into("<II", header, 56, len(strings), string_ids_off)
    ids = bytearray(len(strings) * 4)
    data = bytearray()
    for i, value in enumerate(strings):
        struct.pack_into("<I", ids, i * 4, string_ids_off + len(ids) + len(data))
        data.append(len(value))  # all fixture strings are ASCII
        data.extend(value)
        data.append(0)
    out = header + ids + data
    struct.pack_into("<I", out, 32, len(out))
    out[12:32] = hashlib.sha1(out[32:]).digest()
    struct.pack_into("<I", out, 8, zlib.adler32(out[12:]) & 0xFFFFFFFF)
    return bytes(out)


class DexPatchTests(unittest.TestCase):
    def test_same_size_patch_and_integrity(self):
        original = make_dex([b"fm", b"fmldt", b"fmod", b"fmodstudio", b"fms"])
        patched = PATCHER.patch_dex(original)
        self.assertEqual(len(original), len(patched))
        self.assertIn(b"fmob", patched)
        self.assertNotIn(b"fmod\0", patched)
        self.assertEqual(hashlib.sha1(patched[32:]).digest(), patched[12:32])
        self.assertEqual(zlib.adler32(patched[12:]) & 0xFFFFFFFF,
                         struct.unpack_from("<I", patched, 8)[0])

    def test_modified_utf8_nul_is_decoded_for_utf16_sorting(self):
        original = make_dex([
            bytes((0xC0, 0x80)), b"fmod", b"fmodstudio", b"fms"
        ])
        patched = PATCHER.patch_dex(original)
        self.assertIn(b"fmob", patched)
    def test_rejects_unsorted_replacement(self):
        original = make_dex([b"fmod", b"fmodstudio", b"fmoa"])
        with self.assertRaises(ValueError):
            PATCHER.patch_dex(original)

    def test_requires_exactly_one_target(self):
        original = make_dex([b"fm", b"fmodstudio"])
        with self.assertRaises(ValueError):
            PATCHER.patch_dex(original)


if __name__ == "__main__":
    unittest.main()
