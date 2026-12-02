// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

#include <fmt/format.h>

#include "frontend_common/save_sync.h"

namespace FrontendCommon::SaveSync {

namespace fs = std::filesystem;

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

std::string Upper(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::toupper(c); });
    return s;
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

/// Replaces `to` with a copy of `from` without leaving a half-written folder behind: the copy
/// goes to a sibling first and is renamed over the old one.
bool ReplaceWithCopy(const fs::path& from, const fs::path& to, std::string& error) {
    std::error_code ec;
    const fs::path staging = to.parent_path() / (to.filename().string() + ".arnix-new");
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    fs::copy(from, staging, fs::copy_options::recursive | fs::copy_options::overwrite_existing,
             ec);
    if (ec) {
        error = fmt::format("copying {}: {}", from.string(), ec.message());
        fs::remove_all(staging, ec);
        return false;
    }
    const fs::path old = to.parent_path() / (to.filename().string() + ".arnix-old");
    fs::remove_all(old, ec);
    if (fs::exists(to)) {
        fs::rename(to, old, ec);
        if (ec) {
            error = fmt::format("moving {}: {}", to.string(), ec.message());
            fs::remove_all(staging, ec);
            return false;
        }
    }
    fs::rename(staging, to, ec);
    if (ec) {
        error = fmt::format("placing {}: {}", to.string(), ec.message());
        std::error_code ignored;
        fs::rename(old, to, ignored); // Put the previous save back
        return false;
    }
    fs::remove_all(old, ec);
    return true;
}

} // namespace

std::string HashSaveDir(const fs::path& dir) {
    std::error_code ec;
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(dir, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            break;
        }
        if (it->is_regular_file()) {
            files.push_back(it->path());
        }
    }
    if (files.empty()) {
        return {};
    }
    std::vector<std::string> names;
    for (const auto& file : files) {
        names.push_back(file.lexically_relative(dir).generic_string());
    }
    std::ranges::sort(names);
    u64 hash = FnvOffset;
    std::vector<char> buffer(1 << 16);
    for (const auto& name : names) {
        Fnv(hash, name.data(), name.size());
        const char separator = 0;
        Fnv(hash, &separator, 1);
        std::ifstream in(dir / fs::path(name), std::ios::binary);
        while (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) ||
               in.gcount() > 0) {
            Fnv(hash, buffer.data(), static_cast<std::size_t>(in.gcount()));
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

std::optional<RemoteMeta> ReadRemoteMeta(const fs::path& sync_root, u64 title_id) {
    const auto file = sync_root / TitleName(title_id) / "meta.txt";
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return std::nullopt;
    }
    const auto pairs = ReadPairs(file);
    RemoteMeta meta{ToU64(Value(pairs, "updated")), Value(pairs, "hash"), Value(pairs, "device")};
    if (meta.updated_ms == 0 || meta.hash.empty()) {
        return std::nullopt; // Half-written or foreign file
    }
    return meta;
}

std::optional<LocalState> ReadLocalState(const fs::path& state_dir, u64 title_id) {
    const auto file = state_dir / (TitleName(title_id) + ".txt");
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return std::nullopt;
    }
    const auto pairs = ReadPairs(file);
    return LocalState{Value(pairs, "synced_hash"), ToU64(Value(pairs, "remote_updated"))};
}

void WriteLocalState(const fs::path& state_dir, u64 title_id, const LocalState& state) {
    std::error_code ec;
    fs::create_directories(state_dir, ec);
    std::ofstream(state_dir / (TitleName(title_id) + ".txt"), std::ios::trunc)
        << "synced_hash=" << state.synced_hash << "\nremote_updated=" << state.remote_updated_ms
        << "\n";
}

std::optional<fs::path> FindSaveDir(const fs::path& save_root, u64 title_id) {
    const std::string id = TitleName(title_id);
    std::optional<fs::path> newest;
    fs::file_time_type newest_time{};
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(save_root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            break;
        }
        if (!it->is_directory() || Upper(it->path().filename().string()) != id) {
            continue;
        }
        it.disable_recursion_pending();
        const auto time = fs::last_write_time(it->path(), ec);
        if (!newest || time > newest_time) {
            newest = it->path();
            newest_time = time;
        }
    }
    return newest;
}

std::optional<fs::path> NewSaveDir(const fs::path& save_root, u64 title_id) {
    // nand/user/save/<save space>/<user>/<title>: take the most recently used user folder.
    std::optional<fs::path> user;
    fs::file_time_type newest{};
    std::error_code ec;
    for (const auto& space : fs::directory_iterator(save_root, ec)) {
        if (!space.is_directory()) {
            continue;
        }
        for (const auto& profile : fs::directory_iterator(space.path(), ec)) {
            if (!profile.is_directory() || profile.path().filename().string().size() != 32) {
                continue;
            }
            const auto time = fs::last_write_time(profile.path(), ec);
            if (!user || time > newest) {
                user = profile.path();
                newest = time;
            }
        }
    }
    if (!user) {
        return std::nullopt;
    }
    return *user / TitleName(title_id);
}

std::optional<LocalState> Upload(const fs::path& local_dir, const fs::path& sync_root,
                                 u64 title_id, const std::string& device, u64 now_ms,
                                 std::string& error) {
    const std::string hash = HashSaveDir(local_dir);
    if (hash.empty()) {
        error = "the save folder is empty";
        return std::nullopt;
    }
    const fs::path game_dir = sync_root / TitleName(title_id);
    std::error_code ec;
    fs::create_directories(game_dir, ec);
    // meta.txt goes away first and comes back last, so a reader never pairs it with half a save.
    fs::remove(game_dir / "meta.txt", ec);
    if (!ReplaceWithCopy(local_dir, game_dir / "save", error)) {
        return std::nullopt;
    }
    {
        std::ofstream meta(game_dir / "meta.txt.tmp", std::ios::trunc);
        meta << "updated=" << now_ms << "\nhash=" << hash << "\ndevice=" << device << "\n";
    }
    fs::rename(game_dir / "meta.txt.tmp", game_dir / "meta.txt", ec);
    if (ec) {
        error = fmt::format("writing meta.txt: {}", ec.message());
        return std::nullopt;
    }
    return LocalState{hash, now_ms};
}

std::optional<LocalState> Download(const fs::path& sync_root, u64 title_id,
                                   const fs::path& local_dir, const fs::path& backup_dir,
                                   const std::string& stamp, std::string& error) {
    const auto meta = ReadRemoteMeta(sync_root, title_id);
    const fs::path remote_save = sync_root / TitleName(title_id) / "save";
    if (!meta || HashSaveDir(remote_save) != meta->hash) {
        // Drive may still be syncing the files the meta describes.
        error = "the shared save is incomplete; wait for Google Drive to finish syncing";
        return std::nullopt;
    }
    std::error_code ec;
    if (!HashSaveDir(local_dir).empty()) {
        const fs::path backup = backup_dir / TitleName(title_id) / stamp;
        fs::create_directories(backup, ec);
        fs::copy(local_dir, backup, fs::copy_options::recursive, ec);
        if (ec) {
            error = fmt::format("backing up the local save: {}", ec.message());
            return std::nullopt;
        }
    }
    fs::create_directories(local_dir.parent_path(), ec);
    if (!ReplaceWithCopy(remote_save, local_dir, error)) {
        return std::nullopt;
    }
    return LocalState{meta->hash, meta->updated_ms};
}

} // namespace FrontendCommon::SaveSync
