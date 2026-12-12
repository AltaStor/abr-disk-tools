// SPDX-License-Identifier: Apache-2.0
// Copyright © 2026 Norvitex OÜ (AltaStor.com)
//
// The reads of every name under a folder in one run
//
#pragma once

#include "tool_options.h"

namespace Tool
{
    // 'meta_load --recursive': the metadata blobs called --name in every folder under --path
    int runMetaLoadEntries(const CommonOptions& options);

    // 'info --recursive': what 'info' says of every backup under --path, or of those called --name
    int runInfoEntries(const CommonOptions& options);
}
