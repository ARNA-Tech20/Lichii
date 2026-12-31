// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix: per game resolution learned from play. A session that often ran under the game's own
// 30 or 60 FPS makes the next one run lower: a step, or as many as it takes when the game ran far
// under it. The drop has to pay for itself: when the next session is no faster, the CPU was the
// limit, and the game goes back to the sharper picture. With room to spare it climbs back up to
// the player's own choice and never above it.

#pragma once

#include <string>

#include "common/common_types.h"

namespace FrontendCommon::GameTuner {

struct State {
    int resolution = -1;    ///< Settings::ResolutionSetup as an int; -1 keeps the player's
    int from = -1;          ///< The resolution before a step down that is still to be judged
    double from_fps = 0.0;  ///< Average FPS at `from`
    double from_slow = 0.0; ///< Share of the time under target at `from`
    int hold_down = 0;      ///< Sessions before another step down may be tried
    int hold_up = 0;        ///< Sessions before another step up may be tried
    bool raised = false;    ///< The last change was a step up

    bool operator==(const State&) const = default;
};

/// FPS samples while the game ran unpaused at normal speed with no shaders building.
struct Session {
    u32 samples = 0;
    u32 below_28 = 0; ///< Under a 30 FPS target
    u32 below_55 = 0; ///< Under a 60 FPS target
    u32 at_30 = 0;    ///< Held at 30: a part of the game that is capped there
    u32 from_50 = 0;  ///< At 50 FPS or more
    double fps_sum = 0;

    void Add(double fps);
    [[nodiscard]] double AverageFps() const;
    /// 60 when a quarter of the session reached 50 FPS, else 30.
    [[nodiscard]] int Target() const;
    /// The share of the time under the target. In a 60 FPS game, parts it caps at 30 itself
    /// (menus at 60, gameplay at 30, or the reverse) are not slow.
    [[nodiscard]] double SlowShare() const;
};

std::string Serialize(const State& state);
/// Unknown, malformed or older text gives a fresh State.
State Parse(const std::string& text);

/// The resolution one step lower or higher among 0.5x, 0.75x, 1x, 1.5x, 2x, 3x.
int StepResolution(int resolution, int direction);

/// The resolution for a game that averaged `fps` at `resolution`: the first step down that should
/// bring it near `target` FPS were the GPU's time to follow the pixels, and at least one step.
int DropResolution(int resolution, double fps, int target, int floor);

struct Limits {
    int ceiling; ///< The player's own choice
    int floor;   ///< The lowest the tuner goes by itself
};

enum class Change {
    None,
    Lower,  ///< The game often ran slow
    Higher, ///< There was room to spare
    Back,   ///< The step down had not made it faster
};

struct Outcome {
    State next;
    std::string note{}; ///< What changed, for the log; empty when nothing did
    Change change = Change::None;
    int resolution = -1; ///< The resolution of the next session when it changed
};

/// "0.75x" and so on
const char* ResolutionName(int resolution);

/// The state after a session that ran at `current`.
Outcome Update(const State& state, const Session& session, int current, const Limits& limits);

} // namespace FrontendCommon::GameTuner
