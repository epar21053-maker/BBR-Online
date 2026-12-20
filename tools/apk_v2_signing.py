#!/usr/bin/env python3
"""APK Signature Scheme v2 signing helpers for the BBR test packager."""
from __future__ import annotations

import hashlib
import os
import pathlib
import re
import struct
import subprocess

APK_V2_BLOCK_ID = 0x7109871A
APK_SIG_BLOCK_MAGIC = b"APK Sig Block 42"
APK_SIG_RSA_PKCS1_V1_5_WITH_SHA256 = 0x0103
APK_CONTENT_DIGEST_CHUNK_SIZE = 1024 * 1024


def _lp(data: bytes) -> bytes:
    if len(data) > 0xFFFFFFFF:
        raise ValueError("APK signature field is too large")
    return struct.pack("<I", len(data)) + data


def _apk_eocd(data: bytes) -> tuple[int, int]:
    """Return (EOCD offset, central-directory offset) for a normal APK ZIP."""
    start = max(0, len(data) - (22 + 0xFFFF))
    offset = data.rfind(b"PK\x05\x06", start)
    if offset < 0 or offset + 22 > len(data):
        raise ValueError("APK ZIP End of Central Directory not found")
    comment_length = struct.unpack_from("<H", data, offset + 20)[0]
    if offset + 22 + comment_length != len(data):
        raise ValueError("APK ZIP End of Central Directory has an invalid comment length")
    disk, cd_disk, disk_entries, total_entries, cd_size, cd_offset = struct.unpack_from(
        "<HHHHII", data, offset + 4
    )
    if disk or cd_disk or disk_entries != total_entries:
        raise ValueError("multi-disk APK ZIP archives are not supported")
    if total_entries == 0xFFFF or cd_size == 0xFFFFFFFF or cd_offset == 0xFFFFFFFF:
        raise ValueError("ZIP64 APK archives are not supported by this signer")
    if cd_offset + cd_size != offset:
        raise ValueError("APK central directory does not end at EOCD")
    return offset, cd_offset


def _apk_content_digest(sections: tuple[bytes, ...]) -> bytes:
    """Compute the AOSP APK v2 chunked SHA-256 digest over ordered sections."""
    chunk_digests = []
    for section in sections:
        for start in range(0, len(section), APK_CONTENT_DIGEST_CHUNK_SIZE):
            chunk = section[start:start + APK_CONTENT_DIGEST_CHUNK_SIZE]
            chunk_digests.append(hashlib.sha256(
                b"\xA5" + struct.pack("<I", len(chunk)) + chunk
            ).digest())
    if len(chunk_digests) > 0xFFFFFFFF:
        raise ValueError("too many APK digest chunks")
    return hashlib.sha256(
        b"\x5A" + struct.pack("<I", len(chunk_digests)) + b"".join(chunk_digests)
    ).digest()


def _apk_v2_signed_data(content_digest: bytes, certificate_der: bytes) -> bytes:
    digest_record = struct.pack("<I", APK_SIG_RSA_PKCS1_V1_5_WITH_SHA256) + _lp(content_digest)
    digests = _lp(digest_record)
    certificates = _lp(certificate_der)
    return _lp(digests) + _lp(certificates) + _lp(b"")


def _apk_v2_signer_value(signed_data: bytes, signature: bytes,
                         public_key_der: bytes) -> bytes:
    signature_record = struct.pack("<I", APK_SIG_RSA_PKCS1_V1_5_WITH_SHA256) + _lp(signature)
    signatures = _lp(signature_record)
    signer = _lp(signed_data) + _lp(signatures) + _lp(public_key_der)
    return _lp(_lp(signer))


def _apk_v2_signing_block(v2_value: bytes) -> bytes:
    pair = struct.pack("<Q", len(v2_value) + 4) + struct.pack("<I", APK_V2_BLOCK_ID) + v2_value
    size = len(pair) + 24
    return struct.pack("<Q", size) + pair + struct.pack("<Q", size) + APK_SIG_BLOCK_MAGIC


