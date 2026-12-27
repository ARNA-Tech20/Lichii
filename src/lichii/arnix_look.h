// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix: one-click looks (Fast, Balanced, Beautiful, Cartoon) built on the bundled
// post-processing presets, for one game or for all of them, and colour (brightness, contrast,
// saturation, gamma) that runs after any effects without being stored in the effect settings.

#pragma once

#include <array>
#include <map>
#include <string>
#include <string_view>

#include <QString>

#include "common/common_types.h"
#include "lichii/spotlight/dialog.h"

class QtConfig;
class QLabel;
class QSlider;
class QAbstractButton;
class QRadioButton;

namespace Spotlight {
class Notice;
}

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

/// The effect settings, and whether a running game has its own instead of the global ones
struct Effects {
    bool own = false;
    bool enabled = false;
    std::string preset;
    std::string chain;

    static Effects Current();
    void Apply() const;
};

/// Whether Arnix keeps a look for the game apart from the one for all games.
bool HasOwnLook(QtConfig& config, u64 title_id);
/// Keeps the current effects as the game's look, and forgets it.
void SaveOwnLook(QtConfig& config, u64 title_id);
void ClearOwnLook(QtConfig& config, u64 title_id);
/// At boot: gives the game its own look, if it has one, until the session's settings are undone.
/// Effects in the game's Properties and the ones a safe start turned off come first.
void UseOwnLook(QtConfig& config, u64 title_id);
/// Whether the running game's effects come from elsewhere than Arnix, so that a look for the
/// game would not be used at its next start.
bool EffectsSetElsewhere(QtConfig& config, u64 title_id);
/// Picks a look while the game runs, for that game alone; for all games when title_id is 0.
void ChooseLook(QtConfig& config, u64 title_id, Look look);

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

/// The looks that games have of their own by key ("look_<id>"), with the names Android knows them
/// by too: fast, balanced, beautiful and cartoon, or CustomName for the player's own effects.
std::map<std::string, std::string> AllLooks(QtConfig& config);
/// Gives the games these looks. A Custom one stays unless its name differs from the one in
/// `before`, as it was when the looks were last shared.
void ReplaceLooks(QtConfig& config, const std::map<std::string, std::string>& looks,
                  const std::map<std::string, std::string>& before);
inline constexpr std::string_view CustomName = "custom";

/// Look & Colour: picks a look and sets the colour live while a game runs.
class LookDialog final : public Spotlight::Dialog {
    Q_OBJECT

public:
    LookDialog(QtConfig& config, u64 title_id, const QString& game_name, QWidget* parent);

    void accept() override;
    void reject() override;

private:
    void Refresh();
    Colour SliderColour() const;
    bool ForThisGame() const;

    QtConfig& config;
    u64 title_id;
    bool look_fixed; ///< The game's effects are set elsewhere
    bool look_changed = false;
    Colour initial_colour;
    Effects initial_effects; ///< Put back on Cancel (a Custom chain included)
    QRadioButton* this_game = nullptr;
    std::array<QAbstractButton*, 4> look_buttons{};
    std::array<QSlider*, 4> sliders{};
    std::array<QLabel*, 4> values{};
    QLabel* look_description = nullptr;
};

} // namespace ArnixLook
