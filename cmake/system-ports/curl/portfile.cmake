# SPDX-License-Identifier: Apache-2.0
# Copyright © 2026 Norvitex OÜ (AltaStor.com)
#
# curl of the system for a Linux build, from libcurl4-openssl-dev on Debian, in place of vcpkg's own port.
# It builds and installs nothing: the ports that depend on it, and the tools, find the system's library with
# find_package, so the binaries load it as a shared library and its security fixes come with the system's updates.
# cmake/select-toolchain.cmake names this folder for Linux targets only, and "supports" in vcpkg.json refuses
# any other.

set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
