// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix: the "Arnix" page of Settings, built from the Arnix menu so that the two always offer
// the same things. The properties below tell the page what a menu has no room for.

#pragma once

#include <functional>

class QAction;
class QMenu;
class QString;

namespace Spotlight {
class SettingsPage;
}

namespace ArnixPage {

/// On a separator: the title of the group after it
inline constexpr char SectionProperty[] = "arnixSection";
/// On an entry: what it is for, and its icon
inline constexpr char AboutProperty[] = "arnixAbout";
inline constexpr char IconProperty[] = "arnixIcon";

/// A menu text as a page shows it: without its shortcut mark and the dots after it.
QString PlainText(const QString& menu_text);

/// Adds the category. An entry that can be checked becomes a switch and a submenu a list of
/// choices, both working at once; any other entry goes to `open`, which has to close Settings
/// before it triggers the action.
int AddTo(Spotlight::SettingsPage& page, const QMenu& menu, std::function<void(QAction*)> open);

} // namespace ArnixPage
