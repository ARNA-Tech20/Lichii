// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstdio>

#include "frontend_common/game_tuner.h"

namespace FrontendCommon::GameTuner {

namespace {

template <typename... Args>
std::string Format(const char* pattern, Args... args) {
    char buffer[160];
    std::snprintf(buffer, sizeof(buffer), pattern, args...);
    return buffer;
}

// Settings::ResolutionSetup: Res1_2X 1, Res3_4X 2, Res1X 3, Res3_2X 5, Res2X 6, Res3X 7.
constexpr std::array<int, 6> Steps{1, 2, 3, 5, 6, 7};
constexpr u32 MinSamples = 120;    // A minute of play on the PC, two on Android
constexpr double StepDownAt = 0.15; // Under target for over 15% of the time: step down
constexpr double StepUpAt = 0.02;   // For under 2%: room to step back up
// A step down stays when it gave 4% more FPS or cut the slow time by a third.
constexpr double FpsGain = 1.04;
constexpr double SlowGain = 0.67;
constexpr int HoldSessions = 10;
// A drop of several steps stops where the game should reach this share of its target.
constexpr double CloseEnough = 0.9;

/// Settings::ResolutionSetup as a factor on each side of the picture
double Scale(int resolution) {
    constexpr std::array<double, 8> scales{0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0};
    return resolution < static_cast<int>(scales.size())
               ? scales[static_cast<size_t>(std::max(resolution, 0))]
               : resolution - 4.0; // Res4X 8, Res5X 9...
}

} // Anonymous namespace

const char* ResolutionName(int resolution) {
    switch (resolution) {
    case 1:
        return "0.5x";
    case 2:
        return "0.75x";
    case 3:
        return "1x";
    case 5:
        return "1.5x";
    case 6:
        return "2x";
    case 7:
        return "3x";
    default:
        return "custom";
    }
}

void Session::Add(double fps) {
    ++samples;
    fps_sum += fps;
    below_28 += fps < 28 ? 1 : 0;
    below_55 += fps < 55 ? 1 : 0;
    at_30 += fps >= 29 && fps <= 31 ? 1 : 0;
    from_50 += fps >= 50 ? 1 : 0;
}

double Session::AverageFps() const {
    return samples == 0 ? 0.0 : fps_sum / samples;
}

int Session::Target() const {
    return from_50 * 4 >= samples ? 60 : 30;
}

double Session::SlowShare() const {
    if (samples == 0) {
        return 0.0;
    }
    if (Target() == 30) {
        return static_cast<double>(below_28) / samples;
    }
    // A frame rate that falls passes through 30; one that is capped stays there.
    const u32 capped = at_30 * 4 >= samples ? at_30 : 0;
    return static_cast<double>(below_55 - capped) / samples;
}

std::string Serialize(const State& state) {
    return Format("v2 %d %d %.2f %.4f %d %d %d", state.resolution, state.from, state.from_fps,
                  state.from_slow, state.hold_down, state.hold_up, state.raised ? 1 : 0);
}

State Parse(const std::string& text) {
    State state;
    int raised = 0;
    if (std::sscanf(text.c_str(), "v2 %d %d %lf %lf %d %d %d", &state.resolution, &state.from,
                    &state.from_fps, &state.from_slow, &state.hold_down, &state.hold_up,
                    &raised) != 7) {
        return {};
    }
    state.raised = raised == 1;
    const auto resolution_ok = [](int value) { return value >= -1 && value <= 12; };
    const auto hold_ok = [](int value) { return value >= 0 && value <= HoldSessions; };
    if (!resolution_ok(state.resolution) || !resolution_ok(state.from) ||
        !(state.from_fps >= 0 && state.from_fps < 1000) ||
        !(state.from_slow >= 0 && state.from_slow <= 1) || !hold_ok(state.hold_down) ||
        !hold_ok(state.hold_up)) {
        return {};
    }
    return state;
}

int StepResolution(int resolution, int direction) {
    const auto it = std::ranges::lower_bound(Steps, resolution);
    int index = static_cast<int>(it - Steps.begin());
    if (it == Steps.end() || *it != resolution) {
        // Between steps (1.25x...): stepping down lands on the step below, up on the one above.
        index = direction < 0 ? index - 1 : index;
    } else {
        index += direction;
    }
    index = std::clamp(index, 0, static_cast<int>(Steps.size()) - 1);
    return Steps[static_cast<size_t>(index)];
}

int DropResolution(int resolution, double fps, int target, int floor) {
    int next = std::max(StepResolution(resolution, -1), floor);
    while (next > floor) {
        const double sides = Scale(resolution) / Scale(next);
        if (fps * sides * sides >= target * CloseEnough) {
            break;
        }
        next = std::max(StepResolution(next, -1), floor);
    }
    return next;
}

Outcome Update(const State& state, const Session& session, int current, const Limits& limits) {
    Outcome out{.next = state};
    if (session.samples < MinSamples) {
        return out;
    }
    const double fps = session.AverageFps();
    const double slow = session.SlowShare();
    State& next = out.next;
    next.hold_down = std::max(0, next.hold_down - 1);
    next.hold_up = std::max(0, next.hold_up - 1);
    const auto move_to = [&](int resolution) {
        next.resolution = resolution >= limits.ceiling ? -1 : resolution;
    };

    // Did the last step down pay for itself?
    if (state.from > current) {
        next.from = -1;
        const bool helped = fps > state.from_fps * FpsGain || slow < state.from_slow * SlowGain;
        if (!helped) {
            const int back = std::min(state.from, limits.ceiling);
            move_to(back);
            next.hold_down = HoldSessions;
            next.raised = false;
            out.change = Change::Back;
            out.resolution = back;
            out.note = Format("resolution %s -> %s, since %s was no faster (%.0f vs %.0f FPS)",
                              ResolutionName(current), ResolutionName(back),
                              ResolutionName(current), fps, state.from_fps);
            return out;
        }
    } else {
        next.from = -1;
    }

    int target = current;
    if (slow > StepDownAt && next.hold_down == 0 && current > limits.floor) {
        if (state.raised) {
            // Up was one step too far: the resolution below it is known to be good.
            target = std::max(StepResolution(current, -1), limits.floor);
            next.hold_up = HoldSessions;
        } else {
            target = DropResolution(current, fps, session.Target(), limits.floor);
            next.from = current;
            next.from_fps = fps;
            next.from_slow = slow;
        }
        next.raised = false;
    } else if (slow < StepUpAt && next.hold_up == 0 && current < limits.ceiling) {
        target = std::min(StepResolution(current, +1), limits.ceiling);
        next.raised = true;
    } else if (slow <= StepDownAt) {
        next.raised = false; // This resolution holds
    }
    if (target != current) {
        move_to(target);
        out.change = target < current ? Change::Lower : Change::Higher;
        out.resolution = target;
        out.note = Format("resolution %s -> %s (%.0f%% of the time under %d FPS)",
                          ResolutionName(current), ResolutionName(target), slow * 100,
                          session.Target());
    }
    return out;
}

} // namespace FrontendCommon::GameTuner
