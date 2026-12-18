// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/Chatterino5Page.hpp"

#include "controllers/highlights/ColourGroups.hpp"
#include "singletons/Settings.hpp"
#include "widgets/dialogs/ColourGroupsPanel.hpp"
#include "widgets/settingspages/SettingWidget.hpp"
#include "widgets/watch/FollowingFeed.hpp"
#include "widgets/watch/LayoutPicker.hpp"
#include "widgets/watch/ProxyTable.hpp"
#include "widgets/watch/WatchAuth.hpp"
#include "widgets/watch/WatchPane.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>

#include <algorithm>

namespace chatterino {

namespace {

/// One entry per line; edits are saved as you type.
QPlainTextEdit *listEditor(const QString &text, int minHeight,
                           std::function<void(const QStringList &)> save)
{
    auto *edit = new QPlainTextEdit;
    edit->setPlainText(text);
    edit->setMinimumHeight(minHeight);
    QObject::connect(
        edit, &QPlainTextEdit::textChanged, edit,
        [edit, save = std::move(save)] {
            QStringList lines;
            for (const auto &line : edit->toPlainText().split('\n'))
            {
                if (!line.trimmed().isEmpty())
                {
                    lines.append(line.trimmed());
                }
            }
            save(lines);
        });
    return edit;
}

}  // namespace

Chatterino5Page::Chatterino5Page()
    : view(GeneralPageView::withoutNavigation(this))
{
    auto *y = new QVBoxLayout;
    auto *x = new QHBoxLayout;
    x->addWidget(this->view);
    auto *z = new QFrame;
    z->setLayout(x);
    y->addWidget(z);
    this->setLayout(y);

    this->initLayout(*this->view);
}

void Chatterino5Page::showEvent(QShowEvent *event)
{
    SettingsPage::showEvent(event);
    this->checkProxies();
}

void Chatterino5Page::scrollToProxies()
{
    QTimer::singleShot(50, this, [this] {
        if (this->proxiesTitle_ == nullptr)
        {
            return;
        }
        for (QWidget *w = this->proxiesTitle_->parentWidget(); w != nullptr;
             w = w->parentWidget())
        {
            if (auto *area = qobject_cast<QScrollArea *>(w))
            {
                const auto y =
                    this->proxiesTitle_->mapTo(area->widget(), QPoint(0, 0))
                        .y();
                area->verticalScrollBar()->setValue(std::max(0, y - 10));
                return;
            }
        }
    });
}

void Chatterino5Page::checkProxies()
{
    if (this->playlistProxies_ == nullptr)
    {
        return;
    }

    QString channel;
    QString why;
    for (auto *pane : watch::WatchPane::all())
    {
        if (!pane->currentSourceLabel().isEmpty())
        {
            channel = pane->config().channel;
            why = "you're watching it";
            break;
        }
    }
    auto &feed = watch::FollowingFeed::instance();
    if (channel.isEmpty() && !feed.streams().isEmpty())
    {
        channel = feed.streams().first().login;
        why = "your live follow with the most viewers";
    }

    if (channel.isEmpty())
    {
        if (feed.isLoggedIn() && !this->waitingForFollows_)
        {
            // Load the follows once, then try again.
            this->waitingForFollows_ = true;
            auto conn = std::make_shared<QMetaObject::Connection>();
            *conn = QObject::connect(
                &feed, &watch::FollowingFeed::updated, this, [this, conn] {
                    if (watch::FollowingFeed::instance().isLoading())
                    {
                        return;
                    }
                    QObject::disconnect(*conn);
                    this->checkProxies();
                });
            feed.refresh();
            this->checkLabel_->setText("Finding a live channel to test with…");
            return;
        }
        this->waitingForFollows_ = false;
        this->checkLabel_->setText(
            "No live channel to test with: start a stream in a Watch window, "
            "or log in so your live follows can be used.");
        this->playlistProxies_->refreshInUse();
        this->httpProxies_->refreshInUse();
        this->swapPlayers_->refreshInUse();
        return;
    }
    this->waitingForFollows_ = false;

    this->checkLabel_->setText(
        QString("Testing with <b>%1</b> (%2). Re-checks every minute while "
                "this page is open.")
            .arg(channel, why));
    this->playlistProxies_->check(channel);
    this->httpProxies_->check(channel);
    this->swapPlayers_->check(channel);
}

bool Chatterino5Page::filterElements(const QString &query)
{
    if (this->view)
    {
        return this->view->filterElements(query) || query.isEmpty();
    }
    return false;
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
void Chatterino5Page::initLayout(GeneralPageView &layout)
{
    auto &s = *getSettings();

    // Following tab
    {
        layout.addTitle("Following tab");
        layout.addDescription(
            "The first tab of the main window: the channels you follow that "
            "are live, favourites first, then by most viewers.");

        auto *form = new QFormLayout;
        layout.addLayout(form);
        auto *combo = new QComboBox;
        for (auto l : watch::allLayouts())
        {
            combo->addItem(QIcon(watch::layoutIcon(l, {20, 20}, true,
                                                   combo->devicePixelRatioF())),
                           watch::layoutName(l), static_cast<int>(l));
        }
        combo->setCurrentIndex(
            std::max(0, combo->findData(s.watchDefaultLayout.getValue())));
        combo->setToolTip(
            "Clicking a stream in the Following tab opens a new Watch window "
            "in this layout. With 2 or more streams it asks which position; "
            "the others open empty with a + to add a stream.");
        QObject::connect(combo, &QComboBox::currentIndexChanged, combo,
                         [combo](int /*index*/) {
                             getSettings()->watchDefaultLayout =
                                 combo->currentData().toInt();
                         });
        form->addRow("Default layout", combo);

        SettingWidget::checkbox("Open on the Following tab when Chatterino "
                                "starts",
                                s.watchStartOnFollowing)
            ->addTo(layout);

        layout.addDescription(
            "Favourites, one channel per line (right-click a card → ★ "
            "Favourite also adds them):");
        layout.addWidget(listEditor(s.watchFavourites.getValue()
                                        .split(',', Qt::SkipEmptyParts)
                                        .join('\n'),
                                    90, [](const QStringList &lines) {
                                        QStringList logins;
                                        for (const auto &line : lines)
                                        {
                                            logins.append(line.toLower());
                                        }
                                        getSettings()->watchFavourites =
                                            logins.join(',');
                                    }));
    }

    // Watch window
    {
        layout.addTitle("Watch window");
        layout.addDescription(
            "Plays up to four streams with their chats, using libmpv. On "
            "Windows, put libmpv-2.dll next to chatterino.exe.");
        SettingWidget::checkbox("Show the stream title in the purple bar",
                                s.watchShowTitle)
            ->setTooltip("The full title also shows when you hover the bar")
            ->addTo(layout);
        SettingWidget::checkbox("Sync chat to the video", s.watchSyncChat)
            ->setTooltip(
                "Holds chat back by the stream's ⏱ delay, so reactions show "
                "up when you see the moment. Your own messages show at once. "
                "Per pane: ⋯ → Chat → Sync chat to the video")
            ->addTo(layout);
    }

    // Ad-free subs
    {
        layout.addTitle("Ad-free subs");
        layout.addDescription(
            "Channels you're subbed to play straight from Twitch, logged in "
            "as you (no ads, no proxy). Everything else keeps using the "
            "proxies. The login is kept in Chatterino's settings file and is "
            "never sent to a proxy.");
        auto *row = new QHBoxLayout;
        auto *who = new QLabel;
        auto *loginButton = new QPushButton;
        auto *logoutButton = new QPushButton("Log out");
        auto refresh = [who, loginButton, logoutButton] {
            const bool in = watch::hasWatchLogin();
            who->setText(
                in ? QStringLiteral("Logged in as %1").arg(watch::watchUser())
                   : QStringLiteral("Not logged in"));
            loginButton->setText(in ? "Log in again…"
                                    : "Log in for ad-free subs…");
            logoutButton->setVisible(in);
        };
        refresh();
        QObject::connect(
            loginButton, &QPushButton::clicked, loginButton,
            [loginButton, refresh] {
                watch::WatchLoginDialog dialog(loginButton->window());
                dialog.exec();
                refresh();
            });
        QObject::connect(logoutButton, &QPushButton::clicked, logoutButton,
                         [refresh] {
                             watch::logoutWatch();
                             refresh();
                         });
        row->addWidget(who, 1);
        row->addWidget(loginButton);
        row->addWidget(logoutButton);
        layout.addLayout(row);
    }

    // Player
    {
        layout.addTitle("Player");
        auto *form = new QFormLayout;
        layout.addLayout(form);
        SettingWidget::lineEdit("libmpv path", s.watchLibmpvPath,
                                "leave empty to search next to chatterino")
            ->addTo(layout, form);
        SettingWidget::lineEdit("Hardware decoding", s.watchHwdec, "auto-safe")
            ->setTooltip("mpv's hwdec option: auto-safe, d3d11va, nvdec, no, …")
            ->addTo(layout, form);
        SettingWidget::lineEdit("Supported codecs", s.watchSupportedCodecs,
                                "h265,h264")
            ->setTooltip("Sent to Twitch; add av1 if your GPU decodes it")
            ->addTo(layout, form);
    }

    // Proxies
    {
        this->proxiesTitle_ = layout.addTitle("Proxies");
        layout.addDescription(
            "Streams load through these (the same ones Xtra uses), in order, "
            "falling back to the next one when a proxy fails.");
        auto *form = new QFormLayout;
        layout.addLayout(form);
        SettingWidget::intInput(
            "Proxy timeout", s.watchProxyTimeoutMs,
            {.min = 500, .max = 30000, .singleStep = 500, .suffix = " ms"})
            ->addTo(layout, form);

        // Live status of every proxy
        {
            auto *row = new QHBoxLayout;
            this->checkLabel_ = new QLabel;
            this->checkLabel_->setWordWrap(true);
            auto *checkNow = new QPushButton("⟳ Check now");
            QObject::connect(checkNow, &QPushButton::clicked, this, [this] {
                this->checkProxies();
            });
            row->addWidget(this->checkLabel_, 1);
            row->addWidget(checkNow);
            layout.addLayout(row);

            this->checkTimer_ = new QTimer(this);
            this->checkTimer_->setInterval(60 * 1000);
            QObject::connect(this->checkTimer_, &QTimer::timeout, this, [this] {
                if (this->isVisible())
                {
                    this->checkProxies();
                }
            });
            this->checkTimer_->start();
        }

        SettingWidget::checkbox("Use custom playlist proxies",
                                s.watchUseCustomProxies)
            ->addTo(layout);
        layout.addDescription(
            "Playlist proxies, tried top to bottom. $channel is replaced with "
            "the channel name; end a line with \" noparams\" to stop the "
            "playlist parameters being added. Double-click a proxy to edit "
            "it.");
        this->playlistProxies_ = new watch::ProxyTable(
            watch::ProxyTable::Kind::Playlist, s.watchCustomProxies);
        layout.addWidget(this->playlistProxies_);

        SettingWidget::checkbox("Use HTTP proxies", s.watchUseStreamProxies)
            ->addTo(layout);
        layout.addDescription(
            "HTTP proxies: http://user:pass@host:port followed by what to "
            "send through it, e.g. \"token,master,media\". \"media\" makes "
            "mpv use the proxy for the whole stream.");
        this->httpProxies_ = new watch::ProxyTable(
            watch::ProxyTable::Kind::Http, s.watchStreamProxies);
        layout.addWidget(this->httpProxies_);

        SettingWidget::checkbox(
            "Fall back to loading directly from Twitch if every proxy fails",
            s.watchFallbackDirect)
            ->addTo(layout);
    }

    // Ads that get past the proxies (Xtra's video swap and hide-during-ads)
    {
        layout.addTitle("Ads");
        layout.addDescription(
            "The proxies stop most ads, but Twitch can still put ads into a "
            "stream partway through. Each pane checks the stream for "
            "Twitch's ad markers every 2 seconds.");
        SettingWidget::checkbox("Video swap: play a backup copy during ads",
                                s.watchVideoSwap)
            ->setTooltip("While an ad plays, the pane plays the same stream "
                         "asked for as another Twitch player (often ad-free, "
                         "sometimes lower quality), then goes back when the "
                         "ad is over. Like Xtra's video swap; at most 3 "
                         "minutes at a time.")
            ->addTo(layout);
        layout.addDescription(
            "Backup players, tried top to bottom: the platform, then the "
            "player type. If one has ads too, the next is tried.");
        this->swapPlayers_ = new watch::ProxyTable(
            watch::ProxyTable::Kind::VideoSwap, s.watchVideoSwapPlayers);
        layout.addWidget(this->swapPlayers_);
        SettingWidget::checkbox("Hide the video and mute during ads",
                                s.watchHideAds)
            ->setTooltip("When there's no ad-free backup (or video swap is "
                         "off), cover the video with \"Ad break\" and mute "
                         "it until the ad is over.")
            ->addTo(layout);
        SettingWidget::checkbox("Keep an ad log for each channel (last 7 days)",
                                s.watchAdHistory)
            ->setTooltip("Writes every ad break (where it came from, the "
                         "backups tried, how long it lasted) to "
                         "\"Watch ad logs\\<channel>.txt\" in Chatterino's "
                         "settings folder (⋯ → Open ad logs folder). Xtra5s "
                         "writes the same lines, to compare the two.")
            ->addTo(layout);
    }

    // Chat (Watch chats)
    {
        layout.addTitle("Chat");
        auto *form = new QFormLayout;
        layout.addLayout(form);
        SettingWidget::intInput("Chatter name size", s.watchUsernameFontSize,
                                {.min = 0, .max = 40, .suffix = " pt"})
            ->setTooltip("The name at the start of each message in Watch "
                         "chats. 0 = the same size as the chat font.")
            ->addTo(layout, form);

        // Preview: a name at the chosen size, then normal-size text.
        auto *preview = new QLabel;
        preview->setTextFormat(Qt::RichText);
        layout.addWidget(preview);
        auto updatePreview = [preview] {
            const auto *settings = getSettings();
            const int chatPt = settings->chatFontSize;
            const int namePt = settings->watchUsernameFontSize > 0
                                   ? settings->watchUsernameFontSize.getValue()
                                   : chatPt;
            preview->setText(
                QStringLiteral(
                    "<span style='font-family: \"%1\"; font-size: %2pt;'>"
                    "<b style='color: #bf94ff; font-size: %3pt;'>voll:</b> "
                    "hello chat</span>")
                    .arg(settings->chatFontFamily.getValue().toHtmlEscaped())
                    .arg(chatPt)
                    .arg(namePt));
        };
        updatePreview();
        s.watchUsernameFontSize.connect(updatePreview,
                                        this->settingConnections_, false);
        s.chatFontSize.connect(updatePreview, this->settingConnections_, false);
    }

    // Colours
    {
        layout.addTitle("Colours");
        auto *row = new QHBoxLayout;
        auto *label = new QLabel(
            "User colour groups: folders of users that share a colour, a "
            "default group, and a live preview.");
        label->setWordWrap(true);
        auto *button = new QPushButton("🎨 Open Colours…");
        QObject::connect(button, &QPushButton::clicked, button, [button] {
            ColourGroupsPanel::showPanel(button->window());
        });
        row->addWidget(label, 1);
        row->addWidget(button);
        layout.addLayout(row);

        SettingWidget::checkbox("Colour cheers", s.cheerHighlightEnabled)
            ->addTo(layout);
        auto *cheerForm = new QFormLayout;
        layout.addLayout(cheerForm);
        SettingWidget::colorButton("Cheer colour", s.cheerHighlightColor)
            ->addTo(layout, cheerForm);
        SettingWidget::intInput("Minimum bits", s.cheerHighlightMinBits,
                                {.min = 1, .max = 1000000, .singleStep = 100})
            ->addTo(layout, cheerForm);

        SettingWidget::checkbox("Colour bots", s.botHighlightEnabled)
            ->addTo(layout);
        auto *botForm = new QFormLayout;
        layout.addLayout(botForm);
        SettingWidget::colorButton("Bot colour", s.botHighlightColor)
            ->addTo(layout, botForm);
        layout.addDescription(
            "Bot accounts, one per line. Your own user colours and groups win "
            "over the bot colour. Empty this to go back to the built-in "
            "list.");
        layout.addWidget(listEditor(
            ColourGroups::instance().botAccounts().join('\n'), 140,
            [](const QStringList &lines) {
                QStringList logins;
                for (const auto &line : lines)
                {
                    logins.append(line.toLower());
                }
                getSettings()->botAccounts =
                    logins == ColourGroups::builtInBots() ? QString()
                                                          : logins.join('\n');
            }));
    }
}

}  // namespace chatterino
