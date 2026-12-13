// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QFrame>
#include <QHash>
#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QTimer>

class QLabel;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;

namespace chatterino::watch {

class StreamPickerRow;

/// The popup under a pane's "▸ Watch": your live follows (with thumbnails)
/// and a box to type any channel. Opens on hover and closes when the mouse
/// leaves; a click on the button keeps it open until you click elsewhere.
class StreamPicker : public QFrame
{
    Q_OBJECT

public:
    /// anchor: the button it opens under.
    explicit StreamPicker(QWidget *anchor);

    /// The pane's channel, marked "playing" in the list.
    void setCurrentChannel(const QString &login);
    /// Shows it under the anchor. pinned: stays open until a click
    /// elsewhere (or Esc), instead of closing when the mouse leaves.
    void open(bool pinned);
    bool isPinned() const;

Q_SIGNALS:
    void channelChosen(const QString &login);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    struct Entry {
        QString login;
        QString displayName;
        QString title;
        QString game;
        int viewers = 0;
        bool live = true;
        bool favourite = false;
        /// A name as typed, before (or without) a search result.
        bool typed = false;
    };

    void rebuild();
    void refreshImages();
    void search();
    void choose(const QString &login);
    void checkHover();
    void place();
    bool cursorInside() const;
    QList<Entry> followEntries() const;

    QPointer<QWidget> anchor_;
    QLabel *heading_;
    QScrollArea *scroll_;
    QWidget *listWidget_;
    QVBoxLayout *list_;
    QLabel *empty_;
    QLineEdit *searchBox_;
    QList<StreamPickerRow *> rows_;

    QTimer hoverTimer_;
    QTimer closeTimer_;
    QTimer searchTimer_;
    bool pinned_ = false;
    QString current_;

    int searchGeneration_ = 0;
    /// Search results (empty while not searching).
    QList<Entry> results_;
    bool searching_ = false;
    QHash<QString, QPixmap> searchThumbs_;
    QHash<QString, QPixmap> searchAvatars_;
};

}  // namespace chatterino::watch
