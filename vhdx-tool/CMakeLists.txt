# SPDX-License-Identifier: Apache-2.0
# Copyright © 2026 Norvitex OÜ (AltaStor.com)
#
# abr-vhdx-tool: Hyper-V VHD, VHDX and AVHDX, through the Windows virtual disk
# service. One self-contained .exe; no launcher.

abr_add_tool(abr-vhdx-tool
    DESCRIPTION "AltaStor VHDX backup utility"
    SOURCES disk_tool.cpp system_libraries.cpp
)

# The tool runs on Hyper-V hosts as an administrator, from a folder it was copied to.
# Windows is told to take the libraries it imports from System32 alone, so that one placed beside the tool
# is never loaded. MSVC's linker writes that into the load configuration. MinGW's linker writes none,
# so the entry is set right after the link, from the structure in system_libraries.cpp.
if(MSVC)
    target_link_options(abr-vhdx-tool PRIVATE "/DEPENDENTLOADFLAG:0x800")
else()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_custom_command(TARGET abr-vhdx-tool POST_BUILD
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/cmake/set-load-config.py" "$<TARGET_FILE:abr-vhdx-tool>"
        COMMENT "Setting the load configuration of abr-vhdx-tool"
        VERBATIM
    )
endif()
