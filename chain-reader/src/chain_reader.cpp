// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// A chain of backups read as one disk image, which is how nbdkit serves a restore
//
#include "chain_reader.h"

#include <iostream>
#include <string>

bool Chain::ChainReader::open(std::unique_ptr<BackupChain> chain, const Abr::ChainReadOptions& options)
{
    if (!chain || chain->backups.empty()) {
        std::cerr << "Error: no backup to read\n";
        return false;
    }

    Abr::ChainReadOptions read = options;
    if (m_stop.stop_possible()) {
        read.stopRequested = [stop = m_stop, asked = options.stopRequested] {
            return stop.stop_requested() || (asked && asked());
        };
    }

    m_decoder.close();
    if (!m_decoder.open(chain->backups, chain->names, read)) {
        return false;
    }

    const Abr::BackupInfo& info = chain->backups.front()->getInfo();
    m_geometry.sectors = info.sectors;
    m_geometry.sectorSize = info.sectorSize;
    m_geometry.phySectorSize = info.phySectorSize;

    m_chain = std::move(chain);
    return true;
}

Disk::Error Chain::ChainReader::dataRanges(std::vector<ByteRange>& ranges)
{
    ranges.clear();
    if (!m_chain) {
        return Disk::Error(Disk::ErrorCode::InvalidArgument, "range query on a chain that is not open");
    }

    for (const MergedPiece& piece : m_decoder.plan()) {
        if (!ranges.empty() && ranges.back().offset + ranges.back().length == piece.origOffset) {
            ranges.back().length += piece.length;
        } else {
            ranges.push_back({piece.origOffset, piece.length});
        }
    }
    return {};
}

Disk::Error Chain::ChainReader::read(uint64_t offset, uint32_t length, void* pBuf)
{
    if (!m_chain) {
        return Disk::Error(Disk::ErrorCode::InvalidArgument, "read on a chain that is not open");
    }
    if (!m_stop.stop_requested() && m_decoder.read(offset, length, pBuf)) {
        return {};
    }
    if (m_stop.stop_requested()) {
        return Disk::Error(Disk::ErrorCode::Cancelled, "stopped on request");
    }
    return Disk::Error(Disk::ErrorCode::IoError,
                       "failed to read " + std::to_string(length) + " bytes at offset " + std::to_string(offset));
}
