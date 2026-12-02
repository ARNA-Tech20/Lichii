// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "common/common_types.h"

namespace FrontendCommon {

/// Arnix: one add-on folder written under <mods root>/<title id>/<name>.
struct ImportedMod {
    u64 title_id{};
    std::string name;
    /// False for cheats that should start switched off (only 60 FPS cheats start on).
    bool enabled{true};
};

struct ModImportResult {
    std::vector<ImportedMod> mods;
    /// Parts of the package that could not be placed, with the reason, for the summary.
    std::vector<std::string> skipped;
};

/// Arnix: installs a mod package that uses the Atmosphère layout or the emulator layout.
///
/// Understood layouts, anywhere inside `root`:
///  - Atmosphère / cheat databases: `contents/<TitleID>/...` or `titles/<TitleID>/...` with
///    exefs, romfs, romfs_ext, romfslite or cheats folders. Each cheat in a cheats/<BuildID>.txt
///    file becomes its own add-on so it can be switched on and off; only cheats named 60 FPS
///    start enabled, because a file often holds variants that must not run together.
///  - Atmosphère exefs patches: `exefs_patches/<name>/<BuildID>.ips` (needs `target_title`,
///    since these patches are keyed by build id only).
///  - Emulator mods: folders holding exefs, romfs, romfs_ext, romfslite or cheats. Their title
///    comes from `target_title` or from a `[0100...]` title id in `package_name`.
///
/// `target_title` 0 installs for every title found (only those `wanted` accepts, when given);
/// otherwise only that title is installed. Existing add-ons with the same name are replaced.
[[nodiscard]] ModImportResult ImportModPackage(const std::filesystem::path& root,
                                               const std::filesystem::path& mods_root,
                                               u64 target_title, const std::string& package_name,
                                               const std::function<bool(u64)>& wanted = {});

/// Writes each imported add-on's on/off state into Settings::values.disabled_addons.
void ApplyImportedAddonStates(const ModImportResult& result);

/// True when a dmnt cheat file holds a cheat named 60 FPS.
[[nodiscard]] bool HasSixtyFpsCheat(const std::string& cheat_file);

/// The `[0100...]`-style title id in a file name, or 0.
[[nodiscard]] u64 TitleIdFromName(const std::string& name);

} // namespace FrontendCommon
