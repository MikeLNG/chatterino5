// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/StreamPicker.hpp"

#include "providers/twitch/api/Helix.hpp"
#include "widgets/watch/FollowingFeed.hpp"
#include "widgets/watch/StreamCards.hpp"
#include "widgets/watch/WatchPane.hpp"

#include <QApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace chatterino::watch {

namespace {

constexpr int POPUP_WIDTH = 420;
constexpr int ROW_HEIGHT = 72;
constexpr int THUMB_W = 112;
constexpr int THUMB_H = 63;
constexpr int MAX_VISIBLE_ROWS = 7;
constexpr int SEARCH_RESULTS = 8;

const QColor BACKGROUND("#1f1f24");
const QColor HOVER("#33333c");
const QColor CURRENT("#2c2340");
const QColor ACCENT("#9147ff");

QString searchQuery(QString text)
{
    text = text.trimmed().toLower();
    // Accept pasted links like twitch.tv/name
    if (text.contains('/'))
    {
        text = text.section('/', -1);
    }
    return text;
}

}  // namespace

/// One channel in the picker: thumbnail, then name, category and title.
class StreamPickerRow : public QWidget
{
public:
    StreamPickerRow(QString login, QString name, QString game, QString title,
                    int viewers, bool live, bool favourite, bool current,
                    bool typed, QWidget *parent)
        : QWidget(parent)
        , login_(std::move(login))
        , name_(std::move(name))
        , game_(std::move(game))
        , title_(std::move(title))
        , viewers_(viewers)
        , live_(live)
        , favourite_(favourite)
        , current_(current)
        , typed_(typed)
    {
        this->setFixedHeight(ROW_HEIGHT);
        this->setMouseTracking(true);
        this->setCursor(current ? Qt::ArrowCursor : Qt::PointingHandCursor);
        this->setToolTip(this->title_);
    }

    const QString &login() const
    {
        return this->login_;
    }

    void setImages(const QPixmap &thumb, const QPixmap &avatar)
    {
        this->thumb_ = thumb;
        this->avatar_ = avatar;
        this->update();
    }

    std::function<void(const QString &)> onClick;

protected:
    void enterEvent(QEnterEvent * /*event*/) override
    {
        this->hovered_ = true;
        this->update();
    }

