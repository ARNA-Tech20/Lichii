// SPDX-FileCopyrightText: Copyright 2026 Lichii Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStyle>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include "common/fs/path_util.h"
#include "common/scm_rev.h"
#include "core/core.h"
#include "lichii/bug_report_dialog.h"
#include "lichii/spotlight/notice.h"
#include "lichii/spotlight/theme.h"
#include "lichii/spotlight/widgets.h"

BugReportDialog::BugReportDialog(Core::System& system, QWidget* parent)
    : Spotlight::Dialog(parent), stop{std::make_shared<std::atomic<bool>>(false)},
      bundle{std::make_shared<Core::Nx2Debug::BugBundle>(
          system, Core::Nx2Debug::BugBundle::Options{.trigger = "ui"})},
      program_id{system.GetApplicationProcessProgramID()} {
    setWindowTitle(tr("Report a Bug"));
    SetIcon(u"bug", Spotlight::Color::Accent());
    SetCardWidth(505);

    capture = QtConcurrent::run([bundle = bundle, stop = stop] {
        try {
            bundle->Capture(*stop);
            return QString{};
        } catch (const std::exception& failure) {
            return QString::fromStdString(failure.what());
        }
    });

    auto* const layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);
    auto* const intro = new QLabel(
        tr("Describe what went wrong and what you expected. Lichii saves the log, settings, a "
           "screenshot and the next frame with its shaders to a local ZIP."));
    intro->setWordWrap(true);
    intro->setFont(Spotlight::Font(13, 400));
    Spotlight::SetTextColor(intro, Spotlight::Color::TextSecondary());
    layout->addWidget(intro);

    description = new QPlainTextEdit;
    description->setPlaceholderText(
        tr("For example: the sky turns white after the first cutscene in world 2."));
    description->setFont(Spotlight::Font(13, 400));
    description->setFixedHeight(82);
    layout->addWidget(description);

    auto* const privacy = new Spotlight::Notice;
    privacy->setText(tr("Send the report privately to the Lichii maintainers. It includes a "
                        "frame's game textures and shaders. User names in paths and online service "
                        "settings are left out."));
    layout->addWidget(privacy);

    status = new Spotlight::Notice;
    status->hide();
    layout->addWidget(status);
    for (auto** const label : {&frame_note, &dropped_note}) {
        *label = new QLabel;
        (*label)->setWordWrap(true);
        (*label)->setFont(Spotlight::Font(13, 400));
        Spotlight::SetTextColor(*label, Spotlight::Color::TextSecondary());
        (*label)->setTextInteractionFlags(Qt::TextSelectableByMouse);
        (*label)->hide();
        layout->addWidget(*label);
    }

    buttons = new QDialogButtonBox;
    save = buttons->addButton(tr("Save Report"), QDialogButtonBox::AcceptRole);
    save->setProperty("kind", QStringLiteral("primary"));
    buttons->addButton(QDialogButtonBox::Cancel);
    open_folder = new QPushButton(
        Spotlight::Icon(QStringLiteral("folder-open"), Spotlight::Color::Text(), 16),
        tr("Open Folder"));
    open_folder->setAutoDefault(false);
    open_folder->hide();
    // Arnix: reports go to the fork's issue tracker. Issues are public, so the page asks for
    // the log only; the ZIP holds game textures and shaders.
    open_issue = new QPushButton(tr("Open GitHub Issue"));
    open_issue->setAutoDefault(false);
    open_issue->hide();
    auto* const button_row = new QHBoxLayout;
    button_row->setContentsMargins(0, 12, 0, 0);
    button_row->addWidget(open_folder);
    button_row->addWidget(open_issue);
    button_row->addWidget(buttons, 1);
    layout->addLayout(button_row);

    connect(save, &QPushButton::clicked, this, &BugReportDialog::Save);
    connect(buttons, &QDialogButtonBox::rejected, this, &BugReportDialog::reject);
    connect(open_folder, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(
            Core::Nx2Debug::BugBundle::DefaultDirectory().generic_string())));
    });
    connect(open_issue, &QPushButton::clicked, this, [this] {
        const QString what = description->toPlainText().trimmed();
        QString body = tr("**What happened**\n%1\n\n**Build:** %2\n**Game program id:** %3\n\n"
                          "Attach `eden_log.txt` from the log folder that opened (drag it here). Do not "
                          "attach the report ZIP: it contains game textures and shaders.")
                           .arg(what.isEmpty() ? tr("(describe it here)") : what,
                                QString::fromUtf8(Common::g_build_fullname),
                                QStringLiteral("%1").arg(program_id, 16, 16, QLatin1Char('0'))
                                    .toUpper());
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("title"), what.left(80).section(QLatin1Char('\n'), 0, 0));
        query.addQueryItem(QStringLiteral("body"), body);
        QUrl url(QStringLiteral("https://github.com/ARNA-Tech20/Lichii/issues/new"));
        url.setQuery(query);
        QDesktopServices::openUrl(url);
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(
            Common::FS::GetEdenPath(Common::FS::EdenPath::LogDir).generic_string())));
    });
    connect(&writer, &QFutureWatcher<Written>::finished, this,
            [this] { ShowResult(writer.result()); });
}

