// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/StreamCards.hpp"

#include "widgets/watch/JumpSlider.hpp"
#include "widgets/watch/LayoutPicker.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>

#include <algorithm>

namespace chatterino::watch {

namespace {

constexpr int GAP = 8;
constexpr qreal RADIUS = 6;

}  // namespace

QString shortViewers(int viewers)
{
    if (viewers >= 1000)
    {
        const double k = viewers / 1000.0;
        return QString::number(k, 'f', k < 100 ? 1 : 0) + "K";
    }
    return QString::number(std::max(0, viewers));
}

// StreamCard

StreamCard::StreamCard(QWidget *parent)
    : QWidget(parent)
    , quality_(new QComboBox)
    , mute_(new QToolButton)
    , volume_(new JumpSlider(Qt::Horizontal))
    , remove_(new QToolButton(this))
{
    this->setFixedSize(CARD_WIDTH, CARD_HEIGHT);
    this->setCursor(Qt::PointingHandCursor);

    // Quality, mute and volume along the bottom.
    auto *controls = new QWidget(this);
    controls->setGeometry(4, CARD_HEIGHT - CONTROLS_HEIGHT, CARD_WIDTH - 8,
                          CONTROLS_HEIGHT - 4);
    controls->setCursor(Qt::ArrowCursor);
    auto *row = new QHBoxLayout(controls);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);

    this->quality_->setToolTip("Quality");
    this->quality_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    row->addWidget(this->quality_);

    this->mute_->setCheckable(true);
    this->mute_->setAutoRaise(true);
    this->mute_->setText("🔊");
    this->mute_->setToolTip("Mute");
    QObject::connect(this->mute_, &QToolButton::toggled, this->mute_,
                     [mute = this->mute_](bool muted) {
                         mute->setText(muted ? "🔇" : "🔊");
                     });
    row->addWidget(this->mute_);

    this->volume_->setRange(0, 100);
    this->volume_->setValue(100);
    this->volume_->setToolTip("Volume");
    row->addWidget(this->volume_, 1);

    for (QWidget *w : std::initializer_list<QWidget *>{
             this->quality_, this->mute_, this->volume_})
    {
        w->setEnabled(false);
    }

    // ✕ (top right) takes it out of its position.
    this->remove_->setText("✕");
    this->remove_->setCursor(Qt::PointingHandCursor);
    this->remove_->setToolTip("Take it out of its position");
    this->remove_->setStyleSheet(
        "QToolButton { background: rgba(0, 0, 0, 170); color: white; "
        "border-radius: 4px; padding: 0 5px; font-weight: bold; }"
        "QToolButton:hover { background: #e91916; }");
    const auto size = this->remove_->sizeHint();
    this->remove_->setGeometry(CARD_WIDTH - size.width() - 6, 6, size.width(),
                               size.height());
    this->remove_->hide();
    QObject::connect(this->remove_, &QToolButton::clicked, this, [this] {
        if (this->onRemove)
        {
            this->onRemove();
        }
    });
}

QComboBox *StreamCard::quality() const
{
    return this->quality_;
}

QToolButton *StreamCard::mute() const
{
    return this->mute_;
}

QSlider *StreamCard::volume() const
{
    return this->volume_;
}

const CardInfo &StreamCard::info() const
{
    return this->info_;
}

void StreamCard::setInfo(const CardInfo &info)
{
    this->info_ = info;
    QString tip = info.displayName.isEmpty() ? info.login : info.displayName;
    if (!info.title.isEmpty())
    {
        tip += "\n" + info.title;
    }
    this->setToolTip(tip);
    this->update();
}

void StreamCard::setImage(const QPixmap &image)
{
    this->image_ = image;
    this->update();
}

void StreamCard::setPosition(int position)
{
    if (this->position_ != position)
    {
        this->position_ = position;
        this->update();
    }
    const bool placed = position > 0;
    for (QWidget *w : std::initializer_list<QWidget *>{
             this->quality_, this->mute_, this->volume_})
    {
        w->setEnabled(placed);
    }
    this->remove_->setVisible(placed);
}

void StreamCard::setPicked(bool picked)
{
    if (this->picked_ != picked)
    {
        this->picked_ = picked;
        this->update();
    }
}

