// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// The options every command shares, and the parsing every tool does the same way
//
#pragma once

#include <functional>
#include <istream>
#include <optional>
#include <string>
#include <vector>

#include "abr_backup.h"
#include "chain.h"
#include "cli_options.h"

namespace Tool
{
    // The storage a command reads or writes, and the defaults it starts from, are abr-chain-reader's (chain.h).
    using Chain::kDefaultChunkSize;
    using Chain::kDefaultMode;
    using Chain::kDefaultCompression;
    using Chain::StorageOptions;

    // The highest level backuplib accepts, which is zstd's own.
    constexpr int kMaxCompression = 22;

    //
    // The values the library's own long-only options use.
    //
    // A tool's own start at kOptToolFirst, so a row added to either table can
    // never collide with a row in the other, and the library can grow a new
    // option without renumbering a tool's.
    //
    enum Option {
        kOptEndpoint = 256,
        kOptRegion,
        kOptAccessKey,
        kOptSecretKey,
        kOptProfile,
        kOptPathStyle,
        kOptCreateFolder,
        kOptNoVerifyTls,
        kOptImmutable,
        kOptRetention,
        kOptRetentionTill,
        kOptChangeId,
        kOptType,
        kOptJson,

        // The chain 'copy' merges, and the storage it is read from.
        // Each of the storage options mirrors a destination one and falls back to it,
        // so a copy inside one repository needs none of them and a copy between two
        // needs only what actually differs.
        kOptSourceNames,
        kOptSourceMode,
        kOptSourceFolder,
        kOptSourcePath,
        kOptSourceKey,
        kOptSourceEndpoint,
        kOptSourceRegion,
        kOptSourceAccessKey,
        kOptSourceSecretKey,
        kOptSourceProfile,
        kOptSourcePathStyle,
        kOptSourceNoVerifyTls,

        kOptStdinKeys,
        // The backup 'empty' writes an incremental on top of.
        kOptParent,

        // How 'restore' and 'copy' read their chain: threads, and chunks fetched ahead.
        kOptReadThreads,
        kOptReadAhead,

        // What 'list' shows: the names of subfolders too, and names that hold metadata.
        kOptRecursive,
        kOptMetadata,

        // A storage folder that its group may write into.
        kOptGroupWrite,

        // The recorded digest of each index that 'restore', 'copy' and 'verify' read.
        kOptIndexDigest,

        // 'verify' without a read of the data.
        kOptQuick,

        // Reserved: the library will never use a value at or above this, and
        // leaves room below it to add one. A tool's enum starts here.
        kOptToolFirst = 512,
    };

    // What the --source-<...> options overrode, and nothing else.
    // A field left unset is taken from the destination storage, which is what
    // lets 'copy' read a chain out of the same repository it writes to without
    // being told twice.
    struct SourceStorageOptions {
        std::optional<std::string> mode;
        std::optional<std::string> folder;
        std::optional<std::string> path;
        std::optional<std::string> key;
        std::optional<std::string> endpoint;
        std::optional<std::string> region;
        std::optional<std::string> accessKey;
        std::optional<std::string> secretKey;
        std::optional<std::string> profile;
        std::optional<bool> pathStyle;
        std::optional<bool> verifyTls;
    };

    // Named CommonOptions, not Options, and that is not cosmetic: each tool
    // derives its own "struct Options : Tool::CommonOptions" and keeps it at
    // global scope, where a "using namespace Tool;" is in effect. Two types
    // called Options, one here and one there, would make the unqualified name
    // ambiguous rather than shadowed -- ill-formed at every use site.
    //
    struct CommonOptions {
        StorageOptions storage;
        SourceStorageOptions sourceStorage;

        // The chain 'copy' merges and 'restore' applies, in the order it has to be applied:
        // the backup to start from first, then each incremental on top of the one before it.
        std::vector<std::string> sourceNames;

        // What the index of each of these backups has to be, in the same order; empty when nothing is known of them.
        // See Chain::checkDigest.
        std::vector<std::string> indexDigests;

        // The backup 'empty' goes on top of, in the storage the plain storage options describe.
        std::string parent;

        std::string source;
        std::string target;
        std::string changeId;
        std::string type = "full";

        // What the backup asks to be held in. It is written on the objects of
        // that one backup as its own Object Lock retention, on top of whatever
        // default rule the bucket applies to everything it holds, so it needs S3.
        Abr::ImmutabilityMode immutability = Abr::ImmutabilityMode::NONE;
        int retentionDays = 0;

        // The moment the hold ends, in seconds since the Unix epoch (UTC), when it is named outright
        // instead of a period. One of the two at most, and 0 means not given.
        int64_t retentionTill = 0;

        bool force = false;
        bool help = false;
        bool json = false;

        // How many threads read the chain of 'restore' and 'copy', and how many chunks they fetch ahead. Unset, they
        // depend on where the chain is, see Chain::defaultReadOptions.
        std::optional<uint32_t> readThreads;
        std::optional<uint32_t> readAhead;

        // 'list' descends into subfolders, and shows names that hold metadata with or without a backup.
        bool recursive = false;
        bool metadata = false;

        // 'verify' checks the index, and asks the storage about the data instead of reading it.
        bool quick = false;

