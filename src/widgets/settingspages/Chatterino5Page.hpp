// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/settingspages/GeneralPageView.hpp"
#include "widgets/settingspages/SettingsPage.hpp"

namespace chatterino {

/// Everything Chatterino5 adds to Chatterino, in one place: the Following
/// tab, the Watch window, ad-free subs, the player, proxies and colours.
class Chatterino5Page : public SettingsPage
{
public:
    Chatterino5Page();

    bool filterElements(const QString &query) override;

private:
    void initLayout(GeneralPageView &layout);

    GeneralPageView *view{};
};

}  // namespace chatterino
