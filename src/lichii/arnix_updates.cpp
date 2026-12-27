// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix's part of MainWindow that looks after game updates: it installs the ones the player dumped
// from their own Switch and put in the updates folder, and tells which games have a newer version.

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "core/core.h"
#include "core/file_sys/registered_cache.h"
#include "frontend_common/content_manager.h"
#include "frontend_common/game_versions.h"
#include "lichii/arnix_start_gate.h"
#include "lichii/game/game_list.h"
#include "lichii/game_dialog_layout.h"
#include "lichii/main_window.h"
#include "lichii/spotlight/dialog.h"
#include "lichii/spotlight/theme.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/config/uisettings.h"
#include "qt_common/qt_common.h"
#include "ui_main.h"

/// One look through the updates folder, shared by the window and the worker that does it
struct ArnixUpdateRun {
    ArnixStartGate gate;                 ///< Closed: no other file is started
    std::atomic_bool installing{false};  ///< A file is being installed right now
    std::atomic_bool drop_file{false};   ///< That file is wanted no more
};

namespace {

namespace Versions = FrontendCommon::GameVersions;

/// A file that can't be installed is tried this often by itself, and again on Check Now.
constexpr int MostTries = 3;

struct UpdatesOutcome {
    bool unreachable = false;
    bool still_copying = false;
    int installed = 0;
    int already = 0;       ///< In this or a newer version
    QStringList done;      ///< Stamps of the files that need no other look
    QStringList failed;    ///< Stamps
    QStringList base_games;
};

QString StampOf(const QFileInfo& info) {
    return QStringLiteral("%1|%2|%3")
        .arg(info.absoluteFilePath())
        .arg(info.size())
        .arg(info.lastModified().toMSecsSinceEpoch());
}

QString FileNameIn(const QString& stamp) {
    return QFileInfo(stamp.section(QLatin1Char('|'), 0, -3)).fileName();
}

QSet<QString> Lines(const std::string& text) {
    const QStringList lines = QString::fromStdString(text).split(u'\n', Qt::SkipEmptyParts);
    return {lines.begin(), lines.end()};
}

UpdatesOutcome InstallFrom(const QString& dir, const QSet<QString>& skip, ArnixUpdateRun& run) {
    UpdatesOutcome outcome;
    if (!QDir(dir).exists()) {
        outcome.unreachable = true;
        return outcome;
    }
    QFileInfoList files;
    QDirIterator it(dir, {QStringLiteral("*.nsp"), QStringLiteral("*.nsz")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (skip.contains(StampOf(info))) {
            continue;
        }
        if (info.lastModified().secsTo(QDateTime::currentDateTime()) < 60) {
            outcome.still_copying = true; // Still being copied or synced: next time.
            continue;
        }
        files << info;
    }
    // The newest dump is mostly the newest version. The older ones are then left out at once.
    std::ranges::sort(files, std::greater{}, [](const QFileInfo& info) {
        return info.lastModified().toMSecsSinceEpoch();
    });
    for (const QFileInfo& info : files) {
        if (!run.gate.Run([&run] { run.installing = true; })) {
            break; // A game starts: the rest installs after it.
        }
        LOG_INFO(Frontend, "Updates folder: installing {}", info.fileName().toStdString());
        const auto result = ContentManager::InstallNSP(
            *QtCommon::system, *QtCommon::vfs, info.absoluteFilePath().toStdString(),
            [&run](size_t, size_t) { return run.drop_file.load(); }, true);
        const bool dropped = run.drop_file;
        run.installing = false;
        const QString stamp = StampOf(info);
        switch (result) {
        case ContentManager::InstallResult::Success:
        case ContentManager::InstallResult::Overwrite:
            ++outcome.installed;
            outcome.done << stamp;
            break;
        case ContentManager::InstallResult::NewerInstalled:
            ++outcome.already;
            outcome.done << stamp;
            break;
        case ContentManager::InstallResult::BaseInstallAttempted:
            outcome.base_games << info.fileName();
            outcome.done << stamp;
            break;
        case ContentManager::InstallResult::PartialFailure:
        case ContentManager::InstallResult::Failure:
            if (!dropped) {
                outcome.failed << stamp;
            }
            break;
        }
    }
    return outcome;
}

std::filesystem::path VersionListFile() {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "arnix_game_versions.txt";
}

QString VersionListPath() {
    return QString::fromStdString(Common::FS::PathToUTF8String(VersionListFile()));
}

} // namespace

void MainWindow::OnUpdatesFolderSettings() {
    const QString current = QString::fromStdString(config->ArnixValue("updates_dir"));
    const QString explain =
        tr("Choose a folder for game updates and DLC you dumped from your own Switch. It can be "
           "any folder: on this PC, a USB drive, a network share, or a cloud folder such as "
           "Google Drive, OneDrive or Dropbox.\n\nArnix installs every update and DLC (.nsp, "
           ".nsz) put there, on start, when the folder changes and after a game stops. A newer "
           "update replaces the older one. Base games are left alone: keep those in a game "
           "folder.");
    if (!current.isEmpty()) {
        QMessageBox box(QMessageBox::Question, tr("Updates & DLC Folder"),
                        tr("Installing updates and DLC from:\n%1\n\n%2")
                            .arg(QDir::toNativeSeparators(current), explain),
                        QMessageBox::NoButton, this);
        auto* const check = box.addButton(tr("Check Now"), QMessageBox::AcceptRole);
        auto* const change = box.addButton(tr("Change Folder"), QMessageBox::AcceptRole);
        auto* const off = box.addButton(tr("Turn Off"), QMessageBox::DestructiveRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == check) {
            AutoInstallUpdates(true);
            return;
        }
        if (box.clickedButton() == off) {
            config->SetArnixValue("updates_dir", {});
            config->SaveAllValues();
            WatchUpdatesFolder();
            return;
        }
        if (box.clickedButton() != change) {
            return;
        }
    } else if (QMessageBox::information(this, tr("Updates & DLC Folder"), explain,
                                        QMessageBox::Ok | QMessageBox::Cancel) !=
               QMessageBox::Ok) {
        return;
    }
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Updates & DLC Folder"),
        current.isEmpty() ? QString::fromStdString(UISettings::values.roms_path) : current);
    if (dir.isEmpty()) {
        return;
    }
    config->SetArnixValue("updates_dir", dir.toStdString());
    config->SaveAllValues();
    WatchUpdatesFolder();
    AutoInstallUpdates(true);
}

