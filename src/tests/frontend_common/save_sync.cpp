// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "frontend_common/save_sync.h"

namespace fs = std::filesystem;
using namespace FrontendCommon::SaveSync;

namespace {

constexpr u64 Title = 0x0100152000022000;
const std::string TitleText = "0100152000022000";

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

/// One device with one profile
struct Machine {
    Session session;
    fs::path save;    ///< The profile's save of the game
    fs::path console; ///< The console's save of the game

    Machine(const fs::path& dir, const fs::path& shared, const std::string& name, char profile) {
        fs::create_directories(shared);
        session.save_root = dir / name / "save";
        session.sync_root = shared;
        session.state_dir = dir / name / "state";
        session.profile = {std::string(32, profile), std::string(32, profile)};
        session.device = name;
        save = SaveDir(session.save_root, Title, session.profile, Kind::Account);
        console = SaveDir(session.save_root, Title, session.profile, Kind::Device);
    }

    Result Run(bool starting, u64 now, Choice choice = Choice::Ask, bool commit = true) {
        session.now_ms = now;
        session.stamp = std::to_string(100000 + now);
        const Result result = Sync(session, Title, starting, choice);
        if (commit) {
            Commit(session, result);
        }
        return result;
    }

    fs::path Backup(u64 now, const fs::path& of) const {
        return session.state_dir / "backups" / TitleText / std::to_string(100000 + now) /
               of.lexically_relative(session.save_root);
    }
};

} // namespace

TEST_CASE("Sync decisions", "[save_sync]") {
    const RemoteMeta remote{100, "aa", "Phone", "account"};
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
    // The shared folder holds a save from before the last sync: it must not win by itself.
    REQUIRE(Decide("bb", LocalState{"bb", 200}, remote) == Action::Conflict);
}

TEST_CASE("A save travels PC -> shared folder -> phone and back", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Machine phone{dir.path, dir.path / "drive", "Phone", 'B'};
    Write(pc.save / "slot" / "a.dat", "pc-v1");

    REQUIRE(pc.Run(true, 900).action == Action::None);
    REQUIRE(pc.Run(false, 1000).action == Action::Upload);
    const auto taken = phone.Run(true, 1100);
    REQUIRE(taken.action == Action::Download);
    REQUIRE(taken.other_device == "PC");
    REQUIRE(Read(phone.save / "slot" / "a.dat") == "pc-v1");

    Write(phone.save / "slot" / "a.dat", "phone-v2");
    REQUIRE(phone.Run(false, 1200).action == Action::Upload);
    REQUIRE(pc.Run(true, 1300).action == Action::Download);
    REQUIRE(Read(pc.save / "slot" / "a.dat") == "phone-v2");
    // The save it replaced is kept, with where it belongs.
    REQUIRE(Read(pc.Backup(1300, pc.save) / "slot" / "a.dat") == "pc-v1");
    REQUIRE(pc.Run(false, 1400).action == Action::None);
}

TEST_CASE("An upload that never arrived is not recorded", "[save_sync]") {
    // The phone works on a mirror of the shared folder and copies it out afterwards. When that
    // copy fails, the older shared save must not come back over the newer one at the next start.
    TempDir dir;
    Machine phone{dir.path, dir.path / "drive", "Phone", 'B'};
    Write(phone.save / "a.dat", "level 10");
    REQUIRE(phone.Run(false, 1000).action == Action::Upload);

    Write(phone.save / "a.dat", "level 20");
    const auto drive = phone.session.sync_root;
    phone.session.sync_root = dir.path / "mirror";
    fs::copy(drive, phone.session.sync_root, fs::copy_options::recursive);
    REQUIRE(phone.Run(false, 2000, Choice::Ask, false).action == Action::Upload);

    phone.session.sync_root = drive;
    REQUIRE(phone.Run(true, 3000).action == Action::None);
    REQUIRE(Read(phone.save / "a.dat") == "level 20");
    REQUIRE(phone.Run(false, 4000).action == Action::Upload);
    REQUIRE(Read(drive / TitleText / "save" / "a.dat") == "level 20");
}

