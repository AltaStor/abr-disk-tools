// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// A chain of backups read as one disk image, which is how nbdkit serves a restore
//
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "abr_chain.h"
#include "chain.h"
#include "disk_device.h"

namespace Chain
{
    //
    // Reads a chain as the disk it restores to: a block comes from the newest backup that holds it, as in a restore of
    // the whole chain, and a block that no backup holds reads as zeros.
    //
    // backuplib's ChainDecoder does the reading, in the mode the caller picks: read-ahead for a reader that goes
    // through the disk once, as a restore does, or a block cache for random access, as file-level restore does.
    //
    // Like IRestore, one instance serves one caller at a time. It writes nothing to the repository.
    //
    class ChainReader final : public IDiskReader
    {
    public:
        // Takes a chain that openChain opened and checked, and works out where every block comes from.
        bool open(std::unique_ptr<BackupChain> chain, const Abr::ChainReadOptions& options = Abr::ChainReadOptions());

        // Given before open(), the token also ends the decoder's waits for the repository.
        void setStopToken(std::stop_token token) override { m_stop = std::move(token); }

        const DiskGeometry& geometry() const override { return m_geometry; }

        // The ranges the chain holds data for, merged where they touch.
        Disk::Error dataRanges(std::vector<ByteRange>& ranges) override;

        // backuplib says on stderr why a block could not be read; the error names the range.
        Disk::Error read(uint64_t offset, uint32_t length, void* pBuf) override;

        // Stored chunks decoded so far.
        uint64_t chunkLoads() const { return m_decoder.stats().chunkLoads; }

        Abr::ChainReadStats stats() const { return m_decoder.stats(); }

    private:
        std::unique_ptr<BackupChain> m_chain;
        // After the chain, so that it goes first: its threads stop before the backups close.
        Abr::ChainDecoder m_decoder;
        DiskGeometry m_geometry;
        std::stop_token m_stop;
    };
}
