// SPDX-License-Identifier: GPL-3.0-or-later

#include "lichii/arnix_page.h"

#include <utility>

#include <QAction>
#include <QCoreApplication>
#include <QMenu>
#include <QPointer>
#include <QVBoxLayout>

#include "lichii/spotlight/settings_page.h"
#include "lichii/spotlight/theme.h"
#include "lichii/spotlight/widgets.h"

namespace ArnixPage {

namespace {

QString Tr(const char* text) {
    return QCoreApplication::translate("ArnixPage", text);
}

/// The text of the submenu's checked choice, up to the explanation after a colon
QString Choice(const QMenu& menu) {
    for (const QAction* choice : menu.actions()) {
        if (choice->isChecked()) {
            return PlainText(choice->text()).section(u':', 0, 0);
        }
    }
    return Tr("Choose");
}

QWidget* Control(QAction* action, const std::function<void(QAction*)>& open) {
    if (action->isCheckable()) {
        auto* toggle = new Spotlight::ToggleSwitch;
        toggle->setChecked(action->isChecked());
        QObject::connect(toggle, &QAbstractButton::toggled, action, &QAction::setChecked);
        QObject::connect(action, &QAction::toggled, toggle, &QAbstractButton::setChecked);
        return toggle;
    }
    if (QMenu* choices = action->menu(); choices != nullptr) {
        auto* button = new Spotlight::PillButton(Choice(*choices), QStringLiteral("caret-down"));
        QObject::connect(button, &QAbstractButton::clicked, choices, [button, choices] {
            choices->popup(button->mapToGlobal(QPoint{0, button->rect().bottom() + 4}));
        });
        QObject::connect(choices, &QMenu::triggered, button, [button, choices] {
            button->setText(Choice(*choices));
            button->updateGeometry();
        });
        return button;
    }
    auto* button = new Spotlight::PillButton(Tr("Open"));
    button->setEnabled(action->isEnabled());
    QObject::connect(button, &QAbstractButton::clicked, action,
                     [open, action] { open(action); });
    return button;
}

} // Anonymous namespace

QString PlainText(const QString& menu_text) {
    QString text;
    for (qsizetype i = 0; i < menu_text.size(); ++i) {
        if (menu_text[i] == u'&' && ++i == menu_text.size()) {
            break; // "&&" is one "&"; "&x" marks x
        }
        text += menu_text[i];
    }
    while (text.endsWith(u'.') || text.endsWith(u'…')) {
        text.chop(1);
    }
    return text;
}

int AddTo(Spotlight::SettingsPage& page, const QMenu& menu, std::function<void(QAction*)> open) {
    const int category = page.AddCategory(QStringLiteral("Arnix"),
                                          Tr("What Arnix adds to the emulator"),
                                          QStringLiteral("sparkle"), Spotlight::Color::Accent());
    page.SetBuilder(category, [&page, category, menu = QPointer<const QMenu>(&menu),
                               open = std::move(open)] {
        if (menu == nullptr) {
            return;
        }
        QVBoxLayout* rows = nullptr;
        for (QAction* action : menu->actions()) {
            if (action->isSeparator()) {
                rows = page.AddSection(category, action->property(SectionProperty).toString());
                continue;
            }
            if (!action->isVisible()) {
                continue;
            }
            if (rows == nullptr) {
                rows = page.AddSection(category);
            }
            QWidget* const control = Control(action, open);
            const QString title = PlainText(action->text());
            const QString text = action->property(AboutProperty).toString();
            control->setAccessibleName(title);
            control->setAccessibleDescription(text);
            Spotlight::SettingsPage::AddRow(rows, title, text,
                                            action->property(IconProperty).toString(),
                                            Spotlight::Color::Accent(), control);
        }
    });
    return category;
}

} // namespace ArnixPage
