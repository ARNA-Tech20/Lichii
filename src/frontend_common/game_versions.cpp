// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <charconv>

#include <fmt/format.h>

#include "frontend_common/game_versions.h"

namespace FrontendCommon::GameVersions {

namespace {

/// Fewer games than this is not the list: it had 14,000 in 2026.
constexpr std::size_t FewestGames = 5000;
constexpr u64 UpdateBit = 0x800;

template <typename Fn>
void ForEachPair(std::string_view text, char separator, char end, const Fn& use) {
    while (!text.empty()) {
        const auto stop = text.find(end);
        const std::string_view line = text.substr(0, stop);
        text = stop == std::string_view::npos ? std::string_view{} : text.substr(stop + 1);
        u64 id = 0;
        u32 version = 0;
        const char* const last = line.data() + line.size();
        const auto [after_id, id_error] = std::from_chars(line.data(), last, id, 16);
        if (id_error != std::errc{} || after_id - line.data() != 16 || after_id == last ||
            *after_id != separator) {
            continue;
        }
        if (std::from_chars(after_id + 1, last, version).ec == std::errc{}) {
            use(id, version);
        }
    }
}

} // namespace

List Parse(std::string_view text) {
    List list;
    ForEachPair(text, '|', '\n', [&list](u64 id, u32 version) {
        // The update of a game has the game's id with this bit; add-ons have others.
        if ((id & 0xFFF) == UpdateBit) {
            u32& newest = list[id & ~u64{0xFFF}];
            newest = std::max(newest, version);
        }
    });
    if (list.size() < FewestGames) {
        list.clear();
    }
    return list;
}

std::vector<Newer> Find(const List& newest, const List& installed) {
    std::vector<Newer> games;
    for (const auto& [program_id, version] : installed) {
        const auto it = newest.find(program_id);
        if (it != newest.end() && it->second > version) {
            games.push_back({program_id, version, it->second});
        }
    }
    return games;
}

std::vector<Newer> NotTold(const std::vector<Newer>& games, std::string& told) {
    List before;
    ForEachPair(told, '=', ';', [&before](u64 id, u32 version) { before[id] = version; });
    std::vector<Newer> fresh;
    for (const Newer& game : games) {
        u32& version = before[game.program_id];
        if (game.newest > version) {
            version = game.newest;
            fresh.push_back(game);
        }
    }
    told.clear();
    for (const auto& [program_id, version] : before) {
        told += fmt::format("{:016X}={};", program_id, version);
    }
    return fresh;
}

} // namespace FrontendCommon::GameVersions
