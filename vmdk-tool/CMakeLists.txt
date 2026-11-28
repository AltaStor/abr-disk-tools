# SPDX-License-Identifier: Apache-2.0
# Copyright © 2026 Norvitex OÜ (AltaStor.com)
#
# abr-vmdk-tool: VMware VMDKs, local or on an ESXi host or a vCenter, through
# the VDDK or the vSphere SOAP API. On Linux a binary and the launcher that
# points it at a VDDK installation; on Windows one self-contained .exe that
# finds vixDiskLib.dll itself.
#
# VDDK_DIR and the RPATH lists used below come from tool.cmake, which
# the top-level CMakeLists.txt read before the libraries were added.

# A VMware disk is reached through the VDDK or the SOAP API; a library built with neither
# would give a tool that handles plain files only.
get_target_property(_abr_vmdk_tool_disk_defs abr-disk-lib INTERFACE_COMPILE_DEFINITIONS)
if(NOT "ABR_DISK_HAVE_VDDK" IN_LIST _abr_vmdk_tool_disk_defs
   AND NOT "ABR_DISK_HAVE_SOAP" IN_LIST _abr_vmdk_tool_disk_defs)
    message(FATAL_ERROR
        "abr-vmdk-tool needs the VDDK or the SOAP API, and abr-disk-lib was configured with neither.\n"
        "Point CMake at a LibreVDDK tree or an extracted VDDK with -DVDDK_DIR=/path/to/vddk, or fetch the\n"
        "vsphere-soap-lib submodule with 'git submodule update --init --recursive'."
    )
endif()

# The host's half of the VDDK defaults: the configuration file the VDDK starts with and, on Windows, the library
# the environment names, which a launcher works out on Linux.
if(WIN32)
    set(_abr_vmdk_tool_host_source vddk_host_windows.cpp)
else()
    set(_abr_vmdk_tool_host_source vddk_host_posix.cpp)
endif()

abr_add_tool(abr-vmdk-tool
    DESCRIPTION "AltaStor VMDK backup utility"
    SOURCES disk_tool.cpp ${_abr_vmdk_tool_host_source}
)

# Like abr-vhdx-tool on Windows: every library comes in through the targets abr_add_tool links, as vcpkg's static
# builds, and nothing else is needed. What follows is Linux's: the system libraries, the RPATH and the launcher.
if(WIN32)
    return()
endif()

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

set(AWS_S3_LINK_TARGETS "")

if(AWSSDK_LINK_LIBRARIES)
    list(APPEND AWS_S3_LINK_TARGETS ${AWSSDK_LINK_LIBRARIES})
elseif(TARGET aws-cpp-sdk-s3)
    list(APPEND AWS_S3_LINK_TARGETS aws-cpp-sdk-s3)
elseif(TARGET AWS::aws-cpp-sdk-s3)
    list(APPEND AWS_S3_LINK_TARGETS AWS::aws-cpp-sdk-s3)
endif()

if(NOT AWS_S3_LINK_TARGETS)
    message(FATAL_ERROR "AWS SDK S3 headers were found, but no link libraries were resolved.")
endif()

target_link_libraries(
    abr-vmdk-tool
    PRIVATE
        ${AWS_S3_LINK_TARGETS}
        crc32c
        zstd
        ssl
        crypto
        curl
        z
        cares
        dl
        Threads::Threads
)

set_target_properties(
    abr-vmdk-tool
    PROPERTIES
        BUILD_RPATH "${VDDK_RPATH}"
        INSTALL_RPATH "${VDDK_INSTALL_RPATH}"
        # Left to itself CMake appends the directory of every linked library to
        # the build tree's RPATH, which would put the build machine's VDDK back
        # in -- and ahead of LD_LIBRARY_PATH, so the launcher would appear to
        # select a bundle while a different one was quietly being used.
        # Building against the install RPATH keeps the binary developers run
        # identical to the one they ship.
        BUILD_WITH_INSTALL_RPATH ON
)

# Emit DT_RPATH rather than the default DT_RUNPATH. RUNPATH applies only to this
# binary's direct dependencies, so the VDDK's dlopen'd plugins would not inherit
# it; RPATH is searched for everything loaded afterwards.
# That matters because RPATH is also searched ahead of LD_LIBRARY_PATH: the plugins
# pick up the system libstdc++/libgcc_s from the directories above rather than
# the bundle's older copies, while still finding the VDDK's own libraries through
# the LD_LIBRARY_PATH the launcher exports.
target_link_options(abr-vmdk-tool PRIVATE "-Wl,--disable-new-dtags")

# The launcher looks for the binary beside itself, so a build tree needs a copy
# too -- not just an installed prefix -- for `build/abr-vmdk-tool.sh` to work
# straight out of the build directory.
add_custom_command(
    TARGET abr-vmdk-tool POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_LIST_DIR}/abr-vmdk-tool.sh"
        "$<TARGET_FILE_DIR:abr-vmdk-tool>/abr-vmdk-tool.sh"
    COMMENT "Copying abr-vmdk-tool.sh beside abr-vmdk-tool"
)

# The copy above isn't a tracked build output, so the built-in `clean` target
# would otherwise leave it behind.
set_property(
    DIRECTORY APPEND
    PROPERTY ADDITIONAL_CLEAN_FILES "$<TARGET_FILE_DIR:abr-vmdk-tool>/abr-vmdk-tool.sh"
)

# The launcher has to land beside the binary: that is where it looks for it, and
# it is what callers are expected to run.
install(
    PROGRAMS "${CMAKE_CURRENT_LIST_DIR}/abr-vmdk-tool.sh"
    DESTINATION bin
)
