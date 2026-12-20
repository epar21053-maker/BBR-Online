#!/usr/bin/env python3
"""Patch the BBR1 MainActivity library name without changing DEX layout.

The target string and replacement are both four ASCII bytes. The replacement
must preserve the sorted string_ids order so all offsets and indices remain
valid. The DEX SHA-1 signature and Adler-32 checksum are recalculated.
"""
from __future__ import annotations

import argparse
import hashlib
import pathlib
import struct
import zlib

DEX_MAGIC = b"dex\n"
OLD = b"fmod"
NEW = b"fmob"


def read_uleb128(data: bytearray, offset: int) -> tuple[int, int]:
    value = 0
    shift = 0
    while True:
        if offset >= len(data) or shift >= 35:
            raise ValueError("invalid ULEB128 string length")
        byte = data[offset]
        offset += 1
        value |= (byte & 0x7F) << shift
        if byte < 0x80:
            return value, offset
        shift += 7


def decode_string_data(data: bytearray, offset: int) -> tuple[bytes, int]:
    utf16_size, cursor = read_uleb128(data, offset)
    end = data.find(b"\0", cursor)
    if end < 0:
        raise ValueError("unterminated DEX string_data_item")
    raw = bytes(data[cursor:end])
    # The declared UTF-16 length can differ from the MUTF-8 byte length.
    # Preserve the raw bytes; the target itself is checked against ASCII below.
    return raw, cursor


def patch_dex(source: bytes) -> bytes:
    data = bytearray(source)
    if len(data) < 112 or data[:4] != DEX_MAGIC or data[7] != 0:
        raise ValueError("not a supported DEX file")
    string_count, string_ids_off = struct.unpack_from("<II", data, 56)
    if string_ids_off < 112 or string_ids_off + string_count * 4 > len(data):
        raise ValueError("invalid DEX string_ids table")

    strings: list[bytes] = []
    target_offsets: list[tuple[int, int]] = []
    for index in range(string_count):
        item_off = struct.unpack_from("<I", data, string_ids_off + index * 4)[0]
        value, content_off = decode_string_data(data, item_off)
        strings.append(value)
        if value == OLD:
            target_offsets.append((index, content_off))

    if len(target_offsets) != 1:
        raise ValueError(f"expected exactly one '{OLD.decode()}' string, found {len(target_offsets)}")
    if NEW in strings:
        raise ValueError(f"replacement string '{NEW.decode()}' already exists")

    index, content_off = target_offsets[0]
    strings[index] = NEW
    def utf16_sort_key(value: bytes) -> bytes:
        # DEX strings use Modified UTF-8 but are ordered by UTF-16 code units.
        standard_utf8 = value.replace(bytes((0xC0, 0x80)), bytes((0,)))
        return standard_utf8.decode("utf-8", "surrogatepass").encode(
            "utf-16-be", "surrogatepass"
        )

    if any(utf16_sort_key(strings[i]) > utf16_sort_key(strings[i + 1])
           for i in range(len(strings) - 1)):
        raise ValueError("replacement would violate DEX UTF-16 string_ids sort order")

    data[content_off:content_off + len(OLD)] = NEW
    data[12:32] = hashlib.sha1(data[32:]).digest()
    struct.pack_into("<I", data, 8, zlib.adler32(data[12:]) & 0xFFFFFFFF)

    if hashlib.sha1(data[32:]).digest() != bytes(data[12:32]):
        raise AssertionError("DEX signature recalculation failed")
    if (zlib.adler32(data[12:]) & 0xFFFFFFFF) != struct.unpack_from("<I", data, 8)[0]:
        raise AssertionError("DEX checksum recalculation failed")
    return bytes(data)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    args = parser.parse_args()
    patched = patch_dex(args.input.read_bytes())
    args.output.write_bytes(patched)
    print(f"patched {args.input} -> {args.output} ({len(patched)} bytes)")
    print("MainActivity System.loadLibrary target: fmob")


if __name__ == "__main__":
    main()
