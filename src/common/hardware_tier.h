// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include "common/common_types.h"

namespace Settings {

/// What Arnix knows about the computer when it picks a graphics preset for it.
struct HardwareInfo {
    bool has_gpu = false;      ///< False when no Vulkan device could be read
    int gpu_name_tier = 0;     ///< Tier the GPU's name suggests: 0 low, 1 mid, 2 high
    bool gpu_integrated = false;
    u64 vram_mb = 0;           ///< Largest device-local heap, 0 when unknown
    u32 cpu_threads = 0;       ///< 0 when unknown
    u64 ram_mb = 0;            ///< 0 when unknown
};

/// The graphics preset tier for this computer: 0 low-end, 1 mid-range, 2 high-end.
/// Starts from the GPU's name, then lets the GPU type, VRAM, CPU and RAM raise or cap it.
[[nodiscard]] int SuggestHardwareTier(const HardwareInfo& info);

/// Arnix: computers with less than 12 GiB of RAM keep texture caches small (low-RAM mode).
[[nodiscard]] constexpr bool IsLowRamComputer(u64 ram_mb) {
    return ram_mb != 0 && ram_mb < 12 * 1024;
}

/// A short text that changes when the computer does, so Arnix notices it moved to a new PC.
[[nodiscard]] std::string HardwareSignature(const std::string& gpu_name, const HardwareInfo& info);

} // namespace Settings
