// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/MpvLoader.hpp"

#include "singletons/Settings.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QLibrary>
#include <QStringList>

namespace chatterino::watch {

namespace {

struct LoadState {
    bool attempted = false;
    bool ok = false;
    MpvApi api;
    QString error;
};

LoadState &state()
{
    static LoadState s;
    return s;
}

QStringList candidateLibraries()
{
    QStringList out;

    auto custom = getSettings()->watchLibmpvPath.getValue().trimmed();
    if (!custom.isEmpty())
    {
        out << custom;
    }

    auto appDir = QCoreApplication::applicationDirPath();
#if defined(Q_OS_WIN)
    for (const auto *name : {"libmpv-2.dll", "mpv-2.dll", "mpv-1.dll"})
    {
        out << QDir(appDir).filePath(QString::fromLatin1(name));
        out << QString::fromLatin1(name);
    }
#elif defined(Q_OS_MACOS)
    out << QDir(appDir).filePath("../Frameworks/libmpv.2.dylib");
    out << "libmpv.2.dylib" << "/opt/homebrew/lib/libmpv.2.dylib"
        << "/usr/local/lib/libmpv.2.dylib";
#else
    out << QDir(appDir).filePath("libmpv.so.2");
    out << "libmpv.so.2" << "libmpv.so";
#endif
    return out;
}

template <typename T>
bool resolve(QLibrary &lib, T &target, const char *symbol, QString &error)
{
    target = reinterpret_cast<T>(lib.resolve(symbol));
    if (target == nullptr)
    {
        error = QStringLiteral("libmpv is missing the symbol %1")
                    .arg(QString::fromLatin1(symbol));
        return false;
    }
    return true;
}

bool resolveAll(QLibrary &lib, MpvApi &a, QString &e)
{
    const bool ok =
        resolve(lib, a.create, "mpv_create", e) &&
        resolve(lib, a.initialize, "mpv_initialize", e) &&
        resolve(lib, a.terminateDestroy, "mpv_terminate_destroy", e) &&
        resolve(lib, a.setOptionString, "mpv_set_option_string", e) &&
        resolve(lib, a.setPropertyString, "mpv_set_property_string", e) &&
        resolve(lib, a.setProperty, "mpv_set_property", e) &&
        resolve(lib, a.getProperty, "mpv_get_property", e) &&
        resolve(lib, a.free, "mpv_free", e) &&
        resolve(lib, a.command, "mpv_command", e) &&
        resolve(lib, a.commandAsync, "mpv_command_async", e) &&
        resolve(lib, a.observeProperty, "mpv_observe_property", e) &&
        resolve(lib, a.waitEvent, "mpv_wait_event", e) &&
        resolve(lib, a.setWakeupCallback, "mpv_set_wakeup_callback", e) &&
        resolve(lib, a.errorString, "mpv_error_string", e) &&
        resolve(lib, a.renderContextCreate, "mpv_render_context_create", e) &&
        resolve(lib, a.renderContextRender, "mpv_render_context_render", e) &&
        resolve(lib, a.renderContextSetUpdateCallback,
                "mpv_render_context_set_update_callback", e) &&
        resolve(lib, a.renderContextUpdate, "mpv_render_context_update", e) &&
        resolve(lib, a.renderContextFree, "mpv_render_context_free", e);
    // Optional: only used by diagnostics.
    a.requestLogMessages = reinterpret_cast<decltype(a.requestLogMessages)>(
        lib.resolve("mpv_request_log_messages"));
    return ok;
}

void load()
{
    auto &s = state();
    s.attempted = true;

    QStringList failures;
    for (const auto &candidate : candidateLibraries())
    {
        // Intentionally leaked: libmpv stays loaded for the app's lifetime.
        auto *lib = new QLibrary(candidate);
        if (!lib->load())
        {
            failures << lib->errorString();
            delete lib;
            continue;
        }

        MpvApi api;
        QString error;
        if (!resolveAll(*lib, api, error))
        {
            failures << error;
            lib->unload();
            delete lib;
            continue;
        }

        s.api = api;
        s.ok = true;
        s.error.clear();
        return;
    }

#if defined(Q_OS_WIN)
    s.error = QStringLiteral(
        "libmpv-2.dll was not found. Put libmpv-2.dll next to "
        "chatterino.exe, or set its path in Settings → Chatterino5 → "
        "Player.");
#else
    s.error = QStringLiteral(
        "libmpv was not found. Install libmpv (e.g. the libmpv2 package), or "
        "set its path in Settings → Chatterino5 → Player.");
#endif
    if (!failures.isEmpty())
    {
        s.error += QStringLiteral("\n\n") + failures.last();
    }
}

}  // namespace

const MpvApi *mpvApi()
{
    auto &s = state();
    if (!s.attempted)
    {
        load();
    }
    return s.ok ? &s.api : nullptr;
}

QString mpvLoadError()
{
    mpvApi();
    return state().error;
}

}  // namespace chatterino::watch
