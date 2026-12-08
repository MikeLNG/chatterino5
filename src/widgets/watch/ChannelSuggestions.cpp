// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/ChannelSuggestions.hpp"

#include "Application.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "providers/twitch/TwitchChannel.hpp"
#include "singletons/WindowManager.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainer.hpp"
#include "widgets/Window.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSet>

#include <algorithm>

namespace chatterino::watch {

namespace {

// Twitch's public web client ID (as used by Xtra and the Twitch website).
constexpr const char *GQL_CLIENT_ID = "kimne78kx3ncx6brgo4mv6wki5h1ko";
constexpr int GQL_BATCH = 100;

QDateTime parseTime(const QString &iso)
{
    auto t = QDateTime::fromString(iso, Qt::ISODate);
    return t.isValid() ? t : QDateTime();
}

}  // namespace

ChannelSuggestions::ChannelSuggestions(QObject *parent)
    : QObject(parent)
    , nam_(new QNetworkAccessManager(this))
    , token_(false)
{
}

ChannelSuggestions::~ChannelSuggestions()
{
    this->token_.cancel();
}

const QList<ChannelSuggestions::Entry> &ChannelSuggestions::tabs() const
{
    return this->tabs_;
}

const QList<ChannelSuggestions::Entry> &ChannelSuggestions::followed() const
{
    return this->followed_;
}

void ChannelSuggestions::load()
{
    this->loadTabs();
    this->loadFollowed();
}

void ChannelSuggestions::loadTabs()
{
    this->tabs_.clear();
    QSet<QString> seen;

    auto &notebook = getApp()->getWindows()->getMainWindow().getNotebook();
    for (int i = 0; i < notebook.getPageCount(); i++)
    {
        auto *container = dynamic_cast<SplitContainer *>(notebook.getPageAt(i));
        if (container == nullptr)
        {
            continue;
        }

        // Only tabs with a single channel; tabs with several are skipped.
        const auto splits = container->getSplits();
        if (splits.size() != 1)
        {
            continue;
        }

        auto channel = splits.front()->getChannel();
        auto *twitch = dynamic_cast<TwitchChannel *>(channel.get());
        if (twitch == nullptr)
        {
            continue;
        }

        auto login = twitch->getName().toLower();
        if (login.isEmpty() || seen.contains(login))
        {
            continue;
        }
        seen.insert(login);
        this->tabs_.append({login, twitch->isLive(), {}});
    }
}

void ChannelSuggestions::loadFollowed()
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (account->isAnon())
    {
        return;
    }

    const auto userId = account->getUserId();
    QPointer self(this);

    getHelix()->getFollowedChannels(
        userId,
        [self](const auto &channels, const auto &state) {
            if (self == nullptr)
            {
                return;
            }
            for (const auto &channel : channels)
            {
                self->followedLogins_.append(
                    channel.broadcasterLogin.toLower());
            }
            if (state.done)
            {
                self->followedDone_ = true;
                self->followedReady();
            }
        },
        [](const QString & /*error*/) {
            // Without follows the dropdown just shows the tabs.
        },
        CancellationToken(this->token_));

    getHelix()->getFollowedStreams(
        userId,
        [self](const auto &streams, const auto &state) {
            if (self == nullptr)
            {
                return;
            }
            for (const auto &stream : streams)
            {
                self->liveStarted_.insert(stream.userLogin.toLower(),
                                          parseTime(stream.startedAt));
            }
            if (state.done)
            {
                self->streamsDone_ = true;
                self->followedReady();
            }
        },
        [self](const QString & /*error*/) {
            if (self != nullptr)
            {
                // Still list the follows, just without live info.
                self->streamsDone_ = true;
                self->followedReady();
            }
        },
        CancellationToken(this->token_));
}

void ChannelSuggestions::followedReady()
{
    if (!this->followedDone_ || !this->streamsDone_)
    {
        return;
    }

    // Live state of the tab channels can be fresher from the follows list.
    for (auto &tab : this->tabs_)
    {
        if (this->liveStarted_.contains(tab.login))
        {
            tab.live = true;
        }
    }

    this->sortFollowed();
    Q_EMIT this->updated();

    // Ask Twitch when the offline ones last streamed, then sort again.
    QStringList offline;
    for (const auto &e : this->followed_)
    {
        if (!e.live)
        {
            offline << e.login;
        }
    }
    for (int i = 0; i < offline.size(); i += GQL_BATCH)
    {
        this->loadLastBroadcasts(offline.mid(i, GQL_BATCH));
    }
}

void ChannelSuggestions::loadLastBroadcasts(QStringList logins)
{
    // Twitch's Helix API has no "last streamed" for a channel; the website's
    // GQL API does, for up to 100 logins per request.
    QJsonObject body{
        {"query",
         "query WatchLastBroadcasts($logins: [String!]) { users(logins: "
         "$logins) { login lastBroadcast { startedAt } } }"},
        {"variables",
         QJsonObject{{"logins", QJsonArray::fromStringList(logins)}}},
    };

    QNetworkRequest req(QUrl("https://gql.twitch.tv/gql"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("Client-ID", GQL_CLIENT_ID);
    req.setTransferTimeout(10000);

    this->pendingBatches_++;
    auto *reply = this->nam_->post(
        req, QJsonDocument(body).toJson(QJsonDocument::Compact));

    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto users = QJsonDocument::fromJson(reply->readAll())
                               .object()["data"]
                               .toObject()["users"]
                               .toArray();
        for (const auto &v : users)
        {
            const auto user = v.toObject();
            const auto started = parseTime(
                user["lastBroadcast"].toObject()["startedAt"].toString());
            if (started.isValid())
            {
                this->lastBroadcast_.insert(user["login"].toString().toLower(),
                                            started);
            }
        }

        if (--this->pendingBatches_ == 0)
        {
            this->sortFollowed();
            Q_EMIT this->updated();
        }
    });
}

void ChannelSuggestions::sortFollowed()
{
    QSet<QString> tabLogins;
    for (const auto &tab : this->tabs_)
    {
        tabLogins.insert(tab.login);
    }

    this->followed_.clear();
    QSet<QString> seen;
    for (const auto &login : this->followedLogins_)
    {
        if (login.isEmpty() || tabLogins.contains(login) ||
            seen.contains(login))
        {
            continue;
        }
        seen.insert(login);

        Entry e;
        e.login = login;
        e.live = this->liveStarted_.contains(login);
        e.lastStarted = e.live ? this->liveStarted_.value(login)
                               : this->lastBroadcast_.value(login);
        this->followed_.append(e);
    }

    std::stable_sort(this->followed_.begin(), this->followed_.end(),
                     [](const Entry &a, const Entry &b) {
                         // Live first; within each group the most recent
                         // start first; unknown times last, A-Z.
                         if (a.live != b.live)
                         {
                             return a.live;
                         }
                         if (a.lastStarted.isValid() != b.lastStarted.isValid())
                         {
                             return a.lastStarted.isValid();
                         }
                         if (a.lastStarted != b.lastStarted)
                         {
                             return a.lastStarted > b.lastStarted;
                         }
                         return a.login < b.login;
                     });
}

}  // namespace chatterino::watch
