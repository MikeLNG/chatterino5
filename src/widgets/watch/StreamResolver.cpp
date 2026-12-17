// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/StreamResolver.hpp"

#include "singletons/Settings.hpp"
#include "widgets/watch/WatchAuth.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QUuid>

namespace chatterino::watch {

namespace {

// Twitch's public web client ID, as used by Xtra and streamlink.
constexpr const char *GQL_CLIENT_ID = "kimne78kx3ncx6brgo4mv6wki5h1ko";
constexpr const char *GQL_URL = "https://gql.twitch.tv/gql";
constexpr const char *PLAYBACK_TOKEN_HASH =
    "ed230aa1e33e07eebb8928504583da78a5173989fadfb1ac94be06a04f3cdbe9";
constexpr int DIRECT_TIMEOUT_MS = 10000;

QString hostOf(const QString &url)
{
    QUrl u(url.contains("://") ? url : QStringLiteral("https://") + url);
    return u.host().isEmpty() ? url : u.host();
}

QByteArray tokenRequestBody(const QString &channel, bool persisted,
                            const QString &platform, const QString &playerType)
{
    QJsonObject variables{
        {"isLive", true}, {"login", channel},         {"isVod", false},
        {"vodID", ""},    {"playerType", playerType}, {"platform", platform},
    };

    QJsonObject root;
    if (persisted)
    {
        root["operationName"] = "PlaybackAccessToken";
        root["variables"] = variables;
        root["extensions"] = QJsonObject{
            {"persistedQuery",
             QJsonObject{{"version", 1}, {"sha256Hash", PLAYBACK_TOKEN_HASH}}},
        };
    }
    else
    {
        root["query"] = QStringLiteral(
            "query StreamPlaybackAccessToken($login: String!, $platform: "
            "String!, $playerType: String!) { streamPlaybackAccessToken("
            "channelName: $login, params: { platform: $platform, playerType: "
            "$playerType }) { signature value } }");
        root["variables"] = QJsonObject{
            {"login", channel},
            {"platform", platform},
            {"playerType", playerType},
        };
    }
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QMap<QString, QString> parseAttributes(const QString &line)
{
    static const QRegularExpression re(R"re(([A-Z0-9-]+)=("[^"]*"|[^,]*))re");

    QMap<QString, QString> out;
    auto it = re.globalMatch(line.mid(line.indexOf(':') + 1));
    while (it.hasNext())
    {
        auto m = it.next();
        auto value = m.captured(2);
        if (value.startsWith('"') && value.endsWith('"') && value.size() >= 2)
        {
            value = value.mid(1, value.size() - 2);
        }
        out.insert(m.captured(1), value);
    }
    return out;
}

QString shortValue(const QString &value)
{
    constexpr int maxLength = 80;
    return value.size() > maxLength
               ? value.left(maxLength) + QStringLiteral("…(%1)").arg(value.size())
               : value;
}

}  // namespace

QString tokenFlagsSummary(const QString &tokenJson)
{
    const auto root = QJsonDocument::fromJson(tokenJson.toUtf8()).object();
    if (root.isEmpty())
    {
        return {};
    }
    static const QStringList keys{
        "show_ads",   "server_ads", "hide_ads",    "adblock",
        "subscriber", "turbo",      "role",        "partner",
        "privileged", "platform",   "player_type", "geoblock_reason",
        "ci_gb",      "mature",     "game",
    };
    QStringList parts;
    for (const auto &key : keys)
    {
        if (!root.contains(key))
        {
            continue;
        }
        const auto v = root.value(key);
        QString text;
        if (v.isBool())
        {
            text = v.toBool() ? "true" : "false";
        }
        else if (v.isDouble())
        {
            text = QString::number(v.toDouble());
        }
        else if (v.isNull())
        {
            text = "null";
        }
        else if (v.isString())
        {
            text = v.toString();
        }
        else
        {
            text = QString::fromUtf8(
                QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
        }
        parts << QStringLiteral("%1=%2").arg(key, shortValue(text));
    }
    const auto bitrates =
        root.value("chansub").toObject().value("restricted_bitrates").toArray();
    if (!bitrates.isEmpty())
    {
        parts << QStringLiteral("restricted_bitrates=%1")
                     .arg(QString::fromUtf8(
                         QJsonDocument(bitrates).toJson(QJsonDocument::Compact)));
    }
    return parts.join(QStringLiteral(" · "));
}

QString twitchInfoSummary(const QByteArray &multivariantPlaylist)
{
    static const QStringList drop{"USER-IP", "VIDEO-SESSION-ID", "SERVING-ID",
                                  "SESSION-ID"};
    for (auto line : QString::fromUtf8(multivariantPlaylist).split('\n'))
    {
        line = line.trimmed();
        if (!line.startsWith("#EXT-X-TWITCH-INFO:"))
        {
            continue;
        }
        static const QRegularExpression re(
            R"re(([A-Z0-9-]+)=("[^"]*"|[^,]*))re");
        QStringList parts;
        auto it = re.globalMatch(line.mid(line.indexOf(':') + 1));
        while (it.hasNext())
        {
            const auto m = it.next();
            auto value = m.captured(2);
            if (value.startsWith('"') && value.endsWith('"') &&
                value.size() >= 2)
            {
                value = value.mid(1, value.size() - 2);
            }
            if (!drop.contains(m.captured(1)))
            {
                parts << QStringLiteral("%1=%2").arg(m.captured(1),
                                                     shortValue(value));
            }
        }
        return parts.join(QStringLiteral(" · "));
    }
    return {};
}

const QStringList &qualityNames()
{
    static const QStringList names{
        QUALITY_SOURCE, "1080p", "720p", "480p", "360p", "160p", QUALITY_AUDIO,
    };
    return names;
}

StreamSource customProxySource(QString line)
{
    line = line.trimmed();
    StreamSource src;
    src.kind = StreamSource::Kind::CustomProxy;
    if (line.endsWith(" noparams"))
    {
        src.addQueryParams = false;
        line.chop(QStringLiteral(" noparams").size());
        line = line.trimmed();
    }
    src.customUrl = line;
    src.label = hostOf(line);
    return src;
}

StreamSource httpProxySource(QString line)
{
    auto parts = line.trimmed().split(' ', Qt::SkipEmptyParts);
    StreamSource src;
    src.kind = StreamSource::Kind::HttpProxy;
    src.proxyUrl = parts.value(0);
    if (!src.proxyUrl.contains("://"))
    {
        src.proxyUrl.prepend("http://");
    }
    if (parts.size() > 1)
    {
        auto flags = parts.value(1).toLower().split(',');
        src.proxyToken = flags.contains("token");
        src.proxyMaster = flags.contains("master");
        src.proxyMedia = flags.contains("media");
    }
    src.label = QUrl(src.proxyUrl).host();
    return src;
}

StreamSource videoSwapSource(QString line)
{
    auto parts =
        line.trimmed().replace('/', ' ').split(' ', Qt::SkipEmptyParts);
    StreamSource src;
    src.kind = StreamSource::Kind::Direct;
    src.platform = parts.value(0, QStringLiteral("web"));
    src.playerType = parts.value(1, QStringLiteral("site"));
    src.label =
        QStringLiteral("backup %1/%2").arg(src.platform, src.playerType);
    return src;
}

AdCheck checkPlaylistForAds(const QByteArray &mediaPlaylist)
{
    struct Range {
        QDateTime start;
        QDateTime end;
        QString line;
    };
    QList<Range> adRanges;
    QList<AdMarker> markers;
    int discontinuities = 0;
    int prefetch = 0;
    QDateTime pendingTime;
    QString pendingTitle;
    QDateTime lastTime;
    QString lastTitle;
    bool haveSegment = false;

    const auto lines = QString::fromUtf8(mediaPlaylist).split('\n');
    for (auto line : lines)
    {
        line = line.trimmed();
        if (line.startsWith("#EXT-X-DATERANGE:"))
        {
            const auto attrs = parseAttributes(line);
            auto attr = [&](const QString &key) {
                auto v = attrs.value(key);
                if (v.startsWith('"') && v.endsWith('"') && v.size() >= 2)
                {
                    v = v.mid(1, v.size() - 2);
                }
                return v;
            };
            bool isAd = attr("ID").startsWith("stitched-ad-") ||
                        attr("CLASS") == "twitch-stitched-ad";
            for (auto it = attrs.begin(); !isAd && it != attrs.end(); ++it)
            {
                isAd = it.key().startsWith("X-TV-TWITCH-AD-");
            }
            if (!isAd)
            {
                continue;
            }
            Range r;
            r.start =
                QDateTime::fromString(attr("START-DATE"), Qt::ISODateWithMs);
            if (!r.start.isValid())
            {
                continue;
            }
            r.end = QDateTime::fromString(attr("END-DATE"), Qt::ISODateWithMs);
            if (!r.end.isValid())
            {
                bool ok = false;
                double secs = attr("DURATION").toDouble(&ok);
                if (!ok)
                {
                    secs = attr("PLANNED-DURATION").toDouble(&ok);
                }
                if (!ok)
                {
                    continue;
                }
                r.end = r.start.addMSecs(qint64(secs * 1000));
            }
            r.line = line;
            adRanges.append(r);
            QStringList shown;
            for (auto it = attrs.begin(); it != attrs.end(); ++it)
            {
                shown << QStringLiteral("%1=%2").arg(it.key(),
                                                     shortValue(it.value()));
            }
            markers.append({attr("ID"), r.start, shown.join(' ')});
        }
        else if (line == "#EXT-X-DISCONTINUITY")
        {
            discontinuities++;
        }
        else if (line.startsWith("#EXT-X-TWITCH-PREFETCH:"))
        {
            prefetch++;
        }
        else if (line.startsWith("#EXT-X-PROGRAM-DATE-TIME:"))
        {
            pendingTime =
                QDateTime::fromString(line.mid(25), Qt::ISODateWithMs);
        }
        else if (line.startsWith("#EXTINF:"))
        {
            pendingTitle = line.mid(8).section(',', 1);
        }
        else if (!line.isEmpty() && !line.startsWith('#'))
        {
            lastTime = pendingTime;
            lastTitle = pendingTitle;
            haveSegment = true;
            pendingTime = {};
            pendingTitle.clear();
        }
    }

    AdCheck out;
    out.markers = markers;
    out.discontinuities = discontinuities;
    out.prefetch = prefetch;
    out.newestSegment = lastTime;
    if (!haveSegment)
    {
        return out;
    }
    const auto title = lastTitle.section('|', 0, 0).trimmed();
    if (title == "Amazon" || title == "Adform" || title == "DCM")
    {
        out.ad = true;
        out.reason = QStringLiteral("segment title \"%1\"").arg(lastTitle);
    }
    if (lastTime.isValid())
    {
        for (const auto &r : adRanges)
        {
            if (lastTime >= r.start && lastTime < r.end)
            {
                out.ad = true;
                out.secondsLeft =
                    std::max(0.0, double(lastTime.msecsTo(r.end)) / 1000.0);
                if (out.reason.isEmpty())
                {
                    out.reason = QStringLiteral("segment at %1 is inside %2")
                                     .arg(lastTime.toString(Qt::ISODateWithMs),
                                          r.line.left(300));
                }
                break;
            }
        }
    }
    return out;
}

QList<StreamSource> buildStreamSources(const QString &channel)
{
    auto *s = getSettings();
    QList<StreamSource> out;

    if (hasWatchLogin() && isSubscribedTo(channel))
    {
        StreamSource sub;
        sub.kind = StreamSource::Kind::DirectSub;
        sub.label = QStringLiteral("twitch (sub)");
        out.append(sub);
    }

    if (s->watchUseCustomProxies)
    {
        const auto lines = s->watchCustomProxies.getValue().split('\n');
        for (auto line : lines)
        {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith('#'))
            {
                continue;
            }

            out.append(customProxySource(line));
        }
    }

    if (s->watchUseStreamProxies)
    {
        const auto lines = s->watchStreamProxies.getValue().split('\n');
        for (auto line : lines)
        {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith('#'))
            {
                continue;
            }

            out.append(httpProxySource(line));
        }
    }

