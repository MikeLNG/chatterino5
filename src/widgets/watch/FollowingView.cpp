// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/FollowingView.hpp"

#include "Application.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "singletons/WindowManager.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainer.hpp"
#include "widgets/watch/LayoutPicker.hpp"
#include "widgets/watch/WatchWindow.hpp"
#include "widgets/Window.hpp"

#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace chatterino::watch {

namespace {

constexpr int MARGIN = 12;
constexpr int SPACING = 12;
constexpr int MIN_CARD_WIDTH = 250;
constexpr int INFO_HEIGHT = 66;
constexpr int AVATAR = 36;

const QColor ACCENT("#9146ff");
const QColor CATEGORY("#bf94ff");
const QColor LIVE_RED("#eb0400");

struct Colours {
    QColor card;
    QColor cardHover;
    QColor text;
    QColor dim;
    QColor placeholder;
};

Colours colours()
{
    if (getTheme()->isLightTheme())
    {
        return {QColor("#f2f2f4"), QColor("#e6e6ea"), QColor("#0e0e10"),
                QColor("#53535f"), QColor("#d6d6dc")};
    }
    return {QColor("#1f1f23"), QColor("#26262c"), QColor("#efeff1"),
            QColor("#adadb8"), QColor("#34343c")};
}

QString uptimeText(const QDateTime &started)
{
    if (!started.isValid())
    {
        return {};
    }
    auto secs = started.secsTo(QDateTime::currentDateTimeUtc());
    secs = std::max<qint64>(secs, 0);
    return QString("%1:%2")
        .arg(secs / 3600)
        .arg((secs % 3600) / 60, 2, 10, QChar('0'));
}

QString viewersText(int viewers)
{
    if (viewers >= 1000)
    {
        double k = viewers / 1000.0;
        return QString("%1K viewers")
            .arg(k >= 100 ? QString::number(int(k))
                          : QString::number(k, 'f', 1));
    }
    return QString("%1 viewers").arg(viewers);
}

void drawPill(QPainter &p, const QRectF &r, const QColor &bg)
{
    QPainterPath path;
    path.addRoundedRect(r, 3, 3);
    p.fillPath(path, bg);
}

WatchLayout clampLayout(int value)
{
    if (value < 0 || value > static_cast<int>(WatchLayout::DualStacked))
    {
        return WatchLayout::Single;
    }
    return static_cast<WatchLayout>(value);
}

void openChatTab(const QString &login)
{
    auto &notebook = getApp()->getWindows()->getMainWindow().getNotebook();
    auto *tab = notebook.addPage(true);
    tab->appendNewSplit(false)->setChannel(
        getApp()->getTwitch()->getOrAddChannel(login));
}

}  // namespace

// StreamCardGrid

