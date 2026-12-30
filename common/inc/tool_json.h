// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// The --json result document, and the stderr filter it needs
//
#pragma once

#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "abr_backup.h"
#include "tool_options.h"

namespace Tool
{
    // ---------------------------------------------------------------------------
    // JSON output
    //
    // --json replaces the human-readable report a command ends with by a single
    // JSON document. It covers the result only: the progress percentages a long
    // copy emits stay plain "NN%" lines ahead of it, one per line. The shapes are
    // flat and fixed, so a small writer here is cheaper than taking on a JSON
    // library for them.
    // ---------------------------------------------------------------------------

    // Set once a command has written its result document, so that run() knows
    // not to follow a failure with a second one. JsonObject's constructor is
    // the only thing that sets it.
    bool jsonEmitted();
    void setJsonEmitted();

    // What kind of failure this run ends with, for the "error_code" of its failure
    // document. Set only for a failure that a caller answers in a way of its own;
    // it is empty for every other one.
    const std::string& errorCode();
    void setErrorCode(const std::string& code);

    // The hypervisor cannot tell what changed since --change-id: take a full backup.
    inline constexpr const char* kChangeIdRefused = "change_id_refused";

    // The digest of an index that no backup could be opened from, for the "index_digest" of the failure document.
    // It tells a caller that recorded the digest of the backup whether this is still its index.
    const std::string& refusedIndexDigest();
    void setRefusedIndexDigest(const std::string& digest);

    std::string jsonEscape(const std::string& value);

    // The fields of one flat JSON object, which each kind of document writes out its own way
    class JsonFields
    {
    public:
        virtual ~JsonFields() = default;

        void addString(const std::string& name, const std::string& value)
        {
            add(name, '"' + jsonEscape(value) + '"');
        }

        void addNumber(const std::string& name, uint64_t value) { add(name, std::to_string(value)); }

        void addReal(const std::string& name, double value)
        {
            std::ostringstream text;
            text << value;
            add(name, text.str());
        }

        void addBool(const std::string& name, bool value) { add(name, value ? "true" : "false"); }

    protected:
        // value is the field's value as JSON
        virtual void add(const std::string& name, const std::string& value) = 0;
    };

    // Writes one flat JSON object to stdout, a field per line and as the fields are
    // added; the closing brace goes out when it is destroyed, so nothing else may
    // be written to stdout while one is alive.
    class JsonObject : public JsonFields
    {
    public:
        JsonObject(const std::string& command, const std::string& status)
        {
            std::cout << "{";
            setJsonEmitted();
            addString("command", command);
            addString("status", status);
        }

        ~JsonObject() override { std::cout << "\n}\n" << std::flush; }

        JsonObject(const JsonObject&) = delete;
        JsonObject& operator=(const JsonObject&) = delete;

        void addStrings(const std::string& name, const std::vector<std::string>& values)
        {
            std::ostream& out = key(name);

            if (values.empty()) {
                out << "[]";
                return;
            }

            for (size_t i = 0; i < values.size(); ++i) {
                out << (i == 0 ? "[" : ",") << "\n    \"" << jsonEscape(values[i]) << '"';
            }
            out << "\n  ]";
        }

    protected:
        void add(const std::string& name, const std::string& value) override { key(name) << value; }

    private:
        std::ostream& key(const std::string& name)
        {
            std::cout << (m_empty ? "\n" : ",\n") << "  \"" << jsonEscape(name) << "\": ";
            m_empty = false;
            return std::cout;
        }

        bool m_empty = true;
    };

    // One flat JSON object on a single line, for a file that holds one entry per line
    class JsonLine : public JsonFields
    {
    public:
        // Adds the fields of another line after these
        void append(const JsonLine& other)
        {
            if (!other.m_fields.empty()) {
                m_fields += (m_fields.empty() ? "" : ",") + other.m_fields;
            }
        }

        std::string text() const { return "{" + m_fields + "}"; }

    protected:
        void add(const std::string& name, const std::string& value) override
        {
            m_fields += (m_fields.empty() ? "\"" : ",\"") + jsonEscape(name) + "\":" + value;
        }

    private:
        std::string m_fields;
    };

    // The block of backup properties that 'backup' and 'info' both report.
    void addBackupInfo(JsonFields& json, const Abr::BackupInfo& info);

