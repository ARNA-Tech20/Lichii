// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include "frontend_common/save_restore.h"
#include "frontend_common/save_sync.h"

namespace FrontendCommon::SaveSync {

namespace {

constexpr u64 FnvOffset = 0xcbf29ce484222325ULL;
constexpr u64 FnvPrime = 0x100000001b3ULL;

void Fnv(u64& hash, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        hash = (hash ^ bytes[i]) * FnvPrime;
    }
}

std::string TitleName(u64 title_id) {
    return fmt::format("{:016X}", title_id);
}

/// "key=value" lines.
std::vector<std::pair<std::string, std::string>> ReadPairs(const fs::path& file) {
    std::vector<std::pair<std::string, std::string>> pairs;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto eq = line.find('=');
        if (eq != std::string::npos) {
            pairs.emplace_back(line.substr(0, eq), line.substr(eq + 1));
        }
    }
    return pairs;
}

std::string Value(const std::vector<std::pair<std::string, std::string>>& pairs,
                  std::string_view key) {
    for (const auto& [k, v] : pairs) {
        if (k == key) {
            return v;
        }
    }
    return {};
}

u64 ToU64(const std::string& text) {
    try {
        return text.empty() ? 0 : std::stoull(text);
    } catch (...) {
        return 0;
    }
}

/// Copies the local save to the shared folder, then writes meta.txt. Returns the state to keep.
std::optional<LocalState> Upload(const Session& session, const fs::path& local_dir,
                                 const std::string& hash, const std::string& folder, Kind kind,
                                 const std::optional<RemoteMeta>& remote, std::string& error) {
    const fs::path game_dir = session.sync_root / folder;
    std::error_code ec;
    fs::create_directories(game_dir, ec);
    // meta.txt goes away first and comes back last, so a reader never pairs it with half a save.
    fs::remove(game_dir / "meta.txt", ec);
    if (!SaveBackups::ReplaceFolder(local_dir, game_dir / "save", error)) {
        return std::nullopt;
    }
    if (HashSaveDir(game_dir / "save") != hash) {
        error = "the shared copy does not match the save; is the shared folder full?";
        return std::nullopt;
    }
    // Later than the save it replaces even when the other device's clock is ahead.
    const u64 updated =
        remote ? std::max(session.now_ms, remote->updated_ms + 1) : session.now_ms;
    {
        std::ofstream meta(game_dir / "meta.txt.tmp", std::ios::trunc);
        meta << "updated=" << updated << "\nhash=" << hash << "\ndevice=" << session.device
             << "\nkind=" << (kind == Kind::Device ? "device" : "account") << "\n";
        meta.close();
        if (!meta) {
            error = "meta.txt could not be written; is the shared folder full?";
            return std::nullopt;
        }
    }
    fs::rename(game_dir / "meta.txt.tmp", game_dir / "meta.txt", ec);
    if (ec) {
        error = fmt::format("meta.txt could not be written: {}", ec.message());
        return std::nullopt;
    }
    return LocalState{hash, updated};
}

/// Backs the local save up (when there is one), then replaces it with the shared folder's.
/// Returns the state to keep.
std::optional<LocalState> Download(const Session& session, const fs::path& local_dir,
                                   const std::string& local_hash, const std::string& folder,
                                   u64 title_id, const RemoteMeta& meta, std::string& error) {
    const fs::path shared_save = session.sync_root / folder / "save";
    if (HashSaveDir(shared_save) != meta.hash) {
        // Drive may still be syncing the files the meta describes.
        error = "the shared save is incomplete; wait for the shared folder to finish syncing";
        return std::nullopt;
    }
    if (!local_hash.empty() &&
        !SaveBackups::Keep(session.state_dir / "backups", session.save_root, title_id, local_dir,
                           local_dir, session.stamp, error)) {
        return std::nullopt;
    }
    std::error_code ec;
    fs::create_directories(local_dir.parent_path(), ec);
    if (!SaveBackups::ReplaceFolder(shared_save, local_dir, error, session.guard)) {
        return std::nullopt;
    }
    return LocalState{meta.hash, meta.updated_ms};
}

} // namespace

std::optional<std::string> HashSaveDir(const fs::path& dir) {
    std::error_code ec;
    if (!fs::exists(dir, ec)) {
        return ec ? std::nullopt : std::optional{std::string{}};
    }
    std::vector<std::string> names;
    auto it = fs::recursive_directory_iterator(dir, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code type_error;
        if (it->is_regular_file(type_error)) {
            // UTF-8 on every system, so that they all sort and hash the names alike
            const std::u8string name = it->path().lexically_relative(dir).generic_u8string();
            names.emplace_back(name.begin(), name.end());
        }
        if (type_error) {
            return std::nullopt;
        }
    }
    if (ec) {
        return std::nullopt;
    }
    if (names.empty()) {
        return std::string{};
    }
    std::ranges::sort(names);
    u64 hash = FnvOffset;
    std::vector<char> buffer(1 << 16);
    for (const auto& name : names) {
        Fnv(hash, name.data(), name.size());
        const char separator = 0;
        Fnv(hash, &separator, 1);
        std::ifstream in(dir / fs::path(std::u8string(name.begin(), name.end())), std::ios::binary);
        if (!in) {
            return std::nullopt;
        }
        while (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) ||
               in.gcount() > 0) {
            Fnv(hash, buffer.data(), static_cast<std::size_t>(in.gcount()));
        }
        if (in.bad()) {
            return std::nullopt;
        }
    }
    return fmt::format("{:016x}", hash);
}