StreamCardGrid::StreamCardGrid(QWidget *parent)
    : QWidget(parent)
{
    this->setMouseTracking(true);
    this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void StreamCardGrid::setStreams(const QList<LiveStream> &streams)
{
    this->streams_ = streams;
    this->hovered_ = -1;
    this->updateHeight();
    this->update();
}

StreamCardGrid::Geometry StreamCardGrid::geometry(int width) const
{
    Geometry g;
    int usable = std::max(width - 2 * MARGIN, MIN_CARD_WIDTH);
    g.columns = std::max(1, (usable + SPACING) / (MIN_CARD_WIDTH + SPACING));
    g.cardWidth = (usable - (g.columns - 1) * SPACING) / g.columns;
    g.thumbHeight = g.cardWidth * 9 / 16;
    g.cardHeight = g.thumbHeight + INFO_HEIGHT;
    return g;
}

QRect StreamCardGrid::cardRect(int index, const Geometry &g) const
{
    int row = index / g.columns;
    int col = index % g.columns;
    return {MARGIN + col * (g.cardWidth + SPACING),
            MARGIN + row * (g.cardHeight + SPACING), g.cardWidth, g.cardHeight};
}

int StreamCardGrid::cardAt(const QPoint &pos) const
{
    auto g = this->geometry(this->width());
    for (int i = 0; i < this->streams_.size(); i++)
    {
        if (this->cardRect(i, g).contains(pos))
        {
            return i;
        }
    }
    return -1;
}

void StreamCardGrid::updateHeight()
{
    auto g = this->geometry(this->width());
    int rows = (int(this->streams_.size()) + g.columns - 1) / g.columns;
    int height =
        rows == 0 ? 0 : 2 * MARGIN + rows * g.cardHeight + (rows - 1) * SPACING;
    if (this->minimumHeight() != height)
    {
        this->setFixedHeight(height);
    }
}

void StreamCardGrid::resizeEvent(QResizeEvent * /*event*/)
{
    this->updateHeight();
}

void StreamCardGrid::paintEvent(QPaintEvent *event)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const auto c = colours();
    const auto g = this->geometry(this->width());
    const auto &feed = FollowingFeed::instance();
    const QFont base = this->font();
    QFont bold = base;
    bold.setBold(true);
    QFont small = base;
    small.setPointSizeF(base.pointSizeF() * 0.9);

    for (int i = 0; i < this->streams_.size(); i++)
    {
        const auto rect = this->cardRect(i, g);
        if (!rect.intersects(event->rect()))
        {
            continue;
        }
        const auto &s = this->streams_[i];
        const bool hover = i == this->hovered_;

        QPainterPath cardPath;
        cardPath.addRoundedRect(QRectF(rect), 6, 6);
        p.fillPath(cardPath, hover ? c.cardHover : c.card);

        // Thumbnail, cropped to 16:9
        QRect thumb(rect.x(), rect.y(), rect.width(), g.thumbHeight);
        p.save();
        QPainterPath thumbPath;
        thumbPath.addRoundedRect(QRectF(thumb), 6, 6);
        thumbPath.addRect(
            QRectF(thumb.x(), thumb.bottom() - 6, thumb.width(), 7));
        p.setClipPath(thumbPath.simplified());
        auto pixmap = feed.thumbnail(s.login);
        if (pixmap.isNull())
        {
            p.fillRect(thumb, c.placeholder);
        }
        else
        {
            auto scaled = pixmap.scaled(
                thumb.size() * this->devicePixelRatioF(),
                Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            scaled.setDevicePixelRatio(this->devicePixelRatioF());
            QSizeF logical = scaled.deviceIndependentSize();
            QPointF topLeft(
                thumb.x() + (thumb.width() - logical.width()) / 2,
                thumb.y() + (thumb.height() - logical.height()) / 2);
            p.drawPixmap(topLeft, scaled);
        }
        if (hover)
        {
            // Play hint
            QPointF centre = thumb.center();
            p.setBrush(QColor(0, 0, 0, 130));
            p.setPen(Qt::NoPen);
            p.drawEllipse(centre, 26, 26);
            QPolygonF tri;
            tri << centre + QPointF(-8, -12) << centre + QPointF(14, 0)
                << centre + QPointF(-8, 12);
            p.setBrush(Qt::white);
            p.drawPolygon(tri);
        }
        p.restore();

        // Uptime, top left
        p.setFont(small);
        QFontMetrics sm(small);
        auto uptime = uptimeText(s.started);
        if (!uptime.isEmpty())
        {
            QRectF pill(thumb.x() + 8, thumb.y() + 8,
                        sm.horizontalAdvance(uptime) + 22, sm.height() + 4);
            drawPill(p, pill, QColor(0, 0, 0, 170));
            p.setBrush(LIVE_RED);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(pill.x() + 8, pill.center().y()), 3.5, 3.5);
            p.setPen(Qt::white);
            p.drawText(pill.adjusted(15, 0, 0, 0), Qt::AlignVCenter, uptime);
        }

        // Viewers, bottom left
        auto viewers = viewersText(s.viewers);
        QRectF viewersPill(thumb.x() + 8,
                           thumb.bottom() - 8 - (sm.height() + 4),
                           sm.horizontalAdvance(viewers) + 12, sm.height() + 4);
        drawPill(p, viewersPill, QColor(0, 0, 0, 170));
        p.setPen(Qt::white);
        p.drawText(viewersPill, Qt::AlignCenter, viewers);

        // Queue position, top right
        int queued =
            this->showQueue ? WatchQueue::instance().positionOf(s.login) : 0;
        if (queued != 0)
        {
            QRectF badge(thumb.right() - 8 - 28, thumb.y() + 8, 28, 28);
            p.setBrush(ACCENT);
            p.setPen(QPen(Qt::white, 2));
            p.drawEllipse(badge);
            p.setFont(bold);
            p.setPen(Qt::white);
            p.drawText(badge, Qt::AlignCenter, QString::number(queued));
        }

        // Avatar
        QRectF avatarRect(rect.x() + 10, thumb.bottom() + 12, AVATAR, AVATAR);
        auto avatar = feed.avatar(s.login);
        p.save();
        QPainterPath circle;
        circle.addEllipse(avatarRect);
        p.setClipPath(circle);
        if (avatar.isNull())
        {
            p.fillRect(avatarRect, ACCENT);
            p.setPen(Qt::white);
            p.setFont(bold);
            p.drawText(avatarRect, Qt::AlignCenter,
                       s.displayName.left(1).toUpper());
        }
        else
        {
            p.drawPixmap(avatarRect.toRect(), avatar);
        }
        p.restore();

        // Name, title, category
        int textX = int(avatarRect.right()) + 10;
        int textW = rect.right() - 10 - textX;
        int y = thumb.bottom() + 8;
        QFontMetrics bm(bold);
        QFontMetrics fm(base);

        p.setFont(bold);
        int nameX = textX;
        int nameW = textW;
        if (isFavouriteChannel(s.login))
        {
            const QString star = QStringLiteral("★ ");
            p.setPen(QColor("#f5c518"));
            p.drawText(QRect(nameX, y, nameW, bm.height()), Qt::AlignLeft,
                       star);
            nameX += bm.horizontalAdvance(star);
            nameW -= bm.horizontalAdvance(star);
        }
        p.setPen(c.text);
        p.drawText(
            QRect(nameX, y, nameW, bm.height()), Qt::AlignLeft,
            bm.elidedText(s.displayName.isEmpty() ? s.login : s.displayName,
                          Qt::ElideRight, nameW));
        y += bm.height() + 1;

        p.setFont(base);
        p.setPen(c.dim);
        p.drawText(QRect(textX, y, textW, fm.height()), Qt::AlignLeft,
                   fm.elidedText(s.title, Qt::ElideRight, textW));
        y += fm.height() + 1;

        p.setFont(small);
        p.setPen(CATEGORY);
        p.drawText(QRect(textX, y, textW, sm.height()), Qt::AlignLeft,
                   sm.elidedText(s.game, Qt::ElideRight, textW));

        if (hover)
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(ACCENT, 2));
            p.drawRoundedRect(QRectF(rect).adjusted(1, 1, -1, -1), 6, 6);
        }
    }
}

