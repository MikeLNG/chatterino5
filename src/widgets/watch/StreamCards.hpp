// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QList>
#include <QPixmap>
#include <QString>
#include <QWidget>

#include <functional>

namespace chatterino::watch {

/// What a stream card shows.
struct CardInfo {
    QString login;
    QString displayName;
    QString title;
    QString game;
    bool live = false;
    /// -1 when unknown.
    int viewers = -1;
    /// "Watch as typed": a name nothing was found for (yet).
    bool typed = false;
};

/// A clickable thumbnail of a channel for the Watch dialog. A coloured
/// border and number show the position it is placed in.
class StreamCard : public QWidget
{
public:
    static constexpr int CARD_WIDTH = 160;
    static constexpr int THUMB_HEIGHT = 90;
    static constexpr int CARD_HEIGHT = THUMB_HEIGHT + 40;

    explicit StreamCard(QWidget *parent = nullptr);

    const CardInfo &info() const;
    void setInfo(const CardInfo &info);
    /// The stream preview (live) or profile picture (offline).
    void setImage(const QPixmap &image);
    /// 1-based position this stream is placed in, 0 for none.
    void setPosition(int position);
    /// Waiting for a position to be clicked.
    void setPicked(bool picked);

    std::function<void()> onClick;
    std::function<void()> onDoubleClick;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    CardInfo info_;
    QPixmap image_;
    int position_ = 0;
    bool picked_ = false;
    bool hovered_ = false;
};

/// Cards in rows that wrap to the available width. Put it in a scroll area
/// with widgetResizable.
class CardGrid : public QWidget
{
public:
    explicit CardGrid(QWidget *parent = nullptr);

    /// Shows these channels, in this order. Cards for logins already shown
    /// are kept (with their image).
    void setEntries(const QList<CardInfo> &entries);
    QList<StreamCard *> cards() const;
    StreamCard *card(const QString &login) const;

    /// Shown instead of cards when there are none.
    void setEmptyText(const QString &text);

    /// Called for every new card, to connect its clicks.
    std::function<void(StreamCard *)> onCardCreated;

protected:
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void relayout();

    QList<StreamCard *> cards_;
    QString emptyText_;
};

/// "12.3K" for 12345.
QString shortViewers(int viewers);

}  // namespace chatterino::watch
