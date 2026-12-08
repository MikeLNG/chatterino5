// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QByteArray>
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
    enum class Kind { CustomProxy, HttpProxy, Direct };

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
};

struct ResolvedStream {
    QString sourceLabel;
    QList<StreamVariant> variants;
    /// Passed to mpv's http-proxy option (empty for none).
    QString mpvHttpProxy;
};

/// Builds the ordered source list from the Watch settings.
QList<StreamSource> buildStreamSources();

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
                 const QString &proxyUrl, int timeoutMs, HttpCallback cb);
    void fetchToken(
        const QString &channel, const QString &proxyUrl, bool persisted,
        int generation,
        std::function<void(QString sig, QString token, QString error)> cb);
    void fetchMaster(const QUrl &url, const QString &proxyUrl, int timeoutMs,
                     bool notFoundMeansOffline, const QString &label,
                     const QString &mpvProxy, int generation,
                     const Callback &callback);

    QNetworkAccessManager *nam_;
    int generation_ = 0;
};

}  // namespace chatterino::watch
