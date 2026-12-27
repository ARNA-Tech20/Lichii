// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix's part of MainWindow that looks after saves: Save Sync, Automatic Save Backup and putting
// a save back.

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <fmt/format.h>

#include "common/fs/fs_util.h"
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/hle/service/acc/profile_manager.h"
#include "frontend_common/save_backup.h"
#include "frontend_common/save_restore.h"
#include "frontend_common/save_sync.h"
#include "lichii/arnix_start_gate.h"
#include "lichii/game/game_list.h"
#include "lichii/game_dialog_layout.h"
#include "lichii/main_window.h"
#include "lichii/spotlight/dialog.h"
#include "lichii/spotlight/theme.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/qt_common.h"

namespace {

namespace Backups = FrontendCommon::SaveBackups;
namespace Sync = FrontendCommon::SaveSync;

std::filesystem::path SaveRoot() {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::SaveDir) / "user" / "save";
}

std::filesystem::path SyncState() {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir) / "arnix_sync";
}

std::filesystem::path PathOf(const std::string& utf8) {
    return std::filesystem::path{std::u8string(utf8.begin(), utf8.end())};
}

std::string Stamp() {
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")).toStdString();
}

Sync::Profile ProfileOf(const Common::UUID& uuid) {
    const u128 id = uuid.AsU128();
    return {fmt::format("{:016X}{:016X}", id[1], id[0]), uuid.RawString()};
}

QString ProfileName(const std::string& folder) {
    const auto& manager = QtCommon::system->GetProfileManager();
    for (const auto& uuid : manager.GetAllUsers()) {
        Service::Account::ProfileBase profile{};
        if (uuid.IsValid() && ProfileOf(uuid).folder == folder &&
            manager.GetProfileBase(uuid, profile)) {
            return QString::fromStdString(Common::StringFromFixedZeroTerminatedBuffer(
                reinterpret_cast<const char*>(profile.username.data()), profile.username.size()));
        }
    }
    return {};
}

/// The profile games start with, empty when there is none
Sync::Profile CurrentProfile() {
    const auto user = QtCommon::system->GetProfileManager().GetUser(
        static_cast<std::size_t>(Settings::values.current_user.GetValue()));
    return user && user->IsValid() ? ProfileOf(*user) : Sync::Profile{};
}

/// The profile Save Sync belongs to: the one in use when it was first needed
std::string SyncProfile(const Sync::Profile& current) {
    std::string bound = Sync::BoundProfile(SyncState());
    if ((bound.empty() || ProfileName(bound).isEmpty()) && !current.folder.empty()) {
        bound = current.folder;
        Sync::BindProfile(SyncState(), bound);
    }
    return bound;
}

Sync::Session SessionFor(const std::string& sync_dir, const Sync::Profile& profile) {
    return {
        .save_root = SaveRoot(),
        .sync_root = PathOf(sync_dir),
        .state_dir = SyncState(),
        .profile = profile,
        .device = QSysInfo::machineHostName().toStdString(),
        .now_ms = static_cast<u64>(QDateTime::currentMSecsSinceEpoch()),
        .stamp = Stamp(),
    };
}

/// Off the window's thread: the shared folder can be slow.
Sync::Result SyncAndRecord(const Sync::Session& session, u64 title_id, bool starting,
                           Sync::Choice choice) {
    auto result = Sync::Sync(session, title_id, starting, choice);
    Sync::Commit(session, result);
    if (!result.error.empty()) {
        LOG_ERROR(Frontend, "Save sync for {:016X} failed: {}", title_id, result.error);
    } else {
        LOG_INFO(Frontend, "Save sync for {:016X}: {}", title_id,
                 result.action == Sync::Action::Upload     ? "uploaded"
                 : result.action == Sync::Action::Download ? "downloaded"
                 : result.action == Sync::Action::Conflict ? "both saves changed"
                                                           : "in sync");
    }
    return result;
}

/// Whether one of this PC's profiles has a save folder of this name, in either layout
bool IsProfile(const std::string& folder) {
    return std::ranges::any_of(
        QtCommon::system->GetProfileManager().GetAllUsers(), [&folder](const Common::UUID& uuid) {
            const auto profile = ProfileOf(uuid);
            return uuid.IsValid() && (profile.folder == folder || profile.uuid == folder);
        });
}

