#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright © 2026 Norvitex OÜ (AltaStor.com)
"""Points the header of a Windows executable at the load configuration its sources define.

MinGW's linker writes no load configuration entry. A tool defines the structure itself, behind a marker,
and this step, run right after the link, finds it and enters its address and size in the data directories.
It changes nothing in an executable whose entry is already right, so it is safe to run again.
"""

import struct
import sys

MARKER = b"ABR-LOAD-CONFIG\0"
LOAD_CONFIG_ENTRY = 10
PE32_PLUS = 0x20B
SECTION_HEADER_SIZE = 40


class Refused(Exception):
    pass


def checksum(data: bytes, field: int) -> int:
    """The PE checksum: the 16-bit words summed with their carries, the checksum field left out, plus the length."""
    padded = data + b"\0" * (len(data) % 2)
    total = 0
    for offset in range(0, len(padded), 2):
        if field <= offset < field + 4:
            continue
        total += struct.unpack_from("<H", padded, offset)[0]
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return (total + len(data)) & 0xFFFFFFFF


def set_load_config(data: bytearray) -> tuple[int, int, bool]:
    if data[:2] != b"MZ":
        raise Refused("it is not a Windows executable")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise Refused("it has no PE header")
    file_header = pe + 4
    section_count = struct.unpack_from("<H", data, file_header + 2)[0]
    optional_size = struct.unpack_from("<H", data, file_header + 16)[0]
    optional = file_header + 20
    if struct.unpack_from("<H", data, optional)[0] != PE32_PLUS:
        raise Refused("it is not a 64-bit executable")
    if struct.unpack_from("<I", data, optional + 108)[0] <= LOAD_CONFIG_ENTRY:
        raise Refused("its header has no room for a load configuration entry")

    marker = data.find(MARKER)
    if marker < 0:
        raise Refused("the load configuration marker is not in it")
    if data.find(MARKER, marker + 1) >= 0:
        raise Refused("the load configuration marker is in it more than once")
    config = marker + len(MARKER)
    size = struct.unpack_from("<I", data, config)[0]

    sections = optional + optional_size
    address = None
    for index in range(section_count):
        header = sections + index * SECTION_HEADER_SIZE
        virtual_address, raw_size, raw_offset = struct.unpack_from("<III", data, header + 12)
        if raw_offset <= config and config + size <= raw_offset + raw_size:
            address = virtual_address + config - raw_offset
    if address is None:
        raise Refused("the load configuration lies in no section")

    entry = optional + 112 + LOAD_CONFIG_ENTRY * 8
    changed = struct.unpack_from("<II", data, entry) != (address, size)
    struct.pack_into("<II", data, entry, address, size)
    field = optional + 64
    if changed and struct.unpack_from("<I", data, field)[0]:
        struct.pack_into("<I", data, field, checksum(bytes(data), field))
    return address, size, changed


def main(arguments: list[str]) -> int:
    if len(arguments) != 2:
        print(f"usage: {arguments[0]} <executable>", file=sys.stderr)
        return 2
    path = arguments[1]
    with open(path, "rb") as source:
        data = bytearray(source.read())
    try:
        address, size, changed = set_load_config(data)
    except Refused as reason:
        print(f"{path}: no load configuration was set: {reason}", file=sys.stderr)
        return 1
    if changed:
        with open(path, "wb") as target:
            target.write(data)
    print(f"{path}: load configuration at 0x{address:x}, {size} bytes" + ("" if changed else " (already set)"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
