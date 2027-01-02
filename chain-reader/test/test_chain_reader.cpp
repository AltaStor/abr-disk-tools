// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// ChainReader against chains written with backuplib into a file repository, compared with the image the same writes
// make in memory
//
#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "chain.h"
#include "chain_reader.h"

namespace fs = std::filesystem;

namespace {

constexpr uint64_t kImageSize = 32ull * 1024 * 1024;
constexpr uint64_t kKiB = 1024;
constexpr uint64_t kMiB = 1024 * 1024;

// One write of a backup: where, how much, and the seed of its bytes.
struct Extent {
    uint64_t offset;
    uint64_t length;
    uint8_t seed;
};

// Bytes that depend on their position, so that data copied to the wrong place does not compare equal.
uint8_t patternByte(uint8_t seed, uint64_t position)
{
    return static_cast<uint8_t>(seed + position * 7 + (position >> 12) * 13);
}

class ChainReaderTest : public testing::Test
{
protected:
    void SetUp() override
    {
        m_folder = fs::current_path() / ("chain-test-" + std::string(testing::UnitTest::GetInstance()->current_test_info()->name()));
        fs::remove_all(m_folder);
        fs::create_directories(m_folder);
        fs::permissions(m_folder, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);
        m_image.assign(kImageSize, 0);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::permissions(m_folder, fs::perms::owner_all, ec);
        fs::remove_all(m_folder, ec);
    }

    Chain::StorageOptions storage(const std::string& key = {}, bool create = false) const
    {
        Chain::StorageOptions options;
        options.folder = m_folder.string();
        options.key = key;
        options.createFolder = create;
        return options;
    }

    // Writes a backup of the extents with backuplib, and applies them to the image a restore of the chain makes.
    void writeBackup(const std::string& name, bool incremental, const std::vector<Extent>& extents,
                     const std::string& key = {})
    {
        auto pManager = Chain::openManager(storage(key, true));
        ASSERT_TRUE(pManager);

        Abr::BackupInfo info = {};
        info.sectors = kImageSize / 512;
        info.sectorSize = 512;
        info.phySectorSize = 512;
        info.compression = 3;
        info.encryption = key.empty() ? 0 : 1;
        info.incremental = incremental ? 1 : 0;

        std::shared_ptr<Abr::IBackup> pBackup;
        ASSERT_TRUE(pManager->createBackup("", name, info, pBackup, key));
        for (const Extent& extent : extents) {
            std::vector<uint8_t> data(extent.length);
            for (uint64_t i = 0; i < extent.length; ++i) {
                data[i] = patternByte(extent.seed, extent.offset + i);
            }
            ASSERT_TRUE(pBackup->saveDataRange(data.data(), static_cast<uint32_t>(data.size()), extent.offset));
            std::memcpy(m_image.data() + extent.offset, data.data(), data.size());
        }
        ASSERT_TRUE(pBackup->finalizeBackup(false));
    }

    // A full and two incrementals that overlap it and each other.
    void writeChain(const std::string& key = {})
    {
        writeBackup("full", false, {{0, 1 * kMiB, 0x11}, {8 * kMiB, 64 * kKiB, 0x22}}, key);
        writeBackup("inc1", true, {{512 * kKiB, 128 * kKiB, 0x33}, {16 * kMiB, 4 * kKiB, 0x44}}, key);
        writeBackup("inc2", true, {{0, 4 * kKiB, 0x55}, {8 * kMiB + 32 * kKiB, 64 * kKiB, 0x66}}, key);
    }

    bool openReader(Chain::ChainReader& reader, const std::vector<std::string>& names, const std::string& key = {},
                    const Abr::ChainReadOptions& options = Abr::ChainReadOptions())
    {
        auto pManager = Chain::openManager(storage(key));
        if (!pManager) {
            return false;
        }
        auto pChain = std::make_unique<Chain::BackupChain>();
        return Chain::openChain(*pManager, storage(key), names, *pChain) && reader.open(std::move(pChain), options);
    }

