// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <iterator>
#include <cctype>
#include <cstdlib>
#include <string_view>
#include <system_error>

#include <fmt/format.h>

#include "frontend_common/save_restore.h"

namespace FrontendCommon::SaveBackups {

namespace {

constexpr std::string_view StagedSuffix = ".arnix-new";
constexpr std::string_view ReplacedSuffix = ".arnix-old";

fs::path WithSuffix(const fs::path& path, std::string_view suffix) {
    fs::path sibling = path;
    sibling += suffix;
    return sibling;
}

std::string Utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::size_t CountFiles(const fs::path& dir) {
    std::size_t files = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        files += it->is_regular_file(ec) ? 1 : 0;
    }
    return files;
}

std::vector<fs::path> Folders(const fs::path& dir) {
    std::vector<fs::path> folders;
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        if (it->is_directory(ec)) {
            folders.push_back(it->path());
        }
    }
    std::ranges::sort(folders);
    return folders;
}

/// The title id a text of 16 hex digits is, or 0
u64 TitleIdOf(std::string_view text) {
    if (text.size() != 16 || !std::ranges::all_of(text, [](unsigned char c) {
            return std::isxdigit(c) != 0;
        })) {
        return 0;
    }
    return std::strtoull(std::string{text}.c_str(), nullptr, 16);
}

void AddSnapshots(std::vector<Entry>& entries, const fs::path& game_dir, u64 title_id,
                  const std::string& game) {
    for (const fs::path& snapshot : Folders(game_dir)) {
        if (const std::size_t files = CountFiles(snapshot); files != 0) {
            entries.push_back({title_id, game, snapshot, Utf8(snapshot.filename()), files});
        }
    }
}

/// The save folders of the game in a snapshot, relative to it: none in one that holds the files
/// of the save directly.
std::vector<fs::path> SavesIn(const fs::path& snapshot, u64 title_id) {
    std::vector<fs::path> saves;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(snapshot, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_directory(ec)) {
            continue;
        }
        const u64 id = TitleIdOf(Utf8(it->path().filename()));
        if (it.depth() >= 1 && id != 0 && (id & ~u64{0xFF}) == (title_id & ~u64{0xFF})) {
            saves.push_back(it->path().lexically_relative(snapshot));
            it.disable_recursion_pending();
        } else if (it.depth() >= 3) {
            it.disable_recursion_pending();
        }
    }
    return saves;
}

} // namespace

bool ReplaceFolder(const fs::path& from, const fs::path& to, std::string& error,
                   const SwapGuard& guard) {
    std::error_code ec;
    const fs::path staging = WithSuffix(to, StagedSuffix);
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    fs::copy(from, staging, fs::copy_options::recursive | fs::copy_options::overwrite_existing,
             ec);
    if (ec) {
        error = fmt::format("copying the save failed: {}", ec.message());
        fs::remove_all(staging, ec);
        return false;
    }
    const fs::path old = WithSuffix(to, ReplacedSuffix);
    bool swapped = false;
    const auto swap = [&] {
        std::error_code swap_error;
        fs::remove_all(old, swap_error);
        if (fs::exists(to, swap_error)) {
            fs::rename(to, old, swap_error);
            if (swap_error) {
                error = fmt::format("the old save could not be moved away: {}",
                                    swap_error.message());
                return;
            }
        }
        fs::rename(staging, to, swap_error);
        if (swap_error) {
            error = fmt::format("the new save could not be put in place: {}",
                                swap_error.message());
            std::error_code ignored;
            fs::rename(old, to, ignored); // Put the previous save back
            return;
        }
        swapped = true;
    };
    if (!guard) {
        swap();
    } else if (!guard(swap)) {
        error = "the game started before the shared save arrived";
    }
    fs::remove_all(swapped ? old : staging, ec);
    return swapped;
}

void RecoverInterrupted(const fs::path& dir) {
    std::error_code ec;
    const fs::path old = WithSuffix(dir, ReplacedSuffix);
    if (fs::exists(old, ec) && !fs::exists(dir, ec)) {
        fs::rename(old, dir, ec);
    }
}

std::string StampFrom(const std::string& stamp, const std::string& device) {
    std::string name;
    for (const char c : device) {
        name += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ? c : '_';
    }
    return name.empty() ? stamp : stamp + "-" + name;
}