BugReportDialog::~BugReportDialog() {
    StopCapture();
    writer.waitForFinished();
}

void BugReportDialog::showEvent(QShowEvent* event) {
    Spotlight::Dialog::showEvent(event);
    FitHeight();
}

void BugReportDialog::FitHeight() {
    resize(width(), heightForWidth(width()));
}

void BugReportDialog::StopCapture() {
    stop->store(true);
    capture.waitForFinished();
}

void BugReportDialog::Save() {
    writing = true;
    save->setEnabled(false);
    description->setReadOnly(true);
    buttons->button(QDialogButtonBox::Cancel)->setEnabled(false);
    status->SetTone(Spotlight::Notice::Tone::Neutral);
    status->setText(tr("Writing the report. The frame capture can take a minute in a busy scene."));
    status->show();
    FitHeight();
    writer.setFuture(QtConcurrent::run([bundle = bundle, capture = capture,
                                        text = description->toPlainText().toStdString()] {
        Written written;
        QFuture<QString> pending = capture;
        written.error = pending.result();
        if (!written.error.isEmpty()) {
            return written;
        }
        try {
            written.result = bundle->Write(text);
        } catch (const std::exception& failure) {
            written.error = QString::fromStdString(failure.what());
        }
        return written;
    }));
}

void BugReportDialog::ShowResult(const Written& written) {
    writing = false;
    auto* const close = buttons->button(QDialogButtonBox::Cancel);
    close->setEnabled(true);
    close->setText(tr("Close"));
    close->setProperty("kind", QStringLiteral("primary"));
    close->style()->unpolish(close);
    close->style()->polish(close);
    save->hide();
    if (!written.error.isEmpty()) {
        status->SetTone(Spotlight::Notice::Tone::Error);
        status->setText(tr("The report could not be written: %1").arg(written.error));
        FitHeight();
        return;
    }
    status->SetTone(Spotlight::Notice::Tone::Success);
    status->setText(tr("Saved %1 (%2 MiB).")
                        .arg(QString::fromStdString(written.result.path.generic_string()))
                        .arg(static_cast<double>(written.result.bytes) / (1 << 20), 0, 'f', 1));
    frame_note->setText(
        tr("No frame capture: %1.").arg(QString::fromStdString(written.result.frame_error)));
    frame_note->setHidden(written.result.frame_error.empty());
    dropped_note->setText(tr("Left out to fit the size limit: %1")
                              .arg(QString::number(written.result.dropped.size())));
    dropped_note->setHidden(written.result.dropped.empty());
    open_folder->show();
    open_issue->show();
    FitHeight();
}

void BugReportDialog::reject() {
    if (!writing) {
        QDialog::reject();
    }
}
