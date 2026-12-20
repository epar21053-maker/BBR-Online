#!/usr/bin/env python3
"""Build a separately installable BBR1 native-hook smoke-test XAPK.

Requires Python 3, keytool, OpenSSL and the cryptography Python package. APK
splits are signed v2-only after ZIP alignment; this targets Android 7.0+.
It is not a multiplayer build: it only loads the native bridge and attempts
the validated input hook.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import shutil
import struct
import subprocess
import tempfile
import zipfile

from apk_v2_signing import (
    add_apk_v2_signature, load_signing_credentials, verify_apk_v2_signature,
)

OLD_PACKAGE = "com.vectorunit.purple.googleplay"
TEST_PACKAGE = "com.vectorunit.purple.bbronline1"
MAIN_ACTIVITY = OLD_PACKAGE + ".MainActivity"
BRIDGE_ENTRY = "lib/arm64-v8a/libfmob.so"


def read_uleb(data: bytes, offset: int) -> tuple[int, int]:
    value = shift = 0
    while True:
        byte = data[offset]
        offset += 1
        value |= (byte & 0x7F) << shift
        if byte < 0x80:
            return value, offset
        shift += 7


def read_len8(data: bytes, offset: int) -> tuple[int, int]:
    first = data[offset]
    offset += 1
    if first & 0x80:
        return (((first & 0x7F) << 8) | data[offset]), offset + 1
    return first, offset


def read_len16(data: bytes, offset: int) -> tuple[int, int]:
    first = struct.unpack_from("<H", data, offset)[0]
    offset += 2
    if first & 0x8000:
        second = struct.unpack_from("<H", data, offset)[0]
        return (((first & 0x7FFF) << 16) | second), offset + 2
    return first, offset


def patch_axml(blob: bytes) -> bytes:
    data = bytearray(blob)
    if len(data) < 8 or struct.unpack_from("<H", data, 0)[0] != 0x0003:
        raise ValueError("AndroidManifest.xml is not binary XML")
    offset = 8
    changed = 0
    while offset < len(data):
        chunk_type, header_size, chunk_size = struct.unpack_from("<HHI", data, offset)
        if chunk_size < header_size or offset + chunk_size > len(data):
            raise ValueError("invalid binary XML chunk")
        if chunk_type == 0x0001:
            string_count, _, flags, strings_start, _ = struct.unpack_from(
                "<IIIII", data, offset + 8
            )
            offsets_base = offset + header_size
            strings_base = offset + strings_start
            utf8 = (flags & 0x100) != 0
            for index in range(string_count):
                relative = struct.unpack_from("<I", data, offsets_base + index * 4)[0]
                item = strings_base + relative
                if utf8:
                    _, cursor = read_len8(data, item)
                    byte_len, cursor = read_len8(data, cursor)
                    raw = bytes(data[cursor:cursor + byte_len])
                    encoding = "utf-8"
                else:
                    char_len, cursor = read_len16(data, item)
                    byte_len = char_len * 2
                    raw = bytes(data[cursor:cursor + byte_len])
                    encoding = "utf-16le"
                try:
                    value = raw.decode(encoding)
                except UnicodeDecodeError:
                    continue
                if not value.startswith(OLD_PACKAGE) or value == MAIN_ACTIVITY:
                    continue
                replacement = (TEST_PACKAGE + value[len(OLD_PACKAGE):]).encode(encoding)
                if len(replacement) != byte_len:
                    raise ValueError(f"package replacement changes string length: {value}")
                data[cursor:cursor + byte_len] = replacement
                changed += 1
        offset += chunk_size
    if changed == 0:
        raise ValueError("no package/authority strings found in binary manifest")
    return bytes(data)


def rebuild_apk(source: pathlib.Path, destination: pathlib.Path,
                bridge: bytes | None = None,
                patch_main_dex: bool = False,
                patch_package_manifest: bool = False) -> None:
    with zipfile.ZipFile(source, "r") as zin, zipfile.ZipFile(destination, "w") as zout:
        for old in zin.infolist():
            if bridge is not None and old.filename == BRIDGE_ENTRY:
                continue
            upper = old.filename.upper()
            if upper == "STAMP-CERT-SHA256":
                continue
            if upper.startswith("META-INF/") and upper.endswith((".SF", ".RSA", ".DSA", ".EC", ".MF")):
                continue
            payload = zin.read(old.filename)
            if old.filename == "AndroidManifest.xml" and patch_package_manifest:
                payload = patch_axml(payload)
            elif patch_main_dex and old.filename == "classes2.dex":
                from patch_bbr1_dex_load import patch_dex
                payload = patch_dex(payload)
            info = zipfile.ZipInfo(old.filename, old.date_time)
            info.compress_type = old.compress_type
            info.comment = old.comment
            info.extra = old.extra
            info.internal_attr = old.internal_attr
            info.external_attr = old.external_attr
            info.create_system = old.create_system
            zout.writestr(info, payload)
        if bridge is not None:
            info = zipfile.ZipInfo(BRIDGE_ENTRY, (2026, 12, 20, 0, 0, 0))
            info.compress_type = zipfile.ZIP_STORED
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            current = zout.fp.tell()
            name_bytes = BRIDGE_ENTRY.encode("utf-8")
            padding = (-(current + 30 + len(name_bytes))) % 4096
            if padding and padding < 4:
                padding += 4096
            if padding:
                info.extra = struct.pack("<HH", 0xD935, padding - 4) + b"\0" * (padding - 4)
            data_offset = current + 30 + len(name_bytes) + len(info.extra)
            if data_offset % 4096:
                raise AssertionError("failed to align native library entry")
            zout.writestr(info, bridge)


def align_and_verify_apk(source: pathlib.Path, destination: pathlib.Path) -> None:
    with zipfile.ZipFile(source, "r") as zin, zipfile.ZipFile(destination, "w") as zout:
        for old in zin.infolist():
            payload = zin.read(old.filename)
            info = zipfile.ZipInfo(old.filename, old.date_time)
            info.compress_type = old.compress_type
            info.comment = old.comment
            info.extra = old.extra
            info.internal_attr = old.internal_attr
            info.external_attr = old.external_attr
            info.create_system = old.create_system
            is_native = old.filename.startswith("lib/") and old.filename.endswith(".so")
            is_resources = old.filename == "resources.arsc"
            if is_native or is_resources:
                # Android 11+ requires resources.arsc stored and 4-byte aligned;
                # native libraries must be stored and 4096-byte aligned.
                info.compress_type = zipfile.ZIP_STORED
                alignment = 4096 if is_native else 4
                current = zout.fp.tell()
                name_bytes = old.filename.encode("utf-8")
                padding = (-(current + 30 + len(name_bytes))) % alignment
                if padding and padding < 4:
                    padding += alignment
                info.extra = (struct.pack("<HH", 0xD935, padding - 4) + b"\0" * (padding - 4)) if padding else b""
                data_offset = current + 30 + len(name_bytes) + len(info.extra)
                if data_offset % alignment:
                    raise AssertionError(f"{old.filename} alignment failed")
            zout.writestr(info, payload)
    verify_apk_native_alignment(destination)
    verify_apk_resources_alignment(destination)


def verify_apk_resources_alignment(apk_path: pathlib.Path) -> bool:
    """Verify resources.arsc is stored uncompressed and aligned to 4 bytes."""
    with zipfile.ZipFile(apk_path, "r") as apk, apk_path.open("rb") as stream:
        try:
            item = apk.getinfo("resources.arsc")
        except KeyError:
            return True
        stream.seek(item.header_offset)
        header = stream.read(30)
        if len(header) != 30 or struct.unpack_from("<I", header)[0] != 0x04034B50:
            raise ValueError(f"invalid local ZIP header for resources.arsc in {apk_path.name}")
        name_len, extra_len = struct.unpack_from("<HH", header, 26)
        data_offset = item.header_offset + 30 + name_len + extra_len
        if data_offset % 4 or item.compress_type != zipfile.ZIP_STORED:
            raise ValueError(f"resources.arsc is compressed or not 4-byte aligned: {apk_path.name}")
    return True

def verify_apk_native_alignment(apk_path: pathlib.Path) -> int:
    """Verify every native library in an APK is uncompressed and page-aligned."""
    checked = 0
    with zipfile.ZipFile(apk_path, "r") as apk, apk_path.open("rb") as stream:
        for item in apk.infolist():
            if not (item.filename.startswith("lib/") and item.filename.endswith(".so")):
                continue
            stream.seek(item.header_offset)
            header = stream.read(30)
            if len(header) != 30 or struct.unpack_from("<I", header)[0] != 0x04034B50:
                raise ValueError(f"invalid local ZIP header for {item.filename}")
            name_len, extra_len = struct.unpack_from("<HH", header, 26)
            data_offset = item.header_offset + 30 + name_len + extra_len
            if data_offset % 4096 or item.compress_type != zipfile.ZIP_STORED:
                raise ValueError(
                    f"native library is not stored/page-aligned: {apk_path.name}:{item.filename}"
                )
            checked += 1
    return checked


def write_xapk(root: pathlib.Path, output: pathlib.Path, apk_names: list[str]) -> None:
    """Write only the six declared APK splits and the three XAPK metadata files."""
    allowed = set(apk_names) | {"manifest.json", "info.json", "icon.png"}
    missing_apks = sorted(name for name in apk_names if not (root / name).is_file())
    if missing_apks:
        raise ValueError(f"missing required APK splits: {missing_apks}")
    missing_metadata = sorted(name for name in ("manifest.json", "info.json", "icon.png")
                              if not (root / name).is_file())
    if missing_metadata:
        raise ValueError(f"missing XAPK metadata: {missing_metadata}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as out:
        for name in sorted(allowed):
            out.write(root / name, name)
    with zipfile.ZipFile(output, "r") as check:
        members = set(check.namelist())
    if members != allowed:
        raise ValueError(f"XAPK member allowlist mismatch: {sorted(members ^ allowed)}")


def verify_xapk(output: pathlib.Path, apk_names: list[str]) -> None:
    """Validate the final XAPK container and its package metadata."""
    expected = set(apk_names) | {"manifest.json", "info.json", "icon.png"}
    with zipfile.ZipFile(output, "r") as archive:
        members = set(archive.namelist())
        if members != expected:
            raise ValueError(f"final XAPK member allowlist mismatch: {sorted(members ^ expected)}")
        manifest = json.loads(archive.read("manifest.json"))
        info = json.loads(archive.read("info.json"))
        if manifest.get("package_name") != TEST_PACKAGE or info.get("package_name") != TEST_PACKAGE:
            raise ValueError("final XAPK package metadata does not match the test package")
        actual_size = sum(len(archive.read(name)) for name in apk_names)
        if manifest.get("total_size") != actual_size:
            raise ValueError("final XAPK total_size does not match its APK splits")


def run(command: list[str], env: dict[str, str] | None = None) -> None:
    subprocess.run(command, check=True, env=env)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("xapk", type=pathlib.Path)
    parser.add_argument("bridge", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    parser.add_argument("--keystore", type=pathlib.Path, required=True)
    parser.add_argument("--alias", default="bbrtest")
    args = parser.parse_args()
    password = os.environ.get("BBR_KEYSTORE_PASSWORD")
    if not password:
        raise SystemExit("Set BBR_KEYSTORE_PASSWORD in the environment")
    if not args.xapk.is_file() or not args.bridge.is_file() or not args.keystore.is_file():
        raise SystemExit("XAPK, bridge .so and signing keystore must exist")

    with tempfile.TemporaryDirectory(prefix="bbr-xapk-") as tmp_name:
        tmp = pathlib.Path(tmp_name)
        with zipfile.ZipFile(args.xapk) as zin:
            zin.extractall(tmp / "input")
        root = tmp / "input"
        manifest_path = root / "manifest.json"
        info_path = root / "info.json"
        manifest = json.loads(manifest_path.read_text())
        info = json.loads(info_path.read_text())
        input_package = manifest.get("package_name")
        if input_package not in (OLD_PACKAGE, TEST_PACKAGE):
            raise SystemExit("Unexpected XAPK package name")
        already_test_package = input_package == TEST_PACKAGE
        if already_test_package:
            if info.get("package_name") != TEST_PACKAGE:
                raise SystemExit("XAPK info.json package name does not match test package")
        else:
            manifest["package_name"] = TEST_PACKAGE
            info["package_name"] = TEST_PACKAGE
            manifest_path.write_text(json.dumps(manifest, separators=(",", ":")))
            info_path.write_text(json.dumps(info, separators=(",", ":")))

        arm64_name = "split_config.arm64_v8a.apk"
        apk_names = [
            "base.apk",
            "split_config.arm64_v8a.apk",
            "split_config.ru.apk",
            "split_config.xxhdpi.apk",
            "split_gpdeku.apk",
            "split_gpdeku.config.arm64_v8a.apk",
        ]
        if any(not (root / name).is_file() for name in apk_names):
            raise SystemExit("XAPK does not contain the exact expected six APK splits")
        bridge_bytes = args.bridge.read_bytes()
        private_key, signing_certificate = load_signing_credentials(
            args.keystore, args.alias, password, tmp
        )
        expected_certificate_der = signing_certificate.public_bytes(
            __import__("cryptography.hazmat.primitives.serialization", fromlist=["Encoding"]).Encoding.DER
        )

        for name in apk_names:
            src = root / name
            unsigned = tmp / (name + ".unsigned.apk")
            aligned = tmp / (name + ".aligned.apk")
            rebuild_apk(
                src, unsigned,
                bridge_bytes if name == arm64_name else None,
                patch_main_dex=(name == "base.apk" and not already_test_package),
                patch_package_manifest=not already_test_package,
            )
            # No archive rewrite is allowed after the v2 block is inserted.
            # V2-only signing also avoids v1 signature rollback-protection metadata.
            align_and_verify_apk(unsigned, aligned)
            verify_apk_native_alignment(aligned)
            verify_apk_resources_alignment(aligned)
            certificate_der = add_apk_v2_signature(
                aligned, private_key, signing_certificate
            )
            if certificate_der != expected_certificate_der:
                raise ValueError(f"unexpected v2 certificate in {name}")
            verify_apk_v2_signature(aligned)
            verify_apk_native_alignment(aligned)
            verify_apk_resources_alignment(aligned)
            shutil.copyfile(aligned, src)

        manifest["total_size"] = sum((root / name).stat().st_size for name in apk_names)
        manifest_path.write_text(json.dumps(manifest, separators=(",", ":")))
        write_xapk(root, args.output, apk_names)
        verify_xapk(args.output, apk_names)
    print(f"Built separately signed v2 test package {TEST_PACKAGE}: {args.output}")
    print("All split APKs are v2-only signed and include a verified APK Signature Scheme v2 block.")
    print("Smoke-test only: the bridge hook is not multiplayer and no second car is created.")


if __name__ == "__main__":
    main()
