// SPDX-License-Identifier: GPL-3.0-or-later

// Arnix's part of MainWindow that shares shaders and settings between the player's devices through
// the Save Sync folder. Reading and writing there runs on arnix_pool: a cloud folder that has to
// fetch a file first, or a network share, can take long to answer.

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QSaveFile>
#include <QSysInfo>
#include <QTimer>
#include <QtConcurrentRun>

#include <fmt/format.h>

#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/settings.h"
#include "frontend_common/save_restore.h"
#include "frontend_common/shared_settings.h"
#ifdef HAS_RESHADE
#include "lichii/arnix_look.h"
#endif
#include "lichii/arnix_start_gate.h"
#include "lichii/game/game_list.h"
#include "lichii/main_window.h"
#include "qt_common/config/qt_config.h"
#include "qt_common/config/uisettings.h"
#include "video_core/shader_cache_v2/cache.h"
#include "video_core/shader_cache_v2/cache_share.h"

namespace {

namespace fs = std::filesystem;
namespace Shared = FrontendCommon::SharedSettings;
namespace V2 = VideoCommon::ShaderCacheV2;

constexpr const char* CoverKey = "steamgriddb_key";

/// Where a game's shaders are on this PC and in the shared folder. The records hold the game's own
/// programs and pipeline states; at boot the renderer leaves out the states this graphics card
/// can't do, so any card can take any other's. The format version is part of the path: an older
/// build's cache can't get in the way of a newer one's.
struct ShaderPlaces {
    fs::path local;
    fs::path whole;
    fs::path pieces;
    fs::path older; ///< Builds up to 55 kept one file per graphics card, a folder deeper.

    ShaderPlaces(const std::string& sync_dir, u64 title_id) {
        const std::string version = fmt::format("v{}", V2::FormatVersion);
        const std::string title = fmt::format("{:016X}", title_id);
        const fs::path root{std::u8string(sync_dir.begin(), sync_dir.end())};
        local = Common::FS::GetEdenPath(Common::FS::EdenPath::ShaderDir) /
                fmt::format("{:016x}", title_id) / V2::FileName;
        whole = root / "shaders" / version / (title + ".bin");
        pieces = root / "shaders" / version / title;
        older = root / "Arnix Sync" / "shaders" / version;
    }

    std::vector<fs::path> Files() const {
        std::vector<fs::path> files = V2::SharedCacheFiles(whole, pieces);
        std::error_code ec;
        for (auto it = fs::directory_iterator(older, ec); !ec && it != fs::directory_iterator();
             it.increment(ec)) {
            if (const fs::path file = it->path() / whole.filename(); fs::exists(file, ec)) {
                files.push_back(file);
            }
        }
        return files;
    }
};

/// Changes whenever one of the files does
std::string StampOf(const std::vector<fs::path>& files) {
    std::string stamp;
    std::error_code ec;
    for (const fs::path& file : files) {
        const auto written = fs::last_write_time(file, ec);
        stamp += fmt::format("{}_{} ", fs::file_size(file, ec), written.time_since_epoch().count());
    }
    return stamp;
}

struct TakenShaders {
    u64 added{};
    std::string stamp; ///< Of files that hold nothing new any more
};

} // namespace