    // Reads the whole image in pieces of the given size and compares it with the expected one.
    void expectImage(Chain::ChainReader& reader, uint32_t pieceSize)
    {
        std::vector<uint8_t> buffer(pieceSize);
        for (uint64_t offset = 0; offset < kImageSize; offset += pieceSize) {
            ASSERT_TRUE(reader.read(offset, pieceSize, buffer.data()).ok());
            ASSERT_EQ(0, std::memcmp(buffer.data(), m_image.data() + offset, pieceSize)) << "at offset " << offset;
        }
    }

    fs::path m_folder;
    std::vector<uint8_t> m_image;
};

TEST_F(ChainReaderTest, ReadsTheNewestBlockAndZerosElsewhere)
{
    writeChain();
    Chain::ChainReader reader;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}));

    EXPECT_EQ(kImageSize / 512, reader.geometry().sectors);
    EXPECT_EQ(512u, reader.geometry().sectorSize);
    expectImage(reader, 1 * kMiB);
}

TEST_F(ChainReaderTest, UnalignedReadsAcrossPiecesAndGaps)
{
    writeChain();
    Chain::ChainReader reader;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}));

    // Reads that start and end anywhere, across the boundaries of the pieces and the gaps between them.
    const std::vector<std::pair<uint64_t, uint32_t>> reads = {
        {0, 1}, {4095, 2}, {4 * kKiB - 1, 600 * 1024}, {512 * kKiB - 3, 128 * 1024 + 6}, {1 * kMiB - 100, 200},
        {8 * kMiB - 7, 100 * 1024}, {8 * kMiB + 95 * kKiB, 2 * 1024}, {16 * kMiB + 4095, 1}, {kImageSize - 1, 1},
    };
    for (const auto& [offset, length] : reads) {
        std::vector<uint8_t> buffer(length, 0xee);
        ASSERT_TRUE(reader.read(offset, length, buffer.data()).ok());
        EXPECT_EQ(0, std::memcmp(buffer.data(), m_image.data() + offset, length))
            << "read of " << length << " bytes at " << offset;
    }
}

TEST_F(ChainReaderTest, DataRangesAreWhatTheChainCovers)
{
    writeChain();
    Chain::ChainReader reader;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}));

    std::vector<ByteRange> ranges;
    ASSERT_TRUE(reader.dataRanges(ranges).ok());
    ASSERT_EQ(3u, ranges.size());
    EXPECT_EQ(0u, ranges[0].offset);
    EXPECT_EQ(1 * kMiB, ranges[0].length);
    EXPECT_EQ(8 * kMiB, ranges[1].offset);
    EXPECT_EQ(96 * kKiB, ranges[1].length);
    EXPECT_EQ(16 * kMiB, ranges[2].offset);
    EXPECT_EQ(4 * kKiB, ranges[2].length);
}

TEST_F(ChainReaderTest, SmallReadsDecodeEachChunkOnce)
{
    writeChain();
    Chain::ChainReader reader;
    Abr::ChainReadOptions options;
    options.threads = 0;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}, {}, options));

    // The first MiB comes from three chunks: inc2's, the full's around inc1's, and inc1's. The full's is needed
    // again after inc1's, and the reader still holds it. Without threads nothing is fetched ahead.
    std::vector<uint8_t> buffer(4 * kKiB);
    for (uint64_t offset = 0; offset < 1 * kMiB; offset += buffer.size()) {
        ASSERT_TRUE(reader.read(offset, static_cast<uint32_t>(buffer.size()), buffer.data()).ok());
    }
    EXPECT_EQ(3u, reader.chunkLoads());
}

TEST_F(ChainReaderTest, ReadAheadDecodesEveryChunkOfTheChainOnce)
{
    writeChain();
    Chain::ChainReader reader;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}));

    // Six chunks, two from each backup, read in small steps from start to end.
    expectImage(reader, 4 * kKiB);
    const Abr::ChainReadStats stats = reader.stats();
    EXPECT_EQ(6u, stats.chunkLoads);
    EXPECT_EQ(0u, stats.prefetchUnused);
}

