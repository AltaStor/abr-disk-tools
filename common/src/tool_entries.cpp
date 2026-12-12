// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// 'meta_load --recursive' and 'info --recursive', which read every name under --path in one run
//
// Each name gets one line of JSON in --target, in the order the reads end, such as
//   {"name":"job/vm/session/manifest","status":"ok","metadata":"..."}
// A name that cannot be read gets a line with the reason, so it does not fail the others.
// The names come from the storage, so they are only written into the lines and never made into local paths.
//
#include "tool_entries.h"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include "plat.h"
#include "tool_backup.h"
#include "tool_commands.h"
#include "tool_json.h"

namespace
{
    // How the read of one name ended, as the status of its line says
    enum class Outcome { Read, NotFound, Failed };

    // Reads one name and adds what it read to the fields of its line. It is called from several threads at once.
    using EntryReader = std::function<Outcome(const std::string& name, Tool::JsonLine& fields)>;

    struct Tally {
        uint64_t read = 0;
        uint64_t notFound = 0;
        uint64_t failed = 0;
    };

    bool toStandardOutput(const Tool::CommonOptions& options)
    {
        return options.target.empty() || options.target == "-";
    }

    // Standard output then carries the lines, or the result document, not both
    bool checkTarget(const std::string& command, const Tool::CommonOptions& options)
    {
        if (options.json && toStandardOutput(options)) {
            std::cerr << "Error: " << command << " --recursive with --json requires --target\n";
            return false;
        }
        return true;
    }

    // --path as the reads join it with a name, the way the listing does
    std::string listedPath(const Tool::CommonOptions& options)
    {
        std::string path = options.storage.path;
        while (!path.empty() && path.back() == '/') {
            path.pop_back();
        }
        return path;
    }

    // The names under --path that hold what is asked for, and with --name only those whose last part it is
    bool listEntryNames(Abr::IBackupManager& manager, const Tool::CommonOptions& options,
                        bool Abr::StoredName::* holds, std::vector<std::string>& names)
    {
        std::vector<Abr::StoredName> stored;
        if (!manager.listNames(options.storage.path, true, stored)) {
            std::cerr << "Error: failed to list the names under '" << Tool::storageLocation(options.storage) << "'\n";
            return false;
        }
        for (const auto& entry : stored) {
            const std::string leaf = entry.name.substr(entry.name.rfind('/') + 1);
            if (entry.*holds && (options.storage.name.empty() || leaf == options.storage.name)) {
                names.push_back(entry.name);
            }
        }
        return true;
    }

    // Reads every name on a few threads and writes its line to out.
    // With progress, "NN%" lines go to standard output ahead of the result, as a copy writes them.
    bool readEntries(const Tool::CommonOptions& options, const std::vector<std::string>& names,
                     const EntryReader& reader, std::ostream& out, Tally& tally)
    {
        Tool::ErrorCollector errors(std::cerr);
        Tool::ProgressPrinter progress(names.size(), options.json);
        const bool printProgress = !toStandardOutput(options);
        std::atomic<size_t> next{0};
        std::mutex outputLock;

        auto work = [&]() {
            for (size_t i = next++; i < names.size() && !Plat::interruptRequested(); i = next++) {
                Tool::JsonLine fields;
                Outcome outcome = Outcome::Failed;

                errors.clearLastLine();
                try {
                    outcome = reader(names[i], fields);
                } catch (const std::exception& e) {
                    std::cerr << "Error: " << e.what() << "\n";
                }

                Tool::JsonLine line;
                line.addString("name", names[i]);
                line.addString("status", outcome == Outcome::Read ? "ok"
                                         : outcome == Outcome::NotFound ? "not_found" : "error");
                if (outcome == Outcome::Failed) {
                    const std::string reason = errors.lastLine();
                    line.addString("error", reason.empty() ? "it cannot be read" : reason);
                }
                line.append(fields);

                std::lock_guard<std::mutex> lock(outputLock);
                out << line.text() << '\n';
                (outcome == Outcome::Read ? tally.read : outcome == Outcome::NotFound ? tally.notFound : tally.failed)++;
                if (printProgress) {
                    progress.advance(1);
                }
            }
        };

        const size_t wanted = options.readThreads.value_or(Chain::defaultReadOptions(options.storage.mode).threads);
        {
            // The calling thread reads too, so 0 and 1 both mean one read at a time
            std::vector<std::jthread> helpers;
            for (size_t i = 1; i < std::min(wanted, names.size()); ++i) {
                helpers.emplace_back(work);
            }
            work();
        }

        if (Tool::interrupted()) {
            return false;
        }
        if (printProgress) {
            progress.finish();
        }
        out.flush();
        if (!out) {
            std::cerr << "Error: failed to write the entries to '"
                      << (toStandardOutput(options) ? std::string("standard output") : options.target) << "'\n";
            return false;
        }
        return true;
    }

