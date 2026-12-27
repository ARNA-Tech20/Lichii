// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "common/common_types.h"

/// Arnix: tells the player which of their games have a newer version, from a public list of the
/// newest version of every Switch game. The list is fetched whole, so nobody learns which games
/// the player has. Arnix does not fetch the updates: those come from the player's own Switch.
namespace FrontendCommon::GameVersions {

/// "<title id>|<version>" lines, about 800 KB. It has no Switch 2 games.
inline constexpr std::string_view ListUrl =
    "https://raw.githubusercontent.com/16BitWonder/nx-versions/master/versions.txt";

/// Newest version by the game's program id
using List = std::map<u64, u32>;

/// Reads the list. Empty when the text is something else, such as a page that a hotel's Wi-Fi
/// answers with.
[[nodiscard]] List Parse(std::string_view text);

struct Newer {
    u64 program_id{};
    u32 installed{};
    u32 newest{};

    bool operator==(const Newer&) const = default;
};

/// The games among `installed` (version by program id) that the list has a newer version of
[[nodiscard]] std::vector<Newer> Find(const List& newest, const List& installed);

/// Versions go up in steps of 65536: the number players know as the third update, and so on
[[nodiscard]] constexpr u32 UpdateNumber(u32 version) {
    return version >> 16;
}

/// Of `games`, those the player was not told about yet. `told` is what was kept of the last time,
/// and is brought up to date.
[[nodiscard]] std::vector<Newer> NotTold(const std::vector<Newer>& games, std::string& told);

} // namespace FrontendCommon::GameVersions
