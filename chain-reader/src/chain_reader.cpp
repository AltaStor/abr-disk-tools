// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// A chain of backups read as one disk image, which is how nbdkit serves a restore
//
#include "chain_reader.h"

#include <iostream>

bool Chain::ChainReader::open(std::unique_ptr<BackupChain> chain, const Abr::ChainReadOptions& options)
{
    if (!chain || chain->backups.empty()) {
        std::cerr << "Error: no backup to read\n";
        return false;
    }

    m_decoder.close();
    if (!m_decoder.open(chain->backups, chain->names, options)) {
        return false;
    }

    const Abr::BackupInfo& info = chain->backups.front()->getInfo();
    m_geometry.sectors = info.sectors;
    m_geometry.sectorSize = info.sectorSize;
    m_geometry.phySectorSize = info.phySectorSize;

    m_chain = std::move(chain);
    return true;
}

bool Chain::ChainReader::dataRanges(std::vector<ByteRange>& ranges)
{
    ranges.clear();
    if (!m_chain) {
        std::cerr << "Error: range query on a chain that is not open\n";
        return false;
    }

    for (const MergedPiece& piece : m_decoder.plan()) {
        if (!ranges.empty() && ranges.back().offset + ranges.back().length == piece.origOffset) {
            ranges.back().length += piece.length;
        } else {
            ranges.push_back({piece.origOffset, piece.length});
        }
    }
    return true;
}

bool Chain::ChainReader::read(uint64_t offset, uint32_t length, void* pBuf)
{
    if (!m_chain) {
        std::cerr << "Error: read on a chain that is not open\n";
        return false;
    }
    return m_decoder.read(offset, length, pBuf);
}
