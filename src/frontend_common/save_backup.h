// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

#include "common/common_types.h"

namespace FrontendCommon {

struct SaveBackupResult {
    std::size_t files{};
    std::filesystem::path snapshot; ///< Empty when there was nothing (new) to back up
    std::string error;
};

/// Arnix: copies every save folder of `title_id` under `save_root` (nand/user/save) into
/// `backup_root/<game name> [<title id>]/<stamp>/`, keeping the folders' layout so a snapshot
/// can be copied back as is. Nothing is copied when the newest snapshot holds the same saves, so
/// playing without saving doesn't push the older ones out. Only the newest `keep` snapshots of the game are kept.
[[nodiscard]] SaveBackupResult BackUpSaves(const std::filesystem::path& save_root, u64 title_id,
                                           const std::string& game_name,
                                           const std::filesystem::path& backup_root,
                                           const std::string& stamp, std::size_t keep = 10);

} // namespace FrontendCommon