    void leaveEvent(QEvent * /*event*/) override
    {
        this->hovered_ = false;
        this->update();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && !this->current_ &&
            this->rect().contains(event->position().toPoint()) && this->onClick)
        {
            this->onClick(this->login_);
        }
    }

    void paintEvent(QPaintEvent * /*event*/) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);

        if (this->current_)
        {
            painter.fillRect(this->rect(), CURRENT);
            painter.fillRect(QRect(0, 0, 3, this->height()), ACCENT);
        }
        else if (this->hovered_)
        {
            painter.fillRect(this->rect(), HOVER);
        }

        // Thumbnail (or avatar / placeholder)
        const QRectF thumb(10, (ROW_HEIGHT - THUMB_H) / 2.0, THUMB_W, THUMB_H);
        {
            QPainterPath clip;
            clip.addRoundedRect(thumb, 4, 4);
            painter.save();
            painter.setClipPath(clip);
            painter.fillRect(thumb, QColor("#2a2a31"));
            if (!this->thumb_.isNull() && this->live_)
            {
                const auto scaled = this->thumb_.scaled(
                    thumb.size().toSize() * this->devicePixelRatioF(),
                    Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                painter.drawPixmap(thumb.toRect(), scaled);
            }
            else if (!this->avatar_.isNull())
            {
                const qreal side = THUMB_H - 18;
                QRectF a(thumb.center().x() - side / 2,
                         thumb.center().y() - side / 2, side, side);
                QPainterPath round;
                round.addEllipse(a);
                painter.setClipPath(round, Qt::IntersectClip);
                painter.drawPixmap(a.toRect(), this->avatar_);
            }
            painter.restore();
        }

        // Badge in the thumbnail's corner: viewers, OFFLINE or ⌨
        QString badge;
        QColor badgeColour("#000000");
        badgeColour.setAlpha(190);
        if (this->typed_)
        {
            badge = QStringLiteral("as typed");
        }
        else if (!this->live_)
        {
            badge = QStringLiteral("offline");
        }
        else if (this->viewers_ > 0)
        {
            badge = QStringLiteral("● ") + shortViewers(this->viewers_);
        }
        if (!badge.isEmpty())
        {
            QFont f = this->font();
            f.setPointSizeF(f.pointSizeF() * 0.8);
            f.setBold(true);
            painter.setFont(f);
            const QFontMetrics fm(f);
            QRectF b(thumb.left() + 4, thumb.bottom() - fm.height() - 6,
                     fm.horizontalAdvance(badge) + 10, fm.height() + 2);
            painter.setPen(Qt::NoPen);
            painter.setBrush(badgeColour);
            painter.drawRoundedRect(b, 3, 3);
            painter.setPen(this->live_ && !this->typed_ ? QColor("#ff6b6b")
                                                        : QColor("#c8c8d0"));
            if (this->live_ && !this->typed_)
            {
                // Red dot, white number.
                const auto dot = QStringLiteral("● ");
                painter.drawText(b.adjusted(5, 0, 0, 0),
                                 Qt::AlignLeft | Qt::AlignVCenter, dot);
                painter.setPen(Qt::white);
                painter.drawText(
                    b.adjusted(5 + fm.horizontalAdvance(dot), 0, 0, 0),
                    Qt::AlignLeft | Qt::AlignVCenter,
                    shortViewers(this->viewers_));
            }
            else
            {
                painter.drawText(b, Qt::AlignCenter, badge);
            }
        }

        // Text
        const int textLeft = int(thumb.right()) + 10;
        const int textWidth = this->width() - textLeft - 10;
        QFont nameFont = this->font();
        nameFont.setBold(true);
        QFont small = this->font();
        small.setPointSizeF(small.pointSizeF() * 0.9);
        const QFontMetrics nameFm(nameFont);
        const QFontMetrics smallFm(small);

        QString right;
        if (this->current_)
        {
            right = QStringLiteral("▶ playing");
        }
        const int rightWidth =
            right.isEmpty() ? 0 : smallFm.horizontalAdvance(right) + 8;

        int y = 8;
        painter.setFont(nameFont);
        painter.setPen(QColor("#efeff1"));
        QString name = this->name_.isEmpty() ? this->login_ : this->name_;
        if (this->favourite_)
        {
            name += QStringLiteral(" ★");
        }
        painter.drawText(
            QRect(textLeft, y, textWidth - rightWidth, nameFm.height()),
            Qt::AlignLeft | Qt::AlignVCenter,
            nameFm.elidedText(name, Qt::ElideRight, textWidth - rightWidth));
        if (!right.isEmpty())
        {
            painter.setFont(small);
            painter.setPen(ACCENT.lighter(140));
            painter.drawText(QRect(textLeft, y, textWidth, nameFm.height()),
                             Qt::AlignRight | Qt::AlignVCenter, right);
        }
        y += nameFm.height() + 2;

        painter.setFont(small);
        if (!this->game_.isEmpty())
        {
            painter.setPen(QColor("#bf94ff"));
            painter.drawText(
                QRect(textLeft, y, textWidth, smallFm.height()),
                Qt::AlignLeft | Qt::AlignVCenter,
                smallFm.elidedText(this->game_, Qt::ElideRight, textWidth));
            y += smallFm.height() + 1;
        }
        if (!this->title_.isEmpty())
        {
            painter.setPen(QColor("#a0a0aa"));
            painter.drawText(
                QRect(textLeft, y, textWidth, smallFm.height()),
                Qt::AlignLeft | Qt::AlignVCenter,
                smallFm.elidedText(this->title_, Qt::ElideRight, textWidth));
        }
    }

private:
    QString login_;
    QString name_;
    QString game_;
    QString title_;
    int viewers_;
    bool live_;
    bool favourite_;
    bool current_;
    bool typed_;
    bool hovered_ = false;
    QPixmap thumb_;
    QPixmap avatar_;
};

