// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QOpenGLWidget>
#include <QString>

struct mpv_handle;
struct mpv_render_context;

namespace chatterino::watch {

/// A video surface backed by libmpv's OpenGL render API.
class MpvWidget : public QOpenGLWidget
{
    Q_OBJECT

public:
    explicit MpvWidget(QWidget *parent = nullptr);
    ~MpvWidget() override;

    /// False if libmpv could not be loaded or initialized.
    bool isAvailable() const;

    /// Plays url. httpProxy ("http://user:pass@host:port") may be empty.
    /// A live stream starts about liveMargin seconds behind the newest video.
    void play(const QString &url, const QString &httpProxy, double liveMargin);
    /// After running dry, wait until this many seconds are downloaded
    /// before playing again.
    void setRefillSeconds(double seconds);
    void stop();
    void setPaused(bool paused);
    void setVolume(int volume);
    void setMuted(bool muted);

    /// The id of the stream's closed-captions track, or empty if it has none
    /// (Twitch streams can carry captions inside the video).
    QString captionTrack() const;
    /// Shows captions from trackId, or hides them if trackId is empty.
    void showCaptions(const QString &trackId);

    /// Seconds between what's playing and the newest video already
    /// downloaded (the live edge, for a live stream). -1 if unknown.
    double behindLive() const;
    /// The play position and the end of what's downloaded, in the stream's
    /// own timeline (seconds). False if not playing.
    bool liveTimes(double &position, double &cacheEnd) const;
    /// Jumps to just before the newest downloaded video, without
    /// reconnecting. False if there's nothing to jump to.
    bool seekToLive(double margin);

    /// Reads an mpv property (diagnostics). False if unavailable.
    bool doubleProperty(const char *name, double &value) const;
    bool intProperty(const char *name, qint64 &value) const;
    QString stringProperty(const char *name) const;
    /// Forwards mpv's own warnings and errors as logMessage().
    void setLogMessages(bool enabled);

Q_SIGNALS:
    void playbackStarted();
    /// Playback failed (bad URL, proxy cut off, decoding error, ...)
    void playbackFailed(const QString &reason);
    /// The stream reached its end (usually: the stream went offline)
    void playbackEnded();
    void bufferingChanged(bool buffering);
    void clicked();
    void doubleClicked();
    void contextMenuRequested(const QPoint &globalPos);
    void wheelVolume(int delta);
    /// mpv's own log line (warnings and errors, when enabled)
    void logMessage(const QString &level, const QString &text);
    /// Video was switched back on after a new render context (see
    /// initializeGL)
    void videoRestored();

protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void handleEvents();
    void requestRepaint();
    void destroyRenderContext();
    static void onWakeup(void *ctx);
    static void onUpdate(void *ctx);

    mpv_handle *mpv_ = nullptr;
    mpv_render_context *render_ = nullptr;
    bool stopping_ = false;
};

}  // namespace chatterino::watch
