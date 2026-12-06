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
constexpr u32 MinSamples = 120;      // A minute of play
constexpr double SlowShare = 0.15;   // Over 15% of the time under target: step down
constexpr double RoomShare = 0.02;   // Under 2%: room to step back up
constexpr double RenderGain = 1.03;  // The render thread must be 3% faster to stay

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

} // Anonymous namespace

void Session::Add(double fps) {
    ++samples;
    fps_sum += fps;
    below_28 += fps < 28 ? 1 : 0;
    below_55 += fps < 55 ? 1 : 0;
    from_50 += fps >= 50 ? 1 : 0;
}

std::string Serialize(const State& state) {
    return Format("%d %d %d %.4f", state.resolution, state.render_thread,
                  state.render_trial ? 1 : 0, state.base_speed);
}

State Parse(const std::string& text) {
    State state;
    int resolution = 0, render = 0, trial = 0;
    double base = 0;
    if (std::sscanf(text.c_str(), "%d %d %d %lf", &resolution, &render, &trial, &base) == 4 &&
        resolution >= -1 && resolution <= 12 && render >= -1 && render <= 1 && base >= 0 &&
        base < 1000) {
        state = {resolution, render, trial == 1, base};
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

Outcome Update(const State& state, const Session& session, int current, int ceiling,
               bool render_eligible) {
    Outcome out{state, {}};
    if (session.samples < MinSamples) {
        return out;
    }
    const double speed = session.fps_sum / session.samples;
    const bool targets_60 = session.from_50 * 4 >= session.samples;
    const double slow =
        static_cast<double>(targets_60 ? session.below_55 : session.below_28) / session.samples;

    // The render thread test takes two sessions at the same resolution, so the resolution
    // waits until it is decided.
    if (render_eligible && state.render_thread == -1) {
        if (!state.render_trial) {
            out.next.base_speed = speed;
            out.next.render_trial = true;
            out.note = "next session tries the render thread";
        } else {
            const bool keep = speed > state.base_speed * RenderGain;
            out.next.render_thread = keep ? 1 : 0;
            out.next.render_trial = false;
            out.note = Format("render thread %s (%.1f vs %.1f FPS)", keep ? "kept" : "left off",
                              speed, state.base_speed);
        }
        return out;
    }

    int next = current;
    if (slow > SlowShare) {
        next = StepResolution(current, -1);
    } else if (slow < RoomShare && current < ceiling) {
        next = std::min(StepResolution(current, +1), ceiling);
    }
    if (next != current) {
        out.next.resolution = next >= ceiling ? -1 : next;
        out.note = Format("resolution %s -> %s (%.0f%% of the time under %d FPS)",
                          ResolutionName(current), ResolutionName(next), slow * 100,
                          targets_60 ? 60 : 30);
    }
    return out;
}

} // namespace FrontendCommon::GameTuner