void MainWindow::WatchUpdatesFolder() {
    if (updates_watcher == nullptr) {
        updates_watcher = new QFileSystemWatcher(this);
        // Copies arrive in pieces: wait for the folder to settle before installing.
        connect(updates_watcher, &QFileSystemWatcher::directoryChanged, this,
                [this] { updates_timer->start(15 * 1000); });
    }
    if (const QStringList watched = updates_watcher->directories(); !watched.isEmpty()) {
        updates_watcher->removePaths(watched);
    }
    const QString dir = QString::fromStdString(config->ArnixValue("updates_dir"));
    if (dir.isEmpty() || !QDir(dir).exists()) {
        return;
    }
    QStringList folders{dir};
    QDirIterator it(dir, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && folders.size() < 200) {
        folders << it.next();
    }
    updates_watcher->addPaths(folders);
}

void MainWindow::AutoInstallUpdates(bool report) {
    const QString dir = QString::fromStdString(config->ArnixValue("updates_dir"));
    if (dir.isEmpty()) {
        return;
    }
    if (emulation_running) {
        if (report) {
            QMessageBox::information(this, tr("Updates & DLC Folder"),
                                     tr("Updates install after the game stops."));
        }
        return;
    }
    if (updates_running || boot_in_progress || close_pending ||
        !ui->action_Install_File_NAND->isEnabled()) {
        updates_timer->start(60 * 1000); // Something else is using or changing what is installed.
        return;
    }

    // A file is installed once: "<path>|<size>|<modified ms>" per line. One that failed is
    // "<tries>|<path>|...", and gets another chance.
    QSet<QString> skip;
    if (!report) {
        skip = Lines(config->ArnixValue("updates_done"));
        for (const QString& line : Lines(config->ArnixValue("updates_failed"))) {
            if (line.section(QLatin1Char('|'), 0, 0).toInt() >= MostTries) {
                skip.insert(line.section(QLatin1Char('|'), 1));
            }
        }
    }

    updates_running = true;
    updates_run = std::make_shared<ArnixUpdateRun>();
    auto* const watcher = new QFutureWatcher<UpdatesOutcome>(this);
    connect(watcher, &QFutureWatcher<UpdatesOutcome>::finished, this, [this, watcher, report, dir] {
        const UpdatesOutcome outcome = watcher->result();
        watcher->deleteLater();
        updates_running = false;
        const bool may_ask = !emulation_running && !boot_in_progress && !close_pending;
        if (outcome.unreachable) {
            if (report && may_ask) {
                QMessageBox::warning(this, tr("Updates & DLC Folder"),
                                     tr("The folder %1 can't be reached. Is the drive connected?")
                                         .arg(QDir::toNativeSeparators(dir)));
            }
            return;
        }
        if (outcome.still_copying) {
            updates_timer->start(60 * 1000);
        }

        QStringList done = QString::fromStdString(config->ArnixValue("updates_done"))
                               .split(u'\n', Qt::SkipEmptyParts);
        done += outcome.done;
        done.removeDuplicates();
        while (done.size() > 500) {
            done.removeFirst(); // The files that left the folder would stay forever.
        }
        QStringList failed_lines;
        QStringList failed_now;
        bool new_failure = false;
        const QSet<QString> failed_before = Lines(config->ArnixValue("updates_failed"));
        for (const QString& line : failed_before) {
            const QString stamp = line.section(QLatin1Char('|'), 1);
            if (!outcome.done.contains(stamp) && !outcome.failed.contains(stamp) &&
                QFileInfo::exists(stamp.section(QLatin1Char('|'), 0, -3))) {
                failed_lines << line;
            }
        }
        for (const QString& stamp : outcome.failed) {
            int tries = 0;
            for (const QString& line : failed_before) {
                if (line.section(QLatin1Char('|'), 1) == stamp) {
                    tries = line.section(QLatin1Char('|'), 0, 0).toInt();
                }
            }
            new_failure |= tries == 0;
            failed_now << FileNameIn(stamp);
            if (may_ask) { // One the player can't be told about doesn't count.
                failed_lines << QStringLiteral("%1|%2").arg(tries + 1).arg(stamp);
            }
            done.removeAll(stamp);
        }
        config->SetArnixValue("updates_done", done.join(u'\n').toStdString());
        config->SetArnixValue("updates_failed", failed_lines.join(u'\n').toStdString());
        config->SaveAllValues();
        if (outcome.installed + outcome.already + outcome.failed.size() != 0) {
            LOG_INFO(Frontend,
                     "Updates folder: {} installed, {} not newer, {} failed, {} base games skipped",
                     outcome.installed, outcome.already, outcome.failed.size(),
                     outcome.base_games.size());
        }
        if (outcome.installed > 0) {
            Common::FS::RemoveDirRecursively(
                Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "game_list");
            game_list->PopulateAsync(UISettings::values.game_dirs);
        }
        if (may_ask && (report || new_failure)) {
            const bool nothing = outcome.installed == 0 && failed_now.isEmpty();
            QString text = nothing ? tr("No new updates or DLC in the folder.")
                                   : tr("%n update or DLC file(s) installed.", "",
                                        outcome.installed);
            if (outcome.already != 0) {
                text += QStringLiteral("\n\n") +
                        tr("%n file(s) hold nothing newer than what is installed.", "",
                           outcome.already);
            }
            if (!failed_now.isEmpty()) {
                text += QStringLiteral("\n\n") +
                        tr("Could not install (check your keys and the free space; the file may "
                           "also be damaged):\n%1\n\nWhat was installed before is still there. "
                           "Check Now tries again.")
                            .arg(failed_now.join(u'\n'));
            }
            if (!outcome.base_games.isEmpty()) {
                text += QStringLiteral("\n\n") +
                        tr("Skipped base games (put these in a game folder):\n%1")
                            .arg(outcome.base_games.join(u'\n'));
            }
            QMessageBox::information(this, tr("Updates & DLC Folder"), text);
        } else if (outcome.installed > 0) {
            ShowArnixMessage(tr("Installed %n update or DLC file(s) from the updates folder.", "",
                                outcome.installed));
        }
    });
    watcher->setFuture(QtConcurrent::run(
        [dir, skip, run = updates_run] { return InstallFrom(dir, skip, *run); }));
}

