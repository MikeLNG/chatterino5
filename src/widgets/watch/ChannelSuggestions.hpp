// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "util/CancellationToken.hpp"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

class QNetworkAccessManager;

namespace chatterino::watch {

/// Channels offered in the Watch dialog's dropdowns.
///
/// 1. The main window's tabs that hold exactly one Twitch channel, in tab
///    order (left to right).
/// 2. Followed channels without such a tab: live ones first (most recently
///    started at the top), then the rest by when they last streamed
///    (A-Z if that can't be fetched).
class ChannelSuggestions : public QObject
{
    Q_OBJECT

public:
    struct Entry {
        QString login;
        bool live = false;
        /// Live: when this stream started. Offline: when the last one did.
        QDateTime lastStarted;
    };

    explicit ChannelSuggestions(QObject *parent = nullptr);
    ~ChannelSuggestions() override;

    /// Reads the tabs now and starts loading the followed channels.
    void load();

    const QList<Entry> &tabs() const;
    const QList<Entry> &followed() const;

Q_SIGNALS:
    /// The followed list changed (loaded, or sorted by last stream).
    void updated();

private:
    void loadTabs();
    void loadFollowed();
    void followedReady();
    void loadLastBroadcasts(QStringList logins);
    void sortFollowed();

    QList<Entry> tabs_;
    QList<Entry> followed_;

    QStringList followedLogins_;
    QHash<QString, QDateTime> liveStarted_;
    QHash<QString, QDateTime> lastBroadcast_;
    bool followedDone_ = false;
    bool streamsDone_ = false;
    int pendingBatches_ = 0;

    QNetworkAccessManager *nam_;
    CancellationToken token_;
};

}  // namespace chatterino::watch
