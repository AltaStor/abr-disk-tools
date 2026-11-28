// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// The host's half of the tool's VDDK defaults
//
#pragma once

#include <string>

#include "vddk_disk.h"

namespace VddkHost
{
    // The directory the VDDK keeps its logs and temporary files in when nothing else names one, as the help shows it.
    extern const char* const kDefaultTmpDirectoryText;

    // The same directory as a path; empty when the host cannot say where it is.
    std::string defaultTmpDirectory();

    // A file holding `text` for VixDiskLib_InitEx to read, named by the path it is read from.
    // Empty, with the reason on stderr, when it cannot be made.
    std::string makeConfig(const std::string& text);

    // Removes what makeConfig made, where it leaves a file behind.
    // The tool leaves through _exit(), which runs no destructors, so main() calls this on the way out.
    void removeConfig();

    // The VDDK library the environment names, put into `params`: ABR_VMDK_TOOL_VDDK_LIB on both hosts, and on
    // Windows ABR_VMDK_TOOL_VDDK_DIR too, which on Linux only the launcher reads.
    // False, with the reason on stderr, when what it names cannot be used.
    bool libraryFromEnvironment(Vddk::ConnectParams& params);
}
