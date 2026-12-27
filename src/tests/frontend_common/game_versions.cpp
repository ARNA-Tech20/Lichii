// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "frontend_common/game_versions.h"

using namespace FrontendCommon::GameVersions;

namespace {

constexpr u64 Kart = 0x0100152000022000;
constexpr u64 Zelda = 0x0100F2C0115B6000;
constexpr u64 Other = 0x010015100B514000;

/// As the public list, with as many games as it takes to be one
std::string PublicList() {
    std::string text = "id|version\n"
                       "0100152000022800|1507328\n"
                       "0100152000023001|65536\n" // An add-on
                       "0100F2C0115B6800|786432\r\n";
    for (u64 i = 0; i < 6000; ++i) {
        text += fmt::format("{:016X}|{}\n", 0x0100A00000000800 + i * 0x2000, 65536);
    }
    return text;
}

} // namespace

TEST_CASE("Games with a newer version are found", "[game_versions]") {
    const List list = Parse(PublicList());
    REQUIRE(list.size() == 6002);
    CHECK(list.at(Kart) == 1507328);
    CHECK(list.at(Zelda) == 786432);

    const auto games = Find(list, {{Kart, 1441792}, {Zelda, 786432}, {Other, 0}});
    REQUIRE(games.size() == 1);
    CHECK(games[0] == Newer{Kart, 1441792, 1507328});
    CHECK(UpdateNumber(games[0].installed) == 22);
    CHECK(UpdateNumber(games[0].newest) == 23);
    // Newer than the list, or without any update
    CHECK(Find(list, {{Zelda, 851968}}).empty());
    CHECK(Find(list, {{Zelda, 0}}).size() == 1);
}

TEST_CASE("Something else than the list gives no answer", "[game_versions]") {
    CHECK(Parse("").empty());
    CHECK(Parse("<html><body>Sign in to the Wi-Fi</body></html>").empty());
    CHECK(Parse("id|version\n0100152000022800|1507328\n").empty()); // Cut short
    CHECK(Parse("0100152000022800\n0100152000022800|\n|5\nzz|zz\n").empty());
}

TEST_CASE("The player hears about each version once", "[game_versions]") {
    std::string told;
    CHECK(NotTold({{Kart, 0, 131072}}, told).size() == 1);
    CHECK(NotTold({{Kart, 0, 131072}}, told).empty());
    const auto fresh = NotTold({{Kart, 0, 131072}, {Zelda, 0, 65536}}, told);
    REQUIRE(fresh.size() == 1);
    CHECK(fresh[0].program_id == Zelda);
    // An even newer one is news again.
    CHECK(NotTold({{Kart, 0, 196608}, {Zelda, 0, 65536}}, told).size() == 1);
    CHECK(NotTold({}, told).empty());
    CHECK(NotTold({{Kart, 0, 196608}}, told).empty());
}
