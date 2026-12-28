// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// The usage text every tool prints the same way
//
#include "tool_help.h"

#include <iostream>

#include "tool_options.h"

void Tool::printMainHelp(const std::string& programName, const Branding& branding)
{
    const std::string restored = branding.restoreNoun ? std::string(branding.restoreNoun)
                                                      : std::string("disk/volume/") + branding.diskNoun;

    std::cout << "Usage: " << programName << " <command> [options]\n\n"
              << "Commands:\n"
              << "  backup    Create a backup of a disk/volume/" << branding.diskNoun << "\n"
              << "  restore   Restore a " << restored << " from a backup\n"
              << "  copy      Merge a chain of backups into a new backup\n"
              << "  empty     Write an incremental backup that changes nothing\n"
              << "  list      List available backups\n"
              << "  info      Show information about a backup\n"
              << "  verify    Check the integrity of a backup\n"
              << "  remove    Delete a backup\n"
              << "  retention Change the immutability a stored backup is held under\n"
              << "  meta_save Store a metadata blob alongside a backup\n"
              << "  meta_load Read back the metadata blob of a backup\n\n"
              << "Run '" << programName << " <command> --help' for command-specific options.\n"
              << "Pass --json to any command to get its result on stdout as a JSON document.\n";
}

void Tool::printStorageOptions()
{
    std::cout << "Backup storage options:\n"
              << "  -F, --folder FOLDER     Backup storage folder or S3 bucket (required)\n"
              << "  -m, --mode MODE         Backup storage mode: 'file' or 's3' (default: file)\n"
              << "  -p, --path PATH         Subfolder within the storage folder (optional)\n"
              << "      --create-folder     Create the storage folder/bucket if it is missing\n"
              << "      --group-write       Accept a storage folder its group may write into, as\n"
              << "                          one shared over SMB by hand (file storage only;\n"
              << "                          others must still have no access)\n"
              << "      --endpoint URL      S3 endpoint URL\n"
              << "      --region REGION     S3 region\n"
              << "      --access-key KEY    S3 access key\n"
              << "      --secret-key KEY    S3 secret key\n"
              << "      --stdin-keys        Read key=, access-key=, secret-key=, source-key=,\n"
              << "                          source-access-key= and source-secret-key= lines\n"
              << "                          from standard input, up to an empty line, instead\n"
              << "                          of taking them on the command line\n"
              << "      --aws-profile NAME  Shared AWS profile to take credentials from\n"
              << "      --path-style        Use path-style S3 addressing\n"
              << "      --no-verify-tls     Disable TLS verification for S3\n";
}

void Tool::printSourceStorageOptions()
{
    std::cout << "Source storage options:\n"
              << "  Each of these overrides the matching option above for the storage the\n"
              << "  source chain is read from. Whatever is not given is taken from the\n"
              << "  destination, so a copy within one repository needs none of them.\n\n"
              << "      --source-folder FOLDER     Storage folder or S3 bucket of the chain\n"
              << "      --source-mode MODE         Storage mode: 'file' or 's3'\n"
              << "      --source-path PATH         Subfolder holding the chain\n"
              << "      --source-key KEY           Decryption key of the chain\n"
              << "      --source-endpoint URL      S3 endpoint URL\n"
              << "      --source-region REGION     S3 region\n"
              << "      --source-access-key KEY    S3 access key\n"
              << "      --source-secret-key KEY    S3 secret key\n"
              << "      --source-aws-profile NAME  Shared AWS profile to take credentials from\n"
              << "      --source-path-style        Use path-style S3 addressing\n"
              << "      --source-no-verify-tls     Disable TLS verification for S3\n";
}

