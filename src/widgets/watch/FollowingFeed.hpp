// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "util/CancellationToken.hpp"
#include "widgets/watch/WatchDialog.hpp"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>
#include <QTimer>

class QNetworkAccessManager;

namespace chatterino::watch {

struct LiveStream {
    QString login;
    QString displayName;
    QString userId;
    QString title;
    QString game;
    int viewers = 0;
    QDateTime started;
    QString thumbnailUrl;  // Twitch template with {width}x{height}
};

/// Favourite channels (logins, lower case): shown first in the Following
/// tab, like Xtra5s.
QStringList favouriteChannels();
bool isFavouriteChannel(const QString &login);
void setFavouriteChannel(const QString &login, bool favourite);

/// The live channels you follow, shared by every Following view.
/// Refreshes every minute while at least one view is on screen.
class FollowingFeed : public QObject
{
    Q_OBJECT

public:
    static FollowingFeed &instance();

    const QList<LiveStream> &streams() const;
    bool isLoggedIn() const;
    bool isLoading() const;
    QString errorText() const;
    QDateTime lastUpdated() const;

    QPixmap thumbnail(const QString &login) const;
    QPixmap avatar(const QString &login) const;

    void refresh();

    /// Downloads an image (thumbnails, avatars); done isn't called on
    /// failure.
    void download(const QString &url,
                  std::function<void(const QPixmap &)> done);

    /// Views say when they are shown and hidden; the timer only runs while
    /// one is shown.
    void setViewVisible(QObject *view, bool visible);

Q_SIGNALS:
    void updated();
    void imagesChanged();

private:
    explicit FollowingFeed(QObject *parent);

    void forgetView(QObject *view);
    void finish(QList<LiveStream> streams);
    void loadThumbnails();
    void loadAvatars();

    QList<LiveStream> streams_;
    QList<LiveStream> pending_;
    bool loading_ = false;
    QString error_;
    QDateTime lastUpdated_;
    CancellationToken token_;
    int generation_ = 0;

    QHash<QString, QPixmap> thumbnails_;
    // When each thumbnail was last asked for: refreshes on every hover
    // don't download them again more than once a minute.
    QHash<QString, QDateTime> thumbnailTimes_;
    QHash<QString, QPixmap> avatars_;
    QHash<QString, QString> avatarUrls_;

    QNetworkAccessManager *nam_;
    QTimer timer_;
    QSet<QObject *> visibleViews_;
};

/// Streams queued from the Following tab, by position.
class WatchQueue : public QObject
{
    Q_OBJECT

public:
    static WatchQueue &instance();

    WatchLayout layout() const;
    const QMap<int, QString> &assigned() const;
    /// 1-based position of login, or 0.
    int positionOf(const QString &login) const;
    bool isEmpty() const;

    void set(WatchLayout layout, const QMap<int, QString> &assigned);
    void remove(const QString &login);
    void clear();

    /// The queue as a Watch request (quality etc. left at their defaults).
    WatchRequest request() const;

Q_SIGNALS:
    void changed();

private:
    explicit WatchQueue(QObject *parent);

    WatchLayout layout_ = WatchLayout::Dual;
    QMap<int, QString> assigned_;
};

}  // namespace chatterino::watch