TEST_CASE("A save that was not sent is remembered until it is", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Machine phone{dir.path, dir.path / "drive", "Phone", 'B'};
    Write(pc.save / "a.dat", "v1");
    const auto pending = [](const Machine& machine) {
        return PendingGames(machine.session.state_dir);
    };

    // The game starts and the PC loses power: nothing runs after it.
    REQUIRE(pc.Run(true, 1000).action == Action::None);
    Write(pc.save / "a.dat", "v2");
    REQUIRE(pending(pc).size() == 1);
    REQUIRE(pending(pc)[0].title_id == Title);
    REQUIRE(pending(pc)[0].profile.folder == pc.session.profile.folder);
    REQUIRE(pending(pc)[0].profile.uuid == pc.session.profile.uuid);
    // Arnix sends it at its next start.
    REQUIRE(pc.Run(false, 2000).action == Action::Upload);
    REQUIRE(pending(pc).empty());
    REQUIRE(Read(dir.path / "drive" / TitleText / "save" / "a.dat") == "v2");

    // A shared folder that is not there keeps it waiting, and so does a copy that didn't arrive.
    REQUIRE(pc.Run(true, 3000).action == Action::None);
    Write(pc.save / "a.dat", "v3");
    const auto drive = std::exchange(pc.session.sync_root, dir.path / "gone");
    REQUIRE_FALSE(pc.Run(false, 4000).error.empty());
    REQUIRE(pending(pc).size() == 1);
    pc.session.sync_root = drive;
    REQUIRE(pc.Run(false, 4100, Choice::Ask, false).action == Action::Upload);
    REQUIRE(pending(pc).size() == 1);
    REQUIRE(pc.Run(false, 4200).error.empty());
    REQUIRE(pending(pc).empty());

    // A conflict waits for the player.
    REQUIRE(phone.Run(true, 5000).action == Action::Download);
    REQUIRE(pc.Run(true, 5100).action == Action::None);
    Write(phone.save / "a.dat", "phone");
    Write(pc.save / "a.dat", "pc");
    REQUIRE(phone.Run(false, 5200).action == Action::Upload);
    REQUIRE(pc.Run(false, 5300).action == Action::Conflict);
    REQUIRE(pending(pc).size() == 1);
    REQUIRE(pc.Run(false, 5400, Choice::KeepMine).action == Action::Upload);
    REQUIRE(pending(pc).empty());

    // Nothing that is retried takes the other device's save: that waits for the game's start.
    MarkPending(phone.session.state_dir, Title, phone.session.profile);
    REQUIRE(phone.Run(false, 5500).action == Action::None);
    REQUIRE(Read(phone.save / "a.dat") == "phone");
    REQUIRE(pending(phone).empty());
}

TEST_CASE("A player who doesn't wait keeps the save of this device", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Machine phone{dir.path, dir.path / "drive", "Phone", 'B'};
    Write(pc.save / "a.dat", "v1");
    REQUIRE(pc.Run(false, 1000).action == Action::Upload);
    REQUIRE(phone.Run(true, 1100).action == Action::Download);
    Write(pc.save / "a.dat", "v2");
    REQUIRE(pc.Run(false, 1200).action == Action::Upload);

    phone.session.guard = [](const std::function<void()>&) { return false; };
    REQUIRE_FALSE(phone.Run(true, 1300).error.empty());
    REQUIRE(Read(phone.save / "a.dat") == "v1");
    int swaps = 0;
    phone.session.guard = [&swaps](const std::function<void()>& swap) {
        ++swaps;
        swap();
        return true;
    };
    REQUIRE(phone.Run(true, 1400).action == Action::Download);
    REQUIRE(swaps == 1);
    REQUIRE(Read(phone.save / "a.dat") == "v2");
}

TEST_CASE("Only the profile's own save syncs", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Write(pc.save / "a.dat", "mine");
    // Newer than the save, and neither is this profile's
    Write(pc.session.save_root / "0000000000000000" / std::string(32, 'C') / TitleText / "a.dat",
          "somebody else's");
    Write(pc.session.save_root / "cache" / TitleText / "c.dat", "cache");

    REQUIRE(pc.Run(false, 1000).action == Action::Upload);
    REQUIRE(Read(dir.path / "drive" / TitleText / "save" / "a.dat") == "mine");
    REQUIRE_FALSE(fs::exists(dir.path / "drive" / TitleText / "save" / "c.dat"));

    REQUIRE(BoundProfile(pc.session.state_dir).empty());
    BindProfile(pc.session.state_dir, pc.session.profile.folder);
    REQUIRE(BoundProfile(pc.session.state_dir) == pc.session.profile.folder);
}

