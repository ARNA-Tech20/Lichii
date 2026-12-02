// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "frontend_common/mod_import.h"

namespace fs = std::filesystem;
using FrontendCommon::ImportModPackage;

namespace {

struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("arnix-mod-import-" + std::to_string(rd()));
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

const FrontendCommon::ImportedMod* Find(const FrontendCommon::ModImportResult& result,
                                        const std::string& name) {
    for (const auto& mod : result.mods) {
        if (mod.name == name) {
            return &mod;
        }
    }
    return nullptr;
}

constexpr const char* CheatFile = "{Master}\n04000000 00000000 00000001\n"
                                  "[60 FPS]\n04000000 00000010 00000002\n"
                                  "[30 FPS]\n04000000 00000010 00000001\n"
                                  "[Hide HUD]\n04000000 00000020 00000003\n";

} // namespace

TEST_CASE("Atmosphère contents: one add-on per cheat, only 60 FPS on", "[mod_import]") {
    TempDir pack, mods;
    const auto title = pack.path / "atmosphere" / "contents" / "0100152000022000";
    Write(title / "cheats" / "ABCDEF0123456789.txt", CheatFile);
    Write(title / "cheats" / "toggles.txt", "[60 FPS]\non\n");
    Write(title / "romfs" / "data" / "file.bin", "romfs");

    const auto result = ImportModPackage(pack.path, mods.path, 0, "My Pack");

    REQUIRE(result.skipped.empty());
    REQUIRE(result.mods.size() == 4);
    REQUIRE(Find(result, "My Pack")->enabled);
    REQUIRE(Find(result, "Cheat - 60 FPS")->enabled);
    REQUIRE_FALSE(Find(result, "Cheat - 30 FPS")->enabled);
    REQUIRE_FALSE(Find(result, "Cheat - Hide HUD")->enabled);

    const auto game = mods.path / "0100152000022000";
    REQUIRE(Read(game / "My Pack" / "romfs" / "data" / "file.bin") == "romfs");
    const std::string sixty = Read(game / "Cheat - 60 FPS" / "cheats" / "ABCDEF0123456789.txt");
    REQUIRE(sixty == "{Master}\n04000000 00000000 00000001\n[60 FPS]\n04000000 00000010 00000002\n");
    REQUIRE_FALSE(fs::exists(game / "Cheat - toggles"));
}

TEST_CASE("Cheat database layout and title filters", "[mod_import]") {
    TempDir pack, mods;
    Write(pack.path / "repo" / "titles" / "0100152000022000" / "cheats" / "AAAA.txt", CheatFile);
    Write(pack.path / "repo" / "titles" / "010015100B514000" / "cheats" / "BBBB.txt", CheatFile);

    SECTION("a game's Add-ons page takes only that game") {
        const auto result = ImportModPackage(pack.path, mods.path, 0x0100152000022000, "db");
        REQUIRE(result.mods.size() == 3);
        REQUIRE_FALSE(fs::exists(mods.path / "010015100B514000"));
    }
    SECTION("the global install keeps to the games in the list") {
        const auto result = ImportModPackage(pack.path, mods.path, 0, "db",
                                             [](u64 id) { return id == 0x010015100B514000; });
        REQUIRE(result.mods.size() == 3);
        REQUIRE(result.mods.front().title_id == 0x010015100B514000);
        REQUIRE_FALSE(fs::exists(mods.path / "0100152000022000"));
    }
}

TEST_CASE("exefs_patches need the game they are installed from", "[mod_import]") {
    TempDir pack, mods;
    Write(pack.path / "atmosphere" / "exefs_patches" / "Fast Mode" / "ABCDEF0123456789.ips", "ips");

    const auto global = ImportModPackage(pack.path, mods.path, 0, "patches");
    REQUIRE(global.mods.empty());
    REQUIRE(global.skipped.size() == 1);

    const auto game = ImportModPackage(pack.path, mods.path, 0x0100152000022000, "patches");
    REQUIRE(game.mods.size() == 1);
    REQUIRE(Read(mods.path / "0100152000022000" / "Fast Mode" / "exefs" / "ABCDEF0123456789.ips") ==
            "ips");
}

TEST_CASE("Emulator packs use the title id in their name", "[mod_import]") {
    TempDir pack, mods;
    Write(pack.path / "READ ME.txt", "notes");
    Write(pack.path / "[Stabilize 60FPS v1]" / "exefs" / "1.0.0.pchtxt", "@nsobid-AA");
    Write(pack.path / "[120FPS v1]" / "exefs" / "1.0.0.pchtxt", "@nsobid-BB");
    Write(pack.path / "[21.9 Ultrawide v1]" / "romfs" / "cheats" / "inner.bin", "x");
    const std::string name = "Some Game [010015100B514000][mods]";

    const auto result = ImportModPackage(pack.path, mods.path, 0, name);

    REQUIRE(result.mods.size() == 3);
    REQUIRE(Find(result, "[Stabilize 60FPS v1]")->enabled);
    REQUIRE_FALSE(Find(result, "[120FPS v1]")->enabled);
    REQUIRE_FALSE(Find(result, "[21.9 Ultrawide v1]")->enabled);
    // A folder named cheats inside a mod's romfs stays part of that mod.
    REQUIRE(fs::exists(mods.path / "010015100B514000" / "[21.9 Ultrawide v1]" / "romfs" /
                       "cheats" / "inner.bin"));

    SECTION("installing it into another game is refused") {
        TempDir other;
        const auto wrong = ImportModPackage(pack.path, other.path, 0x0100152000022000, name);
        REQUIRE(wrong.mods.empty());
        REQUIRE(wrong.skipped.size() == 1);
        REQUIRE(fs::is_empty(other.path));
    }
}

TEST_CASE("Title ids are read from file names", "[mod_import]") {
    REQUIRE(FrontendCommon::TitleIdFromName("Game [0100152000022000][mods]") ==
            0x0100152000022000);
    REQUIRE(FrontendCommon::TitleIdFromName("no id here") == 0);
}

TEST_CASE("60 FPS cheats are recognised by name", "[mod_import]") {
    REQUIRE(FrontendCommon::HasSixtyFpsCheat(CheatFile));
    REQUIRE(FrontendCommon::HasSixtyFpsCheat("[Unlock 60fps]\n04000000 0 1\n"));
    REQUIRE_FALSE(FrontendCommon::HasSixtyFpsCheat("[30 FPS]\n04000000 0 1\n[160 FPS]\n0\n"));
    REQUIRE_FALSE(FrontendCommon::HasSixtyFpsCheat(""));
}
