// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// The tool's VDDK defaults on Windows
//
#include "vddk_host.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <system_error>

#include "win_util.h"

namespace {

// The file makeConfig made, for removeConfig; empty when there is none.
std::wstring g_configPath;

// A variable of the process environment in UTF-8; empty when it is not set.
std::string environment(const wchar_t* name)
{
    const wchar_t* value = _wgetenv(name);
    return value ? Win::narrow(value) : std::string();
}

// The account's temporary directory, ending in a backslash; empty when the system does not say.
std::wstring tempDirectory()
{
    std::wstring path(MAX_PATH + 1, L'\0');
    const DWORD length = GetTempPathW(static_cast<DWORD>(path.size()), path.data());
    if (length == 0 || length > path.size()) {
        return {};
    }
    path.resize(length);
    return path;
}

} // namespace

const char* const VddkHost::kDefaultTmpDirectoryText = "%ProgramData%\\AltaStor\\vddk";

std::string VddkHost::defaultTmpDirectory()
{
    const std::string programData = environment(L"ProgramData");
    return programData.empty() ? std::string() : programData + "\\AltaStor\\vddk";
}

// The VDDK takes its settings from a file only, so they go to one in the temporary directory, under a name of this
// process's own. The file is created there by this process alone: a name that is already taken is passed over, since
// another account may have put it there to choose the VDDK's settings.
std::string VddkHost::makeConfig(const std::string& text)
{
    const std::wstring directory = tempDirectory();
    if (directory.empty()) {
        std::cerr << "Error: cannot make the VDDK configuration: the temporary directory is unknown: "
                  << Win::errorText(GetLastError()) << "\n";
        return {};
    }

    // Different for every process and every run, so that a name is rarely taken.
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    const std::wstring prefix = directory + L"abr-vmdk-tool-" + std::to_wstring(GetCurrentProcessId()) + L"-";

    DWORD error = ERROR_FILE_EXISTS;
    for (unsigned attempt = 0; attempt < 16 && error == ERROR_FILE_EXISTS; ++attempt) {
        const std::wstring path = prefix + std::to_wstring(counter.QuadPart + attempt) + L".conf";

        Win::Handle file(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY,
                                     nullptr));
        if (!file.valid()) {
            error = GetLastError();
            continue;
        }
        g_configPath = path;

        DWORD written = 0;
        if (!WriteFile(file.get(), text.data(), static_cast<DWORD>(text.size()), &written, nullptr)
            || written != text.size()) {
            error = GetLastError();
            file.close();
            removeConfig();
            break;
        }
        // Closed on the way out, before the VDDK opens it.
        return Win::narrow(path);
    }

    std::cerr << "Error: cannot make the VDDK configuration in '" << Win::narrow(directory)
              << "': " << Win::errorText(error) << "\n";
    return {};
}

void VddkHost::removeConfig()
{
    if (!g_configPath.empty()) {
        DeleteFileW(g_configPath.c_str());
        g_configPath.clear();
    }
}

// What the launcher does on Linux, done here, since the tool is started directly on Windows. Either variable names
// the library outright; without them it is looked for beside the tool and then on PATH. A name that does not resolve
// is reported rather than passed over, so that no other copy is quietly used in its place.
bool VddkHost::libraryFromEnvironment(Vddk::ConnectParams& params)
{
    const std::string file = environment(L"ABR_VMDK_TOOL_VDDK_LIB");
    const std::string root = environment(L"ABR_VMDK_TOOL_VDDK_DIR");

    if (!file.empty() && !root.empty()) {
        std::cerr << "Error: set ABR_VMDK_TOOL_VDDK_LIB or ABR_VMDK_TOOL_VDDK_DIR, not both\n";
        return false;
    }

    std::error_code error;
    if (!file.empty()) {
        // Made absolute: only then does the loader look for the DLLs the library imports beside it.
        const std::filesystem::path path = std::filesystem::absolute(Win::widen(file), error);
        if (error || !std::filesystem::is_regular_file(path, error)) {
            std::cerr << "Error: ABR_VMDK_TOOL_VDDK_LIB is not a file: " << file << "\n";
            return false;
        }
        params.libraryFile = Win::narrow(path.wstring());
    } else if (!root.empty()) {
        // bin\vixDiskLib.dll, where VMware's VDDK for Windows and LibreVDDK's Windows kit both have it.
        const std::filesystem::path bin = std::filesystem::absolute(Win::widen(root), error) / L"bin";
        if (error || !std::filesystem::is_regular_file(bin / L"vixDiskLib.dll", error)) {
            std::cerr << "Error: ABR_VMDK_TOOL_VDDK_DIR has no bin\\vixDiskLib.dll: " << root << "\n";
            return false;
        }
        params.libraryDir = Win::narrow(bin.wstring());
    }
    return true;
}
