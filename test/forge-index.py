#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright © 2026 Norvitex OÜ (AltaStor.com)
#
# Changes the index of a backup the way someone who can write to the repository may do it: every checksum in it is
# right again afterwards, so only the digest of the whole index tells the change.
#
#   forge-index.py drop FILE.abri           The last block is gone, and the header agrees with that.
#   forge-index.py swap FILE.abri           The first two blocks change places. The header, and so its digest, stays as
#                                           it was: the reserved bytes of the records make up for the change.
#   forge-index.py no-length FILE.abri      The first block has no length, again with the header as it was.
#   forge-index.py claim FILE.abri          The header claims the most records a backup can have, which take 4 GiB.
#
import struct
import sys

HEADER_SIZE, RECORD_SIZE = 4096, 32
HEADER_CRC, INDEX_COUNT, INDEX_CRC, SIZES = 12, 28, 36, 112  # offsets in the header
CHUNK_LENGTH, ORIG_OFFSET, ORIG_LENGTH, RESERVED = 8, 16, 24, 29  # offsets in a record


def crc_table():
    table = []
    for value in range(256):
        for _ in range(8):
            value = (value >> 1) ^ (0x82F63B78 if value & 1 else 0)
        table.append(value)
    return table


TABLE = crc_table()


def crc32c(data):
    crc = 0xFFFFFFFF
    for byte in data:
        crc = TABLE[(crc ^ byte) & 0xFF] ^ (crc >> 8)
    return crc ^ 0xFFFFFFFF


def keep_checksum(records, wanted):
    """Sets the reserved bytes of the first two records so that all of them have the wanted checksum."""
    places = [record * RECORD_SIZE + RESERVED + byte for record in range(2) for byte in range(3)]
    zero = crc32c(bytes(len(records)))
    basis = {}  # by its highest bit, a change of the checksum and the bits that make it
    for bit in range(8 * len(places)):
        probe = bytearray(len(records))
        probe[places[bit // 8]] = 1 << (bit % 8)
        change, bits = crc32c(probe) ^ zero, 1 << bit
        while change:
            top = change.bit_length()
            if top not in basis:
                basis[top] = (change, bits)
                break
            change, bits = change ^ basis[top][0], bits ^ basis[top][1]

    missing, chosen = crc32c(records) ^ wanted, 0
    while missing:
        change, bits = basis[missing.bit_length()]
        missing, chosen = missing ^ change, chosen ^ bits
    for bit in range(8 * len(places)):
        if chosen >> bit & 1:
            records[places[bit // 8]] ^= 1 << (bit % 8)
    assert crc32c(records) == wanted


def seal(header):
    struct.pack_into("<I", header, HEADER_CRC, 0)
    struct.pack_into("<I", header, HEADER_CRC, crc32c(header))


def main():
    how, path = sys.argv[1:]
    with open(path, "rb") as file:
        index = bytearray(file.read())
    header, records = index[:HEADER_SIZE], index[HEADER_SIZE:]
    wanted, = struct.unpack_from("<I", header, INDEX_CRC)
    assert crc32c(records) == wanted and len(records) >= 2 * RECORD_SIZE

    if how == "drop":
        last = len(records) - RECORD_SIZE
        original, stored = struct.unpack_from("<QQ", header, SIZES)
        original -= struct.unpack_from("<I", records, last + ORIG_LENGTH)[0]
        stored -= struct.unpack_from("<I", records, last + CHUNK_LENGTH)[0]
        del records[last:]
        struct.pack_into("<QQ", header, SIZES, original, stored)
        struct.pack_into("<I", header, INDEX_COUNT, len(records) // RECORD_SIZE)
        struct.pack_into("<I", header, INDEX_CRC, crc32c(records))
        seal(header)
    elif how == "claim":
        struct.pack_into("<I", header, INDEX_COUNT, 0x7FFFFFF)
        seal(header)
    elif how == "swap":
        first, second = ORIG_OFFSET, RECORD_SIZE + ORIG_OFFSET
        records[first:first + 8], records[second:second + 8] = records[second:second + 8], records[first:first + 8]
        keep_checksum(records, wanted)
    elif how == "no-length":
        struct.pack_into("<I", records, ORIG_LENGTH, 0)
        keep_checksum(records, wanted)
    else:
        sys.exit(f"unknown change '{how}'")

    with open(path, "wb") as file:
        file.write(header + records)


if __name__ == "__main__":
    main()