StreamPicker::StreamPicker(QWidget *anchor)
    : QFrame(anchor != nullptr ? anchor->window() : nullptr,
             Qt::Tool | Qt::FramelessWindowHint)
    , anchor_(anchor)
    , heading_(new QLabel)
    , scroll_(new QScrollArea)
    , listWidget_(new QWidget)
    , list_(new QVBoxLayout(this->listWidget_))
    , empty_(new QLabel)
    , searchBox_(new QLineEdit)
{
    // Opening on hover mustn't take the keyboard from the chat box.
    this->setAttribute(Qt::WA_ShowWithoutActivating);
    this->setObjectName("streamPicker");
    this->setStyleSheet(
        "#streamPicker { background: #1f1f24; border: 1px solid #4b3a78; "
        "border-radius: 6px; }"
        "QLabel { color: #c8c8d0; }"
        "QLineEdit { background: #2a2a31; color: #efeff1; border: 1px solid "
        "#3c3c44; border-radius: 4px; padding: 4px 6px; }"
        "QLineEdit:focus { border-color: #9147ff; }"
        "QScrollArea, QScrollArea > QWidget > QWidget { background: "
        "transparent; }");
    this->setFixedWidth(POPUP_WIDTH);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(1, 6, 1, 8);
    root->setSpacing(4);

    this->heading_->setContentsMargins(10, 0, 10, 0);
    root->addWidget(this->heading_);

    this->list_->setContentsMargins(0, 0, 0, 0);
    this->list_->setSpacing(0);
    this->scroll_->setWidget(this->listWidget_);
    this->scroll_->setWidgetResizable(true);
    this->scroll_->setFrameShape(QFrame::NoFrame);
    this->scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    root->addWidget(this->scroll_);

    this->empty_->setContentsMargins(12, 10, 12, 10);
    this->empty_->setWordWrap(true);
    this->empty_->setStyleSheet("color: #8b8b96;");
    root->addWidget(this->empty_);

    this->searchBox_->setPlaceholderText(
        "Type a channel… (or paste a twitch.tv link)");
    this->searchBox_->setClearButtonEnabled(true);
    auto *searchRow = new QHBoxLayout;
    searchRow->setContentsMargins(8, 2, 8, 0);
    searchRow->addWidget(this->searchBox_);
    root->addLayout(searchRow);
    this->searchBox_->installEventFilter(this);

    this->hoverTimer_.setInterval(120);
    QObject::connect(&this->hoverTimer_, &QTimer::timeout, this, [this] {
        this->checkHover();
    });
    this->closeTimer_.setSingleShot(true);
    this->closeTimer_.setInterval(350);
    QObject::connect(&this->closeTimer_, &QTimer::timeout, this, [this] {
        if (!this->pinned_ && !this->cursorInside())
        {
            this->hide();
        }
    });
    this->searchTimer_.setSingleShot(true);
    this->searchTimer_.setInterval(300);
    QObject::connect(&this->searchTimer_, &QTimer::timeout, this,
                     &StreamPicker::search);

    QObject::connect(this->searchBox_, &QLineEdit::textEdited, this, [this] {
        // Typing keeps it open.
        this->pinned_ = true;
        this->searchTimer_.start();
    });
    QObject::connect(this->searchBox_, &QLineEdit::returnPressed, this, [this] {
        if (this->searchTimer_.isActive())
        {
            this->searchTimer_.stop();
            this->search();
        }
        for (auto *row : this->rows_)
        {
            if (row->login() != this->current_)
            {
                this->choose(row->login());
                return;
            }
        }
    });

    auto &feed = FollowingFeed::instance();
    QObject::connect(&feed, &FollowingFeed::updated, this, [this] {
        if (this->isVisible() && !this->searching_)
        {
            this->rebuild();
        }
    });
    QObject::connect(&feed, &FollowingFeed::imagesChanged, this, [this] {
        if (this->isVisible())
        {
            this->refreshImages();
        }
    });
}

void StreamPicker::setCurrentChannel(const QString &login)
{
    this->current_ = login.toLower();
}

bool StreamPicker::isPinned() const
{
    return this->pinned_;
}

void StreamPicker::open(bool pinned)
{
    this->pinned_ = pinned;
    if (!this->isVisible())
    {
        this->searchBox_->clear();
        this->searching_ = false;
        this->results_.clear();
        this->rebuild();
        this->place();
        this->show();
        this->raise();
    }
    if (pinned)
    {
        this->activateWindow();
        this->searchBox_->setFocus();
    }
    this->closeTimer_.stop();
}

void StreamPicker::place()
{
    if (this->anchor_ == nullptr)
    {
        return;
    }
    this->adjustSize();
    const QPoint below =
        this->anchor_->mapToGlobal(QPoint(0, this->anchor_->height() + 2));
    QRect r(below, this->size());
    auto *screen = QGuiApplication::screenAt(below);
    if (screen == nullptr)
    {
        screen = this->anchor_->screen();
    }
    if (screen != nullptr)
    {
        const auto avail = screen->availableGeometry();
        if (r.right() > avail.right())
        {
            r.moveRight(avail.right());
        }
        if (r.left() < avail.left())
        {
            r.moveLeft(avail.left());
        }
        if (r.bottom() > avail.bottom())
        {
            // Not enough room below: open above the button.
            r.moveBottom(this->anchor_->mapToGlobal(QPoint(0, 0)).y() - 2);
        }
    }
    this->move(r.topLeft());
}

