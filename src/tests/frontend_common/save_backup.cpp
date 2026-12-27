// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "frontend_common/save_backup.h"

namespace fs = std::filesystem;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("arnix-save-backup-" + std::to_string(rd()));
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

} // namespace

TEST_CASE("A game's saves are copied with their layout", "[save_backup]") {
    TempDir dir;
    const auto saves = dir.path / "nand" / "user" / "save";
    Write(saves / "0000000000000000" / "USER" / "0100152000022000" / "slot" / "a.dat", "a");
    Write(saves / "0000000000000000" / "USER" / "010015100B514000" / "b.dat", "b");

    const auto result = FrontendCommon::BackUpSaves(saves, 0x0100152000022000, "Kart: 8?",
                                                    dir.path / "backup", "20261202-080000");

    REQUIRE(result.error.empty());
    REQUIRE(result.files == 1);
    const auto game = dir.path / "backup" / "Kart  8 [0100152000022000]" / "20261202-080000";
    REQUIRE(fs::exists(game / "0000000000000000" / "USER" / "0100152000022000" / "slot" /
                       "a.dat"));
    REQUIRE_FALSE(fs::exists(game / "0000000000000000" / "USER" / "010015100B514000"));
}

TEST_CASE("Only the newest snapshots are kept", "[save_backup]") {
    TempDir dir;
    const auto saves = dir.path / "save";
    Write(saves / "0" / "U" / "0100152000022000" / "a.dat", "a");
    for (int i = 0; i < 5; ++i) {
        Write(saves / "0" / "U" / "0100152000022000" / "a.dat", "a" + std::to_string(i));
        (void)FrontendCommon::BackUpSaves(saves, 0x0100152000022000, "Game", dir.path / "b",
                                          "2026120" + std::to_string(i), 3);
    }
    const auto game = dir.path / "b" / "Game [0100152000022000]";
    REQUIRE_FALSE(fs::exists(game / "20261200"));
    REQUIRE_FALSE(fs::exists(game / "20261201"));
    REQUIRE(fs::exists(game / "20261202"));
    REQUIRE(fs::exists(game / "20261204"));
}

TEST_CASE("A save that did not change makes no other snapshot", "[save_backup]") {
    TempDir dir;
    const auto saves = dir.path / "save";
    const auto file = saves / "0" / "U" / "0100152000022000" / "a.dat";
    const auto back_up = [&](const std::string& stamp) {
        const auto result = FrontendCommon::BackUpSaves(saves, 0x0100152000022000, "Game",
                                                        dir.path / "b", stamp);
        REQUIRE(result.error.empty());
        return !result.snapshot.empty();
    };
    Write(file, "level 1");
    REQUIRE(back_up("20261227-100000"));
    REQUIRE_FALSE(back_up("20261227-110000"));
    Write(file, "level 2");
    REQUIRE(back_up("20261227-120000"));
    REQUIRE_FALSE(back_up("20261227-130000"));
    // A save for another profile is new even where the first one is the same.
    Write(saves / "0" / "V" / "0100152000022000" / "a.dat", "level 1");
    REQUIRE(back_up("20261227-140000"));
}

TEST_CASE("A game without saves makes no snapshot", "[save_backup]") {
    TempDir dir;
    const auto result = FrontendCommon::BackUpSaves(dir.path / "save", 0x0100000000000001, "None",
                                                    dir.path / "backup", "x");
    REQUIRE(result.snapshot.empty());
    REQUIRE_FALSE(fs::exists(dir.path / "backup"));
}
