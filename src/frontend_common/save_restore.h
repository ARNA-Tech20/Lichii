// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "common/common_types.h"

/// Arnix: the saves that Save Sync replaced and the ones Automatic Save Backup copied, and
/// putting one back. A backup keeps the folders it came from below nand/user/save:
/// <root>/<game>/<stamp>/0000000000000000/<profile>/<TITLEID>/... Backups that older builds
/// made for Save Sync hold the files of the save directly.
namespace FrontendCommon::SaveBackups {

namespace fs = std::filesystem;

inline constexpr std::size_t KeptPerGame = 10;

struct Entry {
    u64 title_id{};
    std::string game;  ///< Its name, empty where only the title id is known
    fs::path path;
    std::string stamp; ///< When, as the device that made it writes it, and what for ("-<text>")
    std::size_t files{};
};

/// A stamp with who a save came from. Only characters every file system takes are kept.
[[nodiscard]] std::string StampFrom(const std::string& stamp, const std::string& device);

/// Copies `from`, a save that belongs at `target` below `save_root`, into the game's backups and
/// drops the oldest ones past KeptPerGame. Nothing to do for a missing or empty `from`.
[[nodiscard]] bool Keep(const fs::path& backups, const fs::path& save_root, u64 title_id,
                        const fs::path& from, const fs::path& target, const std::string& stamp,
                        std::string& error);

/// Removes the oldest snapshots (the names sort by time) of a game past `keep`.
void Prune(const fs::path& game_dir, std::size_t keep);

/// Every backup below the Save Sync backups and the Automatic Save Backup folder (either may be
/// empty or missing): the games by name, the newest backup of a game first.
[[nodiscard]] std::vector<Entry> List(const fs::path& sync_backups, const fs::path& auto_backups);

/// Puts a backup back where it came from, after backing up the save that is there now. One that
/// doesn't say where it came from goes to `default_dir`, and so does the save of a profile that
/// `is_profile` (asked with the name of its save folder) doesn't know: a new installation makes
/// new profiles. The game's cache is left alone.
[[nodiscard]] bool Restore(const Entry& entry, const fs::path& save_root,
                           const fs::path& default_dir, const fs::path& backups,
                           const std::string& stamp, std::string& error,
                           const std::function<bool(const std::string&)>& is_profile = {});

/// Runs the function it is given, which swaps the folders, or returns false to leave things as they
/// are: for a caller that may stop waiting for a slow copy at any moment.
using SwapGuard = std::function<bool(const std::function<void()>& swap)>;

/// Replaces `to` with a copy of `from` without leaving a half-written folder behind: the copy
/// goes to a sibling first and is renamed over the old one.
[[nodiscard]] bool ReplaceFolder(const fs::path& from, const fs::path& to, std::string& error,
                                 const SwapGuard& guard = {});

/// Puts back a folder that ReplaceFolder had moved away when the app was closed before the
/// replacement arrived.
void RecoverInterrupted(const fs::path& dir);

} // namespace FrontendCommon::SaveBackups
