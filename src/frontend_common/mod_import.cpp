// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

#include <fmt/format.h>

#include "common/logging.h"
#include "common/settings.h"
#include "frontend_common/mod_import.h"

namespace FrontendCommon {

namespace fs = std::filesystem;

namespace {

constexpr std::array<std::string_view, 4> LayerFolders{"exefs", "romfs", "romfs_ext",
                                                       "romfslite"};

std::string Lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool IsTitleId(const std::string& name) {
    return name.size() == 16 && std::ranges::all_of(name, [](unsigned char c) {
               return std::isxdigit(c) != 0;
           });
}

u64 ParseTitleId(const std::string& name) {
    return std::stoull(name, nullptr, 16);
}

/// Folder names must be valid on Windows and readable in the Add-ons list.
std::string SafeName(std::string name) {
    std::string out;
    for (const char c : name) {
        if (std::string_view{"<>:\"/\\|?*"}.find(c) != std::string_view::npos ||
            static_cast<unsigned char>(c) < 0x20) {
            out += ' ';
        } else {
            out += c;
        }
    }
    const auto first = out.find_first_not_of(" .");
    const auto last = out.find_last_not_of(" .");
    out = first == std::string::npos ? std::string{} : out.substr(first, last - first + 1);
    if (out.size() > 80) {
        out.resize(80);
    }
    return out.empty() ? std::string{"Mod"} : out;
}

bool CopyInto(const fs::path& from, const fs::path& to, ModImportResult& result) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) {
        result.skipped.push_back(fmt::format("{}: {}", from.filename().string(), ec.message()));
        return false;
    }
    return true;
}

void ReplaceDir(const fs::path& dir) {
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
}

void AddMod(ModImportResult& result, u64 title, const std::string& name, bool enabled) {
    const auto found = std::ranges::find_if(result.mods, [&](const ImportedMod& mod) {
        return mod.title_id == title && mod.name == name;
    });
    if (found == result.mods.end()) {
        result.mods.push_back({title, name, enabled});
    }
}

struct CheatSection {
    std::string name;
    std::string text; ///< Header line plus its opcode lines
};

/// Splits a dmnt cheat file into its master code ({...}) and its named cheats ([...]).
void SplitCheats(const std::string& data, std::string& master, std::vector<CheatSection>& cheats) {
    std::istringstream in(data);
    std::string line;
    std::string* current = nullptr;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line[start] == '{') {
            master = line + '\n';
            current = &master;
        } else if (start != std::string::npos && line[start] == '[') {
            const auto end = line.find(']', start);
            std::string name = line.substr(start + 1, end == std::string::npos
                                                          ? std::string::npos
                                                          : end - start - 1);
            cheats.push_back({name, line + '\n'});
            current = &cheats.back().text;
        } else if (current != nullptr) {
            *current += line + '\n';
        }
    }
}

bool IsSixtyFps(const std::string& cheat_name) {
    static const std::regex sixty{R"((^|[^0-9])60\s*-?\s*fps)", std::regex::icase};
    return std::regex_search(cheat_name, sixty);
}

/// <title>/cheats/<BuildID>.txt: one add-on per named cheat, keeping the master code in each.
void ImportCheats(const fs::path& cheats_dir, const fs::path& mods_root, u64 title,
                  ModImportResult& result) {
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> by_cheat;
    std::error_code ec;
    for (const auto& file : fs::directory_iterator(cheats_dir, ec)) {
        if (!file.is_regular_file() || Lower(file.path().extension().string()) != ".txt") {
            continue;
        }
        const std::string build_id = file.path().stem().string();
        if (Lower(build_id) == "toggles") {
            continue; // Atmosphère default on/off list, not a cheat file
        }
        std::ifstream in(file.path(), std::ios::binary);
        const std::string data{std::istreambuf_iterator<char>(in), {}};
        std::string master;
        std::vector<CheatSection> cheats;
        SplitCheats(data, master, cheats);
        for (const auto& cheat : cheats) {
            by_cheat[cheat.name].emplace_back(build_id, master + cheat.text);
        }
    }
    for (const auto& [cheat_name, files] : by_cheat) {
        const std::string mod_name = SafeName(fmt::format("Cheat - {}", cheat_name));
        const fs::path out_dir = mods_root / fmt::format("{:016X}", title) / mod_name / "cheats";
        ReplaceDir(out_dir);
        for (const auto& [build_id, text] : files) {
            std::ofstream(out_dir / (build_id + ".txt"), std::ios::binary) << text;
        }
        AddMod(result, title, mod_name, IsSixtyFps(cheat_name));
    }
}

/// contents/<TitleID> or titles/<TitleID>: layer folders become one add-on, cheats are split.
void ImportTitleFolder(const fs::path& title_dir, const fs::path& mods_root, u64 title,
                       const std::string& package_name, ModImportResult& result) {
    const std::string mod_name = SafeName(package_name);
    const fs::path mod_dir = mods_root / fmt::format("{:016X}", title) / mod_name;
    bool replaced = false;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(title_dir, ec)) {
        if (!entry.is_directory()) {
            continue;
        }
        const std::string kind = Lower(entry.path().filename().string());
        if (kind == "cheats") {
            ImportCheats(entry.path(), mods_root, title, result);
        } else if (std::ranges::find(LayerFolders, kind) != LayerFolders.end()) {
            if (!replaced) {
                ReplaceDir(mod_dir);
                replaced = true;
            }
            if (CopyInto(entry.path(), mod_dir / kind, result)) {
                AddMod(result, title, mod_name, true);
            }
        }
    }
}

bool HasLayerOrCheats(const fs::path& dir) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        const std::string kind = Lower(entry.path().filename().string());
        if (entry.is_directory() &&
            (kind == "cheats" || std::ranges::find(LayerFolders, kind) != LayerFolders.end())) {
            return true;
        }
    }
    return false;
}

} // namespace

