// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPointer>
#include <QStringList>
#include <QWidget>

class QPropertyAnimation;
class QTimer;

/// Arnix: a short message over the window that can be read wherever the player is: the library,
/// the loading screen, a game in fullscreen and Big Picture. (The status bar is only there while a
/// game runs in a window.) Messages that come together are shown one after the other.
class ArnixToast final : public QWidget {
    Q_OBJECT

public:
    explicit ArnixToast(QWidget* parent);

    /// Shows `text` near the bottom of `anchor`'s window, or once it can be seen again.
    void ShowMessage(QWidget* anchor, const QString& text);

    /// The message on screen, empty when there is none.
    QString Current() const {
        return isVisible() ? text : QString{};
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void Next();
    void Position();

    QPointer<QWidget> anchor;
    QStringList waiting;
    QString text;
    qreal scale = 1.0;
    QTimer* timer;
    QPropertyAnimation* fade;
};
