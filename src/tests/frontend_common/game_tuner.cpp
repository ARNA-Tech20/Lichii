// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "frontend_common/game_tuner.h"

using namespace FrontendCommon::GameTuner;

namespace {

constexpr int Half = 1;
constexpr int Res3_4X = 2;
constexpr int Res1X = 3;
constexpr int Res3_2X = 5;
constexpr int Res2X = 6;
constexpr Limits Pc{.ceiling = Res2X, .floor = Res3_4X};

/// `slow` of the samples at slow_fps, the rest at fast_fps.
Session Played(u32 samples, u32 slow, double slow_fps = 45, double fast_fps = 60) {
    Session session;
    for (u32 i = 0; i < samples; ++i) {
        session.Add(i < slow ? slow_fps : fast_fps);
    }
    return session;
}

} // Anonymous namespace

TEST_CASE("Tuner state survives a round trip and rejects junk", "[game_tuner]") {
    const State state{Res3_4X, Res1X, 41.5, 0.25, 3, 10, true};
    CHECK(Parse(Serialize(state)) == state);
    CHECK(Parse("junk") == State{});
    CHECK(Parse("") == State{});
    CHECK(Parse("2 1 0 57.5000") == State{}); // Builds 32 and 33
    CHECK(Parse("v2 99 -1 0 0 0 0 0") == State{});
    CHECK(Parse("v2 2 -1 nan 0 0 0 0") == State{});
}

TEST_CASE("Resolution steps skip the odd sizes", "[game_tuner]") {
    CHECK(StepResolution(Res2X, -1) == Res3_2X);
    CHECK(StepResolution(Res1X, -1) == Res3_4X);
    CHECK(StepResolution(Half, -1) == Half);
    CHECK(StepResolution(4, -1) == Res1X); // 1.25x
    CHECK(StepResolution(4, +1) == Res3_2X);
}

TEST_CASE("A game that often runs slow gets a lower resolution that stays when it helps",
          "[game_tuner]") {
    auto out = Update(State{}, Played(300, 90), Res2X, Pc);
    CHECK(out.next.resolution == Res3_2X);
    CHECK(out.next.from == Res2X);
    CHECK_FALSE(out.note.empty());

    out = Update(out.next, Played(300, 20), Res3_2X, Pc);
    CHECK(out.next.resolution == Res3_2X);
    CHECK(out.next.from == -1);
    CHECK(out.note.empty());
}

TEST_CASE("A game far under its target drops as far as it needs in one go", "[game_tuner]") {
    // 9 FPS in a 30 FPS game: 1.5x would give 16, 1x about 36
    auto out = Update(State{}, Played(300, 300, 9), Res2X, Pc);
    CHECK(out.change == Change::Lower);
    CHECK(out.next.resolution == Res1X);
    CHECK(out.next.from == Res2X);
    // Faster at 1x: it stays
    out = Update(out.next, Played(300, 10, 25, 30), Res1X, Pc);
    CHECK(out.next.resolution == Res1X);
    CHECK(out.next.from == -1);

    // No faster at 1x: all the way back to where it came from
    out = Update(State{}, Played(300, 300, 9), Res2X, Pc);
    out = Update(out.next, Played(300, 300, 9), Res1X, Pc);
    CHECK(out.change == Change::Back);
    CHECK(out.next.resolution == -1);

    CHECK(DropResolution(Res2X, 9, 30, Res3_4X) == Res1X);
    CHECK(DropResolution(Res2X, 25, 30, Res3_4X) == Res3_2X); // Nearly there: one step
    CHECK(DropResolution(Res2X, 1, 30, Res3_4X) == Res3_4X);  // Never under the floor
    CHECK(DropResolution(Res2X, 1, 30, Half) == Half);
    CHECK(DropResolution(8, 5, 30, Res3_4X) == Res3_2X); // 4x: 3x and 2x give 9 and 20
    CHECK(DropResolution(Res3_4X, 9, 30, Res3_4X) == Res3_4X);
}

TEST_CASE("A lower resolution that is no faster is undone", "[game_tuner]") {
    // The CPU limits this game: 45 FPS at any resolution.
    auto out = Update(State{}, Played(300, 200), Res2X, Pc);
    REQUIRE(out.next.resolution == Res3_2X);
    out = Update(out.next, Played(300, 200), Res3_2X, Pc);
    CHECK(out.next.resolution == -1); // The player's own 2x again
    CHECK_FALSE(out.note.empty());
    // And it doesn't try again the next time
    const auto later = Update(out.next, Played(300, 200), Res2X, Pc);
    CHECK(later.next.resolution == -1);
    CHECK(later.note.empty());
}

TEST_CASE("The tuner never blurs the picture below its floor", "[game_tuner]") {
    CHECK(Update(State{Res3_4X}, Played(300, 200), Res3_4X, Pc).next.resolution == Res3_4X);
    CHECK(Update(State{Res3_4X}, Played(300, 200), Res3_4X, {Res2X, Half}).next.resolution == Half);
    // A player who chose less than the floor keeps it
    CHECK(Update(State{}, Played(300, 200), Half, {Half, Res3_4X}).next.resolution == -1);
}

TEST_CASE("Room to spare steps back up, never above the player's choice", "[game_tuner]") {
    auto out = Update(State{Res3_4X}, Played(300, 0), Res3_4X, Pc);
    CHECK(out.next.resolution == Res1X);
    out = Update(State{Res3_2X}, Played(300, 0), Res3_2X, Pc);
    CHECK(out.next.resolution == -1);
    CHECK(Update(State{}, Played(300, 0), Res2X, Pc).next.resolution == -1);
}

TEST_CASE("A step up that is too much goes back and stays", "[game_tuner]") {
    auto out = Update(State{Res1X}, Played(300, 0), Res1X, Pc);
    REQUIRE(out.next.resolution == Res3_2X);
    out = Update(out.next, Played(300, 100), Res3_2X, Pc);
    CHECK(out.next.resolution == Res1X);
    for (int session = 0; session < 5; ++session) {
        out = Update(out.next, Played(300, 0), Res1X, Pc);
        CHECK(out.next.resolution == Res1X);
    }
}

TEST_CASE("Parts a game caps at 30 itself are not slow", "[game_tuner]") {
    CHECK(Update(State{Res3_4X}, Played(300, 0, 0, 30), Res3_4X, Pc).next.resolution == Res1X);
    // Menus at 60, gameplay locked at 30
    const auto menus = Update(State{}, Played(300, 200, 30.0), Res2X, Pc);
    CHECK(menus.next.resolution == -1);
    CHECK(menus.note.empty());
    // Falling to anything in between still counts
    CHECK(Update(State{}, Played(300, 200, 38.0), Res2X, Pc).next.resolution == Res3_2X);
}

TEST_CASE("Short sessions change nothing", "[game_tuner]") {
    const State state{Res1X};
    CHECK(Update(state, Played(30, 30), Res1X, Pc).next == state);
}
