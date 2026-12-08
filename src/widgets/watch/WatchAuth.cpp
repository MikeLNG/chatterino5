// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/WatchAuth.hpp"

#include "singletons/Settings.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace chatterino::watch {

namespace {

// Same scopes Xtra asks for with "login with code".
constexpr const char *DEVICE_SCOPES =
    "channel_read chat:read user_blocks_edit user_blocks_read "
    "user_follows_edit user_read";

QNetworkReply *postForm(QNetworkAccessManager *nam, const QString &url,
                        const QUrlQuery &form)
{
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  "application/x-www-form-urlencoded");
    req.setTransferTimeout(15000);
    return nam->post(req, form.toString(QUrl::FullyEncoded).toUtf8());
}

QSet<QString> subSet()
{
    QSet<QString> out;
    for (const auto &s : getSettings()->watchSubChannels.getValue().split(
             ',', Qt::SkipEmptyParts))
    {
        out.insert(s.trimmed().toLower());
    }
    return out;
}

}  // namespace

bool hasWatchLogin()
{
    return !getSettings()->watchTwitchToken.getValue().isEmpty();
}

QString watchToken()
{
    return getSettings()->watchTwitchToken.getValue();
}

QString watchUser()
{
    return getSettings()->watchTwitchUser.getValue();
}

void logoutWatch()
{
    getSettings()->watchTwitchToken.setValue({});
    getSettings()->watchTwitchRefreshToken.setValue({});
    getSettings()->watchTwitchUser.setValue({});
}

bool isSubscribedTo(const QString &login)
{
    return subSet().contains(login.toLower());
}

void setSubscribedTo(const QString &login, bool subscribed)
{
    auto set = subSet();
    const auto name = login.toLower();
    if (set.contains(name) == subscribed)
    {
        return;
    }
    if (subscribed)
    {
        set.insert(name);
    }
    else
    {
        set.remove(name);
    }
    QStringList list(set.begin(), set.end());
    list.sort();
    getSettings()->watchSubChannels.setValue(list.join(','));
}

void refreshWatchToken(QObject *context, std::function<void(bool)> cb)
{
    const auto refresh = getSettings()->watchTwitchRefreshToken.getValue();
    if (refresh.isEmpty())
    {
        cb(false);
        return;
    }

    auto *nam = new QNetworkAccessManager(context);
    QUrlQuery form;
    form.addQueryItem("client_id", TV_CLIENT_ID);
    form.addQueryItem("grant_type", "refresh_token");
    form.addQueryItem("refresh_token", refresh);
    auto *reply = postForm(nam, "https://id.twitch.tv/oauth2/token", form);

    QObject::connect(
        reply, &QNetworkReply::finished, context,
        [reply, nam, cb = std::move(cb)] {
            const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
            reply->deleteLater();
            nam->deleteLater();

            const auto token = obj["access_token"].toString();
            if (token.isEmpty())
            {
                cb(false);
                return;
            }
            getSettings()->watchTwitchToken.setValue(token);
            const auto newRefresh = obj["refresh_token"].toString();
            if (!newRefresh.isEmpty())
            {
                getSettings()->watchTwitchRefreshToken.setValue(newRefresh);
            }
            cb(true);
        });
}

WatchLoginDialog::WatchLoginDialog(QWidget *parent)
    : QDialog(parent)
    , nam_(new QNetworkAccessManager(this))
    , pollTimer_(new QTimer(this))
    , status_(new QLabel)
    , code_(new QLabel)
    , openButton_(new QPushButton("Open twitch.tv/activate"))
    , copyButton_(new QPushButton("Copy code"))
{
    this->setWindowTitle("Log in for ad-free subs");

    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(
        "Channels you're subbed to will play directly from Twitch, logged in "
        "as you, so you get no ads. Other channels keep using the proxies.\n\n"
        "1. Open twitch.tv/activate (logged in to your Twitch account)\n"
        "2. Enter the code below and approve");
    intro->setWordWrap(true);
    layout->addWidget(intro);

    this->code_->setAlignment(Qt::AlignCenter);
    this->code_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    this->code_->setStyleSheet(
        "font-size: 28px; font-weight: bold; letter-spacing: 4px; "
        "padding: 12px;");
    this->code_->setText("…");
    layout->addWidget(this->code_);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(this->openButton_);
    buttons->addWidget(this->copyButton_);
    layout->addLayout(buttons);

    this->status_->setWordWrap(true);
    this->status_->setStyleSheet("color: gray;");
    layout->addWidget(this->status_);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Cancel);
    layout->addWidget(box);
    QObject::connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    this->openButton_->setEnabled(false);
    this->copyButton_->setEnabled(false);
    QObject::connect(this->openButton_, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl(this->verificationUri_.isEmpty()
                                           ? "https://www.twitch.tv/activate"
                                           : this->verificationUri_));
    });
    QObject::connect(this->copyButton_, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(this->userCode_);
    });

    QObject::connect(this->pollTimer_, &QTimer::timeout, this, [this] {
        this->poll();
    });

    QObject::connect(this, &QDialog::finished, this, [this] {
        this->pollTimer_->stop();
    });

    this->requestCode();
}

