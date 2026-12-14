// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/FollowingFeed.hpp"

#include "Application.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "singletons/Settings.hpp"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>

#include <algorithm>
#include <utility>

namespace chatterino::watch {

namespace {

constexpr int REFRESH_MS = 60 * 1000;
constexpr int USERS_BATCH = 100;

QString thumbnailUrl(const LiveStream &s)
{
    // Twitch caches preview images for a few minutes; ask for a fresh one
    // every refresh.
    auto url = s.thumbnailUrl;
    url.replace("{width}", "440").replace("{height}", "248");
    return url +
           "?t=" + QString::number(QDateTime::currentSecsSinceEpoch() / 60);
}

}  // namespace

QStringList favouriteChannels()
{
    return getSettings()->watchFavourites.getValue().split(',',
                                                           Qt::SkipEmptyParts);
}

bool isFavouriteChannel(const QString &login)
{
    return favouriteChannels().contains(login.toLower());
}

void setFavouriteChannel(const QString &login, bool favourite)
{
    auto list = favouriteChannels();
    auto name = login.toLower();
    list.removeAll(name);
    if (favourite)
    {
        list.append(name);
    }
    getSettings()->watchFavourites = list.join(',');
}

// FollowingFeed

FollowingFeed &FollowingFeed::instance()
{
    // Parented to the application so its network manager goes away with it.
    static auto *feed = new FollowingFeed(QCoreApplication::instance());
    return *feed;
}

FollowingFeed::FollowingFeed(QObject *parent)
    : QObject(parent)
    , token_(false)
    , nam_(new QNetworkAccessManager(this))
{
    this->timer_.setInterval(REFRESH_MS);
    QObject::connect(&this->timer_, &QTimer::timeout, this, [this] {
        this->refresh();
    });

    QPointer self(this);
    std::ignore =
        getApp()->getAccounts()->twitch.currentUserChanged.connect([self] {
            if (self == nullptr)
            {
                return;
            }
            self->streams_.clear();
            self->avatarUrls_.clear();
            self->avatars_.clear();
            self->thumbnails_.clear();
            Q_EMIT self->updated();
            self->refresh();
        });
}

const QList<LiveStream> &FollowingFeed::streams() const
{
    return this->streams_;
}

bool FollowingFeed::isLoggedIn() const
{
    return !getApp()->getAccounts()->twitch.getCurrent()->isAnon();
}

bool FollowingFeed::isLoading() const
{
    return this->loading_;
}

QString FollowingFeed::errorText() const
{
    return this->error_;
}

QDateTime FollowingFeed::lastUpdated() const
{
    return this->lastUpdated_;
}

QPixmap FollowingFeed::thumbnail(const QString &login) const
{
    return this->thumbnails_.value(login);
}

QPixmap FollowingFeed::avatar(const QString &login) const
{
    return this->avatars_.value(login);
}

void FollowingFeed::refresh()
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (account->isAnon())
    {
        this->streams_.clear();
        this->loading_ = false;
        this->error_.clear();
        Q_EMIT this->updated();
        return;
    }

    // Drop a refresh that's still running.
    this->token_.cancel();
    this->token_ = CancellationToken(false);
    this->pending_.clear();
    this->loading_ = true;
    int generation = ++this->generation_;
    Q_EMIT this->updated();

    QPointer self(this);
    getHelix()->getFollowedStreams(
        account->getUserId(),
        [self, generation](const auto &streams, const auto &state) {
            if (self == nullptr || generation != self->generation_)
            {
                return;
            }
            for (const auto &stream : streams)
            {
                LiveStream s;
                s.login = stream.userLogin.toLower();
                s.displayName = stream.userName;
                s.userId = stream.userId;
                s.title = stream.title;
                s.game = stream.gameName;
                s.viewers = stream.viewerCount;
                s.started =
                    QDateTime::fromString(stream.startedAt, Qt::ISODate);
                s.thumbnailUrl = stream.thumbnailUrl;
                self->pending_.append(s);
            }
            if (state.done)
            {
                self->finish(std::move(self->pending_));
                self->pending_.clear();
            }
        },
        [self, generation](const QString &error) {
            if (self == nullptr || generation != self->generation_)
            {
                return;
            }
            self->loading_ = false;
            self->error_ = error.isEmpty()
                               ? QString("Couldn't load your follows.")
                               : error;
            Q_EMIT self->updated();
        },
        CancellationToken(this->token_));
}

void FollowingFeed::finish(QList<LiveStream> streams)
{
    // Most viewers first (favourites are split out by the views).
    std::stable_sort(streams.begin(), streams.end(),
                     [](const LiveStream &a, const LiveStream &b) {
                         return a.viewers > b.viewers;
                     });
    this->streams_ = std::move(streams);
    this->loading_ = false;
    this->error_.clear();
    this->lastUpdated_ = QDateTime::currentDateTime();
    Q_EMIT this->updated();

    this->loadThumbnails();
    this->loadAvatars();
}