QList<StreamPicker::Entry> StreamPicker::followEntries() const
{
    QList<Entry> favourites;
    QList<Entry> others;
    for (const auto &s : FollowingFeed::instance().streams())
    {
        if (WatchPane::isKnownOffline(s.login))
        {
            // Ended: the player knows before Twitch's list does.
            continue;
        }
        Entry e;
        e.login = s.login.toLower();
        e.displayName = s.displayName;
        e.title = s.title;
        e.game = s.game;
        e.viewers = s.viewers;
        e.live = true;
        e.favourite = isFavouriteChannel(e.login);
        (e.favourite ? favourites : others).append(e);
    }
    auto byViewers = [](const Entry &a, const Entry &b) {
        return a.viewers > b.viewers;
    };
    std::sort(favourites.begin(), favourites.end(), byViewers);
    std::sort(others.begin(), others.end(), byViewers);
    return favourites + others;
}

void StreamPicker::rebuild()
{
    for (auto *row : this->rows_)
    {
        row->deleteLater();
    }
    this->rows_.clear();
    while (auto *item = this->list_->takeAt(0))
    {
        delete item;
    }

    auto &feed = FollowingFeed::instance();
    QList<Entry> entries;
    QString emptyText;
    if (this->searching_)
    {
        this->heading_->setText(QStringLiteral("<b>Search</b>"));
        entries = this->results_;
        if (entries.isEmpty())
        {
            emptyText = QStringLiteral("Searching…");
        }
    }
    else
    {
        entries = this->followEntries();
        this->heading_->setText(
            QStringLiteral("<b>Live now</b> · channels you follow%1%2")
                .arg(entries.isEmpty()
                         ? QString()
                         : QStringLiteral(" (%1)").arg(entries.size()),
                     feed.isLoading() && !entries.isEmpty()
                         ? QStringLiteral(" · updating…")
                         : QString()));
        if (entries.isEmpty())
        {
            if (!feed.isLoggedIn())
            {
                emptyText = QStringLiteral(
                    "Log in to Chatterino to see your live follows. You can "
                    "still type a channel below.");
            }
            else if (feed.isLoading() && !feed.lastUpdated().isValid())
            {
                emptyText = QStringLiteral("Loading…");
            }
            else if (!feed.errorText().isEmpty())
            {
                emptyText = feed.errorText();
            }
            else
            {
                emptyText = QStringLiteral("None of your follows are live.");
            }
        }
    }

    for (const auto &e : entries)
    {
        auto *row = new StreamPickerRow(
            e.login, e.displayName, e.game, e.title, e.viewers, e.live,
            e.favourite, e.login == this->current_, e.typed, this->listWidget_);
        row->onClick = [this](const QString &login) {
            this->choose(login);
        };
        this->list_->addWidget(row);
        this->rows_.append(row);
    }
    this->list_->addStretch(1);
    this->refreshImages();

    this->empty_->setText(emptyText);
    this->empty_->setVisible(!emptyText.isEmpty());
    const int shown = std::min<int>(int(entries.size()), MAX_VISIBLE_ROWS);
    this->scroll_->setVisible(shown > 0);
    this->scroll_->setFixedHeight(shown * ROW_HEIGHT +
                                  (entries.size() > MAX_VISIBLE_ROWS
                                       ? ROW_HEIGHT / 2  // hints at more
                                       : 0));
    if (this->isVisible())
    {
        this->adjustSize();
        this->place();
    }
}

void StreamPicker::refreshImages()
{
    auto &feed = FollowingFeed::instance();
    for (auto *row : this->rows_)
    {
        const auto &login = row->login();
        if (this->searching_)
        {
            row->setImages(
                this->searchThumbs_.value(login),
                this->searchAvatars_.value(login, feed.avatar(login)));
        }
        else
        {
            row->setImages(feed.thumbnail(login), feed.avatar(login));
        }
    }
}