/// Why something went wrong with a save, in the player's language ("<reason>[: <detail>]")
QString Explain(const std::string& error) {
    const auto translated = [](const std::string& text) {
        return QCoreApplication::translate("SaveErrors", text.c_str());
    };
    const auto colon = error.find(": ");
    return colon == std::string::npos
               ? translated(error)
               : translated(error.substr(0, colon)) + QString::fromStdString(error.substr(colon));
}

/// Both saves changed: only the player can choose. Ask when they leave it for later.
Sync::Choice AskWhichSave(QWidget* parent, const Sync::Result& result) {
    const QString device = QString::fromStdString(result.other_device);
    const QString theirs = QLocale().toString(
        QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(result.other_updated_ms)),
        QLocale::ShortFormat);
    QMessageBox box(QMessageBox::Question, MainWindow::tr("Save Sync"),
                    MainWindow::tr("This game's save changed on this PC and on %1 (saved %2) since "
                                   "they last synced.\n\nWhich save do you want to keep? The other "
                                   "one is backed up, not deleted.")
                        .arg(device, theirs),
                    QMessageBox::NoButton, parent);
    auto* const mine =
        box.addButton(MainWindow::tr("Keep This PC's Save"), QMessageBox::AcceptRole);
    auto* const other =
        box.addButton(MainWindow::tr("Use %1's Save").arg(device), QMessageBox::AcceptRole);
    box.addButton(MainWindow::tr("Decide Later"), QMessageBox::RejectRole);
    box.exec();
    return box.clickedButton() == mine    ? Sync::Choice::KeepMine
           : box.clickedButton() == other ? Sync::Choice::TakeTheirs
                                          : Sync::Choice::Ask;
}

/// Where most people's synced folder is, to start the folder picker there
QString LikelySyncedFolder() {
    const QString home = QDir::homePath();
    const QStringList likely{QStringLiteral("G:/My Drive"), QStringLiteral("G:/Drive Saya"),
                             home + QStringLiteral("/OneDrive"), home + QStringLiteral("/Dropbox"),
                             home + QStringLiteral("/Sync")};
    for (const QString& folder : likely) {
        if (QDir(folder).exists()) {
            return folder;
        }
    }
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

/// Picks a game and one of its backups.
class RestoreDialog final : public Spotlight::Dialog {
    Q_DECLARE_TR_FUNCTIONS(ArnixSaves)

public:
    RestoreDialog(QWidget* parent, std::vector<Backups::Entry> entries_,
                  const std::function<QString(const Backups::Entry&)>& name_of)
        : Spotlight::Dialog(parent), entries(std::move(entries_)) {
        setWindowTitle(tr("Restore a Save"));
        SetIcon(u"arrow-counter-clockwise", Spotlight::Color::Accent());
        SetSubtitle(tr("The save you have now is backed up first, so you can go back."));
        const Spotlight::GameDialogLayout metrics(this);
        metrics.Apply(this, 520);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(metrics.Gap());
        games = new QComboBox;
        games->setAccessibleName(tr("Game"));
        for (const auto& entry : entries) {
            if (games->findData(QVariant::fromValue<qulonglong>(entry.title_id)) == -1) {
                games->addItem(name_of(entry), QVariant::fromValue<qulonglong>(entry.title_id));
            }
        }
        layout->addWidget(games);
        backups = new QListWidget;
        backups->setAccessibleName(tr("Backups"));
        backups->setMinimumHeight(metrics.active ? qMin(metrics.body_height, 420) : 260);
        const auto css = [](const QColor& colour) { return Spotlight::CssColor(colour); };
        backups->setStyleSheet(
            QStringLiteral("QListWidget { background: %1; border: 1px solid %2; border-radius: "
                           "12px; padding: 6px; color: %3; }"
                           "QListWidget::item { padding: %6px 10px; border-radius: 8px; }"
                           "QListWidget::item:selected { background: %4; color: %5; }")
                .arg(css(Spotlight::Color::Field()), css(Spotlight::Color::Stroke()),
                     css(Spotlight::Color::Text()), css(Spotlight::Color::Accent()),
                     css(Spotlight::Color::OnAccent()))
                .arg(metrics.active ? metrics.Px(16, 12) : 8));
        backups->setFont(Spotlight::Font(metrics.active ? metrics.Text() : 13, 500));
        layout->addWidget(backups);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        restore = buttons->button(QDialogButtonBox::Ok);
        restore->setText(tr("Restore"));
        if (metrics.active) {
            for (auto* button : buttons->buttons()) {
                metrics.StyleButton(button, true);
            }
        }
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        connect(games, &QComboBox::currentIndexChanged, this, [this] { ShowBackups(); });
        connect(backups, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
        ShowBackups();
    }

    const Backups::Entry* Chosen() const {
        const auto* item = backups->currentItem();
        return item == nullptr ? nullptr
                               : &entries[static_cast<std::size_t>(item->data(Qt::UserRole).toInt())];
    }

private:
    static QString Describe(const Backups::Entry& entry) {
        // <yyyyMMdd-HHmmss>, then "-" and what the backup is
        const QString stamp = QString::fromStdString(entry.stamp);
        const QDateTime when =
            QDateTime::fromString(stamp.left(15), QStringLiteral("yyyyMMdd-HHmmss"));
        const QString note = stamp.mid(16);
        QString text = when.isValid() ? QLocale().toString(when, QLocale::ShortFormat) : stamp;
        if (note == QStringLiteral("before-restore")) {
            text += QStringLiteral("  ·  ") + tr("kept before a restore");
        } else if (when.isValid() && !note.isEmpty()) {
            text += QStringLiteral("  ·  ") + tr("from %1").arg(note);
        }
        return text;
    }

    void ShowBackups() {
        backups->clear();
        const u64 title_id = games->currentData().toULongLong();
        // The newest first, also where two places hold backups of the game
        std::vector<int> rows;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].title_id == title_id) {
                rows.push_back(static_cast<int>(i));
            }
        }
        std::ranges::stable_sort(rows, [this](int a, int b) {
            return entries[static_cast<std::size_t>(a)].stamp >
                   entries[static_cast<std::size_t>(b)].stamp;
        });
        for (const int row : rows) {
            auto* item =
                new QListWidgetItem(Describe(entries[static_cast<std::size_t>(row)]), backups);
            item->setData(Qt::UserRole, row);
        }
        backups->setCurrentRow(0);
        restore->setEnabled(backups->count() != 0);
    }

    std::vector<Backups::Entry> entries;
    QComboBox* games;
    QListWidget* backups;
    QPushButton* restore;
};

} // Anonymous namespace

