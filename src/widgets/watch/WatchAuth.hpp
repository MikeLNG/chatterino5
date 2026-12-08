// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QDialog>
#include <QString>

#include <functional>

class QLabel;
class QNetworkAccessManager;
class QPushButton;
class QTimer;

namespace chatterino::watch {

/// Client ID of Twitch's Android TV app. Tokens from the device-code
/// ("login with code") flow for this client are accepted by Twitch's GQL
/// API, so playback tokens carry the user's subscription (no ads), the same
/// way Xtra's "login with code" works.
inline constexpr const char *TV_CLIENT_ID = "ue6666qo983tsx6so1t0vnawi233wa";

bool hasWatchLogin();
QString watchToken();
QString watchUser();
void logoutWatch();

/// Channels where the subscriber badge was last seen.
bool isSubscribedTo(const QString &login);
void setSubscribedTo(const QString &login, bool subscribed);

/// Uses the refresh token to get a new access token. cb(true) on success.
void refreshWatchToken(QObject *context, std::function<void(bool)> cb);

/// "Log in for ad-free subs": shows a code to enter at twitch.tv/activate
/// and waits for Twitch to confirm.
class WatchLoginDialog : public QDialog
{
    Q_OBJECT

public:
    explicit WatchLoginDialog(QWidget *parent = nullptr);

private:
    void requestCode();
    void poll();
    void finish(const QString &token, const QString &refresh);
    void fail(const QString &message);

    QNetworkAccessManager *nam_;
    QTimer *pollTimer_;
    QLabel *status_;
    QLabel *code_;
    QPushButton *openButton_;
    QPushButton *copyButton_;
    QString deviceCode_;
    QString userCode_;
    QString verificationUri_;
};

}  // namespace chatterino::watch