void StreamCardGrid::mouseMoveEvent(QMouseEvent *event)
{
    int i = this->cardAt(event->pos());
    if (i != this->hovered_)
    {
        this->hovered_ = i;
        this->setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (i >= 0)
        {
            const auto &s = this->streams_[i];
            this->setToolTip(
                QString("%1\n%2\n%3").arg(s.displayName, s.title, s.game));
        }
        else
        {
            this->setToolTip({});
        }
        this->update();
    }
}

void StreamCardGrid::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
    {
        return;
    }
    int i = this->cardAt(event->pos());
    if (i >= 0 && this->onClick)
    {
        // Copy: the handler may refresh the list.
        auto login = this->streams_[i].login;
        this->onClick(login);
    }
}

void StreamCardGrid::mousePressEvent(QMouseEvent *event)
{
    // Keep presses here: unhandled ones travel up to the notebook, whose
    // right-click shows the tab menu instead of the card's.
    event->accept();
    if (event->button() == Qt::RightButton)
    {
        int i = this->cardAt(event->pos());
        if (i >= 0 && this->onContextMenu)
        {
            auto login = this->streams_[i].login;
            this->onContextMenu(login, event->globalPosition().toPoint());
        }
    }
}

void StreamCardGrid::contextMenuEvent(QContextMenuEvent *event)
{
    // Mouse right-clicks are handled on press; this is the menu key.
    event->accept();
    if (event->reason() == QContextMenuEvent::Mouse)
    {
        return;
    }
    int i = this->hovered_;
    if (i >= 0 && i < this->streams_.size() && this->onContextMenu)
    {
        auto login = this->streams_[i].login;
        this->onContextMenu(login, event->globalPos());
    }
}