bool MainWindow::WaitForUpdateInstall(const QString& skip) {
    if (!updates_running || updates_run == nullptr) {
        return true;
    }
    const auto run = updates_run;
    run->gate.Close();
    if (!run->installing) {
        return true; // It was only looking, and won't start to install now.
    }
    QProgressDialog progress(tr("Finishing the update that is being installed..."), skip, 0, 0,
                             this);
    progress.setWindowTitle(tr("Updates & DLC Folder"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setWindowFlag(Qt::WindowCloseButtonHint, false);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    // The copy stops at its next step, and the version that was installed before is still there.
    connect(&progress, &QProgressDialog::canceled, &progress, [run] { run->drop_file = true; });
    progress.show();
    QEventLoop loop;
    QTimer look_again;
    connect(&look_again, &QTimer::timeout, &loop, &QEventLoop::quit);
    look_again.start(100);
    while (run->installing) {
        if (close_pending) {
            run->drop_file = true;
        }
        loop.exec();
    }
    return !close_pending;
}

void MainWindow::CheckGameVersions(bool report) {
    if (!report && config->ArnixValue("game_versions") == "off") {
        return;
    }
    // The list is looked up once a day at most, or when the player asks.
    const QFileInfo kept(VersionListPath());
    const bool fresh =
        kept.exists() && kept.lastModified().secsTo(QDateTime::currentDateTime()) < 20 * 60 * 60;
    if (fresh && !report) {
        CompareGameVersions(false);
        return;
    }
    if (versions_network == nullptr) {
        versions_network = new QNetworkAccessManager(this);
    } else if (!versions_network->findChildren<QNetworkReply*>().isEmpty() && !report) {
        return; // On its way already
    }
    QNetworkRequest request(QUrl(QString::fromUtf8(Versions::ListUrl.data(),
                                                   static_cast<qsizetype>(Versions::ListUrl.size()))));
    request.setTransferTimeout(30 * 1000);
    QNetworkReply* const reply = versions_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, report] {
        reply->deleteLater();
        const QByteArray text = reply->readAll();
        if (reply->error() != QNetworkReply::NoError ||
            Versions::Parse(std::string_view{text.constData(), static_cast<size_t>(text.size())})
                .empty()) {
            LOG_WARNING(Frontend, "The list of game versions could not be fetched: {}",
                        reply->errorString().toStdString());
            if (report && !emulation_running) {
                QMessageBox::warning(this, tr("Newer Game Versions"),
                                     tr("The list of game versions could not be fetched. Is this "
                                        "PC online?"));
            }
            return;
        }
        QSaveFile out(VersionListPath());
        if (out.open(QIODevice::WriteOnly)) {
            out.write(text);
            out.commit();
        }
        CompareGameVersions(report);
    });
}