void MainWindow::OnSaveSyncSettings() {
    const QString current = QString::fromStdString(config->ArnixValue("sync_dir"));
    const QString explain =
        tr("Arnix keeps each game's save the same on this PC and your other devices through a "
           "shared folder. Pick one that a cloud or sync app looks after, such as Google Drive "
           "for desktop, OneDrive, Dropbox or Syncthing.\n\n"
           "On a phone, Google Drive does not offer its folders to other apps. Let an app such as "
           "Syncthing, FolderSync or Autosync keep an ordinary folder there the same as this one, "
           "and pick that folder in Arnix's settings.\n\n"
           "Before a game starts, Arnix takes the newer save from the folder; when you stop it, "
           "Arnix puts your save there. If both changed, Arnix asks which to keep, and the save "
           "it replaces is always backed up first.");
    if (!current.isEmpty()) {
        const auto profile = CurrentProfile();
        const std::string bound = SyncProfile(profile);
        QMessageBox box(QMessageBox::Question, tr("Save Sync"),
                        tr("Syncing the saves of %1 with:\n%2\n\n%3")
                            .arg(ProfileName(bound), QDir::toNativeSeparators(current), explain),
                        QMessageBox::NoButton, this);
        auto* const change = box.addButton(tr("Change Folder"), QMessageBox::AcceptRole);
        QPushButton* use_profile = nullptr;
        if (!profile.folder.empty() && profile.folder != bound) {
            use_profile = box.addButton(tr("Sync %1 Instead").arg(ProfileName(profile.folder)),
                                        QMessageBox::ActionRole);
        }
        auto* const now = box.addButton(tr("Sync Now"), QMessageBox::AcceptRole);
        auto* const off = box.addButton(tr("Turn Off"), QMessageBox::DestructiveRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == now) {
            SyncSharedSettings();
            SendWaitingSaves(true);
            return;
        }
        if (box.clickedButton() == off) {
            config->SetArnixValue("sync_dir", {});
            config->SaveAllValues();
            return;
        }
        if (use_profile != nullptr && box.clickedButton() == use_profile) {
            Sync::BindProfile(SyncState(), profile.folder);
            return;
        }
        if (box.clickedButton() != change) {
            return;
        }
    } else if (QMessageBox::information(this, tr("Save Sync"), explain,
                                        QMessageBox::Ok | QMessageBox::Cancel) != QMessageBox::Ok) {
        return;
    }
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Shared folder for saves"),
                                                             LikelySyncedFolder());
    if (folder.isEmpty()) {
        return;
    }
    // Picking the "Arnix Sync" folder itself, as on the phone, means that one.
    const QString name = QStringLiteral("Arnix Sync");
    const QString target = QDir(folder).dirName() == name ? folder : QDir(folder).filePath(name);
    QDir().mkpath(target);
    config->SetArnixValue("sync_dir", target.toStdString());
    config->SaveAllValues();
    if (const auto profile = CurrentProfile(); !profile.folder.empty()) {
        Sync::BindProfile(SyncState(), profile.folder);
    }
    SyncSharedSettings();
    QMessageBox::information(this, tr("Save Sync"),
                             tr("Saves sync through:\n%1\n\nOn the other device, pick the same "
                                "\"Arnix Sync\" folder.")
                                 .arg(QDir::toNativeSeparators(target)));
}

