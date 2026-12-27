// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <string>
#include <string_view>
#include <utility>

/// Arnix: any text as a value in the settings file. A line break ends a value there, quotes are
/// dropped, and slashes are changed as if every value were a path.
namespace FrontendCommon::IniText {

namespace Detail {
inline constexpr std::array<std::pair<char, std::string_view>, 6> Codes{{
    {'%', "%25"},
    {'\n', "%0A"},
    {'\r', "%0D"},
    {'"', "%22"},
    {'\\', "%5C"},
    {'/', "%2F"},
}};
} // namespace Detail

[[nodiscard]] inline std::string Encode(std::string_view text) {
    std::string encoded;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        // One slash alone is safe, and paths stay readable.
        const bool plain = c == '/' && (i == 0 || text[i - 1] != '/');
        std::string_view code;
        for (const auto& [character, its_code] : Detail::Codes) {
            if (!plain && c == character) {
                code = its_code;
            }
        }
        if (code.empty()) {
            encoded += c;
        } else {
            encoded += code;
        }
    }
    return encoded;
}

/// Also reads what was stored before there was Encode.
[[nodiscard]] inline std::string Decode(std::string_view stored) {
    std::string text;
    for (std::size_t i = 0; i < stored.size(); ++i) {
        char c = stored[i];
        if (c == '%') {
            for (const auto& [character, code] : Detail::Codes) {
                if (stored.substr(i, code.size()) == code) {
                    c = character;
                    i += code.size() - 1;
                    break;
                }
            }
        }
        text += c;
    }
    return text;
}

} // namespace FrontendCommon::IniText