Action Decide(const std::string& local_hash, const std::optional<LocalState>& state,
              const std::optional<RemoteMeta>& remote) {
    if (!remote) {
        return local_hash.empty() ? Action::None : Action::Upload;
    }
    if (remote->hash == local_hash) {
        return Action::None;
    }
    if (local_hash.empty()) {
        return Action::Download;
    }
    if (!state) {
        // Never synced here, and both sides hold a different save: never guess which to keep.
        return Action::Conflict;
    }
    if (remote->updated_ms < state->remote_updated_ms) {
        // The shared folder went back to a save from before the last sync.
        return Action::Conflict;
    }
    const bool local_changed = local_hash != state->synced_hash;
    const bool remote_changed = remote->updated_ms != state->remote_updated_ms;
    if (local_changed && remote_changed) {
        return Action::Conflict;
    }
    if (remote_changed) {
        return Action::Download;
    }
    return local_changed ? Action::Upload : Action::None;
}

std::string FolderName(u64 title_id, Kind kind) {
    return TitleName(title_id) + (kind == Kind::Device ? "-device" : "");
}

std::optional<RemoteMeta> ReadRemoteMeta(const fs::path& sync_root, const std::string& folder) {
    const auto file = sync_root / folder / "meta.txt";
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return std::nullopt;
    }
    const auto pairs = ReadPairs(file);
    RemoteMeta meta{ToU64(Value(pairs, "updated")), Value(pairs, "hash"), Value(pairs, "device"),
                    Value(pairs, "kind")};
    if (meta.updated_ms == 0 || meta.hash.empty()) {
        return std::nullopt; // Half-written or foreign file
    }
    return meta;
}

std::optional<LocalState> ReadLocalState(const fs::path& state_dir, const std::string& folder) {
    const auto file = state_dir / (folder + ".txt");
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return std::nullopt;
    }
    const auto pairs = ReadPairs(file);
    return LocalState{Value(pairs, "synced_hash"), ToU64(Value(pairs, "remote_updated"))};
}

void WriteLocalState(const fs::path& state_dir, const std::string& folder,
                     const LocalState& state) {
    std::error_code ec;
    fs::create_directories(state_dir, ec);
    const auto file = state_dir / (folder + ".txt");
    const auto staged = state_dir / (folder + ".txt.tmp");
    std::ofstream(staged, std::ios::trunc)
        << "synced_hash=" << state.synced_hash << "\nremote_updated=" << state.remote_updated_ms
        << "\n";
    fs::rename(staged, file, ec);
}

fs::path SaveDir(const fs::path& save_root, u64 title_id, const Profile& profile, Kind kind) {
    // As SaveDataFactory::GetFullPath: the newer layout where it is in use, else the older one.
    std::error_code ec;
    const std::string base_title = TitleName(title_id & ~u64{0xFF});
    const fs::path newer = kind == Kind::Device
                               ? save_root / "device" / base_title / "0"
                               : save_root / "account" / profile.uuid / base_title / "0";
    if (fs::is_directory(newer, ec)) {
        return newer;
    }
    return save_root / "0000000000000000" /
           (kind == Kind::Device ? std::string(32, '0') : profile.folder) / TitleName(title_id);
}

std::string BoundProfile(const fs::path& state_dir) {
    return Value(ReadPairs(state_dir / "profile.txt"), "profile");
}

void BindProfile(const fs::path& state_dir, const std::string& folder) {
    std::error_code ec;
    fs::create_directories(state_dir, ec);
    std::ofstream(state_dir / "profile.txt", std::ios::trunc) << "profile=" << folder << "\n";
}

std::vector<Pending> PendingGames(const fs::path& state_dir) {
    std::vector<Pending> games;
    std::error_code ec;
    for (auto it = fs::directory_iterator(state_dir / "pending", ec);
         !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const auto pairs = ReadPairs(it->path());
        const std::string title = Value(pairs, "title");
        const u64 title_id = std::strtoull(title.c_str(), nullptr, 16);
        Profile profile{Value(pairs, "profile"), Value(pairs, "uuid")};
        if (title_id != 0 && !profile.folder.empty()) {
            games.push_back({title_id, std::move(profile)});
        }
    }
    std::ranges::sort(games, {}, &Pending::title_id);
    return games;
}