bool MainWindow::SyncBeforeGame(u64 title_id) {
    const auto profile = CurrentProfile();
    played_profile = {profile.folder, profile.uuid};
    const std::string sync_dir = config->ArnixValue("sync_dir");
    const bool sync = title_id != 0 && !sync_dir.empty() && !profile.folder.empty();
    if (sync) {
        if (const std::string bound = SyncProfile(profile); bound != profile.folder) {
            ShowArnixMessage(tr("Save Sync looks after %1. The saves of %2 stay on this PC.")
                                 .arg(ProfileName(bound), ProfileName(profile.folder)));
            return true;
        }
    } else if (arnix_pool.activeThreadCount() == 0) {
        return true;
    }

    for (auto choice = Sync::Choice::Ask;;) {
        auto gate = std::make_shared<ArnixStartGate>();
        auto result = std::make_shared<Sync::Result>();
        // Also waits for what follows the previous game, which may be this one.
        const auto work = QtConcurrent::run(&arnix_pool, [=, session = SessionFor(sync_dir, profile)] {
            if (sync && !gate->IsClosed()) {
                auto guarded = session;
                guarded.guard = [&gate](const std::function<void()>& swap) {
                    return gate->Run(swap);
                };
                *result = SyncAndRecord(guarded, title_id, true, choice);
            }
        });
        if (!WaitBeforeGame(work, *gate, tr("Getting this game's newest save..."))) {
            if (sync) {
                Sync::MarkPending(SyncState(), title_id, profile);
            }
            return !close_pending;
        }
        if (result->action == Sync::Action::Conflict) {
            choice = AskWhichSave(this, *result);
            if (choice == Sync::Choice::Ask) {
                return true;
            }
            continue;
        }
        if (!result->error.empty()) {
            ShowArnixMessage(
                tr("This game's save was not synced: %1").arg(Explain(result->error)));
        } else if (result->action == Sync::Action::Download) {
            ShowArnixMessage(tr("Took the newer save from %1.")
                                 .arg(QString::fromStdString(result->other_device)));
        }
        return true;
    }
}

void MainWindow::SyncAfterGame(u64 title_id, const QString& title) {
    // The profile the game started with, also when Settings has another one by now
    if (title_id != 0 && !config->ArnixValue("sync_dir").empty() && !played_profile.first.empty() &&
        Sync::BoundProfile(SyncState()) == played_profile.first) {
        SendSave(title_id, static_cast<int>(Sync::Choice::Ask));
    }
    BackUpSavesOf(title_id, title);
    SendShaders(title_id);
}

