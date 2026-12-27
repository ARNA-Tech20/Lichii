// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cctype>
#include <system_error>
#include <vector>

#include <fmt/format.h>

#include "frontend_common/save_backup.h"
#include "frontend_common/save_restore.h"
#include "frontend_common/save_sync.h"

namespace FrontendCommon {

namespace fs = std::filesystem;

namespace {

std::string Upper(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::toupper(c); });
    return s;
}

std::string FolderName(const std::string& game_name, u64 title_id) {
    std::string name;
    for (const char c : game_name) {
        name += std::string_view{"<>:\"/\\|?*"}.find(c) != std::string_view::npos ||
                        static_cast<unsigned char>(c) < 0x20
                    ? ' '
                    : c;
    }
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
        name.pop_back();
    }
    const std::string id = fmt::format("{:016X}", title_id);
    return name.empty() ? id : fmt::format("{} [{}]", name, id);
}

/// The folder in `dir` whose name sorts last, empty when there is none
fs::path NewestFolder(const fs::path& dir) {
    fs::path newest;
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        if (it->is_directory(ec) && (newest.empty() || newest < it->path())) {
            newest = it->path();
        }
    }
    return newest;
}

} // namespace

SaveBackupResult BackUpSaves(const fs::path& save_root, u64 title_id, const std::string& game_name,
                             const fs::path& backup_root, const std::string& stamp,
                             std::size_t keep) {
    SaveBackupResult result;
    const std::string id = fmt::format("{:016X}", title_id);
    std::error_code ec;

    std::vector<fs::path> sources;
    for (auto it = fs::recursive_directory_iterator(save_root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            break;
        }
        if (it.depth() == 0 && it->path().filename() == fs::path("cache")) {
            it.disable_recursion_pending(); // The game builds it again
            continue;
        }
        if (it->is_directory() && Upper(it->path().filename().string()) == id) {
            sources.push_back(it->path());
            it.disable_recursion_pending();
        }
    }
    if (sources.empty()) {
        return result;
    }

    const fs::path game_dir = backup_root / FolderName(game_name, title_id);
    if (const fs::path newest = NewestFolder(game_dir); !newest.empty()) {
        const bool same = std::ranges::all_of(sources, [&](const fs::path& source) {
            const auto now = SaveSync::HashSaveDir(source);
            return now && now == SaveSync::HashSaveDir(newest / source.lexically_relative(save_root));
        });
        if (same) {
            return result;
        }
    }
    const fs::path snapshot = game_dir / stamp;
    for (const auto& source : sources) {
        const fs::path target = snapshot / source.lexically_relative(save_root);
        fs::create_directories(target, ec);
        fs::copy(source, target, fs::copy_options::recursive | fs::copy_options::overwrite_existing,
                 ec);
        if (ec) {
            result.error = ec.message();
            fs::remove_all(snapshot, ec); // Half a backup must not push out a whole one
            return result;
        }
    }
    for (auto it = fs::recursive_directory_iterator(snapshot, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        result.files += it->is_regular_file() ? 1 : 0;
    }
    result.snapshot = snapshot;

    SaveBackups::Prune(game_dir, keep); // Stamps sort by time (yyyyMMdd-HHmmss)
    return result;
}

} // namespace FrontendCommon
