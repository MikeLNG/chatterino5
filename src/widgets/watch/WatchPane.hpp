// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/watch/StreamResolver.hpp"

#include <pajlada/signals/signalholder.hpp>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QWidget>

#include <memory>

class QLabel;
class QNetworkAccessManager;
class QSlider;
class QSplitter;
class QStackedWidget;
class QTimer;
class QToolButton;
class QVariantAnimation;

namespace chatterino {
class Channel;
class Split;
}  // namespace chatterino

namespace chatterino::watch {

class StreamPicker;

class AdHistory;
class PlayButton;
class WatchDiagnostics;

class MpvWidget;

/// What one pane plays. Quality and volume here only apply to the Watch
/// window; they never change Chatterino's other settings.
struct PaneConfig {
    QString channel;
    QString quality = QUALITY_SOURCE;
    int volume = 100;
    bool muted = false;

    QJsonObject toJson() const;
    static PaneConfig fromJson(const QJsonObject &obj);
};

enum class ChatPlacement { Below, Right, Left };

/// One stream: a header bar, the video, and that channel's chat.
class WatchPane : public QWidget
{
    Q_OBJECT

public:
    explicit WatchPane(int index, QWidget *parent = nullptr);
    ~WatchPane() override;

    int index() const;
    void setIndex(int index);
    void setPaneCount(int count);

    /// Loads the channel (video and chat). An empty channel clears the pane.
    void setConfig(const PaneConfig &config);
    const PaneConfig &config() const;

    void setQuality(const QString &quality);
    void setMuted(bool muted);
    void setVolume(int volume);
    void reload();
    void stopPlayback();

    void setChatPlacement(ChatPlacement placement);
    ChatPlacement chatPlacement() const;
    /// Sizes video and chat so the video is exactly 16:9.
    /// Back to the 16:9 fit (forgets a chat size you dragged).
    void fitVideo();
    /// After the window resized: keeps a chat size you dragged, otherwise
    /// fits 16:9 again.
    void refit();
    /// The chat's current height (chat below) or width (chat beside), or -1
    /// while it's hidden.
    int chatSize() const;
    bool chatBelow() const;
    /// The video/chat divider, to remember it per layout:
    /// {"chat": dragged chat size or -1 for the 16:9 fit, "collapsed"}.
    QJsonObject dividerState() const;
    void restoreDividerState(const QJsonObject &state);
    /// Right edge of the video (not its chat), in window coordinates.
    int videoRightInWindow() const;

    void setActive(bool active);

    /// Video and audio downloaded by this pane since its Watch window opened
    /// (an estimate: mpv's download speed added up every second).
    double bytesDownloaded() const;
    /// "412 MB", "1.4 GB"
    static QString formatBytes(double bytes);

    /// Every pane in every Watch window.
    static const QList<WatchPane *> &all();
    /// A pane playing this channel found it offline (Twitch's list of live
    /// follows lags behind by a few minutes).
    static bool isKnownOffline(const QString &login);
    /// The source playing now ("eu.luminous.dev", "direct", …), or empty.
    QString currentSourceLabel() const;
    /// The source the stream was opened through (ignores a backup playing
    /// during an ad), or empty.
    QString mainSourceLabel() const;

Q_SIGNALS:
    /// bytesDownloaded() went up (about once a second while playing).
    void downloadedChanged();
    /// The proxy name in the purple bar was clicked.
    void proxySettingsRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void activated(int index);
    void replaceRequested(int index);
    /// The + on an empty pane.
    void addRequested(int index);
    void swapRequested(int from, int to);
    void fullscreenRequested();
    void configChanged();
    /// The video column moved or resized (the title bar follows it).
    void videoGeometryChanged();

private:
    void startPlayback();
    void tryCurrentSource();
    void playSelectedVariant();
    void sourceFailed(const QString &reason);
    void showMessage(const QString &text);
    void showVideo();
    void updateHeader();
    /// Shows the CC button if the stream has captions, and keeps them
    /// shown or hidden.
    void updateCaptions();
    void updateMuteButton();
    /// The ⋯ menu; with quickControls (right-click on the video), pause,
    /// jump to live, mute and reload come first.
    void showMenu(const QPoint &globalPos, bool quickControls);
    void updatePlayButton();
    void updateChatDelayLabel();
    /// Stopping opens the log's folder unless reveal is false.
    void setRecording(bool recording, bool reveal = true);
    /// Writes a line to the diagnostics log, if recording.
    void logEvent(const QString &text);
    /// An ad-related line: to the diagnostics log (if recording) and the
    /// channel's ad log (Settings → Ads).
    void logAd(const QString &text);
    /// The normal stream's playlist has an ad (or not any more): logs
    /// "Ad break over (N s)" and updates the ad log's totals.
    void setAdInMain(bool inAd, const QString &note = {});
    /// Tells the ad log how the stream is shown now (for its totals).
    void noteAdState();
    /// Sizes that make the video 16:9 (ignoring a hidden chat).
    QList<int> fitSizes() const;
    /// Pixels the video/chat divider takes out of the splitter.
    int handleSpace() const;
    void applySizes();
    /// While dragging the video/chat divider: lock onto another chat's size
    /// or the 16:9 fit when within reach.
    void snapChatDivider();
    /// Double-click on the video/chat divider: keeps the chat and the
    /// window's width, and sets the window's height so this video is 16:9.
    /// Falls back to moving the divider when maximised / full screen.
    void fitWindowToVideo(int attempt = 0, double share = 1.0);
    void showQualityMenu();
    void watchStreamStatus();
    void updateSubscriberState();
    void updateSubLoginHint();
    void setPaused(bool paused);
    void updateStreamInfo();
    void updateInfoElide();
    /// The ⏱ button: latency to the streamer; orange when behind live.
    void updateLatency();
    /// Reads the playlist's timestamps to estimate the stream delay.
    void pollPlaylistEdge();
    void jumpToLive();