void MainWindow::SendSave(u64 title_id, int choice) {
    const Sync::Profile profile{played_profile.first, played_profile.second};
    auto* const watcher = new QFutureWatcher<Sync::Result>(this);
    connect(watcher, &QFutureWatcher<Sync::Result>::finished, this, [this, watcher, title_id] {
        watcher->deleteLater();
        const Sync::Result result = watcher->result();
        if (result.action == Sync::Action::Conflict) {
            // It is asked again when the game starts if this is a bad moment.
            if (emulation_running || boot_in_progress || close_pending) {
                return;
            }
            const auto answer = AskWhichSave(this, result);
            if (answer != Sync::Choice::Ask && !emulation_running && !boot_in_progress) {
                SendSave(title_id, static_cast<int>(answer));
            }
        } else if (!result.error.empty()) {
            ShowArnixMessage(tr("This game's save did not reach the shared folder: %1. Arnix tries "
                                "again by itself.")
                                 .arg(Explain(result.error)));
        }
    });
    watcher->setFuture(QtConcurrent::run(
        &arnix_pool, [title_id, choice, session = SessionFor(config->ArnixValue("sync_dir"),
                                                             profile)] {
            return SyncAndRecord(session, title_id, false, static_cast<Sync::Choice>(choice));
        }));
}

void MainWindow::SendWaitingSaves(bool report) {
    const std::string sync_dir = config->ArnixValue("sync_dir");
    if (sync_dir.empty() || emulation_running || boot_in_progress || close_pending) {
        return;
    }
    const std::string bound = Sync::BoundProfile(SyncState());
    std::vector<std::pair<Sync::Session, u64>> waiting;
    for (const auto& game : Sync::PendingGames(SyncState())) {
        if (game.profile.folder == bound) {
            waiting.emplace_back(SessionFor(sync_dir, game.profile), game.title_id);
        } else {
            Sync::ForgetPending(SyncState(), game.title_id); // Save Sync has another profile now.
        }
    }
    if (waiting.empty()) {
        if (report) {
            QMessageBox::information(this, tr("Save Sync"),
                                     tr("Every save of the games you played is in the shared "
                                        "folder."));
        }
        return;
    }
    struct Outcome {
        int sent{};
        int conflicts{};
        std::string error;
    };
    auto* const watcher = new QFutureWatcher<Outcome>(this);
    connect(watcher, &QFutureWatcher<Outcome>::finished, this, [this, watcher, report] {
        watcher->deleteLater();
        const Outcome outcome = watcher->result();
        if (outcome.sent != 0) {
            ShowArnixMessage(
                tr("%n save(s) that had not reached the shared folder are there now.", "",
                   outcome.sent));
        }
        if (!report || emulation_running || boot_in_progress) {
            return;
        }
        if (!outcome.error.empty()) {
            QMessageBox::warning(
                this, tr("Save Sync"),
                tr("Not every save could be sent: %1").arg(Explain(outcome.error)));
        } else if (outcome.conflicts != 0) {
            QMessageBox::information(
                this, tr("Save Sync"),
                tr("%n game(s) also changed on another device. Arnix asks which save to keep when "
                   "you start the game.",
                   "", outcome.conflicts));
        }
    });
    watcher->setFuture(QtConcurrent::run(&arnix_pool, [waiting] {
        Outcome outcome;
        for (const auto& [session, title_id] : waiting) {
            const auto result = SyncAndRecord(session, title_id, false, Sync::Choice::Ask);
            outcome.sent += result.uploaded.empty() ? 0 : 1;
            outcome.conflicts += result.action == Sync::Action::Conflict ? 1 : 0;
            if (!result.error.empty()) {
                outcome.error = result.error;
            }
        }
        return outcome;
    }));
}

void MainWindow::OnSaveBackupSettings() {
    const QString current = QString::fromStdString(config->ArnixValue("save_backup_dir"));
    if (!current.isEmpty()) {
        QMessageBox box(QMessageBox::Question, tr("Automatic Save Backup"),
                        tr("Saves are backed up to:\n%1\n\nArnix copies a game's saves there "
                           "each time you stop it and keeps the newest 10 copies per game.")
                            .arg(QDir::toNativeSeparators(current)),
                        QMessageBox::NoButton, this);
        auto* const change = box.addButton(tr("Change Folder"), QMessageBox::AcceptRole);
        auto* const off = box.addButton(tr("Turn Off"), QMessageBox::DestructiveRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == off) {
            config->SetArnixValue("save_backup_dir", {});
            config->SaveAllValues();
            return;
        }
        if (box.clickedButton() != change) {
            return;
        }
    }
    const QString folder = QFileDialog::getExistingDirectory(
        this, tr("Folder for save backups (a synced folder keeps them online)"),
        LikelySyncedFolder());
    if (folder.isEmpty()) {
        return;
    }
    const QString target = QDir(folder).filePath(QStringLiteral("Arnix Save Backups"));
    config->SetArnixValue("save_backup_dir", target.toStdString());
    config->SaveAllValues();
    QMessageBox::information(this, tr("Automatic Save Backup"),
                             tr("Saves will be backed up to:\n%1\n\nEach time you stop a game, "
                                "Arnix copies its saves there and keeps the newest 10 copies.")
                                 .arg(QDir::toNativeSeparators(target)));
}

