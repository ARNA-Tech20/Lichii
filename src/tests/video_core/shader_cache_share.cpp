// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/shader_cache_v2/cache_share.h"

namespace {

namespace fs = std::filesystem;
namespace V2 = VideoCommon::ShaderCacheV2;
using V2::RecordKind;
using Contents = std::map<std::pair<RecordKind, u64>, std::vector<u8>>;

struct TempDir {
    fs::path path = fs::temp_directory_path() /
                    ("arnix-shader-share-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TempDir() {
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void Add(const fs::path& file, RecordKind kind, u64 key, std::vector<u8> payload) {
    std::vector<u8> bytes;
    V2::EncodeRecord(bytes, kind, key, payload);
    REQUIRE(V2::AppendToLog(file, bytes) == V2::WriteResult::Written);
}

Contents Read(const fs::path& file) {
    const V2::LogFile log = V2::ReadLogFile(file);
    Contents contents;
    for (const auto& record : log.parsed.live) {
        contents[{record.kind, record.key}] = {record.payload.begin(), record.payload.end()};
    }
    return contents;
}

std::vector<char> Bytes(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

} // Anonymous namespace

TEST_CASE("Shared shader caches gain each other's records", "[arnix][shader_cache]") {
    const TempDir dir;
    const fs::path here = dir.path / "here.bin";
    const fs::path there = dir.path / "cloud" / "gpu" / "there.bin";
    Add(here, RecordKind::Program, 1, {1, 1});
    Add(here, RecordKind::Graphics, 2, {2});

    // The first upload makes the folder
    auto result = V2::AddMissingRecords(there, here);
    CHECK(result.status == V2::WriteResult::Written);
    CHECK(result.added == 2);
    CHECK(Read(there) == Read(here));

    // Both sides grew since: neither loses anything, however big the other is
    Add(there, RecordKind::Program, 3, std::vector<u8>(5000, 3));
    Add(here, RecordKind::Compute, 4, {4});
    CHECK(V2::AddMissingRecords(here, there).added == 1);
    CHECK(V2::AddMissingRecords(there, here).added == 1);
    CHECK(Read(here) == Read(there));
    CHECK(Read(here).size() == 4);
}

TEST_CASE("A shared shader cache keeps what each PC already has", "[arnix][shader_cache]") {
    const TempDir dir;
    const fs::path here = dir.path / "here.bin";
    const fs::path there = dir.path / "there.bin";
    Add(here, RecordKind::Program, 1, {1});
    Add(there, RecordKind::Program, 1, {9});
    Add(there, RecordKind::Migrated, 7, {7});

    const auto before = Bytes(here);
    CHECK(V2::AddMissingRecords(here, there).added == 0);
    CHECK(Bytes(here) == before); // Not even rewritten
}

TEST_CASE("Unusable shared shader caches are left out", "[arnix][shader_cache]") {
    const TempDir dir;
    const fs::path here = dir.path / "here.bin";
    const fs::path there = dir.path / "there.bin";
    Add(here, RecordKind::Program, 1, {1});
    const auto before = Read(here);

    // Nothing there yet
    CHECK(V2::AddMissingRecords(here, there).added == 0);
    // Not a cache at all, such as a cloud client's placeholder
    std::ofstream(there, std::ios::binary) << std::string(200, 'x');
    CHECK(V2::AddMissingRecords(here, there).added == 0);
    // Cut short by an upload still in progress: the whole records count
    fs::remove(there);
    Add(there, RecordKind::Program, 2, std::vector<u8>(100, 2));
    Add(there, RecordKind::Program, 3, std::vector<u8>(100, 3));
    fs::resize_file(there, fs::file_size(there) - 40);
    CHECK(V2::AddMissingRecords(here, there).added == 1);
    CHECK(Read(here).size() == before.size() + 1);
}
