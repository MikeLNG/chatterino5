// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/watch/StreamCards.hpp"
#include "widgets/watch/WatchPane.hpp"

#include <QDialog>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPixmap>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSlider;
class QTimer;
class QToolButton;

namespace chatterino::watch {

class LayoutDiagram;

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

/// A request with channels by position (1-based); other panes are empty and
/// open with a + to add a stream. Qualities start at their defaults.
WatchRequest makeWatchRequest(WatchLayout layout,
                              const QMap<int, QString> &channels);

/// The "Watch…" popup: pick a layout, then click a stream's thumbnail (live
/// follows, or any channel found by typing its name) and the position to put
/// it in. Every position has its own colour, shown on its thumbnail too.
/// Each position has a small quality / mute / volume row.
///
/// Single stream: quality starts at the last single-stream quality.
/// Two or more: every pane starts at 720p; lowering it here only applies to
/// this session.
class WatchDialog : public QDialog
{
    Q_OBJECT

public:
    /// Full dialog: layout picker, streams and positions.
    WatchDialog(const WatchRequest &prefill, QWidget *parent = nullptr);
    /// Replace dialog: one position, no layout picker.
    WatchDialog(int paneIndex, const PaneConfig &current,
                QWidget *parent = nullptr);

    WatchRequest result() const;

    /// Channels to suggest (recently watched first).
    static QStringList recentChannels();
    static void rememberChannels(const QStringList &channels);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    /// The controls laid over one position of the layout picture.
    struct Slot {
        QWidget *strip{};
        QComboBox *quality{};
        bool qualityTouched = false;
        QToolButton *mute{};
        QSlider *volume{};
        QToolButton *clear{};
    };

    void build(bool withLayoutPicker);
    void setLayoutChoice(WatchLayout layout);
    void applyDefaultQualities();
    int positionCount() const;

    void fillLive();
    void updateLiveImages();
    void search();
    void showSearchResults(QList<CardInfo> results);
    void setupCard(StreamCard *card);

    void cardClicked(const QString &login);
    void cardDoubleClicked(const QString &login);
    void positionClicked(int position);
    void place(int position, const QString &login);
    /// Puts login in the chosen or next empty position.
    void placeSomewhere(const QString &login);
    void clearPosition(int position);
    void refresh();
    void placeSlotControls();

    void accept() override;

    bool replaceMode_ = false;
    int replaceIndex_ = 0;
    WatchLayout layout_ = WatchLayout::Single;
    QButtonGroup *layoutGroup_{};
    QCheckBox *makeDefault_{};

    CardGrid *liveGrid_{};
    QLabel *liveStatus_{};
    QLineEdit *searchBox_{};
    CardGrid *searchGrid_{};
    QTimer *searchTimer_{};
    int searchGeneration_ = 0;
    QHash<QString, QPixmap> images_;

    LayoutDiagram *diagram_{};
    QMap<int, Slot> slotControls_;
    QMap<int, QString> assigned_;
    /// A stream waiting for its position.
    QString picked_;
    /// A position waiting for its stream.
    int selectedPosition_ = 0;
    QLabel *hint_{};
    QLabel *qualityHint_{};
};

}  // namespace chatterino::watch
