// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix's part of spotlight/settings_page.h, apart from it so that the page builds without the
// emulator (as its tests do).

#include <thread>

#include "common/hardware_tier.h"
#include "common/memory_detect.h"
#include "lichii/spotlight/settings_page.h"
#include "qt_common/util/vk.h"

namespace Spotlight {

Settings::HardwareInfo DetectHardware(const VkDeviceInfo::Record* device) {
    Settings::HardwareInfo info{};
    info.cpu_threads = std::thread::hardware_concurrency();
    info.ram_mb = Common::GetMemInfo().TotalPhysicalMemory >> 20;
    if (device != nullptr) {
        info.has_gpu = true;
        info.gpu_name_tier =
            SuggestedPresetTier(QString::fromStdString(device->name), device->fsr4_capable);
        info.gpu_integrated = device->integrated;
        info.vram_mb = device->vram_mb;
    }
    return info;
}

// Arnix: Auto weighs the GPU type, VRAM, CPU threads and RAM, not only the GPU's name.
int SuggestedPresetTier(const VkDeviceInfo::Record* device) {
    return Settings::SuggestHardwareTier(DetectHardware(device));
}

} // namespace Spotlight
