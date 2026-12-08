// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "util/CancellationToken.hpp"
#include "widgets/watch/WatchPane.hpp"

#include <QDialog>
#include <QList>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSlider;
class QStringListModel;

namespace chatterino::watch {

enum class WatchLayout : int {
    Single = 0,       // 1 stream, chat below
    SingleSide = 1,   // 1 stream, chat beside
    Dual = 2,         // 2 side by side, chats below
    Triple = 3,       // 2 side by side + 1 wide row with chat beside
    Quad = 4,         // 2x2, chat below each
    DualStacked = 5,  // 2 stacked, chat beside each
};

int paneCount(WatchLayout layout);
QString layoutName(WatchLayout layout);

struct WatchRequest {
    WatchLayout layout = WatchLayout::Single;
    QList<PaneConfig> panes;
};

/// The stored Watch session: {"layout", "panes", "recent", "flipRows",
/// "chatLeft"}. Used to prefill the dialog and restore the window's layout.
QJsonObject loadWatchSession();
void saveWatchSession(const QJsonObject &session);
WatchRequest requestFromSession(const QJsonObject &session);

/// The "Watch…" popup, modelled on Xtra's side-by-side "+" dialog: pick a
/// layout, then a channel, quality, mute and volume for every pane.
///
/// Single stream: quality starts at the last single-stream quality.
/// Two or more: every pane starts at 720p; lowering it here only applies to
/// this session.
class WatchDialog : public QDialog
{
    Q_OBJECT

public:
    /// Full dialog: layout picker plus one row per pane.
    WatchDialog(const WatchRequest &prefill, QWidget *parent = nullptr);
    /// Replace dialog: one row for one pane, no layout picker.
    WatchDialog(int paneIndex, const PaneConfig &current,
                QWidget *parent = nullptr);

    WatchRequest result() const;

    /// Channels to suggest (recently watched first).
    static QStringList recentChannels();
    static void rememberChannels(const QStringList &channels);

private:
    struct Row {
        QLabel *label{};
        QLineEdit *channel{};
        QComboBox *quality{};
        bool qualityTouched = false;
        QCheckBox *mute{};
        QSlider *volume{};
    };

    void build(bool withLayoutPicker, int rows);
    void setLayoutChoice(WatchLayout layout);
    void applyDefaultQualities();
    void loadFollowedChannels();
    void accept() override;

    bool replaceMode_ = false;
    WatchLayout layout_ = WatchLayout::Single;
    QButtonGroup *layoutGroup_{};
    QList<Row> rows_;
    QStringListModel *completionModel_{};
    QLabel *hint_{};
    CancellationToken followedToken_;
};

}  // namespace chatterino::watch