    // Ads that get past the proxies, handled like Xtra: video swap (play a
    // backup copy asked for as another Twitch player until the ad ends),
    // else hide the video and mute.
    enum class AdMode { None, Swap, Hidden };
    /// Every 2 s: reads the playing playlist (and the backup's) for ads.
    void pollAds();
    void handleAdStart(double secondsLeft);
    /// Tries backup player swapIndex_ onwards.
    void trySwap();
    void startSwap(const QString &url, const QString &label);
    void hideForAd(double secondsLeft);
    /// Video swap / hide is off, or nothing was ad-free.
    void giveUpOnAd(double secondsLeft);
    /// The ad is over: back to the normal stream. why is added to the log
    /// line.
    void endAdHandling(const QString &why = {});
    void resetAdState();
    /// Shows the separators that sit between two visible items.
    void updateSeparators();

    int index_;
    int paneCount_ = 1;
    PaneConfig config_;
    ChatPlacement placement_ = ChatPlacement::Below;
    bool active_ = false;
    bool chatCollapsed_ = false;
    /// The chat size you dragged the divider to; -1 = follow the 16:9 fit.
    int manualChatSize_ = -1;
    bool paused_ = false;

    QSplitter *splitter_;
    QWidget *videoColumn_;
    QWidget *header_;
    QToolButton *channelButton_;
    QLabel *liveLabel_;
    QToolButton *latencyButton_{};
    QLabel *viewersLabel_{};
    QLabel *categoryLabel_;
    /// The stream title (if shown), elided, right next to the quality
    QLabel *infoLabel_;
    QLabel *statusLabel_;
    QToolButton *qualityButton_;
    QToolButton *pauseButton_;
    QToolButton *reloadButton_;
    QToolButton *muteButton_;
    /// "▸ Watch" in the purple bar: hover (or click) for the stream picker.
    QToolButton *watchButton_{};
    QPointer<StreamPicker> picker_;
    QTimer *pickerOpenTimer_{};
    void openPicker(bool pinned);
    /// Captions on / off; shown only when the stream has captions.
    QToolButton *ccButton_{};
    bool captionsOn_ = false;
    // The channel last found offline; cleared once it plays again.
    QString offlineChannel_;
    QSlider *volumeSlider_;
    QToolButton *moreButton_;
    /// The dark grey player bar under the video: ⏸ ⟳ … 🔊 volume Source ⛶
    QWidget *controls_{};
    QToolButton *fullscreenButton_{};
    /// Pulses "⏸ Paused" in the ⏱ button
    QVariantAnimation *pausedPulse_{};

