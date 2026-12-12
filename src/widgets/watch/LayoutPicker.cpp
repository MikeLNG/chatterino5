// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/LayoutPicker.hpp"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace chatterino::watch {

namespace {

const QColor BACKGROUND("#0e0e10");
const QColor EMPTY("#34343c");
const QColor FILLED("#4b3a6e");
const QColor MINE("#9146ff");
const QColor CHAT("#26262c");
const QColor MINI_VIDEO("#5a5a66");
const QColor MINI_CHAT("#2f2f37");

LayoutCell video(int pos, qreal x, qreal y, qreal w, qreal h)
{
    return {true, pos, QRectF(x / 100, y / 100, w / 100, h / 100)};
}

LayoutCell chat(int pos, qreal x, qreal y, qreal w, qreal h)
{
    return {false, pos, QRectF(x / 100, y / 100, w / 100, h / 100)};
}

/// The red ✕ in the top right of a box.
QRectF removeRect(const QRectF &box)
{
    const qreal d =
        std::clamp(std::min(box.width(), box.height()) * 0.55, 11.0, 16.0);
    return {box.right() - d - 2, box.y() + 2, d, d};
}

QRectF scaled(const QRectF &r, const QRectF &into)
{
    return {into.x() + r.x() * into.width(), into.y() + r.y() * into.height(),
            r.width() * into.width(), r.height() * into.height()};
}

}  // namespace

const QList<LayoutCell> &layoutCells(WatchLayout layout, bool flipRows)
{
    static const QList<LayoutCell> single{video(1, 0, 0, 100, 62),
                                          chat(1, 0, 62, 100, 38)};
    static const QList<LayoutCell> singleSide{video(1, 0, 0, 72, 100),
                                              chat(1, 72, 0, 28, 100)};
    static const QList<LayoutCell> dual{
        video(1, 0, 0, 50, 56), video(2, 50, 0, 50, 56), chat(1, 0, 56, 50, 44),
        chat(2, 50, 56, 50, 44)};
    static const QList<LayoutCell> dualStacked{
        video(1, 0, 0, 70, 50), chat(1, 70, 0, 30, 50), video(2, 0, 50, 70, 50),
        chat(2, 70, 50, 30, 50)};
    static const QList<LayoutCell> triple{
        video(1, 0, 0, 50, 34),  video(2, 50, 0, 50, 34),
        chat(1, 0, 34, 50, 22),  chat(2, 50, 34, 50, 22),
        video(3, 0, 56, 72, 44), chat(3, 72, 56, 28, 44)};
    static const QList<LayoutCell> tripleFlipped{
        video(3, 0, 0, 72, 44),  chat(3, 72, 0, 28, 44),
        video(1, 0, 44, 50, 34), video(2, 50, 44, 50, 34),
        chat(1, 0, 78, 50, 22),  chat(2, 50, 78, 50, 22)};
    static const QList<LayoutCell> quad{
        video(1, 0, 0, 50, 30),   chat(1, 0, 30, 50, 20),
        video(2, 50, 0, 50, 30),  chat(2, 50, 30, 50, 20),
        video(3, 0, 50, 50, 30),  chat(3, 0, 80, 50, 20),
        video(4, 50, 50, 50, 30), chat(4, 50, 80, 50, 20)};

    switch (layout)
    {
        case WatchLayout::SingleSide:
            return singleSide;
        case WatchLayout::Dual:
            return dual;
        case WatchLayout::DualStacked:
            return dualStacked;
        case WatchLayout::Triple:
            return flipRows ? tripleFlipped : triple;
        case WatchLayout::Quad:
            return quad;
        case WatchLayout::Single:
        default:
            return single;
    }
}

const QList<WatchLayout> &allLayouts()
{
    static const QList<WatchLayout> layouts{
        WatchLayout::Single,      WatchLayout::SingleSide, WatchLayout::Dual,
        WatchLayout::DualStacked, WatchLayout::Triple,     WatchLayout::Quad,
    };
    return layouts;
}

void placeInSlots(QMap<int, QString> &assigned, int position,
                  const QString &login)
{
    int mine = 0;
    for (auto it = assigned.begin(); it != assigned.end(); ++it)
    {
        if (it.value().compare(login, Qt::CaseInsensitive) == 0)
        {
            mine = it.key();
            break;
        }
    }
    if (mine == position)
    {
        return;
    }

    QString other = assigned.value(position);
    if (mine != 0)
    {
        assigned.remove(mine);
        if (!other.isEmpty())
        {
            assigned[mine] = other;
        }
    }
    assigned[position] = login;
}

