import importlib.util
import pathlib
import struct
import sys
import unittest

SCRIPT = pathlib.Path(__file__).parents[1] / "build_test_xapk.py"
sys.path.insert(0, str(SCRIPT.parent))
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


class XapkPackagingTests(unittest.TestCase):
    def test_alignment_covers_every_native_library_in_split(self):
        import tempfile
        import zipfile

        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "source.apk"
            aligned = root / "aligned.apk"
            with zipfile.ZipFile(source, "w") as archive:
                archive.writestr("classes.dex", b"dex")
                archive.writestr("META-INF/MANIFEST.MF", b"Manifest-Version: 1.0\\n")
                archive.writestr("META-INF/BBRTEST.SF", b"Signature-Version: 1.0\\n")
                archive.writestr("META-INF/BBRTEST.RSA", b"test-signature-block")
                archive.writestr("lib/arm64-v8a/libfirst.so", b"first")
                archive.writestr("lib/arm64-v8a/libsecond.so", b"second")
            PACKAGER.align_and_verify_apk(source, aligned)
            self.assertEqual(PACKAGER.verify_apk_native_alignment(aligned), 2)
            with zipfile.ZipFile(aligned) as archive, aligned.open("rb") as stream:
                self.assertEqual(archive.read("META-INF/MANIFEST.MF"), b"Manifest-Version: 1.0\\n")
                self.assertEqual(archive.read("META-INF/BBRTEST.SF"), b"Signature-Version: 1.0\\n")
                self.assertEqual(archive.read("META-INF/BBRTEST.RSA"), b"test-signature-block")
                for item in archive.infolist():
                    if item.filename.endswith(".so"):
                        stream.seek(item.header_offset)
                        header = stream.read(30)
                        name_len, extra_len = struct.unpack_from("<HH", header, 26)
                        offset = item.header_offset + 30 + name_len + extra_len
                        self.assertEqual(offset % 4096, 0)
                        self.assertEqual(item.compress_type, zipfile.ZIP_STORED)

    def test_rebuild_replaces_existing_bridge_without_duplicate_entries(self):
        import tempfile
        import zipfile

        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "source.apk"
            rebuilt = root / "rebuilt.apk"
            with zipfile.ZipFile(source, "w") as archive:
                archive.writestr("classes.dex", b"dex")
                archive.writestr(PACKAGER.BRIDGE_ENTRY, b"old-bridge")
            PACKAGER.rebuild_apk(
                source, rebuilt, bridge=b"new-bridge",
                patch_main_dex=False, patch_package_manifest=False,
            )
            with zipfile.ZipFile(rebuilt) as archive:
                self.assertEqual(archive.namelist().count(PACKAGER.BRIDGE_ENTRY), 1)
                self.assertEqual(archive.read(PACKAGER.BRIDGE_ENTRY), b"new-bridge")

    def test_xapk_writer_uses_exact_allowlist(self):
        import tempfile
        import zipfile

        names = [
            "base.apk", "split_config.arm64_v8a.apk", "split_config.ru.apk",
            "split_config.xxhdpi.apk", "split_gpdeku.apk",
            "split_gpdeku.config.arm64_v8a.apk",
        ]
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory) / "root"
            root.mkdir()
            for name in names:
                (root / name).write_bytes(name.encode())
            for name in ("manifest.json", "info.json", "icon.png"):
                (root / name).write_bytes(name.encode())
            # Temporary build products must never be copied into the XAPK.
            (root / "base.apk.resigned.apk").write_bytes(b"temporary")
            output = pathlib.Path(directory) / "test.xapk"
            PACKAGER.write_xapk(root, output, names)
            with zipfile.ZipFile(output) as archive:
                self.assertEqual(set(archive.namelist()),
                                 set(names) | {"manifest.json", "info.json", "icon.png"})

    def test_final_xapk_verifier_checks_metadata_size_and_allowlist(self):
        import json
        import tempfile
        import zipfile

        names = ["base.apk", "split_config.arm64_v8a.apk"]
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            with zipfile.ZipFile(root / "valid.xapk", "w") as archive:
                for name in names:
                    archive.writestr(name, b"apk-bytes")
                archive.writestr("manifest.json", json.dumps({
                    "package_name": PACKAGER.TEST_PACKAGE,
                    "total_size": len(names) * len(b"apk-bytes"),
                }))
                archive.writestr("info.json", json.dumps({
                    "package_name": PACKAGER.TEST_PACKAGE,
                }))
                archive.writestr("icon.png", b"icon")
            PACKAGER.verify_xapk(root / "valid.xapk", names)

            with zipfile.ZipFile(root / "invalid.xapk", "w") as archive:
                for name in names:
                    archive.writestr(name, b"apk-bytes")
                archive.writestr("manifest.json", json.dumps({
                    "package_name": PACKAGER.TEST_PACKAGE, "total_size": 1,
                }))
                archive.writestr("info.json", json.dumps({
                    "package_name": PACKAGER.TEST_PACKAGE,
                }))
                archive.writestr("icon.png", b"icon")
            with self.assertRaisesRegex(ValueError, "total_size"):
                PACKAGER.verify_xapk(root / "invalid.xapk", names)

    def test_resources_arsc_is_stored_and_four_byte_aligned(self):
        import tempfile
        import zipfile

        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "source.apk"
            aligned = root / "aligned.apk"
            with zipfile.ZipFile(source, "w", compression=zipfile.ZIP_DEFLATED) as archive:
                archive.writestr("classes.dex", b"dex")
                archive.writestr("resources.arsc", b"resource-table")
            PACKAGER.align_and_verify_apk(source, aligned)
            self.assertTrue(PACKAGER.verify_apk_resources_alignment(aligned))
            with zipfile.ZipFile(aligned) as archive, aligned.open("rb") as stream:
                item = archive.getinfo("resources.arsc")
                self.assertEqual(item.compress_type, zipfile.ZIP_STORED)
                stream.seek(item.header_offset)
                header = stream.read(30)
                name_len, extra_len = struct.unpack_from("<HH", header, 26)
                self.assertEqual((item.header_offset + 30 + name_len + extra_len) % 4, 0)

    def test_xapk_writer_ignores_unexpected_and_temporary_files(self):
        import tempfile
        import zipfile

        names = ["base.apk", "split_config.arm64_v8a.apk"]
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            for name in names + ["manifest.json", "info.json", "icon.png"]:
                (root / name).write_bytes(b"x")
            (root / "base.apk.resigned.apk").write_bytes(b"temporary")
            (root / "unexpected.apk").write_bytes(b"temporary")
            output = root / "out.xapk"
            PACKAGER.write_xapk(root, output, names)
            with zipfile.ZipFile(output) as archive:
                self.assertEqual(set(archive.namelist()),
                                 set(names) | {"manifest.json", "info.json", "icon.png"})


