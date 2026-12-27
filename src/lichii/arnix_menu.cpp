// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix's part of MainWindow with the Arnix menu and the messages Arnix shows.

#include <array>
#include <utility>

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QStatusBar>

#include "lichii/arnix_page.h"
#include "lichii/arnix_toast.h"
#include "lichii/bootmanager.h"
#include "lichii/main_window.h"
#include "lichii/spotlight/theme.h"
#include "lichii/util/util.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/qt_common.h"
#include "ui_main.h"

void MainWindow::ShowArnixMessage(const QString& text) {
    if (RunningUnderGamescope()) {
        // Gamescope shows one window at a time: a message window would take the game's place.
        statusBar()->showMessage(text, 10000);
        return;
    }
    if (arnix_toast == nullptr) {
        arnix_toast = new ArnixToast(this);
    }
    const bool own_window = emulation_running && !ui->action_Single_Window_Mode->isChecked();
    arnix_toast->ShowMessage(own_window ? static_cast<QWidget*>(render_window) : this, text);
}

void MainWindow::SetUpArnixMenu() {
    arnix_menu = new QMenu(QStringLiteral("&Arnix"), this);
    ui->menu_Tools->insertMenu(ui->menu_Tools->actions().value(0), arnix_menu);
    ui->menu_Tools->insertSeparator(ui->menu_Tools->actions().value(1));
    arnix_menu->menuAction()->setIcon(
        Spotlight::Icon(u"sparkle", Spotlight::Color::MenuInk, 16));

    const auto section = [this](const QString& title) {
        arnix_menu->addSeparator()->setProperty(ArnixPage::SectionProperty, title);
    };
    const auto describe = [](QAction* action, const QString& icon, const QString& about) {
        action->setProperty(ArnixPage::IconProperty, icon);
        action->setProperty(ArnixPage::AboutProperty, about);
        action->setToolTip(about);
        action->setIcon(Spotlight::Icon(icon, Spotlight::Color::MenuInk, 16));
    };
    const auto add = [&]<typename Fn>(const QString& text, const QString& icon,
                                      const QString& about, const Fn& run) {
        auto* action = arnix_menu->addAction(text);
        describe(action, icon, about);
        connect(action, &QAction::triggered, this, run);
        return action;
    };
    const auto add_switch = [&]<typename Fn>(const QString& text, const QString& icon,
                                             const QString& about, bool on, const Fn& changed) {
        auto* action = arnix_menu->addAction(text);
        describe(action, icon, about);
        action->setIcon({}); // The check mark goes there
        action->setCheckable(true);
        action->setChecked(on);
        connect(action, &QAction::toggled, this, changed);
        return action;
    };

    section(tr("Saves"));
    add(tr("Save S&ync..."), QStringLiteral("arrows-left-right"),
        tr("Go on from the same save on your phone and other PCs, through a folder that a cloud "
           "or sync app shares"),
        &MainWindow::OnSaveSyncSettings);
    add(tr("&Restore a Save..."), QStringLiteral("arrow-counter-clockwise"),
        tr("Go back to an earlier save that Save Sync or the automatic backup kept"),
        &MainWindow::OnRestoreSave);
    add(tr("Automatic Save &Backup..."), QStringLiteral("floppy-disk"),
        tr("Copy a game's saves to a folder of your choice each time you stop it"),
        &MainWindow::OnSaveBackupSettings);

    section(tr("Picture"));
#ifdef HAS_RESHADE
    add(tr("&Look && Colour..."), QStringLiteral("palette"),
        tr("Fast, Balanced, Beautiful or Cartoon, and brightness, contrast and colour, for one "
           "game or all of them"),
        &MainWindow::OnLookAndColour);
#endif
    add(tr("Game &Covers..."), QStringLiteral("image"),
        tr("Download covers and banners for your library from SteamGridDB"),
        [this] { OfferCoverSetup(true); });

    section(tr("Games"));
    add(tr("&Updates && DLC Folder..."), QStringLiteral("download-simple"),
        tr("Install the updates and DLC you dumped from your own Switch as soon as they are in a "
           "folder"),
        &MainWindow::OnUpdatesFolderSettings);
    add(tr("&Newer Game Versions..."), QStringLiteral("arrow-circle-up"),
        tr("See which games in your library have a newer version than the one you have"),
        [this] { CheckGameVersions(true); });
    // On unless the player turns it off
    add_switch(tr("Tell Me About New Game Versions"), QStringLiteral("newspaper"),
               tr("Arnix fetches a public list of game versions once a day. It does not send which "
                  "games you have"),
               config->ArnixValue("game_versions") != "off", [this](bool on) {
                   config->SetArnixValue("game_versions", on ? "" : "off");
                   CheckGameVersions(false);
               });
    add_switch(tr("Look for 60 FPS Cheats Online"), QStringLiteral("magnifying-glass"),
               tr("When a game starts, Arnix asks the NX-60FPS-RES-GFX-Cheats list on GitHub for "
                  "one that fits its version, and offers it afterwards"),
               config->ArnixValue("cheat_lookup") != "off", [this](bool on) {
                   config->SetArnixValue("cheat_lookup", on ? "" : "off");
               });
    add(tr("Install &Mods (Atmosphère / ZIP)..."), QStringLiteral("puzzle-piece"),
        tr("Add mods from a folder laid out for Atmosphère or from a ZIP file"),
        &MainWindow::OnInstallModPacks);

    section(tr("Performance"));
    add(tr("&Auto-Optimize for This PC..."), QStringLiteral("magic-wand"),
        tr("Pick the graphics preset that suits this computer's GPU, CPU and memory"),
        &MainWindow::OnAutoOptimizeForThisPc)
        ->setObjectName(QStringLiteral("arnix_auto_optimize"));
    add(tr("Optimize for &Low-End PC..."), QStringLiteral("gauge"),
        tr("A softer picture for more speed on integrated or older graphics"),
        &MainWindow::OnApplyLowEndPreset)
        ->setObjectName(QStringLiteral("arnix_low_end"));
    // The tuner is on unless the player turns it off, which also forgets what it learnt.
    add_switch(tr("Auto-Tune Resolution for Each Game"), QStringLiteral("target"),
               tr("A game that often runs slow gets a lower resolution next time, and gets it "
                  "back when there is room to spare"),
               config->ArnixValue("tuner") != "off", [this](bool on) {
                   config->SetArnixValue("tuner", on ? "" : "off");
                   if (!on) {
                       config->SetArnixValue("tune", "");
                   }
               });
    add_switch(tr("Share Built Shaders Between My PCs"), QStringLiteral("stack"),
               tr("Through the Save Sync folder: what one PC has built, the others don't have to, "
                  "so a game stutters less there"),
               config->ArnixValue("shader_share") != "off", [this](bool on) {
                   config->SetArnixValue("shader_share", on ? "" : "off");
               });
    {
        auto* battery = new QMenu(tr("Battery Saver on Handhelds"), arnix_menu);
        auto* choices = new QActionGroup(battery);
        const std::array<std::pair<const char*, QString>, 3> modes{{
            {"off", tr("Off")},
            {"", tr("Balanced: no frame generation, one resolution step lower")},
            {"30", tr("Longest battery: Balanced and 30 FPS")},
        }};
        for (const auto& mode : modes) {
            const char* const value = mode.first;
            auto* action = battery->addAction(mode.second);
            action->setCheckable(true);
            action->setChecked(config->ArnixValue("battery_mode") == value);
            choices->addAction(action);
            connect(action, &QAction::triggered, this, [this, value] {
                config->SetArnixValue("battery_mode", value);
                if (QtCommon::emu_thread != nullptr) {
                    CheckBatteryMode();
                }
            });
        }
        arnix_menu->addMenu(battery);
        describe(battery->menuAction(), QStringLiteral("lightning"),
                 tr("What to give up for a longer battery life while a handheld or laptop is "
                    "unplugged"));
    }
    // The stutter trace (a few timers per GPU zone) runs while the report is on.
    const auto trace = [](bool on) {
        if (on) {
            qputenv("EDEN_NX2_STUTTER_TRACE", "1");
        } else {
            qunsetenv("EDEN_NX2_STUTTER_TRACE");
        }
    };
    const bool report = config->ArnixValue("stutter_report") == "on";
    if (report) {
        trace(true);
    }
    add_switch(tr("Stutter Report After Each Game"), QStringLiteral("clipboard-text"),
               tr("When a game stops, see what made it stutter and what to change"), report,
               [this, trace](bool on) {
                   config->SetArnixValue("stutter_report", on ? "on" : "");
                   trace(on);
               });

    connect(arnix_menu, &QMenu::aboutToShow, this, &MainWindow::UpdateArnixMenu);
}

void MainWindow::UpdateArnixMenu() {
    // These replace the graphics settings, which a running game holds on to.
    for (const char* name : {"arnix_auto_optimize", "arnix_low_end"}) {
        if (auto* action = arnix_menu->findChild<QAction*>(QLatin1String(name))) {
            action->setEnabled(!emulation_running);
        }
    }
}