void StreamCard::paintEvent(QPaintEvent * /*event*/)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const QRectF card = QRectF(this->rect()).adjusted(1, 1, -1, -1);
    QPainterPath clip;
    clip.addRoundedRect(card, RADIUS, RADIUS);
    p.fillPath(clip, this->hovered_ ? QColor("#2c2c33") : QColor("#1f1f24"));

    // The picture: preview for live streams, the profile picture (or the
    // first letter) for everyone else.
    const QRectF thumb(card.x(), card.y(), card.width(), THUMB_HEIGHT);
    p.save();
    p.setClipPath(clip);
    p.fillRect(thumb, QColor("#121214"));
    if (!this->image_.isNull())
    {
        if (this->info_.live)
        {
            const auto scaled = this->image_.scaled(
                (thumb.size() * this->devicePixelRatioF()).toSize(),
                Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            QRectF source(0, 0, scaled.width(), scaled.height());
            const qreal wantW = thumb.width() * this->devicePixelRatioF();
            const qreal wantH = thumb.height() * this->devicePixelRatioF();
            source = QRectF((scaled.width() - wantW) / 2,
                            (scaled.height() - wantH) / 2, wantW, wantH);
            p.drawPixmap(thumb, scaled, source);
        }
        else
        {
            const qreal side = THUMB_HEIGHT - 24;
            QRectF avatar(thumb.center().x() - side / 2,
                          thumb.center().y() - side / 2, side, side);
            QPainterPath round;
            round.addEllipse(avatar);
            p.setClipPath(round, Qt::IntersectClip);
            p.drawPixmap(avatar, this->image_, QRectF(this->image_.rect()));
        }
    }
    else
    {
        QFont f = this->font();
        f.setPointSizeF(f.pointSizeF() * 2.2);
        f.setBold(true);
        p.setFont(f);
        p.setPen(QColor("#4a4a55"));
        const auto name = this->info_.displayName.isEmpty()
                              ? this->info_.login
                              : this->info_.displayName;
        p.drawText(thumb, Qt::AlignCenter, name.left(1).toUpper());
    }
    p.restore();

    // LIVE / OFFLINE tag
    {
        QFont f = this->font();
        f.setPointSizeF(f.pointSizeF() * 0.8);
        f.setBold(true);
        p.setFont(f);
        QString text;
        QColor background;
        if (this->info_.typed)
        {
            text = "AS TYPED";
            background = QColor(60, 60, 70, 220);
        }
        else if (this->info_.live)
        {
            text = this->info_.viewers >= 0
                       ? "● " + shortViewers(this->info_.viewers)
                       : QString("● LIVE");
            background = QColor(0xeb, 0x04, 0x00, 230);
        }
        else
        {
            text = "OFFLINE";
            background = QColor(40, 40, 46, 220);
        }
        QFontMetrics fm(f);
        QRectF tag(thumb.x() + 5, thumb.y() + 5,
                   fm.horizontalAdvance(text) + 10, fm.height() + 2);
        QPainterPath tagPath;
        tagPath.addRoundedRect(tag, 3, 3);
        p.fillPath(tagPath, background);
        p.setPen(Qt::white);
        p.drawText(tag, Qt::AlignCenter, text);
    }

    // Name and game
    const QRectF text(card.x() + 6, thumb.bottom() + 3, card.width() - 12,
                      TEXT_HEIGHT - 6);
    QFont nameFont = this->font();
    nameFont.setBold(true);
    QFontMetrics nameMetrics(nameFont);
    p.setFont(nameFont);
    p.setPen(Qt::white);
    const auto name = this->info_.displayName.isEmpty()
                          ? this->info_.login
                          : this->info_.displayName;
    p.drawText(QRectF(text.x(), text.y(), text.width(), nameMetrics.height()),
               Qt::AlignLeft | Qt::AlignVCenter,
               nameMetrics.elidedText(name, Qt::ElideRight, int(text.width())));

    QFont small = this->font();
    small.setPointSizeF(small.pointSizeF() * 0.9);
    QFontMetrics smallMetrics(small);
    p.setFont(small);
    p.setPen(QColor("#adadb8"));
    QString second = this->info_.game;
    if (this->info_.typed)
    {
        second = "Watch this name";
    }
    else if (second.isEmpty())
    {
        second = this->info_.live ? this->info_.title : QString("Offline");
    }
    p.drawText(
        QRectF(text.x(), text.y() + nameMetrics.height(), text.width(),
               smallMetrics.height()),
        Qt::AlignLeft | Qt::AlignVCenter,
        smallMetrics.elidedText(second, Qt::ElideRight, int(text.width())));

    // Placed: a border and a number in the position's colour.
    if (this->position_ > 0)
    {
        const auto colour = positionColour(this->position_);
        p.setPen(QPen(colour, 3));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(card.adjusted(1.5, 1.5, -1.5, -1.5), RADIUS, RADIUS);

        QFont f = this->font();
        f.setBold(true);
        p.setFont(f);
        const qreal d = QFontMetrics(f).height() + 6;
        // Left of the ✕
        QRectF badge(card.right() - d - this->remove_->width() - 10,
                     card.y() + 5, d, d);
        p.setPen(Qt::NoPen);
        p.setBrush(colour);
        p.drawEllipse(badge);
        p.setPen(Qt::white);
        p.drawText(badge, Qt::AlignCenter, QString::number(this->position_));
    }

    // Waiting for a position: a bright outline.
    if (this->picked_)
    {
        p.setPen(QPen(Qt::white, 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(card.adjusted(4, 4, -4, -4), RADIUS - 2, RADIUS - 2);
    }
}

void StreamCard::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && this->onClick)
    {
        this->onClick();
    }
}

