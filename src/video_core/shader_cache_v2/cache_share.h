// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>

#include "common/common_types.h"
#include "video_core/shader_cache_v2/cache_file.h"

/// Arnix: shares a game's shader cache between PCs through a synced folder.
namespace VideoCommon::ShaderCacheV2 {

struct ShareResult {
    WriteResult status{WriteResult::Written};
    u64 added{}; ///< Records `into` didn't have
};

/// Adds the records of `from` that `into` has none of, so neither side ever loses a shader. The
/// result replaces `into` in one step (a cloud client never sees half a file). Nothing is written
/// when there is nothing to add, or when either file is another format version's.
[[nodiscard]] ShareResult AddMissingRecords(const std::filesystem::path& into,
                                            const std::filesystem::path& from);

} // namespace VideoCommon::ShaderCacheV2