void Prune(const fs::path& game_dir, std::size_t keep) {
    std::vector<fs::path> snapshots = Folders(game_dir);
    std::error_code ec;
    for (std::size_t i = 0; i + keep < snapshots.size(); ++i) {
        fs::remove_all(snapshots[i], ec);
    }
}

bool Keep(const fs::path& backups, const fs::path& save_root, u64 title_id, const fs::path& from,
          const fs::path& target, const std::string& stamp, std::string& error) {
    if (CountFiles(from) == 0) {
        return true;
    }
    const fs::path game_dir = backups / fmt::format("{:016X}", title_id);
    const fs::path snapshot = game_dir / fs::path(std::u8string(stamp.begin(), stamp.end()));
    const fs::path copy = snapshot / target.lexically_relative(save_root);
    std::error_code ec;
    fs::create_directories(copy, ec);
    fs::copy(from, copy, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) {
        error = fmt::format("the save could not be backed up: {}", ec.message());
        return false;
    }
    Prune(game_dir, KeptPerGame);
    return true;
}

std::vector<Entry> List(const fs::path& sync_backups, const fs::path& auto_backups) {
    std::vector<Entry> entries;
    if (!sync_backups.empty()) {
        for (const fs::path& game_dir : Folders(sync_backups)) {
            if (const u64 title_id = TitleIdOf(Utf8(game_dir.filename())); title_id != 0) {
                AddSnapshots(entries, game_dir, title_id, {});
            }
        }
    }
    if (!auto_backups.empty()) {
        for (const fs::path& game_dir : Folders(auto_backups)) {
            // "<name> [<title id>]", or only the title id
            const std::string folder = Utf8(game_dir.filename());
            u64 title_id = TitleIdOf(folder);
            std::string game;
            if (title_id == 0 && folder.size() > 19 && folder.ends_with(']')) {
                title_id = TitleIdOf(std::string_view{folder}.substr(folder.size() - 17, 16));
                game = folder.substr(0, folder.size() - 19);
            }
            if (title_id != 0) {
                AddSnapshots(entries, game_dir, title_id, game);
            }
        }
    }
    // A game known by name in one place has it everywhere.
    for (Entry& entry : entries) {
        if (entry.game.empty()) {
            const auto named = std::ranges::find_if(entries, [&](const Entry& other) {
                return other.title_id == entry.title_id && !other.game.empty();
            });
            if (named != entries.end()) {
                entry.game = named->game;
            }
        }
    }
    std::ranges::stable_sort(entries, [](const Entry& a, const Entry& b) {
        if (a.game != b.game) {
            return a.game < b.game;
        }
        return a.title_id != b.title_id ? a.title_id < b.title_id : a.stamp > b.stamp;
    });
    return entries;
}

bool Restore(const Entry& entry, const fs::path& save_root, const fs::path& default_dir,
             const fs::path& backups, const std::string& stamp, std::string& error,
             const std::function<bool(const std::string&)>& is_profile) {
    const std::vector<fs::path> saves = SavesIn(entry.path, entry.title_id);
    const auto put_back = [&](const fs::path& from, const fs::path& to) {
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        return Keep(backups, save_root, entry.title_id, to, to, stamp + "-before-restore", error) &&
               ReplaceFolder(from, to, error);
    };
    if (saves.empty()) {
        return put_back(entry.path, default_dir);
    }
    bool restored = false;
    bool moved = false;
    for (const fs::path& save : saves) {
        const fs::path top = *save.begin();
        if (top == fs::path("cache")) {
            continue;
        }
        // 0000000000000000/<profile>/<title>, or account/<profile>/<title>/0 in the newer layout
        const std::string owner = Utf8(*std::next(save.begin()));
        const bool of_profile = top == fs::path("account") ||
                                (top == fs::path("0000000000000000") &&
                                 owner.find_first_not_of('0') != std::string::npos);
        if (!moved && of_profile && is_profile && !is_profile(owner)) {
            const fs::path from = entry.path / save;
            std::error_code ec;
            const bool newer = top == fs::path("account") && fs::is_directory(from / "0", ec);
            if (!put_back(newer ? from / "0" : from, default_dir)) {
                return false;
            }
            moved = restored = true;
            continue;
        }
        if (!put_back(entry.path / save, save_root / save)) {
            return false;
        }
        restored = true;
    }
    if (!restored) {
        error = "this backup only holds the game's cache";
    }
    return restored;
}

} // namespace FrontendCommon::SaveBackups
