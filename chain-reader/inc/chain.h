// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// A chain of backups: the storage it is read from, opened and checked, and the plan that merges it
//
// abr-chain-reader has no CLI around it and does not depend on Tool::context(), so that the nbdkit plugin can read a
// chain as the tools do. The tools reach these through the same names in Tool, see tool_backup.h.
//
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "abr_backup.h"
#include "abr_chain.h"

namespace Chain
{
    constexpr uint32_t kDefaultChunkSize = 4 * 1024 * 1024;
    constexpr const char* kDefaultMode = "file";
    constexpr int kDefaultCompression = 3;

    struct StorageOptions {
        std::string mode = kDefaultMode;
        std::string folder;
        std::string path;
        std::string name;
        std::string key;
        int compression = kDefaultCompression;

        std::string endpoint;
        std::string region;
        std::string accessKey;
        std::string secretKey;
        std::string profile;
        bool pathStyle = false;
        bool verifyTls = true;
        bool createFolder = false;
        // A file storage folder may let its group write, as one an admin shares over SMB by hand.
        bool groupWrite = false;

        // Asked while a request to a busy S3 storage waits to be tried again, from any thread. True ends the wait.
        std::function<bool()> stopRequested;
    };

    std::shared_ptr<Abr::IBackupManager> openManager(const StorageOptions& storage);

    // How a chain stored in the given mode is read when the caller names no threads or read-ahead. Each S3 request
    // waits for the endpoint's latency, so more of them in flight pay off there; on a local or SMB repository the
    // reads are bound by decoding, which more threads than cores do not speed up.
    Abr::ChainReadOptions defaultReadOptions(const std::string& mode);

    // Whether the key a backup was opened with decrypts it; see the definition
    // for why this has to be asked before a restore touches its target.
    bool checkKey(Abr::IRestore& restore, const std::string& name, const std::string& key);

    //
    // The digest of a backup's index, which whoever recorded it gives back to be sure that the backup is still the one
    // that was taken. It is a SHA-256 in hex, or kUnknownDigest for a backup it was not recorded for.
    //
    constexpr const char* kUnknownDigest = "-";

    // Splits DIGEST[,DIGEST...], one for each backup of a chain in its order. What is wrong with the text goes to error.
    bool parseIndexDigests(const std::string& text, std::vector<std::string>& digests, std::string& error);

    // Whether the digests given, if any, are as many as the backups they are for
    bool checkDigestCount(const std::vector<std::string>& digests, size_t backups, std::string& error);

    // Refuses a backup whose index is not the one the digest was recorded for
    bool checkDigest(Abr::IRestore& restore, const std::string& name, const std::string& digest);

    // Every backup of the chain stays open for the whole copy, since a block may
    // have to be read from any of them. Closing them from one place keeps the error
    // paths from having to.
    struct BackupChain {
        std::vector<std::string> names;
        std::vector<std::shared_ptr<Abr::IRestore>> backups;

        ~BackupChain()
        {
            for (const auto& pBackup : backups) {
                pBackup->close();
            }
        }
    };

    // One run of bytes the copy takes from one data range of one backup of the chain, and where in the image it
    // belongs. backuplib works the plan out, see abr_chain.h.
    using MergedPiece = Abr::ChainPiece;

    bool buildCopyPlan(BackupChain& chain, std::vector<MergedPiece>& plan, uint64_t& total);

    // digests holds the digest of each backup's index, or nothing when none is known.
    bool openChain(Abr::IBackupManager& manager, const StorageOptions& source,
                   const std::vector<std::string>& names, BackupChain& chain,
                   const std::vector<std::string>& digests = {});

    // The largest block any backup of the chain stores, which is as much as one read can use.
    uint32_t chainBufferSize(const BackupChain& chain);
}