void Tool::printChainReadOptions()
{
    std::cout << "Chain read options:\n"
              << "      --read-threads NUM  Threads that fetch and decode the chain's stored\n"
              << "                          blocks ahead of the copy, 0-" << kMaxReadThreads << ", 0 for none\n"
              << "                          (default: 8 for a chain on S3, 4 otherwise)\n"
              << "      --read-ahead NUM    Most stored blocks fetched ahead at a time, 0-" << kMaxReadAhead << "\n"
              << "                          (default: 16 for a chain on S3, 8 otherwise).\n"
              << "                          On S3 more of them when they are small, up to\n"
              << "                          the memory of this many large ones\n";
}

void Tool::printIndexDigestOption(const char* names)
{
    std::cout << "      --index-digest LIST Digest of the index of each backup in " << names << ",\n"
              << "                          as 'index_digest' of the JSON result of backup,\n"
              << "                          copy, empty and info gives it, or '-' for a backup\n"
              << "                          whose digest is not known. A backup whose index has\n"
              << "                          another digest is refused\n";
}

void Tool::printCopyHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " copy [options]\n\n"
              << "Reads a chain of backups (a full backup and, on top of it, the incrementals\n"
              << "taken since) and writes what they add up to as one new full backup.\n"
              << "A block several of them hold is taken from the last one that changed it,\n"
              << "so the result is the disk as of the end of the chain.\n\n"
              << "A chain may also start with an incremental, or be a single backup of\n"
              << "either kind. The new backup is then of the same kind as the first one,\n"
              << "so another repository can be kept up to date one new backup at a time,\n"
              << "and an incremental copied there is applied with 'restore --force'.\n\n"
              << "The new backup is written with the compression, encryption and\n"
              << "immutability given here rather than the chain's, so this is also how\n"
              << "a backup is recompressed, re-keyed, or moved to another repository.\n"
              << "\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Name of the backup to create (required)\n"
              << "      --source-names LIST Comma-separated chain to merge, the backup to\n"
              << "                          start from first and the incrementals on top of\n"
              << "                          it in the order they were taken (required)\n";
    printIndexDigestOption("--source-names");
    std::cout << "  -k, --key KEY           Encryption key for the new backup (optional)\n"
              << "  -c, --compression NUM   Compression level 0-" << kMaxCompression
              << " for the new backup\n"
              << "      --immutable MODE    Hold the new backup in 'governance' or\n"
              << "                          'compliance' mode (S3 only)\n"
              << "      --retention DAYS    How long --immutable holds it, in days\n"
              << "      --retention-till DATE\n"
              << "                          Hold it until DATE instead, in UTC as\n"
              << "                          YYYY-MM-DDTHH:MM:SSZ; one of the two is required\n\n";
    printChainReadOptions();
    std::cout << "\n";
    printStorageOptions();
    std::cout << "\n";
    printSourceStorageOptions();
}

void Tool::printEmptyHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " empty [options]\n\n"
              << "Writes an incremental backup that holds no data, on top of --parent, for a\n"
              << "disk that has not changed since the parent was taken. It is restored and\n"
              << "merged like any other incremental, and changes nothing.\n\n"
              << "It takes the parent's geometry, compression and encryption, so --key is\n"
              << "required for an encrypted parent and refused for one that is not.\n"
              << "\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Name of the backup to create (required)\n"
              << "      --parent NAME       The backup it goes on top of, in the same storage\n"
              << "                          (required)\n"
              << "  -k, --key KEY           The parent's encryption key\n"
              << "      --immutable MODE    Hold the new backup in 'governance' or\n"
              << "                          'compliance' mode (S3 only)\n"
              << "      --retention DAYS    How long --immutable holds it, in days\n"
              << "      --retention-till DATE\n"
              << "                          Hold it until DATE instead, in UTC as\n"
              << "                          YYYY-MM-DDTHH:MM:SSZ; one of the two is required\n\n";
    printStorageOptions();
}

void Tool::printListHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " list [options]\n\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "      --recursive         Also list the names in every subfolder, as\n"
              << "                          subfolder/name\n"
              << "      --metadata          Also list the names that hold metadata, with\n"
              << "                          or without a backup\n"
              << "\n";
    printStorageOptions();
}

