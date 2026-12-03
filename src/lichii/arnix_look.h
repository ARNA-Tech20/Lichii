// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix: one-click looks (Fast, Balanced, Beautiful, Cartoon) built on the bundled
// post-processing presets, and per game colour (brightness, contrast, saturation, gamma) that
// runs after any effects without being stored in the effect settings.

#pragma once

#include <array>
#include <map>
#include <string>

#include <QDialog>

#include "common/common_types.h"

class QtConfig;
class QLabel;
class QSlider;
class QAbstractButton;

namespace ArnixLook {

enum class Look { Fast, Balanced, Beautiful, Cartoon, Custom };

inline constexpr std::array<Look, 4> Looks{Look::Fast, Look::Balanced, Look::Beautiful,
                                           Look::Cartoon};

struct Colour {
    float brightness = 0.0f;
    float contrast = 1.0f;
    float saturation = 1.0f;
    float gamma = 1.0f;

    bool Neutral() const;
    std::string Serialize() const;
    /// Missing or malformed fields keep their neutral value.
    static Colour Parse(const std::string& text);
};

QString LookName(Look look);
QString LookDescription(Look look);

/// The look the current effect settings match, Custom when they match none.
Look CurrentLook();

/// Replaces the effect chain with the look's preset (Fast turns effects off).
void ApplyLook(Look look);

/// Runs the colour after the effects, or nothing when it is neutral. Not stored in settings.
void ApplyColour(const Colour& colour);

/// The colour saved for a game, else the one for all games. title_id 0 is all games.
Colour ColourFor(QtConfig& config, u64 title_id);
void SaveColour(QtConfig& config, u64 title_id, const Colour& colour);
/// Whether the game has its own colour rather than the one for all games.
bool HasOwnColour(QtConfig& config, u64 title_id);
void ClearOwnColour(QtConfig& config, u64 title_id);

/// Every saved colour by key ("colour", "colour_<id>"), for the settings shared with Android.
std::map<std::string, std::string> AllColours(QtConfig& config);
/// Replaces every saved colour with these.
void ReplaceColours(QtConfig& config, const std::map<std::string, std::string>& colours);

/// Look & Colour: picks a look and sets the colour live while a game runs.
class LookDialog final : public QDialog {
    Q_OBJECT

public:
    LookDialog(QtConfig& config, u64 title_id, const QString& game_name, QWidget* parent);

    void accept() override;
    void reject() override;

private:
    void Refresh();
    Colour SliderColour() const;

    QtConfig& config;
    u64 title_id;
    Look initial_look;
    Colour initial_colour;
    // The effect settings as they were, put back on Cancel (a Custom chain included).
    std::string initial_chain;
    std::string initial_preset;
    bool initial_enabled;
    std::array<QAbstractButton*, 4> look_buttons{};
    std::array<QSlider*, 4> sliders{};
    std::array<QLabel*, 4> values{};
    QLabel* look_description = nullptr;
};

} // namespace ArnixLook