void StreamCardGrid::leaveEvent(QEvent * /*event*/)
{
    if (this->hovered_ != -1)
    {
        this->hovered_ = -1;
        this->setCursor(Qt::ArrowCursor);
        this->update();
    }
}

// FollowingView

FollowingView::FollowingView(Mode mode, QWidget *parent)
    : QWidget(parent)
    , mode_(mode)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto &feed = FollowingFeed::instance();
    auto &queue = WatchQueue::instance();

    // Queue bar
    if (mode == Mode::Tab)
    {
        this->queueBar_ = new QWidget;
        this->queueBar_->setObjectName("watchQueueBar");
        this->queueBar_->setAttribute(Qt::WA_StyledBackground);
        this->queueBar_->setStyleSheet(
            "#watchQueueBar { background: rgba(145, 70, 255, 0.14); "
            "border-bottom: 1px solid rgba(145, 70, 255, 0.5); }");
        auto *bar = new QHBoxLayout(this->queueBar_);
        bar->setContentsMargins(MARGIN, 8, MARGIN, 8);
        bar->setSpacing(10);

        auto *title = new QLabel("<b>Queue</b>");
        this->queueDiagram_ = new LayoutDiagram;
        this->queueDiagram_->setCompact(true);
        this->queueDiagram_->setMinimumSize(64, 64);
        this->queueDiagram_->setFixedSize(64, 64);
        this->queueLayoutLabel_ = new QLabel;
        this->queueChips_ = new QHBoxLayout;
        this->queueChips_->setSpacing(6);

        auto *clear = new QPushButton("Clear");
        auto *watch = new QPushButton("▶ Watch");
        watch->setDefault(true);
        watch->setToolTip("Adjust quality and volume, then open a new Watch "
                          "window with the queue");
        QObject::connect(clear, &QPushButton::clicked, this, [] {
            WatchQueue::instance().clear();
        });
        QObject::connect(watch, &QPushButton::clicked, this, [this] {
            this->watchQueue();
        });

        bar->addWidget(title);
        bar->addWidget(this->queueDiagram_);
        bar->addWidget(this->queueLayoutLabel_);
        bar->addSpacing(6);
        bar->addLayout(this->queueChips_);
        bar->addStretch(1);
        bar->addWidget(clear);
        bar->addWidget(watch);
        root->addWidget(this->queueBar_);
    }

    // Typed channel (picker)
    if (mode == Mode::Picker)
    {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(MARGIN, MARGIN, MARGIN, 0);
        this->typed_ = new QLineEdit;
        this->typed_->setPlaceholderText(
            "Or type any channel (or paste a twitch.tv link)");
        auto *add = new QPushButton("Add");
        QObject::connect(this->typed_, &QLineEdit::returnPressed, this, [this] {
            this->submitTyped();
        });
        QObject::connect(add, &QPushButton::clicked, this, [this] {
            this->submitTyped();
        });
        row->addWidget(this->typed_, 1);
        row->addWidget(add);
        root->addLayout(row);
    }

    // Header
    {
        this->header_ = new QWidget;
        auto *row = new QHBoxLayout(this->header_);
        row->setContentsMargins(MARGIN, 8, MARGIN, 8);
        row->setSpacing(10);
        auto *live = new QLabel("<b>Live now</b>");
        this->countLabel_ = new QLabel;
        this->countLabel_->setStyleSheet("color: gray");
        this->refreshButton_ = new QPushButton("⟳ Refresh");
        this->refreshButton_->setToolTip(
            "Refreshes by itself every minute while shown");
        QObject::connect(this->refreshButton_, &QPushButton::clicked, this, [] {
            FollowingFeed::instance().refresh();
        });
        this->hintLabel_ = new QLabel;
        this->hintLabel_->setStyleSheet("color: gray");
        row->addWidget(live);
        row->addWidget(this->countLabel_);
        row->addWidget(this->refreshButton_);
        row->addStretch(1);
        row->addWidget(this->hintLabel_);
        root->addWidget(this->header_);
    }

    this->statusLabel_ = new QLabel;
    this->statusLabel_->setAlignment(Qt::AlignCenter);
    this->statusLabel_->setWordWrap(true);
    this->statusLabel_->setContentsMargins(MARGIN, 40, MARGIN, 40);
    root->addWidget(this->statusLabel_);

    // Favourites first, in their own section (like Xtra5s), then the rest.
    auto makeGrid = [this, mode] {
        auto *grid = new StreamCardGrid;
        grid->showQueue = mode == Mode::Tab;
        grid->onClick = [this](const QString &login) {
            this->cardClicked(login);
        };
        if (mode == Mode::Tab)
        {
            grid->onContextMenu = [this](const QString &login,
                                         const QPoint &pos) {
                this->showMenu(login, pos);
            };
        }
        return grid;
    };
    auto makeSection = [](const QString &text) {
        auto *label = new QLabel(text);
        label->setContentsMargins(MARGIN, 10, MARGIN, 0);
        return label;
    };
    this->favouritesLabel_ = makeSection("<b>★ Favourites</b>");
    this->favouritesGrid_ = makeGrid();
    this->othersLabel_ = makeSection("<b>Everyone else</b>");
    this->grid_ = makeGrid();

    this->scroll_ = new QScrollArea;
    this->scroll_->setWidgetResizable(true);
    this->scroll_->setFrameShape(QFrame::NoFrame);
    this->scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget;
    auto *cl = new QVBoxLayout(content);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(0);
    cl->addWidget(this->favouritesLabel_);
    cl->addWidget(this->favouritesGrid_);
    cl->addWidget(this->othersLabel_);
    cl->addWidget(this->grid_);
    cl->addStretch(1);
    this->scroll_->setWidget(content);
    // See-through, so the cards sit on this view's own background (the
    // default grey looked like a separate window).
    this->scroll_->viewport()->setAutoFillBackground(false);
    content->setAutoFillBackground(false);
    root->addWidget(this->scroll_, 1);

    QObject::connect(&feed, &FollowingFeed::updated, this, [this] {
        this->refreshList();
    });
    QObject::connect(&feed, &FollowingFeed::imagesChanged, this, [this] {
        this->favouritesGrid_->update();
        this->grid_->update();
    });
    QObject::connect(&queue, &WatchQueue::changed, this, [this] {
        this->refreshQueueBar();
        this->favouritesGrid_->update();
        this->grid_->update();
    });
    getSettings()->watchFavourites.connect(
        [this] {
            this->refreshList();
        },
        this->settingsHolder_, false);

    getSettings()->watchDefaultLayout.connect(
        [this] {
            this->refreshHint();
        },
        this->settingsHolder_, false);

    this->refreshList();
    this->refreshQueueBar();
    this->refreshHint();
}

