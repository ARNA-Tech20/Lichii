// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "common/common_types.h"

/// Arnix: keeps one game's save the same on several devices (PC and Android) through a shared
/// folder, such as a Google Drive folder synced by Drive for desktop on the PC and picked with
/// the Android file picker on the phone.
///
/// Shared folder layout, per game: <sync root>/<TITLEID>/save/... (the files of the game's save
/// folder) and <sync root>/<TITLEID>/meta.txt, written last, with lines "updated=<ms since
/// epoch>", "hash=<content hash>" and "device=<name>". Each device keeps, per game, the content
/// hash its save had and the remote "updated" value it saw at its last sync, which tells which
/// side changed since.
namespace FrontendCommon::SaveSync {

struct RemoteMeta {
    u64 updated_ms{};
    std::string hash;
    std::string device;
};

struct LocalState {
    std::string synced_hash;  ///< Local content hash after the last sync
    u64 remote_updated_ms{};  ///< The remote "updated" seen at the last sync
};

enum class Action {
    None,     ///< Both sides hold the same save, or neither has one
    Upload,   ///< Only this device changed: send its save
    Download, ///< Only the other device changed: take its save
    Conflict, ///< Both changed since the last sync: the user chooses
};

/// Content hash of a save folder (FNV-1a 64 over sorted relative paths and bytes); empty for a
/// missing or empty folder. Android computes the same value for the same files.
[[nodiscard]] std::string HashSaveDir(const std::filesystem::path& dir);

/// What to do for one game, from this device's save hash (empty when it has none), what it
/// recorded at its last sync (none when it never synced the game) and the shared folder's meta
/// (none when no device uploaded the game yet).
[[nodiscard]] Action Decide(const std::string& local_hash, const std::optional<LocalState>& state,
                            const std::optional<RemoteMeta>& remote);

[[nodiscard]] std::optional<RemoteMeta> ReadRemoteMeta(const std::filesystem::path& sync_root,
                                                       u64 title_id);
[[nodiscard]] std::optional<LocalState> ReadLocalState(const std::filesystem::path& state_dir,
                                                       u64 title_id);
void WriteLocalState(const std::filesystem::path& state_dir, u64 title_id,
                     const LocalState& state);

/// The game's save folder under nand/user/save: the most recently changed one when several
/// profiles have it, none when no profile saved the game yet.
[[nodiscard]] std::optional<std::filesystem::path> FindSaveDir(
    const std::filesystem::path& save_root, u64 title_id);
/// Where a downloaded save goes when this device has none: the game's folder under the most
/// recently used profile, none when no profile ever saved a game.
[[nodiscard]] std::optional<std::filesystem::path> NewSaveDir(
    const std::filesystem::path& save_root, u64 title_id);

/// Copies the local save to the shared folder, then writes meta.txt. Returns the state to keep.
[[nodiscard]] std::optional<LocalState> Upload(const std::filesystem::path& local_dir,
                                               const std::filesystem::path& sync_root,
                                               u64 title_id, const std::string& device,
                                               u64 now_ms, std::string& error);

/// Backs the local save up to `backup_dir/<stamp>` (when there is one), then replaces it with
/// the shared folder's. Returns the state to keep.
[[nodiscard]] std::optional<LocalState> Download(const std::filesystem::path& sync_root,
                                                 u64 title_id,
                                                 const std::filesystem::path& local_dir,
                                                 const std::filesystem::path& backup_dir,
                                                 const std::string& stamp, std::string& error);

} // namespace FrontendCommon::SaveSync
