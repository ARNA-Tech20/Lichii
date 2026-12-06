// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "frontend_common/game_tuner.h"

using namespace FrontendCommon::GameTuner;

namespace {

// A 60 FPS game: `slow` of the samples at slow_fps, the rest at 60.
Session Played(u32 samples, u32 slow, double slow_fps = 45) {
    Session session;
    for (u32 i = 0; i < samples; ++i) {
        session.Add(i < slow ? slow_fps : 60.0);
    }
    return session;
}

constexpr int Res1X = 3;
constexpr int Res3_4X = 2;
constexpr int Res2X = 6;
constexpr int Res3_2X = 5;

} // Anonymous namespace

TEST_CASE("Tuner state survives a round trip and rejects junk", "[game_tuner]") {
    const State state{Res3_4X, 1, false, 57.5};
    CHECK(Parse(Serialize(state)) == state);
    CHECK(Parse("junk") == State{});
    CHECK(Parse("") == State{});
}

TEST_CASE("Resolution steps skip the odd sizes", "[game_tuner]") {
    CHECK(StepResolution(Res2X, -1) == Res3_2X);
    CHECK(StepResolution(Res1X, -1) == Res3_4X);
    CHECK(StepResolution(1, -1) == 1);
    CHECK(StepResolution(4, -1) == Res1X); // 1.25x
    CHECK(StepResolution(4, +1) == Res3_2X);
}

TEST_CASE("A game that keeps running slow gets a lower resolution", "[game_tuner]") {
    const auto out = Update(State{}, Played(300, 90), Res2X, Res2X, false);
    CHECK(out.next.resolution == Res3_2X);
    CHECK_FALSE(out.note.empty());
}

TEST_CASE("Room to spare steps back up, never above the player's choice", "[game_tuner]") {
    auto out = Update(State{Res3_4X}, Played(300, 0), Res3_4X, Res2X, false);
    CHECK(out.next.resolution == Res1X);
    out = Update(State{Res3_2X}, Played(300, 0), Res3_2X, Res2X, false);
    CHECK(out.next.resolution == -1); // Back to the player's own 2x
}

TEST_CASE("A 30 FPS game is judged against 30", "[game_tuner]") {
    Session steady;
    for (int i = 0; i < 300; ++i) {
        steady.Add(30.0);
    }
    CHECK(Update(State{Res3_4X}, steady, Res3_4X, Res2X, false).next.resolution == Res1X);
}

TEST_CASE("Short sessions change nothing", "[game_tuner]") {
    const State state{Res1X, 0, false, 0.0};
    CHECK(Update(state, Played(30, 30), Res1X, Res2X, true).next == state);
}

TEST_CASE("The render thread is kept only when it is clearly faster", "[game_tuner]") {
    auto out = Update(State{}, Played(300, 60, 40), Res1X, Res1X, true); // 56 FPS average
    CHECK(out.next.render_trial);
    CHECK(out.next.resolution == -1); // Resolution waits for the test
    const State trial = out.next;

    out = Update(trial, Played(300, 10, 40), Res1X, Res1X, true);
    CHECK(out.next.render_thread == 1);
    CHECK_FALSE(out.next.render_trial);

    out = Update(trial, Played(300, 55, 40), Res1X, Res1X, true);
    CHECK(out.next.render_thread == 0);
}