void FollowingView::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    const auto *theme = getTheme();
    painter.fillRect(this->rect(), theme->messages.backgrounds.regular);
    if (this->header_ != nullptr)
    {
        const int bottom = this->header_->geometry().bottom() + 1;
        painter.fillRect(QRect(0, 0, this->width(), bottom),
                         theme->window.background);
        painter.fillRect(QRect(0, bottom - 1, this->width(), 1),
                         theme->tabs.dividerLine);
    }
}

void FollowingView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    FollowingFeed::instance().setViewVisible(this, true);
}

void FollowingView::mousePressEvent(QMouseEvent *event)
{
    // Not the notebook's tab menu when right-clicking empty space here.
    event->accept();
}

void FollowingView::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    FollowingFeed::instance().setViewVisible(this, false);
}

void FollowingView::refreshHint()
{
    if (this->mode_ == Mode::Picker)
    {
        this->hintLabel_->setText("Click a stream to add it");
        return;
    }
    this->hintLabel_->setText(
        QString("Click: watch in your default (%1) · Right-click: Queue… and "
                "more")
            .arg(layoutName(defaultWatchLayout()).toLower()));
}

void FollowingView::refreshList()
{
    const auto &feed = FollowingFeed::instance();
    const auto &streams = feed.streams();

    this->countLabel_->setText(feed.isLoading() && streams.isEmpty()
                                   ? QString("loading…")
                                   : QString("%1 channel%2")
                                         .arg(streams.size())
                                         .arg(streams.size() == 1 ? "" : "s"));
    this->refreshButton_->setEnabled(!feed.isLoading());

    QString status;
    if (!feed.isLoggedIn())
    {
        status = "Log in to Chatterino with your Twitch account to see which "
                 "of the channels you follow are live.";
    }
    else if (!feed.errorText().isEmpty() && streams.isEmpty())
    {
        status = feed.errorText();
    }
    else if (streams.isEmpty() && !feed.isLoading() &&
             feed.lastUpdated().isValid())
    {
        status = "None of the channels you follow are live right now.";
    }
    else if (streams.isEmpty())
    {
        status = "Loading…";
    }
    this->statusLabel_->setText(status);
    this->statusLabel_->setVisible(!status.isEmpty());

    QList<LiveStream> favourites;
    QList<LiveStream> others;
    const auto favouriteList = favouriteChannels();
    for (const auto &stream : streams)
    {
        (favouriteList.contains(stream.login) ? favourites : others)
            .append(stream);
    }
    const bool split = !favourites.isEmpty();
    this->favouritesLabel_->setText(
        QString("<b>★ Favourites</b> <span style='color: gray'>· %1</span>")
            .arg(favourites.size()));
    this->othersLabel_->setText(
        QString("<b>Everyone else</b> <span style='color: gray'>· %1</span>")
            .arg(others.size()));
    this->favouritesLabel_->setVisible(split);
    this->favouritesGrid_->setVisible(split);
    this->othersLabel_->setVisible(split && !others.isEmpty());
    this->favouritesGrid_->setStreams(favourites);
    this->grid_->setStreams(others);
}

