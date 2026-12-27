// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "common/common_types.h"

/// Arnix: the settings that are the same on the player's PCs and phone, kept in settings.txt in
/// the Save Sync folder: the SteamGridDB key, colours and looks. Each setting has a time of its
/// own, so a device that changes one doesn't undo what another device did to the rest, and one
/// that never had a setting doesn't erase it elsewhere.
///
/// The file has one "key=value" per line, a "t_<key>=<ms>" for each, also for a setting that was
/// taken away, and "updated=<ms>" for builds up to 59, which take or write the file as a whole.
namespace FrontendCommon::SharedSettings {

struct Setting {
    std::optional<std::string> value; ///< None when it was taken away
    u64 changed_ms{};

    bool operator==(const Setting&) const = default;
};

using Settings = std::map<std::string, Setting>;
/// What a device has right now
using Values = std::map<std::string, std::string>;

/// The settings of a file. What a build up to 59 wrote has the time of the whole file.
[[nodiscard]] Settings Parse(std::string_view text);

/// The file for the settings. `previous` is the one it replaces: "updated" always moves on, or
/// older builds would not look at it.
[[nodiscard]] std::string Write(const Settings& settings, std::string_view previous = {});

/// Whether this version knows the setting. Those of a later version are passed on as they are.
[[nodiscard]] bool IsKnown(std::string_view key);

/// What the device remembered (its last file), with what it has now: what differs changed at
/// `now_ms`. A device that remembers nothing has `first_ms` for all it has. `current` has every
/// known setting of the device.
[[nodiscard]] Settings Update(Settings remembered, const Values& current, u64 now_ms,
                              u64 first_ms = 1);

/// Both sides' settings, the later change of each. The same change on both sides gives the same
/// answer whichever side asks.
[[nodiscard]] Settings Merge(const Settings& mine, const Settings& shared);

[[nodiscard]] Values Present(const Settings& settings);

} // namespace FrontendCommon::SharedSettings
