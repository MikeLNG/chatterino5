// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/Chatterino5Page.hpp"

#include "controllers/highlights/ColourGroups.hpp"
#include "singletons/Settings.hpp"
#include "widgets/dialogs/ColourGroupsPanel.hpp"
#include "widgets/settingspages/SettingWidget.hpp"
#include "widgets/watch/LayoutPicker.hpp"
#include "widgets/watch/WatchAuth.hpp"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>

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
        SettingWidget::checkbox("Start near the live edge (lower latency)",
                                s.watchLowLatency)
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
        layout.addTitle("Proxies");
        layout.addDescription(
            "Streams load through these (the same ones Xtra uses), in order, "
            "falling back to the next one when a proxy fails.");
        auto *form = new QFormLayout;
        layout.addLayout(form);
        SettingWidget::intInput(
            "Proxy timeout", s.watchProxyTimeoutMs,
            {.min = 500, .max = 30000, .singleStep = 500, .suffix = " ms"})
            ->addTo(layout, form);

        auto addListEditor = [&](QStringSetting &setting,
                                 const QString &description) {
            layout.addDescription(description);
            auto *edit = new QPlainTextEdit;
            edit->setPlainText(setting.getValue());
            edit->setMinimumHeight(140);
            QObject::connect(edit, &QPlainTextEdit::textChanged, edit,
                             [edit, &setting] {
                                 setting.setValue(edit->toPlainText());
                             });
            layout.addWidget(edit);
        };

        SettingWidget::checkbox("Use custom playlist proxies",
                                s.watchUseCustomProxies)
            ->addTo(layout);
        addListEditor(
            s.watchCustomProxies,
            "Playlist proxies, one per line. $channel is replaced with the "
            "channel name. Start a line with # to disable it; end it with "
            "\" noparams\" to stop the playlist parameters being added.");

        SettingWidget::checkbox("Use HTTP proxies", s.watchUseStreamProxies)
            ->addTo(layout);
        addListEditor(
            s.watchStreamProxies,
            "HTTP proxies, one per line: http://user:pass@host:port followed "
            "by what to send through it, e.g. \"token,master,media\". "
            "\"media\" makes mpv use the proxy for the whole stream.");

        SettingWidget::checkbox(
            "Fall back to loading directly from Twitch if every proxy fails",
            s.watchFallbackDirect)
            ->addTo(layout);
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