TEST_F(ChainReaderTest, BlockCacheServesRandomReads)
{
    writeChain();
    Chain::ChainReader reader;
    Abr::ChainReadOptions options;
    options.mode = Abr::ChainReadMode::BlockCache;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}, {}, options));

    // Reads back and forth over the pieces, the gaps and the end, twice: each of the six chunks is decoded once.
    const std::vector<std::pair<uint64_t, uint32_t>> reads = {
        {16 * kMiB, 4096}, {0, 8192}, {8 * kMiB + 60 * kKiB, 8192}, {600 * kKiB, 100 * 1024}, {kImageSize - 4096, 4096},
        {8 * kMiB, 4096}, {4 * kKiB - 1, 2}, {1 * kMiB - 100, 200},
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& [offset, length] : reads) {
            std::vector<uint8_t> buffer(length, 0xee);
            ASSERT_TRUE(reader.read(offset, length, buffer.data()).ok());
            EXPECT_EQ(0, std::memcmp(buffer.data(), m_image.data() + offset, length))
                << "read of " << length << " bytes at " << offset;
        }
    }
    EXPECT_EQ(6u, reader.chunkLoads());
}

TEST_F(ChainReaderTest, EncryptedChainNeedsItsKey)
{
    writeChain("chain-key");

    Chain::ChainReader wrong;
    EXPECT_FALSE(openReader(wrong, {"full", "inc1", "inc2"}, "another-key"));
    Chain::ChainReader missing;
    EXPECT_FALSE(openReader(missing, {"full", "inc1", "inc2"}));

    Chain::ChainReader reader;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}, "chain-key"));
    expectImage(reader, 1 * kMiB);
}

TEST_F(ChainReaderTest, EmptyIncrementalChangesNothing)
{
    writeChain();
    writeBackup("inc3", true, {});
    Chain::ChainReader reader;
    ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2", "inc3"}));

    std::vector<ByteRange> ranges;
    ASSERT_TRUE(reader.dataRanges(ranges).ok());
    EXPECT_EQ(3u, ranges.size());
    expectImage(reader, 1 * kMiB);
}

#ifndef _WIN32
// A restore reads the repository through a read-only mount. Mode bits stand in for it here: a process that is not
// root cannot write to a folder without the write bit.
TEST_F(ChainReaderTest, ReadsFromAReadOnlyFolder)
{
    writeChain();

    auto listing = [this]() {
        std::set<std::string> entries;
        for (const auto& entry : fs::directory_iterator(m_folder)) {
            entries.insert(entry.path().filename().string() + ":" + std::to_string(entry.file_size()) + ":"
                           + std::to_string(entry.last_write_time().time_since_epoch().count()));
        }
        return entries;
    };
    const auto before = listing();
    fs::permissions(m_folder, fs::perms::owner_read | fs::perms::owner_exec);

    {
        Chain::ChainReader reader;
        ASSERT_TRUE(openReader(reader, {"full", "inc1", "inc2"}));
        expectImage(reader, 256 * kKiB);
    }

    fs::permissions(m_folder, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);
    EXPECT_EQ(before, listing());
}

// A folder an admin shares over SMB by hand keeps the group's write for the hosts. It is opened only when the caller
// says the group may write, and stays as it is.
TEST_F(ChainReaderTest, OpensAFolderTheGroupMayWriteIntoOnlyWhenAllowed)
{
    writeChain();
    fs::permissions(m_folder, fs::perms::owner_all | fs::perms::group_all);

    EXPECT_FALSE(Chain::openManager(storage()));

    Chain::StorageOptions shared = storage();
    shared.groupWrite = true;
    auto pManager = Chain::openManager(shared);
    ASSERT_TRUE(pManager);
    std::shared_ptr<Abr::IRestore> pRestore;
    EXPECT_TRUE(pManager->openBackup("", "full", pRestore));
    EXPECT_EQ(fs::perms::owner_all | fs::perms::group_all, fs::status(m_folder).permissions() & fs::perms::all);
}
#endif