void StreamPicker::search()
{
    const auto query = searchQuery(this->searchBox_->text());
    const int generation = ++this->searchGeneration_;
    if (query.isEmpty())
    {
        this->searching_ = false;
        this->results_.clear();
        this->rebuild();
        return;
    }

    // Until Twitch answers (or if it can't), offer the name as typed.
    this->searching_ = true;
    Entry typed;
    typed.login = query;
    typed.live = false;
    typed.typed = true;
    this->results_ = {typed};
    this->rebuild();

    QPointer self(this);
    getHelix()->searchChannels(
        query, SEARCH_RESULTS,
        [self, generation, query](const auto &channels) {
            if (self == nullptr || generation != self->searchGeneration_)
            {
                return;
            }
            QList<Entry> live;
            QList<Entry> offline;
            bool exact = false;
            for (const auto &c : channels)
            {
                Entry e;
                e.login = c.login.toLower();
                e.displayName = c.displayName;
                e.title = c.title;
                e.game = c.gameName;
                e.live = c.isLive;
                e.favourite = isFavouriteChannel(e.login);
                exact = exact || e.login == query;
                (e.live ? live : offline).append(e);

                auto &feed = FollowingFeed::instance();
                const auto login = e.login;
                if (e.live && !self->searchThumbs_.contains(login))
                {
                    feed.download(
                        QStringLiteral("https://static-cdn.jtvnw.net/"
                                       "previews-ttv/live_user_%1-224x126.jpg")
                            .arg(login),
                        [self, login](const QPixmap &pixmap) {
                            if (self != nullptr)
                            {
                                self->searchThumbs_[login] = pixmap;
                                self->refreshImages();
                            }
                        });
                }
                if (!c.profileImageUrl.isEmpty() &&
                    !self->searchAvatars_.contains(login))
                {
                    feed.download(c.profileImageUrl,
                                  [self, login](const QPixmap &pixmap) {
                                      if (self != nullptr)
                                      {
                                          self->searchAvatars_[login] = pixmap;
                                          self->refreshImages();
                                      }
                                  });
                }
            }
            QList<Entry> results = live + offline;
            if (!exact)
            {
                // Still offer exactly what was typed (last).
                Entry typed;
                typed.login = query;
                typed.live = false;
                typed.typed = true;
                results.append(typed);
            }
            self->results_ = results;
            if (self->searching_)
            {
                self->rebuild();
            }
        },
        [](const auto & /*error*/) {
            // Keep offering the name as typed.
        });
}

void StreamPicker::choose(const QString &login)
{
    if (login.isEmpty() || login == this->current_)
    {
        return;
    }
    this->hide();
    Q_EMIT this->channelChosen(login);
}

bool StreamPicker::cursorInside() const
{
    const auto pos = QCursor::pos();
    // A little slack, so the gap between the button and the popup counts.
    if (this->frameGeometry().adjusted(-6, -6, 6, 6).contains(pos))
    {
        return true;
    }
    if (this->anchor_ != nullptr && this->anchor_->isVisible())
    {
        const QRect anchor(this->anchor_->mapToGlobal(QPoint(0, 0)),
                           this->anchor_->size());
        return anchor.adjusted(-2, -2, 2, 6).contains(pos);
    }
    return false;
}

void StreamPicker::checkHover()
{
    if (this->pinned_ || this->searchBox_->hasFocus())
    {
        this->closeTimer_.stop();
        return;
    }
    if (this->cursorInside())
    {
        this->closeTimer_.stop();
    }
    else if (!this->closeTimer_.isActive())
    {
        this->closeTimer_.start();
    }
}

void StreamPicker::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    FollowingFeed::instance().setViewVisible(this, true);
    this->hoverTimer_.start();
    qApp->installEventFilter(this);
}

void StreamPicker::hideEvent(QHideEvent *event)
{
    QFrame::hideEvent(event);
    FollowingFeed::instance().setViewVisible(this, false);
    this->hoverTimer_.stop();
    this->closeTimer_.stop();
    this->searchTimer_.stop();
    this->pinned_ = false;
    qApp->removeEventFilter(this);
}

void StreamPicker::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
    {
        this->hide();
        return;
    }
    QFrame::keyPressEvent(event);
}

void StreamPicker::mousePressEvent(QMouseEvent *event)
{
    // Clicking inside keeps it open.
    this->pinned_ = true;
    QFrame::mousePressEvent(event);
}

bool StreamPicker::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == this->searchBox_ && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
    {
        this->hide();
        return true;
    }
    if (watched == this->searchBox_ &&
        event->type() == QEvent::MouseButtonPress)
    {
        // Typing needs the keyboard: take it now.
        this->pinned_ = true;
        this->activateWindow();
    }

    // A click anywhere else in Chatterino closes it. (A click on the anchor
    // is left to the button, which toggles it.)
    if (event->type() == QEvent::MouseButtonPress && this->isVisible())
    {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const auto pos = mouse->globalPosition().toPoint();
        const bool inPopup = this->frameGeometry().contains(pos);
        bool onAnchor = false;
        if (this->anchor_ != nullptr)
        {
            onAnchor = QRect(this->anchor_->mapToGlobal(QPoint(0, 0)),
                             this->anchor_->size())
                           .contains(pos);
        }
        if (!inPopup && !onAnchor)
        {
            this->hide();
        }
    }
    else if (event->type() == QEvent::ApplicationDeactivate)
    {
        this->hide();
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace chatterino::watch
