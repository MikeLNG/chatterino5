// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/settingspages/GeneralPageView.hpp"
#include "widgets/settingspages/SettingsPage.hpp"

#include <pajlada/signals/signalholder.hpp>

class QLabel;
class QTimer;

namespace chatterino {

namespace watch {
class ProxyTable;
}  // namespace watch

/// Everything Chatterino5 adds to Chatterino, in one place: the Following
/// tab, the Watch window, ad-free subs, the player, proxies and colours.
class Chatterino5Page : public SettingsPage
{
public:
    Chatterino5Page();

    bool filterElements(const QString &query) override;

    /// Scrolls to the Proxies section (from the purple bar's proxy name).
    void scrollToProxies();

protected:
    void showEvent(QShowEvent *event) override;

private:
    pajlada::Signals::SignalHolder settingConnections_;
    void initLayout(GeneralPageView &layout);
    /// Tests every proxy with a live channel: one you're watching, else your
    /// follow with the most viewers.
    void checkProxies();

    GeneralPageView *view{};
    QWidget *proxiesTitle_{};
    watch::ProxyTable *playlistProxies_{};
    watch::ProxyTable *httpProxies_{};
    watch::ProxyTable *swapPlayers_{};
    QLabel *checkLabel_{};
    QTimer *checkTimer_{};
    bool waitingForFollows_ = false;
};

}  // namespace chatterino
