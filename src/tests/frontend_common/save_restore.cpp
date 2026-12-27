// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "frontend_common/save_backup.h"
#include "frontend_common/save_restore.h"

namespace fs = std::filesystem;
using namespace FrontendCommon;

namespace {

constexpr u64 Title = 0x0100152000022000;
const std::string TitleText = "0100152000022000";

struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("arnix-restore-" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void Write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string Read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

TEST_CASE("A save comes back from the automatic backup", "[save_restore]") {
    TempDir dir;
    const auto saves = dir.path / "save";
    const auto mine = saves / "0000000000000000" / std::string(32, 'A') / TitleText;
    const auto console = saves / "0000000000000000" / std::string(32, '0') / TitleText;
    Write(mine / "slot" / "a.dat", "old");
    Write(console / "b.dat", "old console");
    Write(saves / "cache" / TitleText / "c.dat", "cache");
    const auto made = BackUpSaves(saves, Title, "A Game", dir.path / "auto", "20261227-100000");
    REQUIRE(made.error.empty());
    REQUIRE(made.files == 2); // Not the cache

    Write(mine / "slot" / "a.dat", "broken");
    Write(mine / "extra.dat", "broken too");
    Write(console / "b.dat", "broken console");

    const auto entries = SaveBackups::List(dir.path / "sync", dir.path / "auto");
    REQUIRE(entries.size() == 1);
    REQUIRE(entries[0].game == "A Game");
    REQUIRE(entries[0].title_id == Title);
    REQUIRE(entries[0].stamp == "20261227-100000");
    REQUIRE(entries[0].files == 2);

    std::string error;
    REQUIRE(SaveBackups::Restore(entries[0], saves, mine, dir.path / "sync", "20261227-110000",
                                 error));
    REQUIRE(Read(mine / "slot" / "a.dat") == "old");
    REQUIRE_FALSE(fs::exists(mine / "extra.dat"));
    REQUIRE(Read(console / "b.dat") == "old console");
    REQUIRE(Read(saves / "cache" / TitleText / "c.dat") == "cache");

    // Restoring can be undone: the save it replaced is a backup now, and the newest one.
    const auto after = SaveBackups::List(dir.path / "sync", dir.path / "auto");
    REQUIRE(after.size() == 2);
    REQUIRE(after[0].stamp == "20261227-110000-before-restore");
    REQUIRE(after[0].game == "A Game");
    REQUIRE(SaveBackups::Restore(after[0], saves, mine, dir.path / "sync", "20261227-120000",
                                 error));
    REQUIRE(Read(mine / "slot" / "a.dat") == "broken");
    REQUIRE(Read(mine / "extra.dat") == "broken too");
    REQUIRE(Read(console / "b.dat") == "broken console");
}

TEST_CASE("A backup from an older build goes to the profile's save", "[save_restore]") {
    TempDir dir;
    const auto saves = dir.path / "save";
    const auto mine = saves / "0000000000000000" / std::string(32, 'A') / TitleText;
    Write(dir.path / "sync" / TitleText / "1766800000000" / "slot" / "a.dat", "older build");
    const auto entries = SaveBackups::List(dir.path / "sync", {});
    REQUIRE(entries.size() == 1);
    std::string error;
    REQUIRE(SaveBackups::Restore(entries[0], saves, mine, dir.path / "sync", "1766800000001",
                                 error));
    REQUIRE(Read(mine / "slot" / "a.dat") == "older build");
}

TEST_CASE("A backup goes to the profile of a new installation", "[save_restore]") {
    TempDir dir;
    const auto saves = dir.path / "save";
    const std::string old_profile(32, 'A');
    const std::string new_profile(32, 'B');
    const auto mine = saves / "0000000000000000" / new_profile / TitleText;
    const auto known = [&](const std::string& folder) { return folder == new_profile; };
    const auto backup = dir.path / "auto" / "Game [0100152000022000]" / "20261227-100000";
    SECTION("From the older save layout") {
        Write(backup / "0000000000000000" / old_profile / TitleText / "a.dat", "kept");
    }
    SECTION("From the newer save layout") {
        Write(backup / "account" / old_profile / TitleText / "0" / "a.dat", "kept");
    }
    Write(backup / "0000000000000000" / std::string(32, '0') / TitleText / "b.dat", "console");
    const auto entries = SaveBackups::List({}, dir.path / "auto");
    REQUIRE(entries.size() == 1);
    std::string error;
    REQUIRE(SaveBackups::Restore(entries[0], saves, mine, dir.path / "sync", "20261227-110000",
                                 error, known));
    REQUIRE(Read(mine / "a.dat") == "kept");
    REQUIRE(Read(saves / "0000000000000000" / std::string(32, '0') / TitleText / "b.dat") ==
            "console");
    REQUIRE_FALSE(fs::exists(saves / "0000000000000000" / old_profile));
    REQUIRE_FALSE(fs::exists(saves / "account" / old_profile));
}

TEST_CASE("Only the newest backups of a game are kept", "[save_restore]") {
    TempDir dir;
    const auto saves = dir.path / "save";
    const auto mine = saves / "0000000000000000" / std::string(32, 'A') / TitleText;
    Write(mine / "a.dat", "x");
    std::string error;
    for (int i = 10; i < 25; ++i) {
        REQUIRE(SaveBackups::Keep(dir.path / "sync", saves, Title, mine, mine,
                                  fmt::format("20261227-1000{}", i), error));
    }
    const auto entries = SaveBackups::List(dir.path / "sync", {});
    REQUIRE(entries.size() == SaveBackups::KeptPerGame);
    REQUIRE(entries.front().stamp == "20261227-100024");
    REQUIRE(entries.back().stamp == "20261227-100015");
}

TEST_CASE("Nothing is listed or kept where there is nothing", "[save_restore]") {
    TempDir dir;
    std::string error;
    REQUIRE(SaveBackups::Keep(dir.path / "sync", dir.path, Title, dir.path / "none",
                              dir.path / "none", "1", error));
    REQUIRE(SaveBackups::List(dir.path / "sync", dir.path / "auto").empty());
    fs::create_directories(dir.path / "sync" / TitleText / "empty");
    fs::create_directories(dir.path / "sync" / "notes");
    REQUIRE(SaveBackups::List(dir.path / "sync", {}).empty());
    REQUIRE(SaveBackups::StampFrom("1", "Ricky's PC/é") == "1-Ricky_s_PC___");
}
