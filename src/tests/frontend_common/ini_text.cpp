// SPDX-License-Identifier: GPL-3.0-or-later

#include <string>

#include <SimpleIni.h>
#include <catch2/catch_test_macros.hpp>

#include "frontend_common/ini_text.h"

using namespace FrontendCommon;

namespace {

/// What a value is after it was stored as Config does it and the program was started again
std::string StoreAndLoad(const std::string& value) {
    CSimpleIniA ini;
    ini.SetUnicode(true);
    ini.SetSpaces(false);
    ini.SetValue("UI", "arnix_value", value.c_str());
    ini.SetValue("UI", "after", "kept");
    std::string file;
    ini.Save(file);
    CSimpleIniA again;
    again.SetUnicode(true);
    again.SetSpaces(false);
    again.LoadData(file);
    CHECK(std::string{again.GetValue("UI", "after", "")} == "kept");
    return again.GetValue("UI", "arnix_value", "");
}

} // namespace

TEST_CASE("Any text survives the settings file", "[ini_text]") {
    for (const std::string text :
         {"", "off", "G:/My Drive/Arnix Sync", "//server/share/a.nsp|5|6\nC:/b.nsp|7|8",
          "updated=5\ncolour=0.10 1.00 1.00 1.00\nt_colour=5\n", "C:\\folder\\", "100% \"quoted\"",
          "%0A is not a line break", "///", "Pokémon\r\n"}) {
        CAPTURE(text);
        CHECK(IniText::Decode(IniText::Encode(text)) == text);
        CHECK(IniText::Decode(StoreAndLoad(IniText::Encode(text))) == text);
    }
    CHECK(IniText::Encode("G:/My Drive/a.nsp") == "G:/My Drive/a.nsp");
}

TEST_CASE("Values stored before they were encoded are read as they were", "[ini_text]") {
    for (const std::string text : {"C:/50% off/games", "100%", "a=b;c|d", "//server/share"}) {
        CHECK(IniText::Decode(text) == text);
    }
}