bool MainWindow::WaitBeforeGame(const QFuture<void>& work, ArnixStartGate& gate,
                                const QString& text) {
    QEventLoop loop;
    QFutureWatcher<void> watcher;
    connect(&watcher, &QFutureWatcher<void>::finished, &loop, &QEventLoop::quit);
    watcher.setFuture(work);
    // Mostly it takes no time at all, and a window that flashes by would only disturb.
    QTimer::singleShot(400, &loop, &QEventLoop::quit);
    if (!work.isFinished()) {
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    }
    if (work.isFinished()) {
        return true;
    }
    QProgressDialog progress(text, tr("Start Without Waiting"), 0, 0, this);
    progress.setWindowTitle(tr("Save Sync"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setWindowFlag(Qt::WindowCloseButtonHint, false);
    progress.setMinimumDuration(0);
    bool skipped = false;
    connect(&progress, &QProgressDialog::canceled, &loop, [&] {
        skipped = true;
        loop.quit();
    });
    QTimer look_again; // For a window that has to close meanwhile
    connect(&look_again, &QTimer::timeout, &loop, &QEventLoop::quit);
    look_again.start(250);
    progress.show();
    while (!work.isFinished() && !skipped && !close_pending) {
        loop.exec();
    }
    if (work.isFinished()) {
        return true;
    }
    gate.Close();
    LOG_WARNING(Frontend, "The game starts without waiting for the shared folder");
    return false;
}

bool MainWindow::TakeSharedShaders(u64 title_id) {
    const std::string sync_dir = config->ArnixValue("sync_dir");
    if (title_id == 0 || sync_dir.empty() || config->ArnixValue("shader_share") == "off") {
        return true;
    }
    const std::string seen_key = fmt::format("shaders_seen_{:016X}", title_id);
    auto gate = std::make_shared<ArnixStartGate>();
    auto taken = std::make_shared<TakenShaders>();
    const auto work = QtConcurrent::run(&arnix_pool, [places = ShaderPlaces(sync_dir, title_id),
                                                      seen = config->ArnixValue(seen_key), gate,
                                                      taken, title_id] {
        if (gate->IsClosed()) {
            return;
        }
        // The same files as last time hold nothing new; reading them again would only delay the
        // boot.
        const auto files = places.Files();
        const std::string stamp = StampOf(files);
        if (stamp.empty() || stamp == seen) {
            return;
        }
        const auto result = V2::AddMissingRecords(
            places.local, files,
            [&gate](const std::function<void()>& write) { return gate->Run(write); });
        taken->added = result.added;
        if (result.status == V2::WriteResult::Written) {
            taken->stamp = stamp;
        }
        LOG_INFO(Frontend, "Arnix: {} shader records for {:016X} from the sync folder ({})",
                 result.added, title_id, static_cast<int>(result.status));
    });
    if (!WaitBeforeGame(work, *gate, tr("Getting the shaders your other PCs have built..."))) {
        return !close_pending;
    }
    if (taken->added != 0) {
        ShowArnixMessage(
            tr("Shaders built on another PC were brought in: less stutter this time."));
    }
    if (!taken->stamp.empty()) {
        config->SetArnixValue(seen_key, taken->stamp);
    }
    return true;
}

void MainWindow::SendShaders(u64 title_id) {
    const std::string sync_dir = config->ArnixValue("sync_dir");
    if (title_id == 0 || sync_dir.empty() || config->ArnixValue("shader_share") == "off") {
        return;
    }
    const std::string name =
        FrontendCommon::SaveBackups::StampFrom(QDateTime::currentDateTime()
                                                   .toString(QStringLiteral("yyyyMMdd-HHmmss"))
                                                   .toStdString(),
                                               QSysInfo::machineHostName().toStdString()) +
        ".bin";
    (void)QtConcurrent::run(&arnix_pool, [places = ShaderPlaces(sync_dir, title_id), name, title_id,
                                          sync_dir] {
        // Never made here: while a cloud drive isn't mounted, that would start an empty one.
        std::error_code ec;
        if (!fs::is_directory(fs::path{std::u8string(sync_dir.begin(), sync_dir.end())}, ec)) {
            return;
        }
        const auto result = V2::SendMissingRecords(places.whole, places.pieces, name, places.local);
        LOG_INFO(Frontend, "Arnix: {} shader records for {:016X} sent to the sync folder ({})",
                 result.added, title_id, static_cast<int>(result.status));
    });
}

void MainWindow::SyncSharedSettings() {
    const QString dir = QString::fromStdString(config->ArnixValue("sync_dir"));
    if (dir.isEmpty()) {
        MergeSharedSettings({}, {}); // Remember when it changed, for when Save Sync is turned on
        return;
    }
    const QString path = dir + QStringLiteral("/settings.txt");
    using File = std::pair<bool, QByteArray>; // Whether the folder is there, and the file
    auto* const watcher = new QFutureWatcher<File>(this);
    connect(watcher, &QFutureWatcher<File>::finished, this, [this, watcher, path] {
        watcher->deleteLater();
        const File file = watcher->result();
        MergeSharedSettings(file.first ? std::make_optional(file.second) : std::nullopt, path);
    });
    watcher->setFuture(QtConcurrent::run(&arnix_pool, [dir, path] {
        QFile file(path);
        if (file.exists() && !file.open(QIODevice::ReadOnly)) {
            return File{false, {}}; // Not readable now: it must not pass for an empty one
        }
        return File{QDir(dir).exists(), file.isOpen() ? file.readAll() : QByteArray{}};
    }));
}

void MainWindow::MergeSharedSettings(const std::optional<QByteArray>& file, const QString& path) {
    const auto remembered = Shared::Parse(config->ArnixValue("shared_state"));
    const Shared::Values before = Shared::Present(remembered);

    // What this PC has now
    Shared::Values current;
    if (const auto& key = UISettings::values.steamgriddb_api_key.GetValue(); !key.empty()) {
        current.emplace(CoverKey, key);
    }
#ifdef HAS_RESHADE
    current.merge(ArnixLook::AllColours(*config));
    for (const auto& [key, look] : ArnixLook::AllLooks(*config)) {
        if (look != ArnixLook::CustomName) {
            current.emplace(key, look);
        } else if (const auto it = before.find(key); it != before.end()) {
            current.insert(*it); // Effects of the player's own stay on this PC.
        }
    }
#else
    for (const auto& setting : before) {
        if (setting.first != CoverKey) {
            current.insert(setting);
        }
    }
#endif

    // Builds up to 59 had one time for all of them.
    const u64 older = std::strtoull(config->ArnixValue("shared_updated").c_str(), nullptr, 10);
    const std::string text = file ? file->toStdString() : std::string{};
    const auto shared = Shared::Parse(text);
    const auto merged = Shared::Merge(
        Shared::Update(remembered, current,
                       static_cast<u64>(QDateTime::currentMSecsSinceEpoch()),
                       std::max<u64>(older, 1)),
        shared);
    const Shared::Values now = Shared::Present(merged);
    if (now != current) {
        LOG_INFO(Frontend, "Taking settings from the Save Sync folder");
        const auto cover = now.find(CoverKey);
        const std::string key = cover == now.end() ? std::string{} : cover->second;
        const bool new_key = key != UISettings::values.steamgriddb_api_key.GetValue();
        UISettings::values.steamgriddb_api_key.SetValue(key);
#ifdef HAS_RESHADE
        std::map<std::string, std::string> colours;
        std::map<std::string, std::string> looks;
        for (const auto& [name, value] : now) {
            if (name.starts_with("colour")) {
                colours.emplace(name, value);
            } else if (name.starts_with("look_")) {
                looks.emplace(name, value);
            }
        }
        ArnixLook::ReplaceColours(*config, colours);
        ArnixLook::ReplaceLooks(*config, looks, before);
#endif
        if (new_key) {
            game_list->QueueArtworkLookups();
        }
    }
    config->SetArnixValue("shared_state", Shared::Write(merged));
    config->SaveAllValues();
    if (!file || merged == shared) {
        return;
    }
    (void)QtConcurrent::run(&arnix_pool, [path, content = Shared::Write(merged, text)] {
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) ||
            out.write(QByteArray::fromStdString(content)) < 0 || !out.commit()) {
            LOG_WARNING(Frontend, "The shared settings could not be written: {}",
                        out.errorString().toStdString());
        }
    });
}
