// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/watch/FollowingFeed.hpp"
#include "widgets/watch/WatchDialog.hpp"

#include <pajlada/signals/signalholder.hpp>
#include <QString>
#include <QWidget>

#include <functional>

class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;

namespace chatterino::watch {

class LayoutDiagram;

/// The cards of live channels, painted in a grid that fills the width.
class StreamCardGrid : public QWidget
{
public:
    explicit StreamCardGrid(QWidget *parent = nullptr);

    void setStreams(const QList<LiveStream> &streams);

    /// Show ①②… on queued streams.
    bool showQueue = true;

    std::function<void(const QString &login)> onClick;
    std::function<void(const QString &login, const QPoint &globalPos)>
        onContextMenu;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    struct Geometry {
        int columns = 1;
        int cardWidth = 0;
        int thumbHeight = 0;
        int cardHeight = 0;
    };
    Geometry geometry(int width) const;
    QRect cardRect(int index, const Geometry &g) const;
    int cardAt(const QPoint &pos) const;
    void updateHeight();

    QList<LiveStream> streams_;
    int hovered_ = -1;
};

/// The Following tab: live channels you follow as thumbnails.
///
/// Tab: clicking opens a new Watch window in your default layout;
/// right-click queues and more.
/// Picker: clicking (or typing a channel) picks it, for an empty pane's +.
class FollowingView : public QWidget
{
    Q_OBJECT

public:
    enum class Mode { Tab, Picker };

    explicit FollowingView(Mode mode, QWidget *parent = nullptr);

Q_SIGNALS:
    void picked(const QString &login);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    /// Cards on the chat background (near-black in dark themes); the strip
    /// above them a step lighter with a divider line.
    void paintEvent(QPaintEvent *event) override;

private:
    void refreshList();
    void refreshQueueBar();
    void refreshHint();
    void cardClicked(const QString &login);
    void showMenu(const QString &login, const QPoint &globalPos);
    void queue(const QString &login);
    void openIn(const QString &login, WatchLayout layout);
    void watchQueue();
    void submitTyped();

    Mode mode_;

    QWidget *queueBar_{};
    LayoutDiagram *queueDiagram_{};
    QLabel *queueLayoutLabel_{};
    QHBoxLayout *queueChips_{};

    QLabel *countLabel_{};
    QLabel *hintLabel_{};
    QPushButton *refreshButton_{};
    /// The "Live now · Refresh · hint" row (the strip ends under it).
    QWidget *header_{};
    QLineEdit *typed_{};
    QLabel *statusLabel_{};
    QScrollArea *scroll_{};
    QLabel *favouritesLabel_{};
    StreamCardGrid *favouritesGrid_{};
    QLabel *othersLabel_{};
    StreamCardGrid *grid_{};

    pajlada::Signals::SignalHolder settingsHolder_;
};

/// The layout clicks in the Following tab open.
WatchLayout defaultWatchLayout();

/// Opens login in a new Watch window in layout. With 2+ streams, first asks
/// which position. Returns false if cancelled.
bool openStreamInNewWindow(QWidget *parent, const QString &login,
                           WatchLayout layout);

/// The Following grid in its own window (from the Watch window).
void showFollowingPanel(QWidget *parent);

/// Asks for a stream to add: live follows or any typed channel.
/// Empty if cancelled.
QString pickStream(QWidget *parent);

}  // namespace chatterino::watch
