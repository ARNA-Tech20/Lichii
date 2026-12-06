// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "common/hardware_tier.h"

using Settings::HardwareInfo;
using Settings::SuggestHardwareTier;

namespace {

HardwareInfo Pc(int name_tier, bool integrated, u64 vram_gb, u32 threads, u64 ram_gb) {
    HardwareInfo info{};
    info.has_gpu = true;
    info.gpu_name_tier = name_tier;
    info.gpu_integrated = integrated;
    info.vram_mb = vram_gb * 1024;
    info.cpu_threads = threads;
    info.ram_mb = ram_gb * 1024;
    return info;
}

} // namespace

TEST_CASE("No GPU picks the low preset", "[hardware_tier]") {
    REQUIRE(SuggestHardwareTier(HardwareInfo{}) == 0);
}

TEST_CASE("Laptop with Intel UHD, 4 threads and 8 GB RAM is low", "[hardware_tier]") {
    // i3-10110U with Intel UHD Graphics: integrated, shares system memory.
    REQUIRE(SuggestHardwareTier(Pc(0, true, 0, 4, 8)) == 0);
}

TEST_CASE("Strong integrated chips keep the tier their name gives", "[hardware_tier]") {
    // Apple M series: integrated, but the name list rates it mid.
    REQUIRE(SuggestHardwareTier(Pc(1, true, 0, 8, 16)) == 1);
}

TEST_CASE("Integrated graphics never get the high preset", "[hardware_tier]") {
    // Radeon 890M (Ryzen AI 9 HX 370, OneXPlayer): rated high by name and FSR 4, 12 threads,
    // 28 GB RAM, yet 2x stalls the emulator waiting on the GPU.
    REQUIRE(SuggestHardwareTier(Pc(2, true, 0, 24, 28)) == 1);
}

TEST_CASE("Mid-range desktop stays mid", "[hardware_tier]") {
    REQUIRE(SuggestHardwareTier(Pc(1, false, 6, 12, 16)) == 1);
}

TEST_CASE("High-end desktop is high", "[hardware_tier]") {
    REQUIRE(SuggestHardwareTier(Pc(2, false, 12, 16, 32)) == 2);
}

TEST_CASE("Unknown dedicated GPU with 8 GB VRAM is at least mid", "[hardware_tier]") {
    REQUIRE(SuggestHardwareTier(Pc(0, false, 8, 12, 16)) == 1);
    REQUIRE(SuggestHardwareTier(Pc(0, false, 2, 12, 16)) == 0);
}

TEST_CASE("Low VRAM, few threads or little RAM cap the high preset", "[hardware_tier]") {
    REQUIRE(SuggestHardwareTier(Pc(2, false, 3, 16, 32)) == 1);
    REQUIRE(SuggestHardwareTier(Pc(2, false, 12, 4, 32)) == 1);
    REQUIRE(SuggestHardwareTier(Pc(2, false, 12, 16, 8)) == 1);
}

TEST_CASE("Unknown CPU and RAM do not cap the tier", "[hardware_tier]") {
    REQUIRE(SuggestHardwareTier(Pc(2, false, 12, 0, 0)) == 2);
}

TEST_CASE("The hardware signature ignores small RAM differences", "[hardware_tier]") {
    auto a = Pc(0, true, 0, 4, 8);
    auto b = a;
    b.ram_mb -= 200; // Windows reports a little less than installed memory
    REQUIRE(Settings::HardwareSignature("Intel UHD", a) ==
            Settings::HardwareSignature("Intel UHD", b));
    REQUIRE(Settings::HardwareSignature("Intel UHD", a) !=
            Settings::HardwareSignature("RTX 3060", a));
}

TEST_CASE("Low-RAM mode is for computers under 12 GB", "[hardware_tier]") {
    REQUIRE(Settings::IsLowRamComputer(8025));
    REQUIRE_FALSE(Settings::IsLowRamComputer(16 * 1024));
    REQUIRE_FALSE(Settings::IsLowRamComputer(0));
}