QColor positionColour(int position)
{
    switch (position)
    {
        case 2:
            return {0x1f, 0xb5, 0xa8};  // teal
        case 3:
            return {0xff, 0x8a, 0x3d};  // orange
        case 4:
            return {0xff, 0x4f, 0xa3};  // pink
        case 1:
        default:
            return {0x91, 0x47, 0xff};  // purple
    }
}

QPixmap layoutIcon(WatchLayout layout, QSize size, bool selected, qreal dpr)
{
    QPixmap pixmap(size * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QRectF area(0, 0, size.width(), size.height());
    painter.fillRect(area, BACKGROUND);
    for (const auto &cell : layoutCells(layout))
    {
        auto r = scaled(cell.rect, area).adjusted(0.75, 0.75, -0.75, -0.75);
        painter.fillRect(
            r, cell.video ? (selected ? MINE : MINI_VIDEO) : MINI_CHAT);
    }
    return pixmap;
}

// LayoutDiagram

LayoutDiagram::LayoutDiagram(QWidget *parent)
    : QWidget(parent)
{
    this->setMouseTracking(true);
    this->setMinimumSize(120, 120);
}

void LayoutDiagram::setLayoutKind(WatchLayout layout)
{
    this->layout_ = layout;
    this->QWidget::update();
}

void LayoutDiagram::setSlots(const QMap<int, QString> &slots)
{
    this->slots_ = slots;
    this->QWidget::update();
}

void LayoutDiagram::setHighlighted(int position)
{
    this->highlighted_ = position;
    this->QWidget::update();
}

void LayoutDiagram::setClickable(bool clickable)
{
    this->clickable_ = clickable;
    this->setCursor(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void LayoutDiagram::setCompact(bool compact)
{
    this->compact_ = compact;
    this->QWidget::update();
}

void LayoutDiagram::setPositionColours(bool enabled)
{
    this->coloured_ = enabled;
    this->QWidget::update();
}

void LayoutDiagram::setDimmed(bool dimmed)
{
    this->dimmed_ = dimmed;
    this->QWidget::update();
}

void LayoutDiagram::setRemovable(bool removable)
{
    this->removable_ = removable;
    this->QWidget::update();
}

void LayoutDiagram::setPlacing(const QString &login)
{
    this->placing_ = login;
    this->QWidget::update();
}

void LayoutDiagram::setFlipRows(bool flipRows)
{
    this->flipRows_ = flipRows;
    this->QWidget::update();
}

QRect LayoutDiagram::videoRect(int position) const
{
    QRectF area(this->rect());
    for (const auto &cell : layoutCells(this->layout_, this->flipRows_))
    {
        if (cell.video && cell.position == position)
        {
            return scaled(cell.rect, area).adjusted(1, 1, -1, -1).toRect();
        }
    }
    return {};
}

int LayoutDiagram::positionAt(const QPoint &pos) const
{
    QRectF area(this->rect());
    for (const auto &cell : layoutCells(this->layout_, this->flipRows_))
    {
        if (cell.video && scaled(cell.rect, area).contains(pos))
        {
            return cell.position;
        }
    }
    return 0;
}

void LayoutDiagram::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QRectF area(this->rect());
    painter.fillRect(area, BACKGROUND);

    QFont base = this->font();
    for (const auto &cell : layoutCells(this->layout_, this->flipRows_))
    {
        auto r = scaled(cell.rect, area).adjusted(1, 1, -1, -1);
        QString name = this->slots_.value(cell.position);
        if (!cell.video)
        {
            painter.fillRect(r, CHAT);
            if (!this->compact_ && r.height() > 18)
            {
                painter.setPen(QColor("#6b6b75"));
                QFont f = base;
                f.setPointSizeF(base.pointSizeF() * 0.85);
                painter.setFont(f);
                painter.drawText(r, Qt::AlignCenter,
                                 QString("chat %1").arg(cell.position));
            }
            continue;
        }

        bool mine = cell.position == this->highlighted_;
        bool hovered = this->clickable_ && cell.position == this->hovered_;
        if (this->coloured_)
        {
            // The Watch dialog's layout pictures: the selected layout shows
            // filled positions in their colour (empty ones a dim tint of
            // it); the others stay grey. A stream waiting for a position
            // previews its colour on the hovered box.
            const auto colour = positionColour(cell.position);
            const bool placingHere = hovered && !this->placing_.isEmpty();
            const bool filled = !this->dimmed_ && !name.isEmpty();
            QColor fill;
            if (placingHere || filled)
            {
                fill = colour;
            }
            else if (this->dimmed_)
            {
                fill = MINI_VIDEO;
            }
            else
            {
                fill = QColor((EMPTY.red() * 3 + colour.red()) / 4,
                              (EMPTY.green() * 3 + colour.green()) / 4,
                              (EMPTY.blue() * 3 + colour.blue()) / 4);
            }
            if (hovered && !placingHere)
            {
                fill = fill.lighter(125);
            }
            painter.fillRect(r, fill);
            if (!this->dimmed_ || placingHere)
            {
                painter.setPen(QPen(colour.lighter(130), 1.5));
                painter.drawRect(r.adjusted(0.75, 0.75, -0.75, -0.75));
            }
            if (mine)
            {
                painter.setPen(QPen(Qt::white, 2));
                painter.drawRect(r.adjusted(1.5, 1.5, -1.5, -1.5));
            }

            if (filled || placingHere || mine)
            {
                QFont f = base;
                f.setBold(true);
                f.setPixelSize(std::clamp(int(r.height() * 0.55), 8, 16));
                painter.setFont(f);
                painter.setPen(Qt::white);
                painter.drawText(r, Qt::AlignCenter,
                                 QString::number(cell.position));
            }

            if (this->removable_ && hovered && filled &&
                this->placing_.isEmpty())
            {
                // A red ✕ to empty this position.
                const auto x = removeRect(r);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(0xe9, 0x19, 0x16));
                painter.drawEllipse(x);
                painter.setPen(
                    QPen(Qt::white, 1.6, Qt::SolidLine, Qt::RoundCap));
                const auto in = x.adjusted(x.width() * 0.3, x.height() * 0.3,
                                           -x.width() * 0.3, -x.height() * 0.3);
                painter.drawLine(in.topLeft(), in.bottomRight());
                painter.drawLine(in.topRight(), in.bottomLeft());
                painter.setBrush(Qt::NoBrush);
            }
            continue;
        }
        else
        {
            QColor fill = mine ? MINE : (name.isEmpty() ? EMPTY : FILLED);
            if (hovered && !mine)
            {
                fill = fill.lighter(125);
            }
            painter.fillRect(r, fill);
            if (mine && !this->compact_)
            {
                painter.setPen(QPen(Qt::white, 2));
                painter.drawRect(r.adjusted(3, 3, -3, -3));
            }
        }

        painter.setPen(Qt::white);
        if (this->compact_)
        {
            if (!name.isEmpty() && r.height() > 12)
            {
                QFont f = base;
                f.setPointSizeF(base.pointSizeF() * 0.8);
                painter.setFont(f);
                QFontMetrics fm(f);
                painter.drawText(
                    r.adjusted(2, 0, -2, 0), Qt::AlignCenter,
                    fm.elidedText(name, Qt::ElideRight, int(r.width()) - 4));
            }
            continue;
        }

        QFont big = base;
        big.setPointSizeF(base.pointSizeF() * 1.6);
        big.setBold(true);
        QFont small = base;
        QFontMetrics bigMetrics(big);
        QFontMetrics smallMetrics(small);
        qreal total = bigMetrics.height() + smallMetrics.height() + 2;
        qreal top = r.center().y() - total / 2;

        painter.setFont(big);
        painter.drawText(QRectF(r.x(), top, r.width(), bigMetrics.height()),
                         Qt::AlignCenter, QString::number(cell.position));
        painter.setFont(small);
        painter.setPen(name.isEmpty() ? QColor("#adadb8") : Qt::white);
        QString label = name.isEmpty() ? QString("empty") : name;
        painter.drawText(
            QRectF(r.x() + 4, top + bigMetrics.height() + 2, r.width() - 8,
                   smallMetrics.height()),
            Qt::AlignCenter,
            smallMetrics.elidedText(label, Qt::ElideRight, int(r.width()) - 8));
    }
}

void LayoutDiagram::mouseMoveEvent(QMouseEvent *event)
{
    if (!this->clickable_)
    {
        return;
    }
    int pos = this->positionAt(event->pos());
    if (pos != this->hovered_)
    {
        this->hovered_ = pos;
        this->QWidget::update();
    }
}

void LayoutDiagram::mousePressEvent(QMouseEvent *event)
{
    if (!this->clickable_)
    {
        return;
    }
    int pos = this->positionAt(event->pos());
    if (pos == 0)
    {
        if (event->button() == Qt::LeftButton)
        {
            Q_EMIT this->backgroundClicked();
        }
        return;
    }
    if (event->button() == Qt::LeftButton)
    {
        const bool filled = !this->dimmed_ && this->slots_.contains(pos);
        if (this->removable_ && filled && this->placing_.isEmpty() &&
            removeRect(QRectF(this->videoRect(pos)))
                .contains(event->position()))
        {
            Q_EMIT this->positionRemoveClicked(pos);
            return;
        }
        Q_EMIT this->positionClicked(pos);
    }
    else if (event->button() == Qt::RightButton)
    {
        Q_EMIT this->positionRightClicked(pos);
    }
}

void LayoutDiagram::leaveEvent(QEvent * /*event*/)
{
    if (this->hovered_ != 0)
    {
        this->hovered_ = 0;
        this->QWidget::update();
    }
}

// LayoutPickerDialog

LayoutPickerDialog::LayoutPickerDialog(Mode mode, const QString &channel,
                                       WatchLayout layout,
                                       const QMap<int, QString> &assigned,
                                       QWidget *parent)
    : QDialog(parent)
    , mode_(mode)
    , channel_(channel)
    , layout_(layout)
    , slots_(assigned)
{
    bool open = mode == Mode::Open;
    this->setWindowTitle(open ? QString("Watch %1").arg(channel)
                              : QString("Queue %1").arg(channel));

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *heading = new QLabel(open ? QString("<b>Watch %1</b>").arg(channel)
                                    : QString("<b>Queue %1</b>").arg(channel));
    root->addWidget(heading);
    if (open)
    {
        auto *sub = new QLabel(QString("Your default layout: %1")
                                   .arg(layoutName(layout).toLower()));
        sub->setStyleSheet("color: #adadb8");
        root->addWidget(sub);
    }

    if (!open)
    {
        auto *row = new QHBoxLayout;
        auto *group = new QButtonGroup(this);
        for (auto l : allLayouts())
        {
            auto *button = new QToolButton;
            button->setCheckable(true);
            button->setChecked(l == layout);
            button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            button->setText(layoutName(l));
            button->setIconSize(QSize(48, 48));
            button->setIcon(QIcon(
                layoutIcon(l, {48, 48}, true, this->devicePixelRatioF())));
            button->setSizePolicy(QSizePolicy::Expanding,
                                  QSizePolicy::Preferred);
            group->addButton(button, static_cast<int>(l));
            row->addWidget(button);
        }
        QObject::connect(group, &QButtonGroup::idClicked, this, [this](int id) {
            this->setLayoutChoice(static_cast<WatchLayout>(id));
        });
        root->addLayout(row);
    }

    auto *hint = new QLabel(
        open ? QString("Click the position for <b>%1</b>. The others open "
                       "empty with a + to add a stream.")
                   .arg(channel)
             : QString("Click a position for <b>%1</b>. A filled one swaps.")
                   .arg(channel));
    hint->setWordWrap(true);
    root->addWidget(hint);

    this->diagram_ = new LayoutDiagram;
    this->diagram_->setClickable(true);
    this->diagram_->setMinimumSize(420, 420);
    QObject::connect(this->diagram_, &LayoutDiagram::positionClicked, this,
                     [this](int pos) {
                         this->place(pos);
                     });
    root->addWidget(this->diagram_, 1);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton("Cancel");
    QObject::connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    this->ok_ = new QPushButton(open ? "Open" : "Add to queue");
    this->ok_->setDefault(true);
    QObject::connect(this->ok_, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(this->ok_);
    root->addLayout(buttons);

    // Start with the channel where it already is, if queued.
    for (auto it = this->slots_.begin(); it != this->slots_.end(); ++it)
    {
        if (it.value().compare(channel, Qt::CaseInsensitive) == 0)
        {
            this->position_ = it.key();
        }
    }
    if (open && this->position_ == 0)
    {
        this->place(1);
    }
    this->refresh();
}

WatchLayout LayoutPickerDialog::layout() const
{
    return this->layout_;
}

QMap<int, QString> LayoutPickerDialog::assigned() const
{
    return this->slots_;
}

int LayoutPickerDialog::position() const
{
    return this->position_;
}

void LayoutPickerDialog::setLayoutChoice(WatchLayout layout)
{
    this->layout_ = layout;
    int n = paneCount(layout);
    for (auto it = this->slots_.begin(); it != this->slots_.end();)
    {
        if (it.key() > n)
        {
            it = this->slots_.erase(it);
        }
        else
        {
            ++it;
        }
    }
    if (this->position_ > n)
    {
        this->position_ = 0;
    }
    this->refresh();
}

void LayoutPickerDialog::place(int position)
{
    if (this->mode_ == Mode::Open)
    {
        this->slots_.clear();
        this->slots_[position] = this->channel_;
    }
    else
    {
        placeInSlots(this->slots_, position, this->channel_);
    }
    this->position_ = position;
    this->refresh();
}

void LayoutPickerDialog::refresh()
{
    this->diagram_->setLayoutKind(this->layout_);
    this->diagram_->setSlots(this->slots_);
    this->diagram_->setHighlighted(this->position_);
    this->ok_->setEnabled(this->position_ != 0);
}

}  // namespace chatterino::watch