void MainWindow::CompareGameVersions(bool report) {
    if (emulation_running || boot_in_progress || game_list->IsPopulating()) {
        return; // The library asks again when it is complete.
    }
    QFile file(VersionListPath());
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray text = file.readAll();
    const auto newest =
        Versions::Parse(std::string_view{text.constData(), static_cast<size_t>(text.size())});
    if (newest.empty()) {
        file.close();
        file.remove();
        return;
    }
    Versions::List installed;
    for (const u64 program_id : game_list->UpdatableGames()) {
        if (const auto version =
                ContentManager::InstalledVersion(QtCommon::system->GetContentProvider(),
                                                 program_id)) {
            installed.emplace(program_id, *version);
        }
    }
    newer_games = Versions::Find(newest, installed);
    LOG_INFO(Frontend, "{} of {} games have a newer version", newer_games.size(), installed.size());
    std::string told = config->ArnixValue("game_versions_told");
    const auto news = Versions::NotTold(newer_games, told);
    config->SetArnixValue("game_versions_told", told);
    if (report) {
        ShowGameVersions();
    } else if (news.size() == 1) {
        ShowArnixMessage(tr("%1 has a newer version: update %2.")
                             .arg(game_list->GameTitle(news[0].program_id))
                             .arg(Versions::UpdateNumber(news[0].newest)));
    } else if (!news.empty()) {
        ShowArnixMessage(tr("%n of your games have a newer version. See Tools › Arnix › Newer "
                            "Game Versions.",
                            "", static_cast<int>(news.size())));
    }
}

