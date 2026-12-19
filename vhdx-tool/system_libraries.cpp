// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// abr-vhdx-tool is copied to Hyper-V hosts and runs there as an administrator.
// So Windows has to take the libraries it loads from System32 alone, never from the folder the tool lies in,
// where a library of the same name could have been put.

#include "system_libraries.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>

#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif

#if !defined(_MSC_VER)

namespace
{
    // IMAGE_LOAD_CONFIG_DIRECTORY64 with its first fields named and the later ones left as zeros.
    // Windows takes the load flags only from a structure longer than its first version of 112 bytes,
    // so this one has the length of the current version. Zeros in the later fields turn their features off.
    struct LoadConfig
    {
        uint32_t size;
        uint32_t timeDateStamp;
        uint16_t majorVersion;
        uint16_t minorVersion;
        uint32_t globalFlagsClear;
        uint32_t globalFlagsSet;
        uint32_t criticalSectionDefaultTimeout;
        uint64_t deCommitFreeBlockThreshold;
        uint64_t deCommitTotalFreeThreshold;
        uint64_t lockPrefixTable;
        uint64_t maximumAllocationSize;
        uint64_t virtualMemoryThreshold;
        uint64_t processAffinityMask;
        uint32_t processHeapFlags;
        uint16_t csdVersion;
        uint16_t dependentLoadFlags;
        uint64_t laterFields[30];
    };

    static_assert(sizeof(LoadConfig) == 320, "the load configuration has the length of the current Windows version");
    static_assert(offsetof(LoadConfig, dependentLoadFlags) == 78, "the load flags are where Windows reads them");

    struct MarkedLoadConfig
    {
        char marker[16];
        LoadConfig config;
    };
}

// Windows resolves the imports of an executable with the flags that its load configuration names.
// MSVC's linker writes them when given /DEPENDENTLOADFLAG. MinGW's linker writes no load configuration at all,
// so one is defined here, and the build points the header of the executable at it once it is linked.
// That step finds the structure by its marker.
extern "C" const MarkedLoadConfig abr_load_config = {
    {'A', 'B', 'R', '-', 'L', 'O', 'A', 'D', '-', 'C', 'O', 'N', 'F', 'I', 'G', '\0'},
    {sizeof(LoadConfig), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, LOAD_LIBRARY_SEARCH_SYSTEM32, {}},
};

#endif

void Vhdx::useSystemLibrariesOnly()
{
#if !defined(_MSC_VER)
    // A reference keeps the linker from dropping the structure as unused.
    static const volatile uint32_t* const keep = &abr_load_config.config.size;
    (void)*keep;
#endif

    // The imports are loaded by now. This covers the libraries that are loaded later by name.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetDllDirectoryW(L"");
}