    if (s->watchFallbackDirect || out.isEmpty())
    {
        StreamSource direct;
        direct.kind = StreamSource::Kind::Direct;
        direct.label = QStringLiteral("direct");
        out.append(direct);
    }

    return out;
}

QString buildCustomProxyUrl(const QString &entry, bool addQueryParams,
                            const QString &channel, const QString &codecs)
{
    auto raw = entry;
    raw.replace(QStringLiteral("$channel"), channel);
    if (!raw.contains("://"))
    {
        raw.prepend(QStringLiteral("https://"));
    }

    QUrl url(raw);
    if (!addQueryParams)
    {
        return url.toString(QUrl::FullyEncoded);
    }

    QUrlQuery query(url);
    auto addIfMissing = [&](const QString &key, const QString &value) {
        if (!query.hasQueryItem(key) && !value.isEmpty())
        {
            query.addQueryItem(key, value);
        }
    };
    addIfMissing("allow_source", "true");
    addIfMissing("allow_audio_only", "true");
    addIfMissing("fast_bread", "true");
    addIfMissing("include_unavailable", "true");
    addIfMissing("supported_codecs", codecs);
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

QList<StreamVariant> parseMultivariantPlaylist(const QByteArray &body,
                                               const QUrl &base)
{
    QList<StreamVariant> out;
    QMap<QString, QString> mediaNames;  // GROUP-ID -> NAME

    const auto lines = QString::fromUtf8(body).split('\n');
    std::optional<QMap<QString, QString>> pendingInf;

    for (auto line : lines)
    {
        line = line.trimmed();
        if (line.isEmpty())
        {
            continue;
        }

        if (line.startsWith("#EXT-X-MEDIA:"))
        {
            auto attrs = parseAttributes(line);
            if (attrs.value("TYPE") == "VIDEO")
            {
                mediaNames.insert(attrs.value("GROUP-ID"), attrs.value("NAME"));
            }
        }
        else if (line.startsWith("#EXT-X-STREAM-INF:"))
        {
            pendingInf = parseAttributes(line);
        }
        else if (!line.startsWith('#') && pendingInf)
        {
            StreamVariant v;
            v.url = base.resolved(QUrl(line)).toString(QUrl::FullyEncoded);
            v.bandwidth = pendingInf->value("BANDWIDTH").toInt();
            auto res = pendingInf->value("RESOLUTION");
            v.height = res.section('x', 1, 1).toInt();
            auto group = pendingInf->value("VIDEO");
            v.audioOnly = group == "audio_only" || v.height == 0;
            v.name = mediaNames.value(group);
            if (v.name.isEmpty())
            {
                v.name = v.audioOnly ? QUALITY_AUDIO
                                     : QStringLiteral("%1p").arg(v.height);
            }
            out.append(v);
            pendingInf.reset();
        }
    }
    return out;
}

const StreamVariant *pickVariant(const QList<StreamVariant> &variants,
                                 const QString &quality)
{
    if (variants.isEmpty())
    {
        return nullptr;
    }

    const StreamVariant *best = nullptr;  // highest video rendition
    const StreamVariant *audio = nullptr;
    for (const auto &v : variants)
    {
        if (v.audioOnly)
        {
            audio = &v;
        }
        else if (best == nullptr || v.height > best->height ||
                 (v.height == best->height && v.bandwidth > best->bandwidth))
        {
            best = &v;
        }
    }

    if (quality == QUALITY_AUDIO)
    {
        return audio != nullptr ? audio : best;
    }
    if (best == nullptr)
    {
        return audio;
    }

    bool ok = false;
    int target = QString(quality).remove('p').toInt(&ok);
    if (quality == QUALITY_SOURCE || !ok)
    {
        return best;
    }

    const StreamVariant *pick = nullptr;
    const StreamVariant *lowest = nullptr;
    for (const auto &v : variants)
    {
        if (v.audioOnly)
        {
            continue;
        }
        if (lowest == nullptr || v.height < lowest->height)
        {
            lowest = &v;
        }
        if (v.height <= target &&
            (pick == nullptr || v.height > pick->height ||
             (v.height == pick->height && v.bandwidth > pick->bandwidth)))
        {
            pick = &v;
        }
    }
    return pick != nullptr ? pick : lowest;
}

StreamResolver::StreamResolver(QObject *parent)
    : QObject(parent)
    , nam_(new QNetworkAccessManager(this))
{
}

void StreamResolver::cancel()
{
    this->generation_++;
}

void StreamResolver::request(const QUrl &url, const QByteArray &postBody,
                             const QString &proxyUrl, int timeoutMs,
                             HttpCallback cb, const QString &oauth)
{
    auto *nam = this->nam_;
    if (!proxyUrl.isEmpty())
    {
        QUrl p(proxyUrl);
        nam = new QNetworkAccessManager(this);
        nam->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, p.host(),
                                    static_cast<quint16>(p.port(8080)),
                                    p.userName(), p.password()));
    }

