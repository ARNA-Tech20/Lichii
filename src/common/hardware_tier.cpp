// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>

#include <fmt/format.h>

#include "common/hardware_tier.h"

namespace Settings {

namespace {

constexpr u64 MiB_per_GiB = 1024;

} // namespace

int SuggestHardwareTier(const HardwareInfo& info) {
    if (!info.has_gpu) {
        return 0;
    }
    int tier = std::clamp(info.gpu_name_tier, 0, 2);

    // A dedicated GPU the name list does not know yet, but with plenty of VRAM, is at least mid.
    if (!info.gpu_integrated && tier == 0 && info.vram_mb >= 8 * MiB_per_GiB) {
        tier = 1;
    }
    // A dedicated GPU with little VRAM cannot hold 2x textures.
    if (!info.gpu_integrated && info.vram_mb != 0 && info.vram_mb < 4 * MiB_per_GiB) {
        tier = std::min(tier, 1);
    }
    // Integrated graphics share system memory and bandwidth: stay low unless the name says the
    // chip is strong (for example Apple M series).
    if (info.gpu_integrated && info.gpu_name_tier < 1) {
        tier = 0;
    }
    // Even the strongest integrated graphics (Radeon 890M in handhelds such as OneXPlayer) stall
    // at 2x: the GPU shares memory bandwidth with the CPU, so they stay at mid (1x).
    if (info.gpu_integrated) {
        tier = std::min(tier, 1);
    }
    // Few CPU threads or little RAM keep the computer away from the high preset.
    if ((info.cpu_threads != 0 && info.cpu_threads < 6) ||
        (info.ram_mb != 0 && info.ram_mb < 12 * MiB_per_GiB)) {
        tier = std::min(tier, 1);
    }
    return tier;
}

std::string HardwareSignature(const std::string& gpu_name, const HardwareInfo& info) {
    // RAM is rounded to whole GiB so small reporting differences do not count as a new PC.
    // The trailing rule number makes Auto pick again for this computer when the tier rules change
    // (r2: integrated graphics capped at mid).
    return fmt::format("{}|{}|{}|{}|r2", gpu_name, info.cpu_threads,
                       (info.ram_mb + MiB_per_GiB / 2) / MiB_per_GiB, info.vram_mb / MiB_per_GiB);
}

} // namespace Settings