    // Diagnostics (⋯ → Record diagnostics)
    WatchDiagnostics *diagnostics_{};
    QLabel *recLabel_{};
    // "Sub · log in for no ads": subbed here, but without the ad-free
    // login the stream still comes through the proxies (with their ads).
    QToolButton *subLoginButton_{};
    bool hadWatchLogin_ = false;
    // The volume when a slider drag began: dragging down to 0 mutes, and
    // unmuting brings this back.
    int dragStartVolume_ = 0;
    /// ⚑: writes MARK into the log; greyed out while not recording
    QToolButton *markButton_{};
    /// How long the last playlist check took (ms), for the log
    qint64 lastPlaylistMs_ = -1;
    QStackedWidget *stack_;
    MpvWidget *video_;
    QLabel *message_;
    QWidget *emptyPage_;
    Split *chat_;

    StreamResolver *resolver_;
    QList<StreamSource> sources_;
    int sourceIndex_ = 0;
    QString lastError_;
    ResolvedStream resolved_;
    QString currentVariantName_;
    QTimer *retryTimer_;
    /// The big ⏸ / ▶ in the middle of the video, shown on hover
    PlayButton *playButton_;
    /// Hides the play button once the mouse rests
    QTimer *hoverTimer_;

    // Latency (the ⏱ button)
    QTimer *latencyTimer_{};
    QTimer *dataTimer_{};
    QLabel *dataLabel_{};
    double bytesDownloaded_ = 0;
    QElapsedTimer countingSince_;
    QTimer *edgeTimer_{};
    QNetworkAccessManager *nam_{};

    QTimer *adTimer_{};
    /// Fetches the playing playlist the way mpv does (same proxy).
    QNetworkAccessManager *adNam_{};
    /// Fetches backup playlists (always direct from Twitch).
    QNetworkAccessManager *swapNam_{};
    StreamResolver *swapResolver_{};
    /// Video swap lasts 3 minutes at most per ad break (like Xtra).
    QTimer *swapLimit_{};
    /// Shows the stream at the latest 30 s after an ad is over.
    QTimer *adReturnGuard_{};
    AdMode adMode_ = AdMode::None;
    /// The normal stream's playlist has an ad right now.
    bool adInMain_ = false;
    bool adPollInFlight_ = false;
    /// Nothing more to try for this ad break.
    bool adGaveUp_ = false;
    QList<StreamSource> swapSources_;
    int swapIndex_ = 0;
    QString swapUrl_;
    QString swapLabel_;
    /// Diagnostics: ad markers already logged, the last stream-break and
    /// prefetch counts, and when the current stream was opened.
    QSet<QString> adMarkersSeen_;
    int lastDiscontinuities_ = -1;
    int lastPrefetch_ = -1;
    QElapsedTimer streamOpened_;
    /// Where a newly resolved stream comes from, its playback token's ad
    /// flags and Twitch's server info. why: what asked for it ("opening",
    /// "reload", …).
    void logStreamRequest(const QString &why, bool toAdHistory);
    /// The always-on ad log for the channel playing (null when none).
    std::unique_ptr<AdHistory> adHistory_;
    /// Why the next stream request is made, for the ad log.
    QString requestReason_;
    QElapsedTimer adBreakTimer_;
    /// Bumped to drop backup lookups and "ad over" timers in flight.
    int swapGeneration_ = 0;
    QString variantUrl_;
    /// Maps the stream's timeline to real time: the wall clock (ms since
    /// epoch) at stream time 0, from Twitch's segment timestamps. The median
    /// of the last few measurements; empty until the first one.
    QList<qint64> wallOffsets_;
    qint64 wallOffset_ = 0;
    /// Faint lines between the purple bar's items: (line, item it leads).
    QList<QPair<QWidget *, QWidget *>> separators_;
    QElapsedTimer pausedFor_;
    bool failedWhilePaused_ = false;

    /// Seconds of buffer kept behind the newest video: 4, raised by 2 after
    /// each stutter (up to 8) for the rest of the stream.
    double liveMargin_ = 4.0;

    /// Chat held back by the ⏱ delay (⋯ → Chat → Sync chat to the video)
    bool syncChat_ = true;
    int chatDelayMs_ = 0;
    QLabel *chatDelayLabel_{};
    QString marginChannel_;
    /// Since playback (re)started or jumped: early stalls aren't stutters.
    QElapsedTimer steadyFor_;

    // Live info (uptime, viewers, category, title) for the purple bar
    std::shared_ptr<Channel> statusChannel_;
    pajlada::Signals::SignalHolder statusSignals_;
    pajlada::Signals::SignalHolder settingSignals_;
    QString infoText_;
};

}  // namespace chatterino::watch