void MarkPending(const fs::path& state_dir, u64 title_id, const Profile& profile) {
    std::error_code ec;
    fs::create_directories(state_dir / "pending", ec);
    std::ofstream(state_dir / "pending" / (TitleName(title_id) + ".txt"), std::ios::trunc)
        << "title=" << TitleName(title_id) << "\nprofile=" << profile.folder
        << "\nuuid=" << profile.uuid << "\n";
}

void ForgetPending(const fs::path& state_dir, u64 title_id) {
    std::error_code ec;
    fs::remove(state_dir / "pending" / (TitleName(title_id) + ".txt"), ec);
}

Result Sync(const Session& session, u64 title_id, bool starting, Choice choice) {
    struct Save {
        Kind kind{};
        std::string folder{};
        fs::path local_dir{};
        std::string local_hash{};
        std::optional<RemoteMeta> remote{};
        Action action{};
        bool chosen{};
    };
    Result result;
    result.title_id = title_id;
    result.starting = starting;
    std::error_code ec;
    if (title_id == 0 || session.profile.folder.empty()) {
        return result;
    }
    if (starting) {
        MarkPending(session.state_dir, title_id, session.profile);
    }
    if (!fs::is_directory(session.sync_root, ec)) {
        // Never made here: while a cloud drive isn't mounted, that would start an empty one.
        result.error = "the shared folder is not available right now";
        return result;
    }

    std::vector<Save> saves;
    for (const Kind kind : {Kind::Account, Kind::Device}) {
        Save save{.kind = kind,
                  .folder = FolderName(title_id, kind),
                  .local_dir = SaveDir(session.save_root, title_id, session.profile, kind)};
        SaveBackups::RecoverInterrupted(save.local_dir);
        const auto hash = HashSaveDir(save.local_dir);
        if (!hash) {
            result.error = "this device's save could not be read";
            return result;
        }
        save.local_hash = *hash;
        save.remote = ReadRemoteMeta(session.sync_root, save.folder);
        save.action =
            Decide(save.local_hash, ReadLocalState(session.state_dir, save.folder), save.remote);
        saves.push_back(std::move(save));
    }
    // Older builds put whichever folder of the game was newest into the first one. A game that
    // only has a console save here sent that one, which is no profile's.
    if (auto& account = saves[0];
        account.remote && account.remote->kind.empty() && account.local_hash.empty() &&
        !saves[1].local_hash.empty()) {
        account.action = Action::None;
    }

    for (auto& save : saves) {
        if ((starting && save.action == Action::Upload) ||
            (!starting && save.action == Action::Download)) {
            save.action = Action::None;
        }
        if (save.action != Action::Conflict) {
            continue;
        }
        if (choice == Choice::Ask) {
            result.action = Action::Conflict;
            result.other_device = save.remote->device;
            result.other_updated_ms = save.remote->updated_ms;
            return result;
        }
        save.chosen = true;
        save.action = choice == Choice::KeepMine ? Action::Upload : Action::Download;
    }

    for (const auto& save : saves) {
        std::optional<LocalState> state;
        if (save.action == Action::Upload) {
            if (save.chosen) {
                // Keep the other device's save before it is replaced.
                const fs::path shared_save = session.sync_root / save.folder / "save";
                if (!SaveBackups::Keep(session.state_dir / "backups", session.save_root, title_id,
                                       shared_save, save.local_dir,
                                       SaveBackups::StampFrom(session.stamp, save.remote->device),
                                       result.error)) {
                    return result;
                }
            }
            state = Upload(session, save.local_dir, save.local_hash, save.folder, save.kind,
                           save.remote, result.error);
            if (state) {
                result.uploaded.push_back(save.folder);
            }
        } else if (save.action == Action::Download) {
            state = Download(session, save.local_dir, save.local_hash, save.folder, title_id,
                             *save.remote, result.error);
        } else if (!save.local_hash.empty() && save.remote &&
                   save.remote->hash == save.local_hash) {
            result.states.emplace_back(save.folder,
                                       LocalState{save.local_hash, save.remote->updated_ms});
            continue;
        } else {
            continue;
        }
        if (!state) {
            return result;
        }
        result.states.emplace_back(save.folder, *state);
        result.action = save.action;
        if (save.remote) {
            result.other_device = save.remote->device;
            result.other_updated_ms = save.remote->updated_ms;
        }
    }
    return result;
}

void Commit(const Session& session, const Result& result) {
    for (const auto& [folder, state] : result.states) {
        WriteLocalState(session.state_dir, folder, state);
    }
    if (!result.starting && result.title_id != 0 && result.error.empty() &&
        result.action != Action::Conflict) {
        ForgetPending(session.state_dir, result.title_id);
    }
}

} // namespace FrontendCommon::SaveSync
