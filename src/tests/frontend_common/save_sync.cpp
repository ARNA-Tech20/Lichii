// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "frontend_common/save_sync.h"

namespace fs = std::filesystem;
using namespace FrontendCommon::SaveSync;

namespace {

constexpr u64 Title = 0x0100152000022000;

struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("arnix-save-sync-" + std::to_string(rd()));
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

TEST_CASE("Sync decisions", "[save_sync]") {
    const RemoteMeta remote{100, "aa", "Phone"};
    REQUIRE(Decide("", std::nullopt, std::nullopt) == Action::None);
    REQUIRE(Decide("x", std::nullopt, std::nullopt) == Action::Upload);
    REQUIRE(Decide("", std::nullopt, remote) == Action::Download);
    REQUIRE(Decide("aa", std::nullopt, remote) == Action::None);
    // Never synced here and the saves differ: the user decides, nothing is guessed.
    REQUIRE(Decide("bb", std::nullopt, remote) == Action::Conflict);
    REQUIRE(Decide("bb", LocalState{"bb", 100}, remote) == Action::None);
    REQUIRE(Decide("cc", LocalState{"bb", 100}, remote) == Action::Upload);
    REQUIRE(Decide("bb", LocalState{"bb", 50}, remote) == Action::Download);
    REQUIRE(Decide("cc", LocalState{"bb", 50}, remote) == Action::Conflict);
}

TEST_CASE("A save travels PC -> shared folder -> phone and back", "[save_sync]") {
    TempDir dir;
    const auto pc = dir.path / "pc" / "save" / "0000000000000000" /
                    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA" / "0100152000022000";
    const auto drive = dir.path / "drive";
    const auto phone_root = dir.path / "phone" / "save";
    Write(pc / "slot" / "a.dat", "pc-v1");
    fs::create_directories(phone_root / "0000000000000000" /
                           "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB" / "010000000000AAAA");
    std::string error;

    const auto pc_state = Upload(pc, drive, Title, "PC", 1000, error);
    REQUIRE(pc_state);
    REQUIRE(ReadRemoteMeta(drive, Title)->hash == HashSaveDir(pc));

    REQUIRE_FALSE(FindSaveDir(phone_root, Title));
    const auto phone = NewSaveDir(phone_root, Title);
    REQUIRE(phone);
    REQUIRE(Download(drive, Title, *phone, dir.path / "phone-backup", "s1", error));
    REQUIRE(Read(*phone / "slot" / "a.dat") == "pc-v1");

    Write(*phone / "slot" / "a.dat", "phone-v2");
    REQUIRE(Upload(*phone, drive, Title, "Phone", 2000, error));
    REQUIRE(Decide(HashSaveDir(pc), pc_state, ReadRemoteMeta(drive, Title)) == Action::Download);
    REQUIRE(Download(drive, Title, pc, dir.path / "pc-backup", "s2", error));
    REQUIRE(Read(pc / "slot" / "a.dat") == "phone-v2");
    // The save it replaced is kept.
    REQUIRE(Read(dir.path / "pc-backup" / "0100152000022000" / "s2" / "slot" / "a.dat") ==
            "pc-v1");
}

TEST_CASE("A half-synced shared save is not taken", "[save_sync]") {
    TempDir dir;
    const auto local = dir.path / "local" / "0100152000022000";
    const auto drive = dir.path / "drive";
    Write(local / "a.dat", "mine");
    std::string error;
    REQUIRE(Upload(local, drive, Title, "PC", 1000, error));
    Write(drive / "0100152000022000" / "save" / "a.dat", "partial");

    REQUIRE_FALSE(Download(drive, Title, local, dir.path / "backup", "s", error));
    REQUIRE_FALSE(error.empty());
    REQUIRE(Read(local / "a.dat") == "mine");
}

TEST_CASE("The sync state survives a restart", "[save_sync]") {
    TempDir dir;
    WriteLocalState(dir.path, Title, LocalState{"abc", 42});
    const auto state = ReadLocalState(dir.path, Title);
    REQUIRE(state);
    REQUIRE(state->synced_hash == "abc");
    REQUIRE(state->remote_updated_ms == 42);
    REQUIRE_FALSE(ReadLocalState(dir.path, 0x0100000000000001));
}
