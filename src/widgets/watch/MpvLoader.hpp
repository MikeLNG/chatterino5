// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_gl.h>
#include <QString>

namespace chatterino::watch {

/// Function table for libmpv, resolved at runtime.
///
/// libmpv is loaded with QLibrary instead of being linked, so Chatterino
/// builds without libmpv and still runs when the library is missing.
struct MpvApi {
    decltype(&::mpv_create) create = nullptr;
    decltype(&::mpv_initialize) initialize = nullptr;
    decltype(&::mpv_terminate_destroy) terminateDestroy = nullptr;
    decltype(&::mpv_set_option_string) setOptionString = nullptr;
    decltype(&::mpv_set_property_string) setPropertyString = nullptr;
    decltype(&::mpv_set_property) setProperty = nullptr;
    decltype(&::mpv_get_property) getProperty = nullptr;
    decltype(&::mpv_free) free = nullptr;
    /// Optional (diagnostics): may be null on odd builds.
    decltype(&::mpv_request_log_messages) requestLogMessages = nullptr;
    decltype(&::mpv_command) command = nullptr;
    decltype(&::mpv_command_async) commandAsync = nullptr;
    decltype(&::mpv_observe_property) observeProperty = nullptr;
    decltype(&::mpv_wait_event) waitEvent = nullptr;
    decltype(&::mpv_set_wakeup_callback) setWakeupCallback = nullptr;
    decltype(&::mpv_error_string) errorString = nullptr;
    decltype(&::mpv_render_context_create) renderContextCreate = nullptr;
    decltype(&::mpv_render_context_render) renderContextRender = nullptr;
    decltype(&::mpv_render_context_set_update_callback)
        renderContextSetUpdateCallback = nullptr;
    decltype(&::mpv_render_context_update) renderContextUpdate = nullptr;
    decltype(&::mpv_render_context_free) renderContextFree = nullptr;
};

/// Returns the loaded libmpv API, or nullptr if libmpv could not be loaded.
/// Loading is attempted once; later calls return the cached result.
const MpvApi *mpvApi();

/// Human readable reason why libmpv could not be loaded (empty if loaded).
QString mpvLoadError();

}  // namespace chatterino::watch
