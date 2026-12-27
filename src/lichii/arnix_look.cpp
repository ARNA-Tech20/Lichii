// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QVBoxLayout>

#include <fmt/format.h>

#include "common/settings.h"
#include "lichii/arnix_look.h"
#include "lichii/spotlight/notice.h"
#include "lichii/spotlight/theme.h"
#include "qt_common/config/qt_config.h"
#include "video_core/post_processing/fx_chain.h"
#include "video_core/post_processing/fx_preset.h"

namespace ArnixLook {

namespace {

constexpr std::string_view ColourFile = "ArnixColor.fx";
constexpr std::string_view ColourTechnique = "ArnixColor";

std::string_view PresetName(Look look) {
    switch (look) {
    case Look::Balanced:
        return "Arnix Clear";
    case Look::Beautiful:
        return "Arnix Vivid";
    case Look::Cartoon:
        return "Arnix Cartoon";
    default:
        return {};
    }
}

std::string ColourKey(u64 title_id) {
    return title_id == 0 ? std::string{"colour"} : fmt::format("colour_{:016X}", title_id);
}

std::string LookKey(u64 title_id) {
    return fmt::format("look_{:016X}", title_id);
}

bool Near(float a, float b) {
    return std::abs(a - b) < 0.005f;
}

/// Slider ranges, in hundredths: brightness, contrast, saturation, gamma.
constexpr std::array<std::array<int, 2>, 4> SliderRange{{{-50, 50}, {50, 150}, {0, 200}, {50, 200}}};

// The settings file has no way to list keys, so the keys in use are kept in one value.
std::vector<std::string> KeysIn(QtConfig& config, const char* list) {
    std::vector<std::string> keys;
    std::istringstream in(config.ArnixValue(list));
    for (std::string key; in >> key;) {
        keys.push_back(key);
    }
    return keys;
}

void SetListed(QtConfig& config, const char* list, const std::string& key,
               const std::string& value) {
    config.SetArnixValue(key, value);
    auto keys = KeysIn(config, list);
    const bool listed = std::ranges::find(keys, key) != keys.end();
    if (value.empty() && listed) {
        std::erase(keys, key);
    } else if (!value.empty() && !listed) {
        keys.push_back(key);
    } else {
        return;
    }
    std::string joined;
    for (const auto& k : keys) {
        joined += (joined.empty() ? "" : " ") + k;
    }
    config.SetArnixValue(list, joined);
}

std::vector<std::string> ColourKeys(QtConfig& config) {
    return KeysIn(config, "colour_keys");
}

void SetColourValue(QtConfig& config, const std::string& key, const std::string& value) {
    SetListed(config, "colour_keys", key, value);
}

void SetLookValue(QtConfig& config, const std::string& key, const std::string& value) {
    SetListed(config, "look_keys", key, value);
}

/// A look as the settings keep it: "<on>=<preset>=<chain>". The chain is there too, as the player
/// may have changed the preset's effects. Preset names have no '=' in them.
std::string StoredLook(bool enabled, const std::string& preset, const std::string& chain) {
    return fmt::format("{}={}={}", enabled ? 1 : 0, preset, chain);
}

std::optional<Effects> ReadStoredLook(const std::string& saved) {
    const auto preset_at = saved.find('=');
    const auto chain_at =
        preset_at == std::string::npos ? preset_at : saved.find('=', preset_at + 1);
    if (chain_at == std::string::npos) {
        return std::nullopt;
    }
    return Effects{.own = true,
                   .enabled = saved.starts_with('1'),
                   .preset = saved.substr(preset_at + 1, chain_at - preset_at - 1),
                   .chain = saved.substr(chain_at + 1)};
}

/// The names of the looks in the settings shared with Android
constexpr std::array<std::pair<Look, std::string_view>, 4> SharedNames{{
    {Look::Fast, "fast"},
    {Look::Balanced, "balanced"},
    {Look::Beautiful, "beautiful"},
    {Look::Cartoon, "cartoon"},
}};

/// The chain of a look's preset, as the settings keep it
std::string PresetChain(Look look) {
    const auto* preset = VideoCore::FindFxPreset(PresetName(look));
    if (preset == nullptr) {
        VideoCore::ReloadFxPresetCatalog();
        preset = VideoCore::FindFxPreset(PresetName(look));
    }
    return preset == nullptr
               ? std::string{}
               : VideoCore::SerializeFxChain(VideoCore::ParseFxChain(preset->chain));
}

std::string_view SharedName(const std::string& saved) {
    const auto effects = ReadStoredLook(saved);
    if (!effects) {
        return CustomName;
    }
    if (!effects->enabled) {
        return SharedNames[0].second;
    }
    for (const auto& [look, name] : SharedNames) {
        if (look != Look::Fast && effects->preset == PresetName(look) &&
            VideoCore::SerializeFxChain(VideoCore::ParseFxChain(effects->chain)) ==
                PresetChain(look)) {
            return name;
        }
    }
    return CustomName;
}

} // Anonymous namespace

bool Colour::Neutral() const {
    return Near(brightness, 0.0f) && Near(contrast, 1.0f) && Near(saturation, 1.0f) &&
           Near(gamma, 1.0f);
}

std::string Colour::Serialize() const {
    return fmt::format("{:.2f} {:.2f} {:.2f} {:.2f}", brightness, contrast, saturation, gamma);
}

Colour Colour::Parse(const std::string& text) {
    Colour colour;
    float b = 0, c = 1, s = 1, g = 1;
    if (std::sscanf(text.c_str(), "%f %f %f %f", &b, &c, &s, &g) == 4 && std::isfinite(b) &&
        std::isfinite(c) && std::isfinite(s) && std::isfinite(g)) {
        colour = {b, c, s, g};
    }
    return colour;
}

QString LookName(Look look) {
    switch (look) {
    case Look::Fast:
        return QObject::tr("Fast");
    case Look::Balanced:
        return QObject::tr("Balanced");
    case Look::Beautiful:
        return QObject::tr("Beautiful");
    case Look::Cartoon:
        return QObject::tr("Cartoon");
    case Look::Custom:
        return QObject::tr("Custom");
    }
    return {};
}

QString LookDescription(Look look) {
    switch (look) {
    case Look::Fast:
        return QObject::tr("No effects: the game as it renders, for the most FPS.");
    case Look::Balanced:
        return QObject::tr("Smooths banded skies and sharpens edges. Costs very little, fine "
                           "for integrated GPUs.");
    case Look::Beautiful:
        return QObject::tr("Richer colour, deeper blacks and a crisp picture. A little more "
                           "work for the GPU than Balanced.");
    case Look::Cartoon:
        return QObject::tr("Strong, halo-free sharpening and brighter colour for cartoon-style "
                           "games such as Pokémon and Kirby.");
    case Look::Custom:
        return QObject::tr("Your own effects from Post-processing settings.");
    }
    return {};
}

Look CurrentLook() {
    if (!Settings::values.post_shader_enabled.GetValue() ||
        VideoCore::FxChain::Instance().Size() == 0) {
        return Look::Fast;
    }
    if (VideoCore::IsActiveFxPresetModified()) {
        return Look::Custom;
    }
    const std::string active = VideoCore::GetActiveFxPreset();
    for (const Look look : Looks) {
        if (look != Look::Fast && active == PresetName(look)) {
            return look;
        }
    }
    return Look::Custom;
}

void ApplyLook(Look look) {
    if (look == Look::Custom) {
        return;
    }
    if (look == Look::Fast) {
        Settings::values.post_shader_enabled.SetValue(false);
        return;
    }
    const std::string_view name = PresetName(look);
    if (VideoCore::FindFxPreset(name) == nullptr) {
        VideoCore::ReloadFxPresetCatalog();
    }
    if (VideoCore::ApplyFxPreset(name)) {
        Settings::values.post_shader_enabled.SetValue(true);
    }
}

Effects Effects::Current() {
    return {.own = !Settings::values.post_shader_enabled.UsingGlobal(),
            .enabled = Settings::values.post_shader_enabled.GetValue(),
            .preset = VideoCore::GetActiveFxPreset(),
            .chain = Settings::values.post_shader_chain.GetValue()};
}

void Effects::Apply() const {
    if (own) {
        VideoCore::UsePerGameFxSettings();
    } else {
        VideoCore::UseGlobalFxSettings();
    }
    Settings::values.post_shader_chain.SetValue(chain);
    VideoCore::FxChain::Instance().LoadFromSettings();
    VideoCore::SetActiveFxPreset(preset);
    Settings::values.post_shader_enabled.SetValue(enabled);
}

bool HasOwnLook(QtConfig& config, u64 title_id) {
    return title_id != 0 && !config.ArnixValue(LookKey(title_id)).empty();
}

void SaveOwnLook(QtConfig& config, u64 title_id) {
    const Effects effects = Effects::Current();
    SetLookValue(config, LookKey(title_id),
                 StoredLook(effects.enabled, effects.preset, effects.chain));
}

void ClearOwnLook(QtConfig& config, u64 title_id) {
    if (HasOwnLook(config, title_id)) {
        SetLookValue(config, LookKey(title_id), {});
    }
}

void UseOwnLook(QtConfig& config, u64 title_id) {
    if (!HasOwnLook(config, title_id) || !Settings::values.post_shader_enabled.UsingGlobal() ||
        !Settings::values.post_shader_chain.UsingGlobal()) {
        return;
    }
    const std::string saved = config.ArnixValue(LookKey(title_id));
    SetLookValue(config, LookKey(title_id), saved); // Build 59 did not list them
    if (const auto effects = ReadStoredLook(saved)) {
        effects->Apply();
    }
}

bool EffectsSetElsewhere(QtConfig& config, u64 title_id) {
    return title_id != 0 && !Settings::values.post_shader_enabled.UsingGlobal() &&
           !HasOwnLook(config, title_id);
}

void ChooseLook(QtConfig& config, u64 title_id, Look look) {
    const bool elsewhere = EffectsSetElsewhere(config, title_id);
    if (title_id != 0 && Settings::values.post_shader_enabled.UsingGlobal()) {
        VideoCore::UsePerGameFxSettings();
    }
    ApplyLook(look);
    if (title_id != 0 && !elsewhere) {
        SaveOwnLook(config, title_id);
    }
}

void ApplyColour(const Colour& colour) {
    std::vector<VideoCore::FxChainEntry> extra;
    if (!colour.Neutral()) {
        VideoCore::FxChainEntry entry;
        entry.file = std::string(ColourFile);
        entry.technique = std::string(ColourTechnique);
        entry.values["Brightness"] = {colour.brightness, 0, 0, 0};
        entry.values["Contrast"] = {colour.contrast, 0, 0, 0};
        entry.values["Saturation"] = {colour.saturation, 0, 0, 0};
        entry.values["Gamma"] = {colour.gamma, 0, 0, 0};
        extra.push_back(std::move(entry));
    }
    VideoCore::FxChain::Instance().SetExtraEntries(std::move(extra));
}

Colour ColourFor(QtConfig& config, u64 title_id) {
    if (title_id != 0) {
        if (const std::string own = config.ArnixValue(ColourKey(title_id)); !own.empty()) {
            return Colour::Parse(own);
        }
    }
    return Colour::Parse(config.ArnixValue(ColourKey(0)));
}

void SaveColour(QtConfig& config, u64 title_id, const Colour& colour) {
    SetColourValue(config, ColourKey(title_id), colour.Serialize());
}

std::map<std::string, std::string> AllColours(QtConfig& config) {
    std::map<std::string, std::string> colours;
    for (const auto& key : ColourKeys(config)) {
        if (const std::string value = config.ArnixValue(key); !value.empty()) {
            colours.emplace(key, value);
        }
    }
    return colours;
}

void ReplaceColours(QtConfig& config, const std::map<std::string, std::string>& colours) {
    for (const auto& key : ColourKeys(config)) {
        if (!colours.contains(key)) {
            SetColourValue(config, key, {});
        }
    }
    for (const auto& [key, value] : colours) {
        SetColourValue(config, key, value);
    }
}

std::map<std::string, std::string> AllLooks(QtConfig& config) {
    std::map<std::string, std::string> looks;
    for (const auto& key : KeysIn(config, "look_keys")) {
        if (const std::string saved = config.ArnixValue(key); !saved.empty()) {
            looks.emplace(key, SharedName(saved));
        }
    }
    return looks;
}

void ReplaceLooks(QtConfig& config, const std::map<std::string, std::string>& looks,
                  const std::map<std::string, std::string>& before) {
    const auto mine = AllLooks(config);
    const auto name_in = [](const std::map<std::string, std::string>& names,
                            const std::string& key) {
        const auto it = names.find(key);
        return it == names.end() ? std::string{} : it->second;
    };
    for (const auto& [key, name] : mine) {
        if (!looks.contains(key) && (name != CustomName || before.contains(key))) {
            SetLookValue(config, key, {});
        }
    }
    for (const auto& [key, name] : looks) {
        const std::string now = name_in(mine, key);
        if (now == name || (now == CustomName && name_in(before, key) == name)) {
            continue;
        }
        const auto known = std::ranges::find(SharedNames, name,
                                             &std::pair<Look, std::string_view>::second);
        if (known == SharedNames.end()) {
            continue;
        }
        const Look look = known->first;
        SetLookValue(config, key,
                     StoredLook(look != Look::Fast, std::string{PresetName(look)},
                                look == Look::Fast ? std::string{} : PresetChain(look)));
    }
}

bool HasOwnColour(QtConfig& config, u64 title_id) {
    return title_id != 0 && !config.ArnixValue(ColourKey(title_id)).empty();
}

void ClearOwnColour(QtConfig& config, u64 title_id) {
    if (title_id != 0) {
        SetColourValue(config, ColourKey(title_id), {});
    }
}

LookDialog::LookDialog(QtConfig& config_, u64 title_id_, const QString& game_name,
                       QWidget* parent)
    : Spotlight::Dialog(parent), config{config_}, title_id{title_id_},
      look_fixed{EffectsSetElsewhere(config_, title_id_)},
      initial_colour{ColourFor(config_, title_id_)}, initial_effects{Effects::Current()} {
    setWindowTitle(tr("Look & Colour"));
    SetIcon(u"palette", Spotlight::Color::Accent());
    if (title_id != 0) {
        SetSubtitle(game_name);
        // What is tried out here stays with the game until it is accepted for all of them.
        if (!initial_effects.own) {
            VideoCore::UsePerGameFxSettings();
        }
    }
    setMinimumWidth(460);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    if (Settings::values.hdr_mode.GetValue() != Settings::HdrMode::Off) {
        auto* hdr = new Spotlight::Notice;
        hdr->SetTone(Spotlight::Notice::Tone::Warning);
        hdr->setText(tr("HDR output is on in the graphics settings. A game shown in HDR gets no "
                        "look, colour or other effects: turn HDR off to use them."));
        layout->addWidget(hdr);
        layout->addSpacing(8);
    }

    auto* look_title = new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Look")), this);
    layout->addWidget(look_title);
    auto* look_row = new QGridLayout;
    auto* group = new QButtonGroup(this);
    for (size_t i = 0; i < Looks.size(); ++i) {
        auto* button = new QPushButton(LookName(Looks[i]), this);
        button->setCheckable(true);
        button->setAutoDefault(false);
        button->setEnabled(!look_fixed);
        group->addButton(button, static_cast<int>(i));
        look_row->addWidget(button, 0, static_cast<int>(i));
        look_buttons[i] = button;
    }
    layout->addLayout(look_row);
    look_description = new QLabel(this);
    look_description->setWordWrap(true);
    layout->addWidget(look_description);
    connect(group, &QButtonGroup::idClicked, this, [this](int id) {
        ApplyLook(Looks[static_cast<size_t>(id)]);
        look_changed = true;
        Refresh();
    });

    layout->addSpacing(12);
    layout->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Colour")), this));

    auto* grid = new QGridLayout;
    const std::array<QString, 4> names{tr("Brightness"), tr("Contrast"), tr("Saturation"),
                                       tr("Gamma")};
    const std::array<float, 4> start{initial_colour.brightness, initial_colour.contrast,
                                     initial_colour.saturation, initial_colour.gamma};
    for (size_t i = 0; i < sliders.size(); ++i) {
        auto* slider = new QSlider(Qt::Horizontal, this);
        slider->setMinimumHeight(24); // Else the style cuts the handle off
        slider->setRange(SliderRange[i][0], SliderRange[i][1]);
        slider->setValue(static_cast<int>(std::lround(start[i] * 100.0f)));
        values[i] = new QLabel(this);
        values[i]->setMinimumWidth(40);
        grid->addWidget(new QLabel(names[i], this), static_cast<int>(i), 0);
        grid->addWidget(slider, static_cast<int>(i), 1);
        grid->addWidget(values[i], static_cast<int>(i), 2);
        sliders[i] = slider;
        connect(slider, &QSlider::valueChanged, this, [this] {
            ApplyColour(SliderColour());
            Refresh();
        });
    }
    layout->addLayout(grid);

    if (title_id != 0) {
        layout->addSpacing(12);
        layout->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Use for")), this));
        this_game = new QRadioButton(tr("This game only"), this);
        auto* all_games = new QRadioButton(tr("All games without a look or colour of their own"),
                                           this);
        this_game->setChecked(true);
        layout->addWidget(this_game);
        layout->addWidget(all_games);
        layout->addSpacing(4);
    }

    auto* reset = new QPushButton(tr("Reset Colour"), this);
    reset->setAutoDefault(false);
    connect(reset, &QPushButton::clicked, this, [this] {
        const std::array<int, 4> neutral{0, 100, 100, 100};
        for (size_t i = 0; i < sliders.size(); ++i) {
            sliders[i]->setValue(neutral[i]);
        }
    });
    auto* note = new QLabel(
        tr("Changes show at once while a game runs. Effects run after the game renders, so "
           "they cost a little GPU time but no CPU."),
        this);
    note->setWordWrap(true);
    layout->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->addButton(reset, QDialogButtonBox::ResetRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    Refresh();
}

Colour LookDialog::SliderColour() const {
    return Colour{sliders[0]->value() / 100.0f, sliders[1]->value() / 100.0f,
                  sliders[2]->value() / 100.0f, sliders[3]->value() / 100.0f};
}

void LookDialog::Refresh() {
    const Look look = CurrentLook();
    // A Custom chain leaves every button up, which an exclusive group doesn't allow.
    auto* const group = look_buttons[0]->group();
    group->setExclusive(false);
    for (size_t i = 0; i < Looks.size(); ++i) {
        look_buttons[i]->setChecked(Looks[i] == look);
    }
    group->setExclusive(true);
    look_description->setText(
        look_fixed ? tr("This game's effects are set in its Properties, or were turned off for a "
                        "safe start, so its look can't be changed here.")
                   : LookDescription(look));
    const Colour colour = SliderColour();
    const std::array<float, 4> shown{colour.brightness, colour.contrast, colour.saturation,
                                     colour.gamma};
    for (size_t i = 0; i < values.size(); ++i) {
        values[i]->setText(QString::number(shown[i], 'f', 2));
    }
}

bool LookDialog::ForThisGame() const {
    return this_game != nullptr && this_game->isChecked();
}

void LookDialog::accept() {
    const Colour colour = SliderColour();
    if (ForThisGame()) {
        // A game keeps its own colour only when it differs from the one for all games.
        if (colour.Serialize() == ColourFor(config, 0).Serialize()) {
            ClearOwnColour(config, title_id);
        } else {
            SaveColour(config, title_id, colour);
        }
        if (look_changed) {
            SaveOwnLook(config, title_id);
        } else if (!initial_effects.own) {
            initial_effects.Apply(); // Still the look for all games
        }
    } else {
        SaveColour(config, 0, colour);
        ClearOwnColour(config, title_id);
        if (title_id != 0 && !look_fixed) {
            Effects effects = Effects::Current();
            effects.own = false;
            effects.Apply();
            ClearOwnLook(config, title_id);
        }
    }
    Spotlight::Dialog::accept();
}

void LookDialog::reject() {
    initial_effects.Apply();
    ApplyColour(initial_colour);
    Spotlight::Dialog::reject();
}

} // namespace ArnixLook
