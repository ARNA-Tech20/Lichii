// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix: per game tuning learned from play. Each session's frame rate decides the next
// session's resolution (lower when the game keeps running slow, back up to the player's own
// choice when there is room), and on CPUs with 8+ threads one session without and one with the
// experimental render thread decide whether the game keeps it.

#pragma once

#include <string>

#include "common/common_types.h"

namespace FrontendCommon::GameTuner {

struct State {
    int resolution = -1;     ///< Settings::ResolutionSetup as an int; -1 keeps the player's
    int render_thread = -1;  ///< -1 not tried yet, 0 off, 1 on
    bool render_trial = false; ///< The next session runs with the render thread to compare
    double base_speed = 0.0; ///< Average FPS of the session without it

    bool operator==(const State&) const = default;
};

/// FPS samples from the status bar (twice a second) while the game ran unpaused at normal speed
/// with no shaders building. The game's target (30 or 60) is read from the samples.
struct Session {
    u32 samples = 0;
    u32 below_28 = 0;  ///< Under a 30 FPS target
    u32 below_55 = 0;  ///< Under a 60 FPS target
    u32 from_50 = 0;   ///< At 50 FPS or more: the game targets 60 when a quarter are
    double fps_sum = 0;

    void Add(double fps);
};

std::string Serialize(const State& state);
/// Unknown or malformed text gives a fresh State.
State Parse(const std::string& text);

/// The resolution one step lower or higher among 0.5x, 0.75x, 1x, 1.5x, 2x, 3x.
int StepResolution(int resolution, int direction);

struct Outcome {
    State next;
    std::string note; ///< What changed, empty when nothing did
};

/// The state after a session. current is the resolution the session ran at, ceiling the
/// player's own choice (the tuner never goes above it). render_eligible: the player left the
/// render thread off and global, and the CPU has the threads for it.
Outcome Update(const State& state, const Session& session, int current, int ceiling,
               bool render_eligible);

} // namespace FrontendCommon::GameTuner