    QNetworkRequest req(url);
    req.setTransferTimeout(timeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = nullptr;
    if (postBody.isNull())
    {
        reply = nam->get(req);
    }
    else
    {
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        if (oauth.isEmpty())
        {
            req.setRawHeader("Client-ID", GQL_CLIENT_ID);
        }
        else
        {
            req.setRawHeader("Client-ID", TV_CLIENT_ID);
            req.setRawHeader("Authorization", "OAuth " + oauth.toUtf8());
        }
        req.setRawHeader(
            "X-Device-Id",
            QUuid::createUuid().toString(QUuid::Id128).left(32).toUtf8());
        reply = nam->post(req, postBody);
    }

    QObject::connect(
        reply, &QNetworkReply::finished, this,
        [reply, nam, ownNam = nam != this->nam_, cb = std::move(cb)] {
            auto status =
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                    .toInt();
            QString error;
            if (reply->error() != QNetworkReply::NoError && status == 0)
            {
                error = reply->errorString();
            }
            cb(status, reply->readAll(), error);
            reply->deleteLater();
            if (ownNam)
            {
                nam->deleteLater();
            }
        });
}

void StreamResolver::resolve(const QString &channel, const StreamSource &source,
                             Callback callback)
{
    const int generation = ++this->generation_;
    this->platform_ = source.platform;
    this->playerType_ = source.playerType;
    auto *s = getSettings();
    const int proxyTimeout = std::max(500, s->watchProxyTimeoutMs.getValue());
    const auto codecs = s->watchSupportedCodecs.getValue();

    if (source.kind == StreamSource::Kind::CustomProxy)
    {
        QUrl url(buildCustomProxyUrl(source.customUrl, source.addQueryParams,
                                     channel, codecs));
        this->fetchMaster(url, {}, proxyTimeout, false, source.label, {},
                          generation, callback);
        return;
    }

    const bool viaProxy = source.kind == StreamSource::Kind::HttpProxy;
    const auto oauth =
        source.kind == StreamSource::Kind::DirectSub ? watchToken() : QString();
    const auto tokenProxy =
        viaProxy && source.proxyToken ? source.proxyUrl : QString();
    const auto masterProxy =
        viaProxy && source.proxyMaster ? source.proxyUrl : QString();
    const auto mediaProxy =
        viaProxy && source.proxyMedia ? source.proxyUrl : QString();
    const int timeout = viaProxy ? proxyTimeout : DIRECT_TIMEOUT_MS;

    QPointer self(this);
    this->fetchToken(
        channel, tokenProxy, true, generation, oauth, true,
        [self, channel, codecs, masterProxy, mediaProxy, timeout, generation,
         label = source.label, platform = source.platform,
         callback](QString sig, QString token, QString error) {
            if (self == nullptr || generation != self->generation_)
            {
                return;
            }
            if (token.isEmpty())
            {
                callback({Outcome::Failed,
                          {},
                          QStringLiteral("Could not get a playback token: %1")
                              .arg(error)});
                return;
            }

            QUrl url(QStringLiteral(
                         "https://usher.ttvnw.net/api/v2/channel/hls/%1.m3u8")
                         .arg(channel));
            QList<std::pair<QString, QString>> params{
                {"allow_source", "true"},
                {"allow_audio_only", "true"},
                {"fast_bread", "true"},
                {"include_unavailable", "true"},
                {"p",
                 QString::number(QRandomGenerator::global()->bounded(9999999))},
                {"platform", platform},
                {"player_backend", "mediaplayer"},
                {"sig", sig},
                {"token", token},
            };
            if (!codecs.isEmpty())
            {
                params.append({"supported_codecs", codecs});
            }
            QStringList parts;
            for (const auto &[key, value] : params)
            {
                parts << key + '=' +
                             QString::fromLatin1(
                                 QUrl::toPercentEncoding(value));
            }
            url.setQuery(parts.join('&'), QUrl::StrictMode);

            self->fetchMaster(url, masterProxy, timeout, true, label,
                              mediaProxy, generation, callback);
        });
}

void StreamResolver::fetchToken(
    const QString &channel, const QString &proxyUrl, bool persisted,
    int generation, const QString &oauth, bool mayRefresh,
    std::function<void(QString, QString, QString)> cb)
{
    const int timeout =
        proxyUrl.isEmpty()
            ? DIRECT_TIMEOUT_MS
            : std::max(500, getSettings()->watchProxyTimeoutMs.getValue());

    QPointer self(this);
    this->request(
        QUrl(GQL_URL),
        tokenRequestBody(channel, persisted, this->platform_,
                         this->playerType_),
        proxyUrl, timeout,
        [self, channel, proxyUrl, persisted, generation, oauth, mayRefresh, cb](
            int status, const QByteArray &body, const QString &netError) {
            if (self == nullptr || generation != self->generation_)
            {
                return;
            }

            if (status == 401 && !oauth.isEmpty())
            {
                // The Watch login expired: refresh it once and retry.
                if (!mayRefresh)
                {
                    cb({}, {}, QStringLiteral("Twitch login expired"));
                    return;
                }
                refreshWatchToken(self, [self, channel, proxyUrl, persisted,
                                         generation, cb](bool ok) {
                    if (self == nullptr || generation != self->generation_)
                    {
                        return;
                    }
                    if (!ok)
                    {
                        cb({}, {},
                           QStringLiteral("Twitch login expired; log in "
                                          "again in settings"));
                        return;
                    }
                    self->fetchToken(channel, proxyUrl, persisted, generation,
                                     watchToken(), false, cb);
                });
                return;
            }

            auto root = QJsonDocument::fromJson(body).object();
            auto token =
                root["data"].toObject()["streamPlaybackAccessToken"].toObject();
            auto value = token["value"].toString();
            if (!value.isEmpty())
            {
                cb(token["signature"].toString(), value, {});
                return;
            }

            if (persisted)
            {
                // The persisted query hash can rotate; retry with the full
                // query, like Xtra does.
                self->fetchToken(channel, proxyUrl, false, generation, oauth,
                                 mayRefresh, cb);
                return;
            }

            QString error = netError;
            if (error.isEmpty())
            {
                auto errors = root["errors"].toArray();
                error = errors.isEmpty()
                            ? QStringLiteral("HTTP %1").arg(status)
                            : errors.first().toObject()["message"].toString();
            }
            cb({}, {}, error);
        },
        oauth);
}

void StreamResolver::fetchMaster(const QUrl &url, const QString &proxyUrl,
                                 int timeoutMs, bool notFoundMeansOffline,
                                 const QString &label, const QString &mpvProxy,
                                 int generation, const Callback &callback)
{
    QPointer self(this);
    this->request(
        url, QByteArray(), proxyUrl, timeoutMs,
        [self, url, notFoundMeansOffline, label, mpvProxy, generation,
         callback](int status, const QByteArray &body, const QString &error) {
            if (self == nullptr || generation != self->generation_)
            {
                return;
            }

            if (status == 404 && notFoundMeansOffline)
            {
                callback({Outcome::Offline, {}, QStringLiteral("Offline")});
                return;
            }
            if (status != 200 || !body.trimmed().startsWith("#EXTM3U"))
            {
                callback({Outcome::Failed,
                          {},
                          error.isEmpty()
                              ? QStringLiteral("HTTP %1").arg(status)
                              : error});
                return;
            }

            Result result;
            result.outcome = Outcome::Ok;
            result.stream.sourceLabel = label;
            result.stream.mpvHttpProxy = mpvProxy;
            result.stream.variants = parseMultivariantPlaylist(body, url);
            result.stream.tokenFlags = tokenFlagsSummary(
                QUrlQuery(url).queryItemValue("token", QUrl::FullyDecoded));
            result.stream.twitchInfo = twitchInfoSummary(body);
            if (result.stream.variants.isEmpty())
            {
                callback(
                    {Outcome::Failed, {}, QStringLiteral("Empty playlist")});
                return;
            }
            callback(result);
        });
}

}  // namespace chatterino::watch