void MainWindow::BackUpSavesOf(u64 title_id, const QString& title) {
    const std::string backup_dir = config->ArnixValue("save_backup_dir");
    if (backup_dir.empty()) {
        return;
    }
    // Copying runs off the UI thread; the saves are closed once emulation has stopped.
    (void)QtConcurrent::run(&arnix_pool, [this, title_id, name = title.toStdString(), root = PathOf(backup_dir),
                             stamp = Stamp()] {
        const auto result = FrontendCommon::BackUpSaves(SaveRoot(), title_id, name, root, stamp);
        if (!result.error.empty()) {
            LOG_ERROR(Frontend, "Save backup for {:016X} failed: {}", title_id, result.error);
            QMetaObject::invokeMethod(this, [this, error = Explain(result.error)] {
                ShowArnixMessage(tr("This game's save was not backed up: %1").arg(error));
            });
        } else if (!result.snapshot.empty()) {
            LOG_INFO(Frontend, "Backed up {} save files of {:016X} to {}", result.files, title_id,
                     Common::FS::PathToUTF8String(result.snapshot));
        }
    });
}

void MainWindow::OnRestoreSave() {
    if (emulation_running) {
        QMessageBox::information(this, tr("Restore a Save"),
                                 tr("Stop the game first. It would write its own save over the "
                                    "one you restore."));
        return;
    }
    if (arnix_pool.activeThreadCount() != 0) {
        QMessageBox::information(this, tr("Restore a Save"),
                                 tr("Arnix is still copying the saves of the last game. Try again "
                                    "in a moment."));
        return;
    }
    const auto sync_backups = SyncState() / "backups";
    auto entries = Backups::List(sync_backups, PathOf(config->ArnixValue("save_backup_dir")));
    if (entries.empty()) {
        QMessageBox::information(
            this, tr("Restore a Save"),
            tr("There are no save backups yet. Turn on Automatic Save Backup to keep a copy each "
               "time you stop a game. Save Sync also keeps every save it replaces."));
        return;
    }
    const auto name_of = [this](const Backups::Entry& entry) {
        const QString title = game_list->GameTitle(entry.title_id);
        return !title.isEmpty()      ? title
               : !entry.game.empty() ? QString::fromStdString(entry.game)
                                     : QStringLiteral("%1").arg(entry.title_id, 16, 16, QChar(u'0'));
    };
    RestoreDialog dialog(this, std::move(entries), name_of);
    if (dialog.exec() != QDialog::Accepted || dialog.Chosen() == nullptr) {
        return;
    }
    const Backups::Entry& entry = *dialog.Chosen();
    const auto profile = CurrentProfile();
    std::string error;
    if (Backups::Restore(entry, SaveRoot(),
                         Sync::SaveDir(SaveRoot(), entry.title_id, profile, Sync::Kind::Account),
                         sync_backups, Stamp(), error, IsProfile)) {
        LOG_INFO(Frontend, "Restored the save of {:016X} from {}", entry.title_id, entry.stamp);
        ShowArnixMessage(tr("The save of %1 is back.").arg(name_of(entry)));
        if (!config->ArnixValue("sync_dir").empty() &&
            Sync::BoundProfile(SyncState()) == profile.folder) {
            Sync::MarkPending(SyncState(), entry.title_id, profile);
            SendWaitingSaves(false);
        }
    } else {
        LOG_ERROR(Frontend, "Restoring the save of {:016X} failed: {}", entry.title_id, error);
        QMessageBox::warning(
            this, tr("Restore a Save"),
            tr("The save could not be restored: %1").arg(Explain(error)));
    }
}