        // The secrets come on standard input rather than on the command line,
        // which every process on the host can read. See readStdinKeys.
        bool stdinKeys = false;

        bool incremental() const { return type == "incremental" || type == "inc"; }
    };

    // All ten short options are shared; a tool needing a letter of its own
    // appends to this when it builds its parser.
    inline constexpr const char* kShortOptions = "hF:m:p:n:s:t:k:c:f";

    //
    // The table Cli::OptionParser wants is one null-terminated array, and its
    // prefix matching makes the ORDER observable: "--t" names four options in
    // abr-vmdk-tool, and the ambiguity message lists them in table order.
    // So the library hands out its rows in the two blocks they occupy today --
    // the shared options before a tool's, the --source-<...> ones after --
    // rather than as one block a tool would have to append to.
    //
    extern const Cli::LongOption kHeadLongOptions[];
    extern const Cli::LongOption kTailLongOptions[];

    //
    // kHeadLongOptions, then the tool's own rows, then kTailLongOptions, as
    // the single array the parser takes. Joined at run time rather than by a macro
    // so that both halves stay plain, commentable C++ rows.
    //
    class OptionTable
    {
    public:
        // own is the tool's own null-terminated rows, or nullptr for none.
        explicit OptionTable(const Cli::LongOption* own);

        const Cli::LongOption* rows() const { return m_rows.data(); }

    private:
        std::vector<Cli::LongOption> m_rows;
    };

    // Called for a value the library does not know -- a tool's own row, which
    // is to say a value at or above kOptToolFirst.
    // Returns false for an argument it rejects, having said why on std::cerr
    // behind "Error: ".
    using ToolOptionHandler = std::function<bool(int value, const std::string& argument)>;

    // A secret of a tool's own that --stdin-keys takes as well, such as
    // abr-vmdk-tool's --password. name is the tool's long option without the dashes;
    // value is the field that option fills, which is how a secret given on the command
    // line too is caught: it is no longer empty by the time standard input is read.
    //
    struct StdinKey {
        const char* name;
        std::string* value;
    };
    using StdinKeys = std::vector<StdinKey>;

    // Fills the options every command shares, handing a tool's own to setToolOption.
    // '?' from the parser is refused here, before the hook: the parser has already
    // reported it, and handing a failure to the tool to reject again would read
    // as if it were a value the tool did not know.
    //
    // setToolOption may be empty, for a parse that wants the shared half only.
    // toolKeys are the tool's own secrets for --stdin-keys, beside the shared ones.
    //
    bool parseSharedOptions(int argc, char* argv[], const Cli::LongOption* longOptions,
                            CommonOptions& options, const ToolOptionHandler& setToolOption,
                            const StdinKeys& toolKeys = {});

    // What --stdin-keys reads: "name=value" lines, one per secret, up to an empty
    // line or the end of the input.
    // The names are the long options the values would otherwise be given with --
    // key, access-key, secret-key, source-key, source-access-key, source-secret-key,
    // then the tool's own toolKeys.
    // The S3 access keys are no secret by themselves, but they are half of the credentials
    // and may stay off the command line too.
    // Whatever follows the empty line is left on the stream for the command, so that
    // remove can still read its answer and meta_save its data from the same standard input.
    //
    // Refuses an unknown name, a name given twice, an empty value, and a secret also given
    // on the command line: either would leave the tool to guess which value was meant,
    // and an empty key would quietly make an unencrypted backup.
    //
    bool readStdinKeys(std::istream& in, CommonOptions& options, const StdinKeys& toolKeys = {});

    bool parseImmutabilityMode(const std::string& text, Abr::ImmutabilityMode& mode);
    bool parseRetentionDays(const std::string& text, int& days);

    // What --retention-till takes: "YYYY-MM-DDTHH:MM:SS" in UTC, with a space allowed in place of
    // the T and an optional trailing Z, and nothing else. A moment already reached is refused here,
    // since it would hold nothing.
    bool parseRetentionTill(const std::string& text, int64_t& seconds);

    // The same moment written back as "YYYY-MM-DDTHH:MM:SSZ", which is how every output names it.
    std::string formatRetentionTill(int64_t seconds);
    bool parseCompression(const std::string& text, int& level);

    // The most --read-threads and --read-ahead take.
    constexpr uint32_t kMaxReadThreads = 64;
    constexpr uint32_t kMaxReadAhead = 256;

    // A count no greater than max, for --read-threads and --read-ahead.
    bool parseReadCount(const char* option, const std::string& text, uint32_t max, uint32_t& value);
    bool parseBackupNames(const std::string& text, std::vector<std::string>& names);

    bool checkStorageOptions(const StorageOptions& storage);
    bool checkSourceStorageOptions(const StorageOptions& source);
    bool checkImmutabilityOptions(const CommonOptions& options);

    // Whether --type names a kind this run can actually take. 
    // diskOption is the tool's own disk option ("--vhdx", "--vmdk") and
    // diskGiven whether it was named: an incremental rests on the hypervisor's
    // own changed block tracking, which a plain file has no equivalent of, and
    // silently falling back to a full copy would be a trap.
    //
    bool checkBackupType(const CommonOptions& options, const char* diskOption, bool diskGiven);

    // The destination storage with every --source-<...> override laid over it.
    StorageOptions sourceStorage(const CommonOptions& options);
}