void StreamCard::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && this->onDoubleClick)
    {
        this->onDoubleClick();
    }
}

void StreamCard::enterEvent(QEnterEvent * /*event*/)
{
    this->hovered_ = true;
    this->update();
}

void StreamCard::leaveEvent(QEvent * /*event*/)
{
    this->hovered_ = false;
    this->update();
}

// CardGrid

CardGrid::CardGrid(QWidget *parent)
    : QWidget(parent)
{
}

void CardGrid::setEntries(const QList<CardInfo> &entries)
{
    QList<StreamCard *> next;
    auto old = this->cards_;
    for (const auto &entry : entries)
    {
        StreamCard *card = nullptr;
        for (int i = 0; i < old.size(); i++)
        {
            if (old[i]->info().login == entry.login)
            {
                card = old.takeAt(i);
                break;
            }
        }
        if (card == nullptr)
        {
            card = new StreamCard(this);
            if (this->onCardCreated)
            {
                card->setInfo(entry);
                this->onCardCreated(card);
            }
        }
        card->setInfo(entry);
        card->show();
        next.append(card);
    }
    for (auto *card : old)
    {
        card->deleteLater();
    }
    this->cards_ = next;
    this->relayout();
    this->update();
}

QList<StreamCard *> CardGrid::cards() const
{
    return this->cards_;
}

StreamCard *CardGrid::card(const QString &login) const
{
    for (auto *card : this->cards_)
    {
        if (card->info().login == login)
        {
            return card;
        }
    }
    return nullptr;
}

void CardGrid::setEmptyText(const QString &text)
{
    this->emptyText_ = text;
    this->update();
}

void CardGrid::resizeEvent(QResizeEvent * /*event*/)
{
    this->relayout();
}

void CardGrid::paintEvent(QPaintEvent * /*event*/)
{
    if (!this->cards_.isEmpty() || this->emptyText_.isEmpty())
    {
        return;
    }
    QPainter p(this);
    p.setPen(QColor("#8a8a95"));
    p.drawText(this->rect().adjusted(8, 8, -8, -8),
               Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap,
               this->emptyText_);
}

void CardGrid::relayout()
{
    const int columns =
        std::max(1, (this->width() + GAP) / (StreamCard::CARD_WIDTH + GAP));
    for (int i = 0; i < this->cards_.size(); i++)
    {
        const int row = i / columns;
        const int column = i % columns;
        this->cards_[i]->move(column * (StreamCard::CARD_WIDTH + GAP),
                              row * (StreamCard::CARD_HEIGHT + GAP));
    }
    const int rows = (int(this->cards_.size()) + columns - 1) / columns;
    const int height = this->cards_.isEmpty()
                           ? 40
                           : rows * (StreamCard::CARD_HEIGHT + GAP) - GAP;
    if (this->minimumHeight() != height)
    {
        this->setMinimumHeight(height);
    }
}

}  // namespace chatterino::watch
