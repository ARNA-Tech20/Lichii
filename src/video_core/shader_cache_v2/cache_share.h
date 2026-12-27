// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "common/common_types.h"
#include "video_core/shader_cache_v2/cache_file.h"

/// Arnix: shares a game's shader cache between PCs through a synced folder.
namespace VideoCommon::ShaderCacheV2 {

struct ShareResult {
    WriteResult status{WriteResult::Written};
    u64 added{}; ///< Records that were new there
};

/// Runs the function it is given, which writes, or returns false to leave things as they are: for
/// a player who starts the game without waiting for a slow folder.
using WriteGuard = std::function<bool(const std::function<void()>& write)>;

/// Adds the records of every `from` that `into` has none of, so neither side ever loses a shader.
/// The result replaces `into` in one step (a cloud client never sees half a file). Nothing is
/// written when there is nothing to add, or when `into` is another format version's. A `from`
/// that can't be used is left out, and the status says so.
[[nodiscard]] ShareResult AddMissingRecords(const std::filesystem::path& into,
                                            std::span<const std::filesystem::path> from,
                                            const WriteGuard& guard = {});
[[nodiscard]] ShareResult AddMissingRecords(const std::filesystem::path& into,
                                            const std::filesystem::path& from);

/// The files a game's shared cache is made of: `whole`, and the pieces that were sent since, in
/// the folder `pieces`.
[[nodiscard]] std::vector<std::filesystem::path> SharedCacheFiles(
    const std::filesystem::path& whole, const std::filesystem::path& pieces);

/// Pieces become part of the whole from this many on, once they are a good part of its size
inline constexpr std::size_t ManyPieces = 16;
inline constexpr std::size_t MostPieces = 64;

/// Sends the records of `local` that no shared file has, as a new piece called `name`: a sync app
/// uploads a changed file whole, and the whole cache of a game can be hundreds of megabytes. Now
/// and then the pieces are put together again.
[[nodiscard]] ShareResult SendMissingRecords(const std::filesystem::path& whole,
                                             const std::filesystem::path& pieces,
                                             const std::string& name,
                                             const std::filesystem::path& local);

} // namespace VideoCommon::ShaderCacheV2