void WatchLoginDialog::requestCode()
{
    this->status_->setText("Asking Twitch for a code…");

    QUrlQuery form;
    form.addQueryItem("client_id", TV_CLIENT_ID);
    form.addQueryItem("scopes", DEVICE_SCOPES);
    auto *reply =
        postForm(this->nam_, "https://id.twitch.tv/oauth2/device", form);

    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        this->deviceCode_ = obj["device_code"].toString();
        this->userCode_ = obj["user_code"].toString();
        this->verificationUri_ = obj["verification_uri"].toString();

        if (this->deviceCode_.isEmpty() || this->userCode_.isEmpty())
        {
            this->fail(QStringLiteral("Twitch didn't give a code (%1).")
                           .arg(obj["message"].toString(reply->errorString())));
            return;
        }

        this->code_->setText(this->userCode_);
        this->openButton_->setEnabled(true);
        this->copyButton_->setEnabled(true);
        this->status_->setText("Waiting for you to approve on Twitch…");
        const int interval = std::max(2, obj["interval"].toInt(5));
        this->pollTimer_->start(interval * 1000);

        // Open the page straight away; the code is shown here to type in.
        QDesktopServices::openUrl(QUrl(this->verificationUri_.isEmpty()
                                           ? "https://www.twitch.tv/activate"
                                           : this->verificationUri_));
    });
}

void WatchLoginDialog::poll()
{
    QUrlQuery form;
    form.addQueryItem("client_id", TV_CLIENT_ID);
    form.addQueryItem("device_code", this->deviceCode_);
    form.addQueryItem("grant_type",
                      "urn:ietf:params:oauth:grant-type:device_code");
    auto *reply =
        postForm(this->nam_, "https://id.twitch.tv/oauth2/token", form);

    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        const auto token = obj["access_token"].toString();
        if (!token.isEmpty())
        {
            this->pollTimer_->stop();
            this->finish(token, obj["refresh_token"].toString());
            return;
        }

        const auto message = obj["message"].toString();
        if (message == "authorization_pending" || message == "slow_down")
        {
            return;  // keep waiting
        }
        this->fail(message.isEmpty() ? reply->errorString() : message);
    });
}

void WatchLoginDialog::finish(const QString &token, const QString &refresh)
{
    this->status_->setText("Approved. Checking the login…");

    QNetworkRequest req{QUrl("https://id.twitch.tv/oauth2/validate")};
    req.setRawHeader("Authorization", "OAuth " + token.toUtf8());
    req.setTransferTimeout(15000);
    auto *reply = this->nam_->get(req);

    QObject::connect(
        reply, &QNetworkReply::finished, this, [this, reply, token, refresh] {
            reply->deleteLater();
            const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
            const auto login = obj["login"].toString();
            if (login.isEmpty())
            {
                this->fail("Twitch didn't accept the login.");
                return;
            }

            getSettings()->watchTwitchToken.setValue(token);
            getSettings()->watchTwitchRefreshToken.setValue(refresh);
            getSettings()->watchTwitchUser.setValue(login);
            this->accept();
        });
}

void WatchLoginDialog::fail(const QString &message)
{
    this->pollTimer_->stop();
    this->status_->setStyleSheet("color: #e05050;");
    this->status_->setText(QStringLiteral("Login failed: %1").arg(message));
}

}  // namespace chatterino::watch
