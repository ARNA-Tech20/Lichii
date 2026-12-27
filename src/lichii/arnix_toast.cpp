// SPDX-License-Identifier: GPL-3.0-or-later

#include "lichii/arnix_toast.h"

#include <algorithm>
#include <QEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QTimer>

#include "lichii/spotlight/big_picture.h"
#include "lichii/spotlight/game_overlay_scale.h"
#include "lichii/spotlight/theme.h"

namespace {

constexpr int Padding = 16;
constexpr int IconSize = 20;
constexpr int IconGap = 12;
constexpr int MaxTextWidth = 420;
/// Messages past these are dropped: old news by the time they could be read
constexpr int MaxWaiting = 4;
constexpr int RetryMs = 1000;

Qt::WindowFlags Flags() {
    // As FullscreenHint: Big Picture's window is above ordinary tool windows.
    return (Spotlight::IsBigPictureActive() ? Qt::ToolTip : Qt::Tool) | Qt::FramelessWindowHint |
           Qt::NoDropShadowWindowHint | Qt::WindowTransparentForInput |
           Qt::WindowDoesNotAcceptFocus;
}

/// Long enough to read: about 15 characters a second, and never a blink.
int ReadingTime(const QString& text) {
    return std::clamp(2500 + static_cast<int>(text.size()) * 65, 5000, 14000);
}

} // namespace

ArnixToast::ArnixToast(QWidget* parent)
    : QWidget(parent, Flags()), timer(new QTimer(this)),
      fade(new QPropertyAnimation(this, "windowOpacity", this)) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    timer->setSingleShot(true);
    fade->setDuration(300);
    fade->setStartValue(1.0);
    fade->setEndValue(0.0);
    connect(timer, &QTimer::timeout, this, [this] {
        if (isVisible()) {
            fade->start();
        } else {
            Next();
        }
    });
    connect(fade, &QPropertyAnimation::finished, this, [this] {
        hide();
        Next();
    });
}

void ArnixToast::ShowMessage(QWidget* widget, const QString& message) {
    if (widget == nullptr || message.isEmpty() || message == Current() ||
        waiting.contains(message)) {
        return;
    }
    if (anchor != nullptr) {
        anchor->removeEventFilter(this);
    }
    anchor = widget->window();
    anchor->installEventFilter(this);
    waiting << message;
    while (waiting.size() > MaxWaiting) {
        waiting.removeFirst();
    }
    if (!isVisible()) {
        Next();
    }
}

void ArnixToast::Next() {
    if (waiting.isEmpty()) {
        return;
    }
    if (anchor == nullptr || !anchor->isVisible() || anchor->isMinimized()) {
        timer->start(RetryMs);
        return;
    }
    text = waiting.takeFirst();
    setAccessibleName(text);
    if (parentWidget() != anchor || windowType() != (Flags() & Qt::WindowType_Mask)) {
        setParent(anchor, Flags());
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
    }
    fade->stop();
    setWindowOpacity(1.0);
    Position();
    show();
    raise();
    timer->start(ReadingTime(text));
}

void ArnixToast::Position() {
    if (anchor == nullptr) {
        return;
    }
    scale = Spotlight::GameOverlayScale(anchor->size());
    const int side = qRound(20 * scale);
    const QFontMetrics metrics(Spotlight::Font(14, 600));
    const int extra = Padding + IconSize + IconGap + Padding;
    const int room = std::max(120, qRound((anchor->width() - side * 2) / scale) - extra);
    const QRect needed = metrics.boundingRect(QRect{0, 0, std::min(MaxTextWidth, room), 4000},
                                              Qt::TextWordWrap, text);
    const QSize card{needed.width() + 2 + extra,
                     std::max(IconSize, needed.height()) + Padding * 2 - 6};
    setFixedSize(card * scale);
    move(anchor->mapToGlobal(QPoint{(anchor->width() - width()) / 2,
                                    anchor->height() - height() - qRound(56 * scale)}));
}

bool ArnixToast::eventFilter(QObject* watched, QEvent* event) {
    if (watched == anchor && isVisible()) {
        switch (event->type()) {
        case QEvent::Resize:
        case QEvent::Move:
            Position();
            break;
        case QEvent::Hide:
            hide();
            timer->start(RetryMs);
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ArnixToast::paintEvent(QPaintEvent*) {
    using namespace Spotlight;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    const QRectF card{QPointF{}, QSizeF{size()} / scale};
    painter.setPen(QPen(Color::MenuStroke(), 1));
    painter.setBrush(Color::WithAlpha(Color::HudSolid(), 0xf5));
    painter.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 16, 16);
    painter.drawPixmap(QPointF{qreal(Padding), (card.height() - IconSize) / 2},
                       IconPixmap(u"info", IconSize, Color::Accent(), devicePixelRatioF() * scale));
    painter.setFont(Font(14, 600));
    painter.setPen(Color::Text());
    const qreal left = Padding + IconSize + IconGap;
    painter.drawText(QRectF{left, 0, card.width() - left - Padding + 2, card.height()},
                     Qt::AlignVCenter | Qt::TextWordWrap, text);
}
