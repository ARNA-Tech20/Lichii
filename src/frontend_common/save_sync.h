// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "common/common_types.h"
#include "frontend_common/save_restore.h"

/// Arnix: keeps one game's save the same on several devices (PC and Android) through a shared
/// folder, such as a Google Drive folder synced by Drive for desktop on the PC.
///
/// Shared folder layout, per game: <sync root>/<TITLEID>/save/... (the files of the save of the
/// profile that syncs) and <sync root>/<TITLEID>/meta.txt, written last, with lines "updated=<ms
/// since epoch>", "hash=<content hash>", "device=<name>" and "kind=<account or device>". A game
/// that also keeps a save for the whole console has a second folder, <TITLEID>-device. Each device
/// keeps, per folder, the content hash its save had and the remote "updated" value it saw at its
/// last sync, which tells which side changed since.
namespace FrontendCommon::SaveSync {

namespace fs = std::filesystem;

/// The two kinds of save a game can have in nand/user/save. Its cache is never synced.
enum class Kind {
    Account, ///< One per profile
    Device,  ///< One for the console
};

/// The profile whose saves sync, as its save folders are named
struct Profile {
    std::string folder; ///< 32 hex digits: the folder under save/0000000000000000
    std::string uuid;   ///< The folder under save/account, in the newer layout
};

struct RemoteMeta {
    u64 updated_ms{};
    std::string hash;
    std::string device;
    std::string kind; ///< Empty from builds that could upload any of the game's folders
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

enum class Choice {
    Ask,        ///< Leave a conflict to the user
    KeepMine,   ///< This device's save wins
    TakeTheirs, ///< The shared save wins
};

/// Everything a sync works with
struct Session {
    fs::path save_root; ///< nand/user/save
    fs::path sync_root;
    fs::path state_dir; ///< This device's sync state and the saves it replaced
    Profile profile;
    std::string device; ///< This device's name for the others
    u64 now_ms{};
    std::string stamp;  ///< Names this sync's backups; later ones sort after earlier ones
    /// Around each moment a save of this device is replaced, for a player who won't wait for it
    SaveBackups::SwapGuard guard{};
};

struct Result {
    Action action{Action::None}; ///< What was done, or Conflict when the user has to choose
    std::string other_device;    ///< Who sent the shared save, and when
    u64 other_updated_ms{};
    std::string error;           ///< Why nothing (more) was done, empty when all went well
    /// The state to record once the shared folder really holds the save (see Commit)
    std::vector<std::pair<std::string, LocalState>> states;
    /// The game folders of the sync root an upload wrote
    std::vector<std::string> uploaded;
    u64 title_id{};
    bool starting{};
};

/// Content hash of a save folder (FNV-1a 64 over sorted relative paths and bytes); empty for a
/// missing or empty folder. Android computes the same value for the same files. None when some of
/// it can't be read: the save must not be taken for a missing one then.
[[nodiscard]] std::optional<std::string> HashSaveDir(const fs::path& dir);

/// What to do for one save, from this device's hash (empty when it has none), what it recorded at
/// its last sync (none when it never synced it) and the shared folder's meta (none when no device
/// uploaded it yet).
[[nodiscard]] Action Decide(const std::string& local_hash, const std::optional<LocalState>& state,
                            const std::optional<RemoteMeta>& remote);

/// The folder of a game in the sync root, which also names its state
[[nodiscard]] std::string FolderName(u64 title_id, Kind kind);

[[nodiscard]] std::optional<RemoteMeta> ReadRemoteMeta(const fs::path& sync_root,
                                                       const std::string& folder);
[[nodiscard]] std::optional<LocalState> ReadLocalState(const fs::path& state_dir,
                                                       const std::string& folder);
void WriteLocalState(const fs::path& state_dir, const std::string& folder,
                     const LocalState& state);

/// Where the profile's save of the game is, or goes when there is none yet
[[nodiscard]] fs::path SaveDir(const fs::path& save_root, u64 title_id, const Profile& profile,
                               Kind kind);

/// Save Sync belongs to one profile: another one playing the same game on this device would
/// otherwise send its own save to the first one's phone. Empty when none was chosen yet.
[[nodiscard]] std::string BoundProfile(const fs::path& state_dir);
void BindProfile(const fs::path& state_dir, const std::string& folder);

/// Games that were started and whose save the shared folder may not have yet: the game or the
/// console crashed, or the folder could not be reached. Sync notes a game that starts and Commit
/// forgets it once its save was sent, or did not change.
struct Pending {
    u64 title_id{};
    Profile profile;
};
[[nodiscard]] std::vector<Pending> PendingGames(const fs::path& state_dir);
/// For a save that changed without the game, as when an earlier one was put back.
void MarkPending(const fs::path& state_dir, u64 title_id, const Profile& profile);
void ForgetPending(const fs::path& state_dir, u64 title_id);

/// Syncs a game's saves: before it starts only the other device's matter, after it stopped only
/// this one's. A save that is replaced on either side is backed up on this device first. Record
/// the result with Commit; what isn't recorded is looked at again next time.
[[nodiscard]] Result Sync(const Session& session, u64 title_id, bool starting, Choice choice);

/// Records what Sync did. Call it only once the shared folder holds what was uploaded: a state
/// written before a copy that then fails would let the older shared save replace the newer one.
void Commit(const Session& session, const Result& result);

} // namespace FrontendCommon::SaveSync
