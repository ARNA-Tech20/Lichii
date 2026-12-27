// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "frontend_common/shared_settings.h"

using namespace FrontendCommon::SharedSettings;

namespace {

/// A PC or phone, as they use the file
struct Device {
    std::string remembered;
    Values values;

    void Sync(std::string& file, u64 now) {
        const Settings mine = Update(Parse(remembered), values, now);
        const Settings merged = Merge(mine, Parse(file));
        values = Present(merged);
        if (merged != Parse(file)) {
            file = Write(merged, file);
        }
        remembered = Write(merged);
    }
};

} // namespace

TEST_CASE("Each shared setting travels by itself", "[shared_settings]") {
    std::string file;
    Device pc;
    Device phone;
    pc.values = {{"steamgriddb_key", "abc"}, {"colour", "0.10 1.00 1.00 1.00"}};
    pc.Sync(file, 1000);
    // The phone never had a key: it must take the PC's, not erase it.
    phone.values = {{"colour_0100152000022000", "0.00 1.20 1.00 1.00"}};
    phone.Sync(file, 2000);
    CHECK(phone.values.at("steamgriddb_key") == "abc");
    CHECK(phone.values.size() == 3);
    pc.Sync(file, 3000);
    CHECK(pc.values == phone.values);

    // Both change something before they see each other's file.
    pc.values["look_0100152000022000"] = "cartoon";
    phone.values["colour"] = "0.20 1.00 1.00 1.00";
    phone.Sync(file, 5000);
    pc.Sync(file, 6000);
    phone.Sync(file, 7000);
    CHECK(pc.values == phone.values);
    CHECK(pc.values.at("look_0100152000022000") == "cartoon");
    CHECK(pc.values.at("colour") == "0.20 1.00 1.00 1.00");

    // Taking a setting away travels too, and it doesn't come back from the other side.
    pc.values.erase("steamgriddb_key");
    pc.Sync(file, 8000);
    phone.Sync(file, 9000);
    CHECK_FALSE(phone.values.contains("steamgriddb_key"));
    pc.Sync(file, 10000);
    CHECK_FALSE(pc.values.contains("steamgriddb_key"));
    // Nothing new: the file stays as it is, so a cloud app has nothing to send.
    const std::string before = file;
    phone.Sync(file, 11000);
    CHECK(file == before);
}

TEST_CASE("The later change of the same setting wins on both sides", "[shared_settings]") {
    std::string file;
    Device pc;
    Device phone;
    pc.values = {{"colour", "a"}};
    pc.Sync(file, 1000);
    phone.Sync(file, 1100);
    pc.values["colour"] = "pc";
    phone.values["colour"] = "phone";
    // The phone changed it later but is seen first.
    const Settings from_pc = Update(Parse(pc.remembered), pc.values, 2000);
    const Settings from_phone = Update(Parse(phone.remembered), phone.values, 3000);
    CHECK(Present(Merge(from_pc, from_phone)).at("colour") == "phone");
    CHECK(Merge(from_pc, from_phone) == Merge(from_phone, from_pc));
    // At the very same moment both sides still agree.
    const Settings same_time = Update(Parse(phone.remembered), phone.values, 2000);
    CHECK(Merge(from_pc, same_time) == Merge(same_time, from_pc));
    // A clock that runs behind: a change after seeing the other one is the later one.
    pc.Sync(file, 9000);
    phone.Sync(file, 9100);
    phone.values["colour"] = "newest";
    phone.Sync(file, 10);
    pc.Sync(file, 9200);
    CHECK(pc.values.at("colour") == "newest");
}

TEST_CASE("Shared settings work with builds up to 59", "[shared_settings]") {
    // Such a build wrote this whole file, with one time.
    std::string file = "updated=5000\nsteamgriddb_key=old\ncolour=x\n";
    Device pc;
    pc.values = {{"colour", "y"}};
    pc.Sync(file, 100); // First start of this build: what it has is older than any dated change
    CHECK(pc.values.at("colour") == "x");
    CHECK(pc.values.at("steamgriddb_key") == "old");

    // It takes a file as a whole when "updated" is higher than the last one it saw.
    pc.values["colour"] = "z";
    pc.Sync(file, 200);
    CHECK(file.starts_with("updated=5001\n"));
    CHECK(file.find("\ncolour=z\n") != std::string::npos);

    // It writes the file again without the times. What it lacks is not taken away from others.
    file = "updated=7000\ncolour=w\n";
    pc.Sync(file, 8000);
    CHECK(pc.values.at("colour") == "w");
    CHECK(pc.values.at("steamgriddb_key") == "old");
    CHECK(file.find("\nsteamgriddb_key=old\n") != std::string::npos);
}

TEST_CASE("Settings of a later build are passed on", "[shared_settings]") {
    std::string file = "updated=5\nfuture=1\nt_future=5\n";
    Device pc;
    pc.Sync(file, 10);
    pc.values = {{"colour", "x"}}; // It doesn't keep the one it doesn't know.
    pc.Sync(file, 20);
    CHECK(file.find("\nfuture=1\n") != std::string::npos);
}

TEST_CASE("A damaged shared settings file is harmless", "[shared_settings]") {
    CHECK(Parse("").empty());
    CHECK(Parse("\n=\n=x\nnothing\r\n").empty());
    const Settings settings = Parse("updated=abc\r\ncolour = 1 2 3 \r\nt_look=9\r\n");
    CHECK(settings.at("colour").value == "1 2 3");
    CHECK(settings.at("colour").changed_ms == 0);
    CHECK_FALSE(settings.at("look").value);
    CHECK(Parse(Write(settings)) == settings);
}
