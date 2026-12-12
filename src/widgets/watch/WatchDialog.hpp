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

#include <optional>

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
    /// 3-stream layout only: the wide row on top. Unset keeps what the
    /// window remembers for that layout.
    std::optional<bool> flipRows;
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

/// The "Watch…" popup: click a stream's thumbnail (live follows, or any
/// channel found by typing its name), then a box in one of the layout
/// pictures to put it in that position (and pick that layout). Every
/// position has its own colour, shown on the layout picture and the
/// stream's thumbnail. Quality, mute and volume sit under each thumbnail.
///
/// Single stream: quality starts at the last single-stream quality.
/// Two or more: every pane starts at 720p; lowering it here only applies to
/// this session.
class WatchDialog : public QDialog
{
    Q_OBJECT

public:
    /// Full dialog: layout pictures and streams.
    WatchDialog(const WatchRequest &prefill, QWidget *parent = nullptr);
    /// Replace dialog: one pane, no layout pictures.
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
    /// Quality, mute and volume of one stream (kept by login, so they
    /// survive its card being rebuilt).
    struct StreamSettings {
        QString quality;
        bool qualityTouched = false;
        bool muted = false;
        int volume = 100;
    };

    struct LayoutTile {
        WatchLayout layout{};
        QWidget *tile{};
        LayoutDiagram *diagram{};
        /// ⇅ on the 3-stream tile (shown while it's selected).
        QToolButton *flip{};
    };

    void build(bool withLayoutPicker);
    void setLayoutChoice(WatchLayout layout);
    QString defaultQuality() const;
    void applyDefaultQualities();
    int positionCount() const;
    StreamSettings settingsFor(const QString &login) const;

    void fillLive();
    void updateLiveImages();
    void search();
    void showSearchResults(QList<CardInfo> results);
    void setupCard(StreamCard *card);
    void loadCardSettings(StreamCard *card);

    void cardClicked(const QString &login);
    void cardDoubleClicked(const QString &login);
    void positionClicked(WatchLayout layout, int position);
    void place(int position, const QString &login);
    /// Puts login in the chosen or next empty position.
    void placeSomewhere(const QString &login);
    void clearPosition(int position);
    void removeStream(const QString &login);
    void refresh();

    void accept() override;

    bool replaceMode_ = false;
    int replaceIndex_ = 0;
    QString replaceQuality_;
    WatchLayout layout_ = WatchLayout::Single;
    /// 3-stream layout: the wide row on top.
    bool flipRows_ = false;
    QList<LayoutTile> layoutTiles_;
    QCheckBox *makeDefault_{};

    CardGrid *liveGrid_{};
    QLabel *liveStatus_{};
    QLineEdit *searchBox_{};
    CardGrid *searchGrid_{};
    QTimer *searchTimer_{};
    int searchGeneration_ = 0;
    QHash<QString, QPixmap> images_;

    QHash<QString, StreamSettings> settings_;
    QMap<int, QString> assigned_;
    /// A stream waiting for its position.
    QString picked_;
    QLabel *hint_{};
    QLabel *qualityHint_{};
};

}  // namespace chatterino::watch