    // What restore applied: the backup and its name, or the storage and the chain read from it,
    // reported the way 'copy' reports its chain.
    void addRestoredFrom(JsonObject& json, const CommonOptions& options);

    // The block of folder properties that 'list' and 'info' both report.
    void addFolderInfo(JsonObject& json, const Abr::BackupFolderInfo& folder);

    // The immutability a stored backup is actually held under. The storage
    // reports it when the backup is opened, since the backup itself keeps no
    // record of it.
    void addBackupImmutability(JsonFields& json, const Abr::BackupInfo& info,
                               const Abr::BackupFolderInfo& folder);

    std::string backupImmutability(const Abr::BackupInfo& info);
    std::string folderImmutability(const Abr::BackupFolderInfo& folder);

    // The immutability a command was asked to hold a backup in, as 'backup', 'copy' and
    // 'retention' report it: the period in days, or the moment it ends, whichever was given.
    void addRequestedImmutability(JsonObject& json, const CommonOptions& options);
    std::string requestedImmutability(const CommonOptions& options);
    std::string requestedRetention(const CommonOptions& options);

    // In --json mode the result document is the only thing a caller parses, so
    // a command that fails still has to report through it.
    // Every diagnostic in the tool and in the disk layers under it goes to std::cerr
    // behind an "Error: " prefix; this filter keeps the first such line, with what S3 answered, while passing
    // everything -- warnings and the disk layers' notes included -- on to the real stderr.
    // Several threads may write at once: each one's lines are put together apart from the others',
    // so a thread can also ask for the last line it wrote.
    class ErrorCollector : public std::streambuf
    {
    public:
        explicit ErrorCollector(std::ostream& stream)
            : m_stream(stream)
            , m_pTarget(stream.rdbuf(this))
        {}

        ~ErrorCollector() override { m_stream.rdbuf(m_pTarget); }

        ErrorCollector(const ErrorCollector&) = delete;
        ErrorCollector& operator=(const ErrorCollector&) = delete;

        std::string firstError() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_firstError;
        }

        // Forgets the calling thread's last line, ahead of a step whose own error is asked for
        void clearLastLine()
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_lines[std::this_thread::get_id()].last.clear();
        }

        // The last line the calling thread completed, without its "Error: " prefix
        std::string lastLine() const
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const auto found = m_lines.find(std::this_thread::get_id());
            return found == m_lines.end() ? std::string() : found->second.last;
        }

    protected:
        int overflow(int ch) override
        {
            if (ch == traits_type::eof()) {
                return traits_type::not_eof(ch);
            }

            std::lock_guard<std::mutex> lock(m_mutex);
            char c = traits_type::to_char_type(ch);
            Line& line = m_lines[std::this_thread::get_id()];
            if (c == '\n') {
                takeLine(line);
            } else {
                line.current += c;
            }
            return m_pTarget->sputc(c);
        }

        int sync() override
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_pTarget->pubsync();
        }

    private:
        struct Line {
            std::string current;
            std::string last;
            std::string answer; // of S3 to a read that failed
        };

        void takeLine(Line& line)
        {
            static const std::string kPrefix = "Error: ";
            static const std::string kAnswer = "Error Getting object: ";
            static const std::string kWarning = "Warning: ";
            const bool error = line.current.compare(0, kPrefix.size(), kPrefix) == 0;

            if (!line.current.empty()) {
                line.last = error ? line.current.substr(kPrefix.size()) : line.current;
            }
            // What S3 answered to a failed read has a line of its own, ahead of the errors that follow from it
            if (line.current.compare(0, kAnswer.size(), kAnswer) == 0) {
                line.answer = line.current.substr(kAnswer.size());
            } else if (error) {
                if (m_firstError.empty()) {
                    m_firstError = line.answer.empty() ? line.last : line.last + ": " + line.answer;
                }
                line.answer.clear();
            } else if (line.current.compare(0, kWarning.size(), kWarning) == 0) {
                line.answer.clear();
            }
            line.current.clear();
        }

        std::ostream& m_stream;
        std::streambuf* m_pTarget;
        mutable std::mutex m_mutex;
        std::map<std::thread::id, Line> m_lines;
        std::string m_firstError;
    };

    // Spotted ahead of the command, so that a failure is still reported as JSON
    // when it happens before -- or instead of -- the command's own option
    // parsing.
    bool jsonRequested(int argc, char* argv[]);
}