    // Reads the names into --target, or to standard output, and reports how many of each there were
    int writeEntries(const std::string& command, const Tool::CommonOptions& options,
                     const std::vector<std::string>& names, const EntryReader& reader)
    {
        std::ofstream file;
        if (!toStandardOutput(options)) {
            file.open(Plat::path(options.target), std::ios::binary | std::ios::trunc);
            if (!file) {
                std::cerr << "Error: failed to open target '" << options.target << "'\n";
                return 1;
            }
        }

        Tally tally;
        std::ostream& out = toStandardOutput(options) ? std::cout : static_cast<std::ostream&>(file);
        if (!readEntries(options, names, reader, out, tally)) {
            return 1;
        }
        if (toStandardOutput(options)) {
            return 0;
        }

        if (options.json) {
            Tool::JsonObject json(command, "ok");
            json.addString("location", Tool::storageLocation(options.storage));
            json.addString("target", options.target);
            json.addNumber("count", names.size());
            json.addNumber("read", tally.read);
            json.addNumber("not_found", tally.notFound);
            json.addNumber("failed", tally.failed);
        } else {
            std::cout << "Read " << tally.read << " of " << names.size() << " name(s) in '"
                      << Tool::storageLocation(options.storage) << "' into '" << options.target << "'";
            if (tally.notFound || tally.failed) {
                std::cout << ", " << tally.notFound << " not found, " << tally.failed << " failed";
            }
            std::cout << "\n";
        }
        return 0;
    }
}

int Tool::runMetaLoadEntries(const CommonOptions& options)
{
    if (!checkTarget("meta_load", options)) {
        return 1;
    }
    auto pManager = openManager(options.storage);
    std::vector<std::string> names;
    if (!pManager || !listEntryNames(*pManager, options, &Abr::StoredName::metadata, names)) {
        return 1;
    }

    const std::string path = listedPath(options);
    return writeEntries("meta_load", options, names, [&](const std::string& name, JsonLine& fields) {
        std::ostringstream blob;
        if (pManager->loadMetaData(path, name, blob)) {
            fields.addString("metadata", blob.str());
            return Outcome::Read;
        }
        return pManager->metaDataPresence(path, name) == Abr::MetaDataPresence::ABSENT ? Outcome::NotFound
                                                                                       : Outcome::Failed;
    });
}

int Tool::runInfoEntries(const CommonOptions& options)
{
    if (!checkTarget("info", options)) {
        return 1;
    }
    auto pManager = openManager(options.storage);
    std::vector<std::string> names;
    if (!pManager || !listEntryNames(*pManager, options, &Abr::StoredName::backup, names)) {
        return 1;
    }

    const std::string path = listedPath(options);
    return writeEntries("info", options, names, [&](const std::string& name, JsonLine& fields) {
        Abr::BackupInfo info = {};
        if (!pManager->readBackupInfo(path, name, info)) {
            return Outcome::Failed;
        }
        fields.addString("kind", info.incremental ? "incremental" : "full");
        addBackupInfo(fields, info);
        addBackupImmutability(fields, info, pManager->getFolderInfo());
        return Outcome::Read;
    });
}