TEST_F(ChainReaderTest, OpensOnlyTheChainThatWasRecorded)
{
    writeChain();
    auto pManager = Chain::openManager(storage());
    ASSERT_TRUE(pManager);

    std::vector<std::string> digests;
    for (const std::string name : {"full", "inc1", "inc2"}) {
        std::shared_ptr<Abr::IRestore> pRestore;
        ASSERT_TRUE(pManager->openBackup("", name, pRestore));
        digests.push_back(pRestore->getInfo().indexDigest);
    }

    const std::vector<std::string> names = {"full", "inc1", "inc2"};
    const auto opens = [&](const std::vector<std::string>& expected) {
        Chain::BackupChain chain;
        return Chain::openChain(*pManager, storage(), names, chain, expected);
    };
    EXPECT_TRUE(opens(digests));
    EXPECT_TRUE(opens({}));
    EXPECT_TRUE(opens({digests[0], Chain::kUnknownDigest, digests[2]}));

    // Two backups that changed places, and a list that does not name every backup.
    EXPECT_FALSE(opens({digests[0], digests[2], digests[1]}));
    EXPECT_FALSE(opens({digests[0], digests[1]}));
}

TEST_F(ChainReaderTest, ReadsAListOfDigests)
{
    const std::string digest(64, 'a');
    std::vector<std::string> digests;
    std::string error;
    EXPECT_TRUE(Chain::parseIndexDigests(digest + ",-," + std::string(64, 'B'), digests, error));
    EXPECT_EQ((std::vector<std::string>{digest, Chain::kUnknownDigest, std::string(64, 'b')}), digests);

    EXPECT_FALSE(Chain::parseIndexDigests(digest.substr(1), digests, error));
    EXPECT_FALSE(Chain::parseIndexDigests(digest + ",", digests, error));
    EXPECT_FALSE(Chain::parseIndexDigests("sha256:" + digest, digests, error));
    EXPECT_EQ("'sha256:" + digest + "' is not the digest of an index, which has 64 hexadecimal digits", error);
}

TEST_F(ChainReaderTest, RefusesReadsPastTheEndAndWhenNotOpen)
{
    Chain::ChainReader unopened;
    std::vector<ByteRange> ranges;
    uint8_t byte = 0;
    EXPECT_EQ(0u, unopened.geometry().sectors);
    EXPECT_EQ(Disk::ErrorCode::InvalidArgument, unopened.dataRanges(ranges).code());
    EXPECT_EQ(Disk::ErrorCode::InvalidArgument, unopened.read(0, 1, &byte).code());
    EXPECT_FALSE(unopened.open(nullptr));

    writeChain();
    Chain::ChainReader reader;
    ASSERT_TRUE(openReader(reader, {"full"}));
    EXPECT_FALSE(reader.read(kImageSize, 1, &byte).ok());
    EXPECT_FALSE(reader.read(kImageSize - 1, 2, &byte).ok());
}

TEST_F(ChainReaderTest, StopsWhenAsked)
{
    writeChain();
    for (const auto mode : {Abr::ChainReadMode::ReadAhead, Abr::ChainReadMode::BlockCache}) {
        std::stop_source stop;
        Abr::ChainReadOptions options;
        options.mode = mode;

        Chain::ChainReader reader;
        reader.setStopToken(stop.get_token());
        ASSERT_TRUE(openReader(reader, {"full", "inc1"}, {}, options));

        uint8_t byte = 0;
        EXPECT_TRUE(reader.read(0, 1, &byte).ok());

        stop.request_stop();
        EXPECT_EQ(Disk::ErrorCode::Cancelled, reader.read(1, 1, &byte).code());
    }
}

} // namespace

int main(int argc, char** argv)
{
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