class ApkV2SigningTests(unittest.TestCase):
    def test_v2_signature_verifies_and_detects_apk_content_changes(self):
        import tempfile
        import zipfile
        from datetime import datetime, timedelta, timezone
        from cryptography import x509
        from cryptography.hazmat.primitives import hashes
        from cryptography.hazmat.primitives.asymmetric import rsa
        from cryptography.x509.oid import NameOID

        private_key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "BBR v2 signing test")])
        now = datetime.now(timezone.utc)
        certificate = (
            x509.CertificateBuilder()
            .subject_name(name).issuer_name(name).public_key(private_key.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now - timedelta(days=1))
            .not_valid_after(now + timedelta(days=30))
            .sign(private_key, hashes.SHA256())
        )

        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source, aligned = root / "source.apk", root / "aligned.apk"
            payload = b"BBR_APK_V2_CONTENT_DIGEST_TEST_PAYLOAD"
            with zipfile.ZipFile(source, "w", compression=zipfile.ZIP_STORED) as archive:
                archive.writestr("classes.dex", payload)
                archive.writestr("resources.arsc", b"resource-table")
            PACKAGER.align_and_verify_apk(source, aligned)
            expected_cert = certificate.public_bytes(
                __import__("cryptography.hazmat.primitives.serialization", fromlist=["Encoding"]).Encoding.DER
            )
            self.assertEqual(PACKAGER.add_apk_v2_signature(aligned, private_key, certificate), expected_cert)
            self.assertEqual(PACKAGER.verify_apk_v2_signature(aligned), expected_cert)
            self.assertTrue(PACKAGER.verify_apk_resources_alignment(aligned))
            with zipfile.ZipFile(aligned) as archive:
                self.assertEqual(archive.read("classes.dex"), payload)

            damaged = bytearray(aligned.read_bytes())
            location = damaged.find(payload)
            self.assertGreaterEqual(location, 0)
            damaged[location] ^= 0x01
            aligned.write_bytes(damaged)
            with self.assertRaisesRegex(ValueError, "content digest mismatch"):
                PACKAGER.verify_apk_v2_signature(aligned)


if __name__ == "__main__":
    unittest.main()
