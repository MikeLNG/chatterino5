// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QMap>
#include <QString>

namespace chatterino::watch {

/// The always-on ad log (Settings → Chatterino5 → Ads): one text file per
/// channel in "Watch ad logs", added to each time the channel is watched,
/// lines older than 7 days dropped. Xtra5s writes the same lines (tagged
/// X5s instead of C5), so the two can be compared side by side.
class AdHistory
{
public:
    /// How the stream is shown while an ad is in it.
    enum class Display { Shown, Hidden, Backup };

    /// Starts a session: drops old lines, writes "=== Opened …".
    explicit AdHistory(const QString &channel);
    /// Writes "=== Closed … after h:mm:ss · ad totals".
    ~AdHistory();

    AdHistory(const AdHistory &) = delete;
    AdHistory &operator=(const AdHistory &) = delete;

    static QString folder();
    static bool enabled();

    const QString &channel() const;

    /// Writes a timestamped line (if the ad log is on).
    void event(const QString &text) const;

    /// Whether the stream has an ad in it right now and how it's shown, for
    /// the totals in the closing line.
    void setAdState(bool inBreak, Display display);

private:
    void tick();

    QString channel_;
    QString file_;
    QElapsedTimer opened_;
    bool inBreak_ = false;
    Display display_ = Display::Shown;
    QElapsedTimer sinceTick_;
    int breaks_ = 0;
    qint64 adMs_ = 0;
    qint64 backupMs_ = 0;
    qint64 hiddenMs_ = 0;
    qint64 shownMs_ = 0;
};

// Shared with Xtra5s's AdHistory.kt: keep the wording the same.

/// "2026-12-18 14:03:22.123  C5   text"
QString adHistoryLine(const QDateTime &when, const QString &text);

/// Drops lines written before cutoff (a line without a time stays with the
/// one before it).
QByteArray pruneAdHistory(const QByteArray &contents, const QDateTime &cutoff);

/// "1:02:03" (or "2:03" under an hour).
QString adHistoryDuration(qint64 seconds);

/// "=== Closed x after …" totals: "3 ad breaks · ads 75 s (on a backup 40 s ·
/// hidden 35 s · shown 0 s)" or "no ad breaks".
QString adHistoryTotals(int breaks, qint64 adMs, qint64 backupMs,
                        qint64 hiddenMs, qint64 shownMs);

/// An ad marker (EXT-X-DATERANGE attributes, quotes removed) as
/// "ID=… CLASS=… START=14:03:22.123 LENGTH=30.000s X-TV-TWITCH-AD-…=…",
/// with START in local time and the X- attributes sorted.
QString adMarkerText(const QMap<QString, QString> &attributes,
                     const QDateTime &start, const QDateTime &end);

/// "(starts 4.0 s after the newest segment)" (or "before").
QString adMarkerLead(const QDateTime &newestSegment, const QDateTime &start);

}  // namespace chatterino::watch