void Tool::printInfoHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " info [options]\n\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Backup name; without it the storage folder's\n"
              << "                          own info is reported (optional)\n"
              << "  -k, --key KEY           Also tell whether this key decrypts the backup,\n"
              << "                          from its first stored chunk (with --name)\n"
              << "      --recursive         Report every backup in every folder under --path,\n"
              << "                          or those called --name, one JSON line each\n"
              << "  -t, --target PATH       File to write those lines to ('-' or omitted writes\n"
              << "                          to standard output, not with --json)\n"
              << "      --read-threads NUM  Backups read at a time with --recursive, 0-" << kMaxReadThreads << "\n"
              << "                          (default: 8 on S3, 4 otherwise)\n\n";
    printStorageOptions();
}

void Tool::printVerifyHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " verify [options]\n\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Backup name (required)\n"
              << "  -k, --key KEY           Decryption key, to also check that it decrypts\n"
              << "                          the backup; the data checksums are verified\n"
              << "                          without decrypting (optional)\n";
    printIndexDigestOption("--name");
    std::cout << "      --quick             Check the index, and compare it with the size and\n"
              << "                          the checksum the storage keeps of the data file,\n"
              << "                          without reading the data. That proves that the right\n"
              << "                          data was stored, and not that the storage still\n"
              << "                          holds it intact. Only S3 storage that supports\n"
              << "                          checksums of whole objects has one to compare\n"
              << "      --read-threads NUM  Threads that read a backup on S3, 0-" << kMaxReadThreads << ", 0 for\n"
              << "                          none (default: 8)\n\n";
    printStorageOptions();
}

void Tool::printRemoveHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " remove [options]\n\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Backup name (required)\n"
              << "  -f, --force             Remove without asking for confirmation\n\n";
    printStorageOptions();
}

void Tool::printRetentionHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " retention [options]\n\n"
              << "Changes the immutability a stored backup is already held under. The\n"
              << "period is counted from now, so it states what the backup has left rather\n"
              << "than what it was originally given. --retention-till names the moment the\n"
              << "hold ends instead.\n\n"
              << "What can be changed is the storage's call, not this tool's: a compliance\n"
              << "hold may only ever be extended, and a governance one cannot be shortened\n"
              << "without the permission to bypass it. A refusal is reported as it was\n"
              << "given.\n\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Backup name (required)\n"
              << "      --immutable MODE    Hold the backup in 'governance' or 'compliance'\n"
              << "                          mode (required, S3 only)\n"
              << "      --retention DAYS    How long to hold it from now, in days\n"
              << "      --retention-till DATE\n"
              << "                          Hold it until DATE instead, in UTC as\n"
              << "                          YYYY-MM-DDTHH:MM:SSZ; one of the two is required\n\n";
    printStorageOptions();
}

void Tool::printMetaSaveHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " meta_save [options]\n\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Backup name (required)\n"
              << "  -s, --source PATH       File to read the metadata from ('-' or omitted\n"
              << "                          reads standard input)\n\n";
    printStorageOptions();
}

void Tool::printMetaLoadHelp(const std::string& programName)
{
    std::cout << "Usage: " << programName << " meta_load [options]\n\n"
              << "Options:\n"
              << "  -h, --help              Show this help message\n"
              << "      --json              Print the command result to stdout as JSON\n"
              << "  -n, --name NAME         Backup name (required)\n"
              << "  -t, --target PATH       File to write the metadata to ('-' or omitted\n"
              << "                          writes to standard output)\n"
              << "      --recursive         Read the metadata called --name in every folder under\n"
              << "                          --path, one JSON line each in --target (not to\n"
              << "                          standard output with --json)\n"
              << "      --read-threads NUM  Names read at a time with --recursive, 0-" << kMaxReadThreads << "\n"
              << "                          (default: 8 on S3, 4 otherwise)\n\n";
    printStorageOptions();
}