void FollowingView::refreshQueueBar()
{
    if (this->queueBar_ == nullptr)
    {
        return;
    }
    const auto &queue = WatchQueue::instance();
    this->queueBar_->setVisible(!queue.isEmpty());
    this->queueDiagram_->setLayoutKind(queue.layout());
    this->queueDiagram_->setSlots(queue.assigned());
    this->queueLayoutLabel_->setText(layoutName(queue.layout()));

    while (auto *item = this->queueChips_->takeAt(0))
    {
        // Later: this can run from inside the chip's own click.
        if (auto *widget = item->widget())
        {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    const auto &assigned = queue.assigned();
    for (auto it = assigned.begin(); it != assigned.end(); ++it)
    {
        auto *chip = new QToolButton;
        chip->setText(QString("%1  %2  ×").arg(it.key()).arg(it.value()));
        chip->setToolTip("Remove from the queue");
        chip->setStyleSheet(
            "QToolButton { background: rgba(145, 70, 255, 0.35); "
            "border-radius: 10px; padding: 3px 10px; }"
            "QToolButton:hover { background: rgba(145, 70, 255, 0.6); }");
        auto login = it.value();
        QObject::connect(chip, &QToolButton::clicked, this, [login] {
            WatchQueue::instance().remove(login);
        });
        this->queueChips_->addWidget(chip);
    }
}

void FollowingView::cardClicked(const QString &login)
{
    if (this->mode_ == Mode::Picker)
    {
        Q_EMIT this->picked(login);
        return;
    }
    openStreamInNewWindow(this, login, defaultWatchLayout());
}

void FollowingView::showMenu(const QString &login, const QPoint &globalPos)
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(login);

    int queued = WatchQueue::instance().positionOf(login);
    menu->addAction(queued != 0 ? QString("Queue… (position %1)").arg(queued)
                                : QString("Queue…"),
                    this, [this, login] {
                        this->queue(login);
                    });
    if (queued != 0)
    {
        menu->addAction("Remove from queue", this, [login] {
            WatchQueue::instance().remove(login);
        });
    }

    const bool favourite = isFavouriteChannel(login);
    menu->addAction(
        favourite ? QString("☆ Unfavourite") : QString("★ Favourite"), this,
        [login, favourite] {
            setFavouriteChannel(login, !favourite);
        });

    auto *watchIn = menu->addMenu("Watch in…");
    for (auto layout : allLayouts())
    {
        auto *action =
            watchIn->addAction(QIcon(layoutIcon(layout, {20, 20}, true,
                                                this->devicePixelRatioF())),
                               layoutName(layout), this, [this, login, layout] {
                                   openStreamInNewWindow(this, login, layout);
                               });
        if (layout == defaultWatchLayout())
        {
            action->setText(layoutName(layout) + "  (default)");
        }
    }

    menu->addSeparator();
    menu->addAction("Open chat in a new tab", this, [login] {
        openChatTab(login);
    });
    menu->addAction("Add to Watch…", this, [this, login] {
        WatchWindow::openDialog(this, login);
    });
    menu->addAction("Open in browser", this, [login] {
        QDesktopServices::openUrl(QUrl("https://www.twitch.tv/" + login));
    });

    menu->popup(globalPos);
}

void FollowingView::queue(const QString &login)
{
    auto &queue = WatchQueue::instance();
    LayoutPickerDialog dialog(LayoutPickerDialog::Mode::Queue, login,
                              queue.layout(), queue.assigned(), this);
    if (dialog.exec() == QDialog::Accepted)
    {
        queue.set(dialog.layout(), dialog.assigned());
    }
}

void FollowingView::watchQueue()
{
    auto &queue = WatchQueue::instance();
    if (queue.isEmpty())
    {
        return;
    }
    if (WatchWindow::openDialogNew(this, queue.request()))
    {
        queue.clear();
    }
}

void FollowingView::submitTyped()
{
    auto name = this->typed_->text().trimmed().toLower();
    if (name.contains('/'))
    {
        name = name.section('/', -1);
    }
    if (name.isEmpty())
    {
        return;
    }
    Q_EMIT this->picked(name);
}

// Free functions

WatchLayout defaultWatchLayout()
{
    return clampLayout(getSettings()->watchDefaultLayout.getValue());
}

bool openStreamInNewWindow(QWidget *parent, const QString &login,
                           WatchLayout layout)
{
    int position = 1;
    if (paneCount(layout) > 1)
    {
        LayoutPickerDialog dialog(LayoutPickerDialog::Mode::Open, login, layout,
                                  {}, parent);
        if (dialog.exec() != QDialog::Accepted || dialog.position() == 0)
        {
            return false;
        }
        position = dialog.position();
    }
    WatchWindow::openNew(makeWatchRequest(layout, {{position, login}}));
    return true;
}

void showFollowingPanel(QWidget *parent)
{
    static const QString name = "watchFollowingPanel";
    if (auto *existing = parent->findChild<QDialog *>(name))
    {
        existing->show();
        existing->raise();
        existing->activateWindow();
        return;
    }

    auto *dialog = new QDialog(parent, Qt::Window);
    dialog->setObjectName(name);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Following");
    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new FollowingView(FollowingView::Mode::Tab));
    dialog->resize(960, 720);
    dialog->show();
}

QString pickStream(QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle("Add a stream");
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *view = new FollowingView(FollowingView::Mode::Picker);
    layout->addWidget(view);

    QString result;
    QObject::connect(view, &FollowingView::picked, &dialog,
                     [&](const QString &login) {
                         result = login;
                         dialog.accept();
                     });
    dialog.resize(900, 640);
    if (dialog.exec() != QDialog::Accepted)
    {
        return {};
    }
    return result;
}

}  // namespace chatterino::watch
