// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <sstream>
#include <vector>

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

#include <fmt/format.h>

#include "common/settings.h"
#include "lichii/arnix_look.h"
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

bool Near(float a, float b) {
    return std::abs(a - b) < 0.005f;
}

/// Slider ranges, in hundredths: brightness, contrast, saturation, gamma.
constexpr std::array<std::array<int, 2>, 4> SliderRange{{{-50, 50}, {50, 150}, {0, 200}, {50, 200}}};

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

namespace {

// The settings file has no way to list keys, so the colour keys in use are kept in one value.
std::vector<std::string> ColourKeys(QtConfig& config) {
    std::vector<std::string> keys;
    std::istringstream in(config.ArnixValue("colour_keys"));
    for (std::string key; in >> key;) {
        keys.push_back(key);
    }
    return keys;
}

void SetColourValue(QtConfig& config, const std::string& key, const std::string& value) {
    config.SetArnixValue(key, value);
    auto keys = ColourKeys(config);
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
    config.SetArnixValue("colour_keys", joined);
}

} // Anonymous namespace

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
    : QDialog(parent), config{config_}, title_id{title_id_}, initial_look{CurrentLook()},
      initial_colour{ColourFor(config_, title_id_)},
      initial_chain{Settings::values.post_shader_chain.GetValue()},
      initial_preset{VideoCore::GetActiveFxPreset()},
      initial_enabled{Settings::values.post_shader_enabled.GetValue()} {
    setWindowTitle(tr("Look & Colour"));
    setMinimumWidth(440);
    auto* layout = new QVBoxLayout(this);

    auto* look_title = new QLabel(tr("<b>Look</b> (all games)"), this);
    layout->addWidget(look_title);
    auto* look_row = new QGridLayout;
    auto* group = new QButtonGroup(this);
    for (size_t i = 0; i < Looks.size(); ++i) {
        auto* button = new QPushButton(LookName(Looks[i]), this);
        button->setCheckable(true);
        button->setChecked(Looks[i] == initial_look);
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
        Refresh();
    });

    layout->addSpacing(12);
    auto* colour_title = new QLabel(
        title_id == 0 ? tr("<b>Colour</b> (all games)")
                      : tr("<b>Colour</b> for %1").arg(game_name.toHtmlEscaped()),
        this);
    layout->addWidget(colour_title);

    auto* grid = new QGridLayout;
    const std::array<QString, 4> names{tr("Brightness"), tr("Contrast"), tr("Saturation"),
                                       tr("Gamma")};
    const std::array<float, 4> start{initial_colour.brightness, initial_colour.contrast,
                                     initial_colour.saturation, initial_colour.gamma};
    for (size_t i = 0; i < sliders.size(); ++i) {
        auto* slider = new QSlider(Qt::Horizontal, this);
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

    auto* reset = new QPushButton(tr("Reset Colour"), this);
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
    for (size_t i = 0; i < Looks.size(); ++i) {
        look_buttons[i]->setChecked(Looks[i] == look);
    }
    look_description->setText(LookDescription(look));
    const Colour colour = SliderColour();
    const std::array<float, 4> shown{colour.brightness, colour.contrast, colour.saturation,
                                     colour.gamma};
    for (size_t i = 0; i < values.size(); ++i) {
        values[i]->setText(QString::number(shown[i], 'f', 2));
    }
}

void LookDialog::accept() {
    const Colour colour = SliderColour();
    // A game keeps its own colour only when it differs from the one for all games.
    if (title_id != 0 && colour.Serialize() == ColourFor(config, 0).Serialize()) {
        ClearOwnColour(config, title_id);
    } else {
        SaveColour(config, title_id, colour);
    }
    QDialog::accept();
}

void LookDialog::reject() {
    Settings::values.post_shader_chain.SetValue(initial_chain);
    VideoCore::FxChain::Instance().LoadFromSettings();
    VideoCore::SetActiveFxPreset(initial_preset);
    Settings::values.post_shader_enabled.SetValue(initial_enabled);
    ApplyColour(initial_colour);
    QDialog::reject();
}

} // namespace ArnixLook