def add_apk_v2_signature(apk_path: pathlib.Path, private_key, certificate) -> bytes:
    """Insert a v2 signing block after all ZIP rewrites and alignment are complete."""
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import padding, rsa

    if not isinstance(private_key, rsa.RSAPrivateKey):
        raise ValueError("APK v2 signer currently requires an RSA private key")
    data = apk_path.read_bytes()
    eocd_offset, cd_offset = _apk_eocd(data)
    if data[max(0, cd_offset - 16):cd_offset] == APK_SIG_BLOCK_MAGIC:
        raise ValueError(f"APK already contains an APK Signing Block: {apk_path.name}")

    certificate_der = certificate.public_bytes(serialization.Encoding.DER)
    public_key_der = certificate.public_key().public_bytes(
        serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo
    )
    dummy_data = _apk_v2_signed_data(b"\0" * 32, certificate_der)
    dummy_signature = b"\0" * (private_key.key_size // 8)
    dummy_block = _apk_v2_signing_block(
        _apk_v2_signer_value(dummy_data, dummy_signature, public_key_der)
    )

    new_cd_offset = cd_offset + len(dummy_block)
    eocd_for_digest = bytearray(data[eocd_offset:])
    # AOSP specifies the signing-block start offset in the digest's EOCD copy.
    struct.pack_into("<I", eocd_for_digest, 16, cd_offset)
    digest = _apk_content_digest((
        data[:cd_offset], data[cd_offset:eocd_offset], bytes(eocd_for_digest)
    ))
    eocd_for_zip = bytearray(data[eocd_offset:])
    struct.pack_into("<I", eocd_for_zip, 16, new_cd_offset)

    signed_data = _apk_v2_signed_data(digest, certificate_der)
    signature = private_key.sign(signed_data, padding.PKCS1v15(), hashes.SHA256())
    block = _apk_v2_signing_block(
        _apk_v2_signer_value(signed_data, signature, public_key_der)
    )
    if len(block) != len(dummy_block):
        raise AssertionError("APK signing block size changed after digest calculation")
    apk_path.write_bytes(
        data[:cd_offset] + block + data[cd_offset:eocd_offset] + bytes(eocd_for_zip)
    )
    verify_apk_v2_signature(apk_path)
    return certificate_der


def verify_apk_v2_signature(apk_path: pathlib.Path) -> bytes:
    """Verify APK v2 structure, content digest and RSA signature; return cert DER."""
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import padding, rsa

    data = apk_path.read_bytes()
    eocd_offset, cd_offset = _apk_eocd(data)
    if data[cd_offset - 16:cd_offset] != APK_SIG_BLOCK_MAGIC:
        raise ValueError(f"APK Signature Scheme v2 block is missing: {apk_path.name}")
    footer_size = struct.unpack_from("<Q", data, cd_offset - 24)[0]
    total_block_size = footer_size + 8
    block_start = cd_offset - total_block_size
    if block_start < 0 or struct.unpack_from("<Q", data, block_start)[0] != footer_size:
        raise ValueError(f"invalid APK Signing Block size: {apk_path.name}")

    pair_cursor = block_start + 8
    pair_end = cd_offset - 24
    v2_value = None
    while pair_cursor < pair_end:
        pair_length = struct.unpack_from("<Q", data, pair_cursor)[0]
        pair_cursor += 8
        if pair_length < 4 or pair_cursor + pair_length > pair_end:
            raise ValueError(f"invalid APK Signing Block pair: {apk_path.name}")
        pair_id = struct.unpack_from("<I", data, pair_cursor)[0]
        value = data[pair_cursor + 4:pair_cursor + pair_length]
        if pair_id == APK_V2_BLOCK_ID:
            if v2_value is not None:
                raise ValueError("duplicate APK v2 signing block")
            v2_value = value
        pair_cursor += pair_length
    if pair_cursor != pair_end or v2_value is None:
        raise ValueError(f"APK v2 signing block not found or malformed: {apk_path.name}")

    def take_lp(blob: bytes, offset: int) -> tuple[bytes, int]:
        if offset + 4 > len(blob):
            raise ValueError("truncated APK v2 length-prefixed field")
        length = struct.unpack_from("<I", blob, offset)[0]
        offset += 4
        if offset + length > len(blob):
            raise ValueError("APK v2 length-prefixed field exceeds its container")
        return blob[offset:offset + length], offset + length

    signers_sequence, end = take_lp(v2_value, 0)
    if end != len(v2_value):
        raise ValueError("unexpected trailing bytes in APK v2 value")
    signer, end = take_lp(signers_sequence, 0)
    if end != len(signers_sequence):
        raise ValueError("this verifier expects exactly one APK v2 signer")
    signed_data, pos = take_lp(signer, 0)
    signatures, pos = take_lp(signer, pos)
    public_key_der, pos = take_lp(signer, pos)
    if pos != len(signer):
        raise ValueError("unexpected trailing bytes in APK v2 signer")

    digests_blob, pos = take_lp(signed_data, 0)
    certificates_blob, pos = take_lp(signed_data, pos)
    attributes_blob, pos = take_lp(signed_data, pos)
    if pos != len(signed_data) or attributes_blob:
        raise ValueError("unexpected APK v2 signed-data attributes")
    digest_record, pos = take_lp(digests_blob, 0)
    if pos != len(digests_blob) or len(digest_record) < 8:
        raise ValueError("unexpected APK v2 digest records")
    digest_algorithm = struct.unpack_from("<I", digest_record, 0)[0]
    expected_digest, p = take_lp(digest_record, 4)
    if p != len(digest_record) or digest_algorithm != APK_SIG_RSA_PKCS1_V1_5_WITH_SHA256:
        raise ValueError("unsupported APK v2 content digest algorithm")

    certificate_der, pos = take_lp(certificates_blob, 0)
    if pos != len(certificates_blob):
        raise ValueError("this verifier expects exactly one APK v2 certificate")
    cert = x509.load_der_x509_certificate(certificate_der)
    cert_public_key = cert.public_key()
    if not isinstance(cert_public_key, rsa.RSAPublicKey):
        raise ValueError("APK v2 certificate does not contain an RSA public key")
    if cert_public_key.public_bytes(
        serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo
    ) != public_key_der:
        raise ValueError("APK v2 public key does not match its certificate")

    signature_record, pos = take_lp(signatures, 0)
    if pos != len(signatures) or len(signature_record) < 8:
        raise ValueError("unexpected APK v2 signature records")
    signature_algorithm = struct.unpack_from("<I", signature_record, 0)[0]
    signature, p = take_lp(signature_record, 4)
    if p != len(signature_record) or signature_algorithm != APK_SIG_RSA_PKCS1_V1_5_WITH_SHA256:
        raise ValueError("unsupported APK v2 signature algorithm")

    eocd_for_digest = bytearray(data[eocd_offset:])
    struct.pack_into("<I", eocd_for_digest, 16, block_start)
    actual_digest = _apk_content_digest((
        data[:block_start], data[cd_offset:eocd_offset], bytes(eocd_for_digest)
    ))
    if actual_digest != expected_digest:
        raise ValueError(f"APK v2 content digest mismatch: {apk_path.name}")
    cert_public_key.verify(signature, signed_data, padding.PKCS1v15(), hashes.SHA256())
    return certificate_der


def load_signing_credentials(keystore: pathlib.Path, alias: str, password: str,
                             work_dir: pathlib.Path):
    """Export the selected JKS key and certificate for v2 signing."""
    from cryptography import x509
    from cryptography.hazmat.primitives import serialization

    p12_path = work_dir / "bbr-v2-signing.p12"
    pem_path = work_dir / "bbr-v2-signing.pem"
    env = os.environ.copy()
    env["BBR_KEYSTORE_PASSWORD"] = password
    subprocess.run([
        "keytool", "-importkeystore",
        "-srckeystore", str(keystore), "-srcstoretype", "JKS",
        "-srcstorepass:env", "BBR_KEYSTORE_PASSWORD",
        "-srcalias", alias, "-srckeypass:env", "BBR_KEYSTORE_PASSWORD",
        "-destkeystore", str(p12_path), "-deststoretype", "PKCS12",
        "-deststorepass:env", "BBR_KEYSTORE_PASSWORD",
        "-destkeypass:env", "BBR_KEYSTORE_PASSWORD", "-destalias", alias,
        "-noprompt",
    ], check=True, env=env)
    subprocess.run([
        "openssl", "pkcs12", "-in", str(p12_path), "-nodes",
        "-passin", "env:BBR_KEYSTORE_PASSWORD", "-out", str(pem_path),
    ], check=True, env=env)
    pem = pem_path.read_bytes()
    key_match = re.search(
        rb"-----BEGIN (?:RSA )?PRIVATE KEY-----.*?-----END (?:RSA )?PRIVATE KEY-----",
        pem, re.S,
    )
    cert_match = re.search(
        rb"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", pem, re.S
    )
    if not key_match or not cert_match:
        raise ValueError("could not extract RSA private key and certificate from keystore")
    private_key = serialization.load_pem_private_key(key_match.group(0), password=None)
    certificate = x509.load_pem_x509_certificate(cert_match.group(0))
    return private_key, certificate
