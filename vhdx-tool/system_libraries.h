// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)

#pragma once

namespace Vhdx
{
    // Makes Windows take every library the tool loads from now on from System32 alone.
    // Call it first thing in main.
    void useSystemLibrariesOnly();
}
