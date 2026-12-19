import importlib.util
import pathlib
import struct
import unittest

SCRIPT = pathlib.Path(__file__).parents[1] / "build_test_xapk.py"
SPEC = importlib.util.spec_from_file_location("build_test_xapk", SCRIPT)
PACKAGER = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(PACKAGER)


def make_utf16_axml(strings):
    header = bytearray(8)
    struct.pack_into("<HHI", header, 0, 0x0003, 8, 0)
    pool_header_size = 28
    offsets = bytearray()
    string_data = bytearray()
    for value in strings:
        encoded = value.encode("utf-16le")
        offsets.extend(struct.pack("<I", len(string_data)))
        string_data.extend(struct.pack("<H", len(value)))
        string_data.extend(encoded)
        string_data.extend(b"\0\0")
    strings_start = pool_header_size + len(offsets)
    chunk_size = strings_start + len(string_data)
    pool = bytearray(struct.pack(
        "<HHIIIIII",
        0x0001, pool_header_size, chunk_size,
        len(strings), 0, 0, strings_start, 0
    ))
    pool.extend(offsets)
    pool.extend(string_data)
    struct.pack_into("<I", header, 4, len(header) + len(pool))
    return bytes(header + pool)


def read_utf16_axml_strings(blob):
    off = 8
    while off < len(blob):
        kind, header_size, chunk_size = struct.unpack_from("<HHI", blob, off)
        if kind == 0x0001:
            count, _, _, strings_start, _ = struct.unpack_from("<IIIII", blob, off + 8)
            base = off + strings_start
            result = []
            for i in range(count):
                rel = struct.unpack_from("<I", blob, off + header_size + i * 4)[0]
                pos = base + rel
                length = struct.unpack_from("<H", blob, pos)[0]
                pos += 2
                result.append(blob[pos:pos + length * 2].decode("utf-16le"))
            return result
        off += chunk_size
    raise AssertionError("no string pool")


class BinaryManifestPatchTests(unittest.TestCase):
    def test_package_and_authorities_change_but_activity_class_does_not(self):
        values = [
            PACKAGER.OLD_PACKAGE,
            PACKAGER.OLD_PACKAGE + ".DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION",
            PACKAGER.MAIN_ACTIVITY,
            PACKAGER.OLD_PACKAGE + ".firebaseinitprovider",
        ]
        original = make_utf16_axml(values)
        patched = PACKAGER.patch_axml(original)
        self.assertEqual(len(original), len(patched))
        result = read_utf16_axml_strings(patched)
        self.assertEqual(result[0], PACKAGER.TEST_PACKAGE)
        self.assertEqual(result[1], PACKAGER.TEST_PACKAGE + ".DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION")
        self.assertEqual(result[2], PACKAGER.MAIN_ACTIVITY)
        self.assertEqual(result[3], PACKAGER.TEST_PACKAGE + ".firebaseinitprovider")

    def test_application_id_is_same_byte_length(self):
        self.assertEqual(len(PACKAGER.OLD_PACKAGE), len(PACKAGER.TEST_PACKAGE))


if __name__ == "__main__":
    unittest.main()