void MainWindow::ShowGameVersions() {
    Spotlight::Dialog dialog(this);
    dialog.setWindowTitle(tr("Newer Game Versions"));
    dialog.SetIcon(u"arrow-circle-up", Spotlight::Color::Accent());
    dialog.SetSubtitle(newer_games.empty()
                           ? tr("No game in your library has a newer version. The list Arnix "
                                "compares with has no Switch 2 games.")
                           : tr("Update these on your Switch, dump the updates, and put them in "
                                "the updates folder: Arnix installs them. The list Arnix compares "
                                "with has no Switch 2 games."));
    const Spotlight::GameDialogLayout metrics(&dialog);
    metrics.Apply(&dialog, 560);
    auto* const layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(metrics.Gap());
    if (!newer_games.empty()) {
        std::vector<std::pair<QString, QString>> rows;
        for (const auto& game : newer_games) {
            const u32 have = Versions::UpdateNumber(game.installed);
            rows.emplace_back(game_list->GameTitle(game.program_id),
                              have == 0 ? tr("No update installed, newest is update %1")
                                              .arg(Versions::UpdateNumber(game.newest))
                                        : tr("Update %1 installed, newest is update %2")
                                              .arg(have)
                                              .arg(Versions::UpdateNumber(game.newest)));
        }
        std::ranges::sort(rows, [](const auto& a, const auto& b) {
            return a.first.localeAwareCompare(b.first) < 0;
        });
        auto* const list = new QWidget;
        auto* const column = new QVBoxLayout(list);
        column->setContentsMargins(0, 0, 8, 0);
        column->setSpacing(metrics.active ? metrics.Px(20, 14) : 12);
        for (const auto& [title, versions] : rows) {
            auto* const row = new QLabel(QStringLiteral("<b>%1</b><br>%2")
                                             .arg(title.toHtmlEscaped(), versions.toHtmlEscaped()));
            row->setTextFormat(Qt::RichText);
            row->setWordWrap(true);
            row->setFont(Spotlight::Font(metrics.active ? metrics.Text() : 13, 500));
            column->addWidget(row);
        }
        column->addStretch(1);
        auto* const scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(list);
        scroll->setMinimumHeight(
            qMin(metrics.active ? qMin(metrics.body_height, 420) : 360,
                 list->sizeHint().height() + 4));
        layout->addWidget(scroll);
    }
    auto* const buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* const folder =
        buttons->addButton(tr("Updates && DLC Folder..."), QDialogButtonBox::ActionRole);
    if (metrics.active) {
        for (auto* button : buttons->buttons()) {
            metrics.StyleButton(button, button == folder);
        }
    }
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(folder, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    if (dialog.exec() == QDialog::Accepted) {
        OnUpdatesFolderSettings();
    }
}
