// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <charconv>

#include "frontend_common/shared_settings.h"

namespace FrontendCommon::SharedSettings {

namespace {

constexpr std::string_view TimePrefix = "t_";
constexpr std::string_view Updated = "updated";

std::string_view Trim(std::string_view text) {
    constexpr std::string_view space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(space) - first + 1);
}

u64 Number(std::string_view text) {
    u64 number = 0;
    std::from_chars(text.data(), text.data() + text.size(), number);
    return number;
}

std::map<std::string, std::string> Lines(std::string_view text) {
    std::map<std::string, std::string> lines;
    while (!text.empty()) {
        const auto end = text.find('\n');
        const std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (const auto at = line.find('='); at != std::string_view::npos && at != 0) {
            lines[std::string{Trim(line.substr(0, at))}] = Trim(line.substr(at + 1));
        }
    }
    return lines;
}

u64 UpdatedOf(const std::map<std::string, std::string>& lines) {
    const auto it = lines.find(std::string{Updated});
    return it == lines.end() ? 0 : Number(it->second);
}

} // namespace

Settings Parse(std::string_view text) {
    const auto lines = Lines(text);
    const u64 updated = UpdatedOf(lines);
    Settings settings;
    for (const auto& [key, value] : lines) {
        if (key == Updated) {
            continue;
        }
        if (key.starts_with(TimePrefix)) {
            settings[key.substr(TimePrefix.size())].changed_ms = Number(value);
            continue;
        }
        Setting& setting = settings[key];
        setting.value = value;
        if (!lines.contains(std::string{TimePrefix} + key)) {
            setting.changed_ms = updated;
        }
    }
    return settings;
}

std::string Write(const Settings& settings, std::string_view previous) {
    const u64 before = UpdatedOf(Lines(previous));
    u64 updated = before == 0 ? 0 : before + 1;
    for (const auto& [key, setting] : settings) {
        updated = std::max(updated, setting.changed_ms);
    }
    std::string text = std::string{Updated} + "=" + std::to_string(updated) + "\n";
    for (const auto& [key, setting] : settings) {
        if (setting.value) {
            text += key + "=" + *setting.value + "\n";
        }
        text += std::string{TimePrefix} + key + "=" + std::to_string(setting.changed_ms) + "\n";
    }
    return text;
}

bool IsKnown(std::string_view key) {
    return key == "steamgriddb_key" || key == "colour" || key.starts_with("colour_") ||
           key.starts_with("look_");
}

Settings Update(Settings remembered, const Values& current, u64 now_ms, u64 first_ms) {
    const u64 changed = remembered.empty() ? first_ms : now_ms;
    for (auto& [key, setting] : remembered) {
        if (setting.value && !current.contains(key) && IsKnown(key)) {
            setting = {std::nullopt, std::max(now_ms, setting.changed_ms + 1)};
        }
    }
    for (const auto& [key, value] : current) {
        Setting& setting = remembered[key];
        if (setting.value != value) {
            // Later than what it replaces, also when another device's clock was ahead
            const u64 before = setting.changed_ms;
            setting = {value, before == 0 ? changed : std::max(changed, before + 1)};
        }
    }
    return remembered;
}

Settings Merge(const Settings& mine, const Settings& shared) {
    Settings merged = mine;
    for (const auto& [key, theirs] : shared) {
        const auto [it, added] = merged.try_emplace(key, theirs);
        Setting& setting = it->second;
        if (added) {
            continue;
        }
        if (theirs.value == setting.value) {
            setting.changed_ms = std::max(setting.changed_ms, theirs.changed_ms);
        } else if (theirs.changed_ms > setting.changed_ms ||
                   (theirs.changed_ms == setting.changed_ms && theirs.value > setting.value)) {
            setting = theirs;
        }
    }
    return merged;
}

Values Present(const Settings& settings) {
    Values values;
    for (const auto& [key, setting] : settings) {
        if (setting.value) {
            values.emplace(key, *setting.value);
        }
    }
    return values;
}

} // namespace FrontendCommon::SharedSettings
