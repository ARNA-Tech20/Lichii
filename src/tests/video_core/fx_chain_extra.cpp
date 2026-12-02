// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#ifdef HAS_RESHADE
#include "common/settings.h"
#include "video_core/post_processing/fx_chain.h"

namespace {

VideoCore::FxChainEntry Entry(const char* file, float value) {
    VideoCore::FxChainEntry entry;
    entry.file = file;
    entry.technique = file;
    entry.values["Amount"] = {value, 0, 0, 0};
    return entry;
}

} // Anonymous namespace

TEST_CASE("Arnix colour runs after the chain, also with effects off", "[fx]") {
    auto& chain = VideoCore::FxChain::Instance();
    const bool was_enabled = Settings::values.post_shader_enabled.GetValue();
    chain.SetEntries({Entry("Sharpen.fx", 0.5f)});

    Settings::values.post_shader_enabled.SetValue(true);
    chain.SetExtraEntries({Entry("ArnixColor.fx", 1.2f)});
    auto snapshot = chain.Snapshot();
    REQUIRE(snapshot.entries.size() == 2);
    CHECK(snapshot.entries[1].file == "ArnixColor.fx");
    CHECK(chain.SnapshotValues(0).at("Amount")[0] == 0.5f);
    CHECK(chain.SnapshotValues(1).at("Amount")[0] == 1.2f);
    CHECK(chain.Entries().size() == 1);

    Settings::values.post_shader_enabled.SetValue(false);
    snapshot = chain.Snapshot();
    REQUIRE(snapshot.entries.size() == 1);
    CHECK(snapshot.entries[0].file == "ArnixColor.fx");
    CHECK(chain.SnapshotValues(0).at("Amount")[0] == 1.2f);
    CHECK(chain.SnapshotValues(1).empty());

    // New values alone keep the effects built; another effect rebuilds them.
    const u64 generation = chain.Snapshot().generation;
    chain.SetExtraEntries({Entry("ArnixColor.fx", 0.8f)});
    CHECK(chain.Snapshot().generation == generation);
    CHECK(chain.SnapshotValues(0).at("Amount")[0] == 0.8f);
    chain.SetExtraEntries({});
    CHECK(chain.Snapshot().generation != generation);
    CHECK_FALSE(chain.HasExtraEntries());

    chain.SetEntries({});
    Settings::values.post_shader_enabled.SetValue(was_enabled);
}
#endif
