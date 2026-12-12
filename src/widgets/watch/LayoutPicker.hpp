// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/watch/WatchDialog.hpp"

#include <QColor>
#include <QDialog>
#include <QMap>
#include <QPixmap>
#include <QRectF>
#include <QString>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QPushButton;

namespace chatterino::watch {

/// One box of a layout diagram, in 0..1 coordinates.
struct LayoutCell {
    bool video = true;
    int position = 1;  // 1-based
    QRectF rect;
};

const QList<LayoutCell> &layoutCells(WatchLayout layout);

/// The layouts in the order they are offered.
const QList<WatchLayout> &allLayouts();

/// Puts login at position (1-based), like the queue does: if login was
/// elsewhere and the position was taken, the two swap; otherwise whoever was
/// there drops out.
void placeInSlots(QMap<int, QString> &assigned, int position,
                  const QString &login);

/// The colour of a position (1-based) in the Watch dialog: purple, teal,
/// orange, pink.
QColor positionColour(int position);

/// A small picture of a layout (for buttons and the queue bar).
QPixmap layoutIcon(WatchLayout layout, QSize size, bool selected,
                   qreal dpr = 1.0);

/// Draws a layout with its positions; optionally clickable.
class LayoutDiagram : public QWidget
{
    Q_OBJECT

public:
    explicit LayoutDiagram(QWidget *parent = nullptr);

    void setLayoutKind(WatchLayout layout);
    /// Channel names shown in positions.
    void setSlots(const QMap<int, QString> &slots);
    /// The position drawn as "this one" (0 for none).
    void setHighlighted(int position);
    void setClickable(bool clickable);
    /// Small version: no numbers or names.
    void setCompact(bool compact);
    /// Every position in its own colour (see positionColour).
    void setPositionColours(bool enabled);
    /// Pixels kept free at the bottom of each video box (for controls laid
    /// over it); numbers and names are centred above them.
    void setBottomReserve(int pixels);
    /// While a stream waits for a position: hovered boxes preview it.
    void setPlacing(const QString &login);

    /// Where a position's video box is drawn (empty if the layout has none).
    QRect videoRect(int position) const;

Q_SIGNALS:
    void positionClicked(int position);
    void positionRightClicked(int position);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    int positionAt(const QPoint &pos) const;

    WatchLayout layout_ = WatchLayout::Single;
    QMap<int, QString> slots_;
    int highlighted_ = 0;
    int hovered_ = 0;
    bool clickable_ = false;
    bool compact_ = false;
    bool coloured_ = false;
    int bottomReserve_ = 0;
    QString placing_;
};

/// "Queue…": choose a layout and a position for a channel.
/// "Open": choose only the position, in a given layout.
class LayoutPickerDialog : public QDialog
{
    Q_OBJECT

public:
    enum class Mode { Queue, Open };

    LayoutPickerDialog(Mode mode, const QString &channel, WatchLayout layout,
                       const QMap<int, QString> &assigned,
                       QWidget *parent = nullptr);

    WatchLayout layout() const;
    /// Slots after placing the channel (Queue mode).
    QMap<int, QString> assigned() const;
    /// The position chosen for the channel (1-based, 0 if none).
    int position() const;

private:
    void setLayoutChoice(WatchLayout layout);
    void place(int position);
    void refresh();

    Mode mode_;
    QString channel_;
    WatchLayout layout_;
    QMap<int, QString> slots_;
    int position_ = 0;

    LayoutDiagram *diagram_;
    QPushButton *ok_;
};

}  // namespace chatterino::watch
