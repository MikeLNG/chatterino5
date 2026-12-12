// SPDX-FileCopyrightText: 2019 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#ifdef USEWINSDK

#    include <QString>
#    include <Windows.h>

#    include <optional>

namespace chatterino {

enum class AssociationQueryType { Protocol, FileExtension };

std::optional<UINT> getWindowDpi(HWND hwnd);
void flushClipboard();

bool isRegisteredForStartup();
void setRegisteredForStartup(bool isRegistered);

QString getAssociatedExecutable(AssociationQueryType queryType, LPCWSTR query);

/// Gives one window its own taskbar ID, so it gets its own taskbar button
/// instead of grouping with the app's other windows. An empty id clears it.
void setWindowAppUserModelID(HWND hwnd, const QString &id);

}  // namespace chatterino

#endif