TEST_CASE("A console save syncs beside the profile's", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Machine phone{dir.path, dir.path / "drive", "Phone", 'B'};
    Write(pc.save / "a.dat", "profile");
    Write(pc.console / "a.dat", "island");
    const auto sent = pc.Run(false, 1000);
    REQUIRE(sent.uploaded == std::vector<std::string>{TitleText, TitleText + "-device"});
    REQUIRE(phone.Run(true, 1100).action == Action::Download);
    REQUIRE(Read(phone.save / "a.dat") == "profile");
    REQUIRE(Read(phone.console / "a.dat") == "island");
}

TEST_CASE("The newer save layout is used where it exists", "[save_sync]") {
    TempDir dir;
    const Profile profile{std::string(32, 'A'), "uuid"};
    REQUIRE(SaveDir(dir.path, Title, profile, Kind::Account) ==
            dir.path / "0000000000000000" / std::string(32, 'A') / TitleText);
    fs::create_directories(dir.path / "account" / "uuid" / TitleText / "0");
    REQUIRE(SaveDir(dir.path, Title, profile, Kind::Account) ==
            dir.path / "account" / "uuid" / TitleText / "0");
    REQUIRE(SaveDir(dir.path, Title, profile, Kind::Device) ==
            dir.path / "0000000000000000" / std::string(32, '0') / TitleText);
}

TEST_CASE("Both saves changed: the player chooses and the other is kept", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Machine phone{dir.path, dir.path / "drive", "Phone", 'B'};
    Write(pc.save / "a.dat", "v1");
    REQUIRE(pc.Run(false, 1000).action == Action::Upload);
    REQUIRE(phone.Run(true, 1100).action == Action::Download);
    Write(pc.save / "a.dat", "pc");
    Write(phone.save / "a.dat", "phone");
    REQUIRE(phone.Run(false, 5000).action == Action::Upload);

    const auto asked = pc.Run(true, 1300);
    REQUIRE(asked.action == Action::Conflict);
    REQUIRE(asked.other_device == "Phone");
    REQUIRE(Read(pc.save / "a.dat") == "pc");

    // This PC's clock is behind the phone's: its upload still counts as the newer one.
    REQUIRE(pc.Run(true, 1300, Choice::KeepMine).action == Action::Upload);
    REQUIRE(ReadRemoteMeta(dir.path / "drive", TitleText)->updated_ms == 5001);
    REQUIRE(Read(pc.session.state_dir / "backups" / TitleText / "101300-Phone" /
                 pc.save.lexically_relative(pc.session.save_root) / "a.dat") == "phone");
    REQUIRE(phone.Run(true, 5100).action == Action::Download);
    REQUIRE(Read(phone.save / "a.dat") == "pc");
}

TEST_CASE("A half-synced shared save is not taken", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Machine phone{dir.path, dir.path / "drive", "Phone", 'B'};
    Write(pc.save / "a.dat", "whole");
    REQUIRE(pc.Run(false, 1000).action == Action::Upload);
    Write(dir.path / "drive" / TitleText / "save" / "a.dat", "part");

    Write(phone.save / "a.dat", "mine");
    const auto result = phone.Run(true, 1100, Choice::TakeTheirs);
    REQUIRE_FALSE(result.error.empty());
    REQUIRE(result.states.empty());
    REQUIRE(Read(phone.save / "a.dat") == "mine");
}

TEST_CASE("A shared folder that is not there is never made", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Write(pc.save / "a.dat", "mine");
    fs::remove_all(dir.path / "drive");
    REQUIRE_FALSE(pc.Run(false, 1000).error.empty());
    REQUIRE_FALSE(fs::exists(dir.path / "drive"));
    REQUIRE_FALSE(ReadLocalState(pc.session.state_dir, TitleText));
}

TEST_CASE("A save an interrupted sync moved away comes back", "[save_sync]") {
    TempDir dir;
    Machine pc{dir.path, dir.path / "drive", "PC", 'A'};
    Write(fs::path{pc.save.string() + ".arnix-old"} / "a.dat", "mine");
    REQUIRE(pc.Run(false, 1000).action == Action::Upload);
    REQUIRE(Read(pc.save / "a.dat") == "mine");
}

TEST_CASE("The sync state survives a restart", "[save_sync]") {
    TempDir dir;
    WriteLocalState(dir.path, TitleText, LocalState{"abc", 42});
    const auto state = ReadLocalState(dir.path, TitleText);
    REQUIRE(state);
    REQUIRE(state->synced_hash == "abc");
    REQUIRE(state->remote_updated_ms == 42);
    REQUIRE_FALSE(ReadLocalState(dir.path, "0100000000000001"));
}
