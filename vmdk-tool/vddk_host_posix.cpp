// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// The tool's VDDK defaults on Linux
//
#include "vddk_host.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>

#include <sys/mman.h>
#include <unistd.h>

const char* const VddkHost::kDefaultTmpDirectoryText = "/var/log/altastor-backup/vddk";

std::string VddkHost::defaultTmpDirectory()
{
    return kDefaultTmpDirectoryText;
}

// The VDDK takes its settings from a file only, so they are written to an anonymous memory file it opens through
// /proc. The descriptor stays open for the life of the process and leaves nothing behind.
std::string VddkHost::makeConfig(const std::string& text)
{
    const int fd = memfd_create("abr-vmdk-tool-vddk-config", MFD_CLOEXEC);
    if (fd < 0 || write(fd, text.data(), text.size()) != static_cast<ssize_t>(text.size())) {
        std::cerr << "Error: cannot make the VDDK configuration: " << std::strerror(errno) << "\n";
        if (fd >= 0) {
            close(fd);
        }
        return {};
    }
    return "/proc/self/fd/" + std::to_string(fd);
}

void VddkHost::removeConfig()
{
}

// The launcher has checked the file and made its path absolute, and put its directory on the library search path.
// The binary has to load the same file, which the bare library name would not find under another name.
bool VddkHost::libraryFromEnvironment(Vddk::ConnectParams& params)
{
    if (const char* file = std::getenv("ABR_VMDK_TOOL_VDDK_LIB"); file && *file) {
        params.libraryFile = file;
    }
    return true;
}