bool HasSixtyFpsCheat(const std::string& cheat_file) {
    std::string master;
    std::vector<CheatSection> cheats;
    SplitCheats(cheat_file, master, cheats);
    return std::ranges::any_of(cheats, [](const CheatSection& c) { return IsSixtyFps(c.name); });
}

u64 TitleIdFromName(const std::string& name) {
    static const std::regex title{R"(\[(0100[0-9A-Fa-f]{12})\])"};
    std::smatch match;
    return std::regex_search(name, match, title) ? ParseTitleId(match[1].str()) : 0;
}

ModImportResult ImportModPackage(const fs::path& root, const fs::path& mods_root,
                                 u64 target_title, const std::string& package_name,
                                 const std::function<bool(u64)>& wanted) {
    const auto take = [&](u64 title) {
        return target_title != 0 ? title == target_title : (!wanted || wanted(title));
    };
    ModImportResult result;
    std::set<fs::path> handled; // folders already used by an Atmosphère layout

    // 1. Atmosphère layouts: contents|titles/<TitleID>, exefs_patches/<name>.
    std::vector<fs::path> dirs;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            break;
        }
        if (it->is_directory()) {
            dirs.push_back(it->path());
        }
    }
    std::ranges::sort(dirs);
    for (const auto& dir : dirs) {
        const std::string name = dir.filename().string();
        const std::string parent = Lower(dir.parent_path().filename().string());
        if (IsTitleId(name) && (parent == "contents" || parent == "titles")) {
            handled.insert(dir);
            const u64 title = ParseTitleId(name);
            if (!take(title)) {
                continue;
            }
            ImportTitleFolder(dir, mods_root, title, package_name, result);
        } else if (parent == "exefs_patches") {
            handled.insert(dir);
            if (target_title == 0) {
                result.skipped.push_back(fmt::format(
                    "exefs_patches/{}: install it from the game's Properties > Add-ons, these "
                    "patches do not name their game",
                    name));
                continue;
            }
            const std::string mod_name = SafeName(name);
            const fs::path mod_dir = mods_root / fmt::format("{:016X}", target_title) / mod_name;
            ReplaceDir(mod_dir);
            if (CopyInto(dir, mod_dir / "exefs", result)) {
                AddMod(result, target_title, mod_name, true);
            }
        }
    }

    // 2. Emulator layout: <mod>/exefs|romfs|cheats, outside the folders handled above.
    const u64 named_title = TitleIdFromName(package_name);
    if (target_title != 0 && named_title != 0 && named_title != target_title) {
        result.skipped.push_back(fmt::format(
            "{}: made for title {:016X}, not this game", package_name, named_title));
        return result;
    }
    const u64 emulator_title = target_title != 0 ? target_title : named_title;
    if (emulator_title != 0 && !take(emulator_title)) {
        result.skipped.push_back(
            fmt::format("{}: title {:016X} is not in your game list", package_name, emulator_title));
        return result;
    }
    std::vector<std::pair<fs::path, std::string>> emulator_mods;
    for (const auto& dir : dirs) {
        const bool inside_handled = std::ranges::any_of(handled, [&](const fs::path& h) {
            const auto rel = dir.lexically_relative(h);
            return !rel.empty() && *rel.begin() != "..";
        });
        if (inside_handled || !HasLayerOrCheats(dir)) {
            continue;
        }
        // A folder inside another mod folder (romfs/.../cheats) is part of that mod.
        const bool nested = std::ranges::any_of(dirs, [&](const fs::path& other) {
            if (other == dir || !HasLayerOrCheats(other)) {
                return false;
            }
            const auto rel = dir.lexically_relative(other);
            return !rel.empty() && *rel.begin() != "..";
        });
        if (nested) {
            continue;
        }
        if (emulator_title == 0) {
            result.skipped.push_back(fmt::format(
                "{}: no title id; install it from the game's Properties > Add-ons",
                dir.filename().string()));
            continue;
        }
        emulator_mods.emplace_back(dir,
                                   SafeName(dir == root ? package_name : dir.filename().string()));
    }
    // Packs often hold variants that must not run together (120 and 60 FPS, 21:9 and 32:9):
    // a lone mod starts on, otherwise only the 60 FPS ones do.
    for (const auto& [dir, mod_name] : emulator_mods) {
        const fs::path mod_dir = mods_root / fmt::format("{:016X}", emulator_title) / mod_name;
        ReplaceDir(mod_dir);
        bool copied = false;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            const std::string kind = Lower(entry.path().filename().string());
            if (entry.is_directory() && (kind == "cheats" || std::ranges::find(LayerFolders, kind) !=
                                                                  LayerFolders.end())) {
                copied |= CopyInto(entry.path(), mod_dir / kind, result);
            }
        }
        if (copied) {
            AddMod(result, emulator_title, mod_name,
                   emulator_mods.size() == 1 || IsSixtyFps(mod_name));
        }
    }

    LOG_INFO(Frontend, "Imported {} add-ons from {}, skipped {}", result.mods.size(),
             package_name, result.skipped.size());
    return result;
}

void ApplyImportedAddonStates(const ModImportResult& result) {
    for (const auto& mod : result.mods) {
        auto& disabled = Settings::values.disabled_addons[mod.title_id];
        const auto found = std::ranges::find(disabled, mod.name);
        if (!mod.enabled && found == disabled.end()) {
            disabled.push_back(mod.name);
        } else if (mod.enabled && found != disabled.end()) {
            disabled.erase(found);
        }
        std::ranges::sort(disabled);
        if (disabled.empty()) {
            Settings::values.disabled_addons.erase(mod.title_id);
        }
    }
}

} // namespace FrontendCommon
