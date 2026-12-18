// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;

namespace chatterino::watch {

/// Qualities offered in the UI, best first.
const QStringList &qualityNames();
inline const QString QUALITY_SOURCE = QStringLiteral("Source");
inline const QString QUALITY_AUDIO = QStringLiteral("Audio only");
inline const QString QUALITY_MULTI_DEFAULT = QStringLiteral("720p");

/// One rendition from a Twitch multivariant (master) playlist.
struct StreamVariant {
    QString name;
    QString url;
    int height = 0;
    int bandwidth = 0;
    bool audioOnly = false;
};

/// Where a stream can be loaded from. The resolver tries these in order,
/// the same way Xtra does: custom playlist proxies, then HTTP proxies, then
/// Twitch directly.
struct StreamSource {
    /// DirectSub: straight from Twitch, logged in with the Watch login, for
    /// channels you're subscribed to (no ads, never through a proxy).
    enum class Kind { DirectSub, CustomProxy, HttpProxy, Direct };

    Kind kind = Kind::Direct;
    /// Shown in the pane header, e.g. "eu.luminous.dev" or "direct".
    QString label;

    // CustomProxy
    QString customUrl;
    bool addQueryParams = true;

    // HttpProxy ("http://user:pass@host:port")
    QString proxyUrl;
    bool proxyToken = false;
    bool proxyMaster = false;
    bool proxyMedia = true;

    // Direct / DirectSub / HttpProxy: which Twitch player the stream is
    // asked for as (Xtra's "video swap" uses other ones during ads).
    QString platform = QStringLiteral("web");
    QString playerType = QStringLiteral("site");
};

struct ResolvedStream {
    QString sourceLabel;
    QList<StreamVariant> variants;
    /// Passed to mpv's http-proxy option (empty for none).
    QString mpvHttpProxy;
    /// For the diagnostics log: the playback token's ad flags (show_ads,
    /// server_ads, hide_ads, subscriber, turbo...; never IDs or the IP), and
    /// Twitch's EXT-X-TWITCH-INFO line (country, cluster, node...; never the
    /// IP or session IDs). Empty when the playlist doesn't carry them.
    QString tokenFlags;
    QString twitchInfo;
};

/// The playback token's ad-related flags, e.g. "show_ads=true · server_ads=
/// true · subscriber=false", from the token's JSON. User / device IDs and the
/// IP address are never included.
QString tokenFlagsSummary(const QString &tokenJson);
/// Twitch's EXT-X-TWITCH-INFO attributes from a multivariant playlist, without
/// USER-IP and the session / serving IDs.
QString twitchInfoSummary(const QByteArray &multivariantPlaylist);

/// One line of the playlist-proxy list / HTTP-proxy list as a source (the
/// line without a leading '#').
StreamSource customProxySource(QString line);
StreamSource httpProxySource(QString line);
/// One line of the ad backup-player list ("android autoplay": platform,
/// then player type), as a direct source.
StreamSource videoSwapSource(QString line);

/// What a media playlist says about ads, read like Xtra does: the newest
/// segment is an ad if its title is Amazon / Adform / DCM, or it falls
/// inside one of Twitch's stitched-ad date ranges.
/// One of Twitch's ad markers (EXT-X-DATERANGE) in a media playlist.
struct AdMarker {
    QString id;
    QDateTime start;
    /// "ID=… CLASS=… START=… LENGTH=…s X-…" for the logs (adMarkerText).
    QString line;
};

struct AdCheck {
    /// Every ad marker in the playlist, and the newest segment's time (for
    /// how far ahead of the live edge a marker appears).
    QList<AdMarker> markers;
    QDateTime newestSegment;
    /// Stream breaks (EXT-X-DISCONTINUITY) and Twitch's prefetch segments in
    /// the playlist: early signs of a stitched ad.
    int discontinuities = 0;
    int prefetch = 0;
    bool ad = false;
    /// Seconds until the ad break ends, if the playlist says (else -1).
    double secondsLeft = -1;
    /// What counted as an ad (for the logs): 'segment title "Amazon|…"' or
    /// "segment at 14:03:22.123 is inside ID=stitched-ad-…".
    QString reason;
};
AdCheck checkPlaylistForAds(const QByteArray &mediaPlaylist);

/// Builds the ordered source list from the Watch settings. Subscribed
/// channels start with a logged-in direct source when there is a login.
QList<StreamSource> buildStreamSources(const QString &channel);

/// Parses a multivariant playlist. Relative URLs are resolved against base.
QList<StreamVariant> parseMultivariantPlaylist(const QByteArray &body,
                                               const QUrl &base);

/// Picks the rendition for a quality name ("Source", "720p", "Audio only").
/// Returns nullptr if variants is empty.
const StreamVariant *pickVariant(const QList<StreamVariant> &variants,
                                 const QString &quality);

/// Expands a custom proxy entry into the playlist URL for a channel.
QString buildCustomProxyUrl(const QString &entry, bool addQueryParams,
                            const QString &channel, const QString &codecs);

/// Resolves a channel's stream from one source.
class StreamResolver : public QObject
{
    Q_OBJECT

public:
    enum class Outcome { Ok, Failed, Offline };

    struct Result {
        Outcome outcome = Outcome::Failed;
        ResolvedStream stream;
        QString error;
    };
    using Callback = std::function<void(const Result &)>;

    explicit StreamResolver(QObject *parent = nullptr);

    void resolve(const QString &channel, const StreamSource &source,
                 Callback callback);
    /// Drops the callback of any request in flight.
    void cancel();

private:
    using HttpCallback = std::function<void(int status, const QByteArray &body,
                                            const QString &error)>;

    void request(const QUrl &url, const QByteArray &postBody,
                 const QString &proxyUrl, int timeoutMs, HttpCallback cb,
                 const QString &oauth = {});
    /// oauth: the Watch login token (DirectSub only, never with a proxy).
    void fetchToken(
        const QString &channel, const QString &proxyUrl, bool persisted,
        int generation, const QString &oauth, bool mayRefresh,
        std::function<void(QString sig, QString token, QString error)> cb);
    void fetchMaster(const QUrl &url, const QString &proxyUrl, int timeoutMs,
                     bool notFoundMeansOffline, const QString &label,
                     const QString &mpvProxy, int generation,
                     const Callback &callback);

    QNetworkAccessManager *nam_;
    int generation_ = 0;
    /// The Twitch player the current request asks as (see StreamSource).
    QString platform_ = QStringLiteral("web");
    QString playerType_ = QStringLiteral("site");
};

}  // namespace chatterino::watch