void FollowingFeed::loadThumbnails()
{
    QPointer self(this);
    for (const auto &s : this->streams_)
    {
        if (s.thumbnailUrl.isEmpty())
        {
            continue;
        }
        const auto now = QDateTime::currentDateTime();
        const auto last = this->thumbnailTimes_.value(s.login);
        if (last.isValid() && last.secsTo(now) < 60)
        {
            continue;
        }
        this->thumbnailTimes_.insert(s.login, now);
        auto login = s.login;
        this->download(thumbnailUrl(s), [self, login](const QPixmap &pixmap) {
            if (self != nullptr)
            {
                self->thumbnails_.insert(login, pixmap);
                Q_EMIT self->imagesChanged();
            }
        });
    }
}

void FollowingFeed::loadAvatars()
{
    QStringList missing;
    for (const auto &s : this->streams_)
    {
        if (!this->avatarUrls_.contains(s.login))
        {
            missing << s.login;
        }
    }

    QPointer self(this);
    for (int i = 0; i < missing.size(); i += USERS_BATCH)
    {
        getHelix()->fetchUsers(
            {}, missing.mid(i, USERS_BATCH),
            [self](const std::vector<HelixUser> &users) {
                if (self == nullptr)
                {
                    return;
                }
                for (const auto &user : users)
                {
                    auto login = user.login.toLower();
                    auto url = user.profileImageUrl;
                    url.replace("300x300", "70x70");
                    self->avatarUrls_.insert(login, url);
                    if (url.isEmpty())
                    {
                        continue;
                    }
                    self->download(url, [self, login](const QPixmap &pixmap) {
                        if (self != nullptr)
                        {
                            self->avatars_.insert(login, pixmap);
                            Q_EMIT self->imagesChanged();
                        }
                    });
                }
            },
            [] {
                // Cards just show the first letter instead.
            });
    }
}

void FollowingFeed::download(const QString &url,
                             std::function<void(const QPixmap &)> done)
{
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(15000);
    auto *reply = this->nam_->get(req);
    QObject::connect(reply, &QNetworkReply::finished, this,
                     [reply, done = std::move(done)] {
                         reply->deleteLater();
                         if (reply->error() != QNetworkReply::NoError)
                         {
                             return;
                         }
                         QPixmap pixmap;
                         if (pixmap.loadFromData(reply->readAll()))
                         {
                             done(pixmap);
                         }
                     });
}

void FollowingFeed::setViewVisible(QObject *view, bool visible)
{
    if (visible)
    {
        QObject::connect(view, &QObject::destroyed, this,
                         &FollowingFeed::forgetView, Qt::UniqueConnection);
        bool first = this->visibleViews_.isEmpty();
        this->visibleViews_.insert(view);
        if (first)
        {
            this->timer_.start();
            auto stale =
                !this->lastUpdated_.isValid() ||
                this->lastUpdated_.secsTo(QDateTime::currentDateTime()) >= 55;
            if (stale && !this->loading_)
            {
                this->refresh();
            }
        }
    }
    else
    {
        this->forgetView(view);
    }
}

void FollowingFeed::forgetView(QObject *view)
{
    this->visibleViews_.remove(view);
    if (this->visibleViews_.isEmpty())
    {
        this->timer_.stop();
    }
}

// WatchQueue

WatchQueue &WatchQueue::instance()
{
    static auto *queue = new WatchQueue(QCoreApplication::instance());
    return *queue;
}

WatchQueue::WatchQueue(QObject *parent)
    : QObject(parent)
{
}

WatchLayout WatchQueue::layout() const
{
    return this->layout_;
}

const QMap<int, QString> &WatchQueue::assigned() const
{
    return this->assigned_;
}

int WatchQueue::positionOf(const QString &login) const
{
    for (auto it = this->assigned_.begin(); it != this->assigned_.end(); ++it)
    {
        if (it.value().compare(login, Qt::CaseInsensitive) == 0)
        {
            return it.key();
        }
    }
    return 0;
}

bool WatchQueue::isEmpty() const
{
    return this->assigned_.isEmpty();
}

void WatchQueue::set(WatchLayout layout, const QMap<int, QString> &assigned)
{
    this->layout_ = layout;
    this->assigned_ = assigned;
    Q_EMIT this->changed();
}

void WatchQueue::remove(const QString &login)
{
    int pos = this->positionOf(login);
    if (pos != 0)
    {
        this->assigned_.remove(pos);
        Q_EMIT this->changed();
    }
}

void WatchQueue::clear()
{
    this->assigned_.clear();
    Q_EMIT this->changed();
}

WatchRequest WatchQueue::request() const
{
    return makeWatchRequest(this->layout_, this->assigned_);
}

}  // namespace chatterino::watch
