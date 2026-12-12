// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/MpvWidget.hpp"

#include "singletons/Settings.hpp"
#include "widgets/watch/MpvLoader.hpp"

#include <QMetaObject>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace chatterino::watch {

namespace {

void *getProcAddress(void * /*ctx*/, const char *name)
{
    auto *glctx = QOpenGLContext::currentContext();
    if (glctx == nullptr)
    {
        return nullptr;
    }
    return reinterpret_cast<void *>(glctx->getProcAddress(QByteArray(name)));
}

}  // namespace

MpvWidget::MpvWidget(QWidget *parent)
    : QOpenGLWidget(parent)
{
    this->setMinimumSize(64, 36);
    // Mouse movement shows the play / pause button.
    this->setMouseTracking(true);

    const auto *api = mpvApi();
    if (api == nullptr)
    {
        return;
    }

    this->mpv_ = api->create();
    if (this->mpv_ == nullptr)
    {
        return;
    }

    auto opt = [&](const char *name, const QString &value) {
        api->setOptionString(this->mpv_, name, value.toUtf8().constData());
    };

    opt("vo", "libmpv");
    opt("terminal", "no");
    opt("msg-level", "all=no");
    opt("idle", "yes");
    opt("keep-open", "no");
    opt("osc", "no");
    opt("ytdl", "no");
    opt("input-default-bindings", "no");
    opt("input-vo-keyboard", "no");
    opt("network-timeout", "10");
    opt("hwdec", getSettings()->watchHwdec.getValue());
    opt("cache", "yes");
    opt("demuxer-max-bytes", "64MiB");
    // After running dry, refill a few seconds before playing again (the
    // pane raises this after a stutter).
    opt("cache-pause-wait", "2");
    // Captions: hidden until the pane's CC button turns them on. When on,
    // ignore their own placement (which overlaps and sits wherever the
    // caption data says) and show them like Twitch does: bottom centre,
    // white on a see-through dark box, one line under the other.
    opt("sid", "no");
    opt("sub-ass-override", "strip");
    if (api->setOptionString(this->mpv_, "sub-border-style", "background-box") <
        0)
    {
        opt("sub-border-style", "opaque-box");
    }
    opt("sub-back-color", "#B0000000");
    opt("sub-color", "#FFFFFFFF");
    opt("sub-font-size", "36");
    opt("sub-margin-y", "28");

    if (api->initialize(this->mpv_) < 0)
    {
        api->terminateDestroy(this->mpv_);
        this->mpv_ = nullptr;
        return;
    }

    api->observeProperty(this->mpv_, 0, "paused-for-cache", MPV_FORMAT_FLAG);
    api->setWakeupCallback(this->mpv_, &MpvWidget::onWakeup, this);
}

MpvWidget::~MpvWidget()
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }

    api->setWakeupCallback(this->mpv_, nullptr, nullptr);
    this->makeCurrent();
    this->destroyRenderContext();
    this->doneCurrent();
    api->terminateDestroy(this->mpv_);
    this->mpv_ = nullptr;
}

bool MpvWidget::isAvailable() const
{
    return this->mpv_ != nullptr;
}

void MpvWidget::play(const QString &url, const QString &httpProxy,
                     double liveMargin)
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }

    this->stopping_ = false;
    api->setPropertyString(this->mpv_, "http-proxy",
                           httpProxy.toUtf8().constData());
    // Twitch segments are 2 s: start enough of them back from the newest
    // one to have liveMargin seconds of buffer (4 s → 3 segments).
    const int segmentsBack = int(std::ceil(liveMargin / 2.0)) + 1;
    api->setPropertyString(
        this->mpv_, "demuxer-lavf-o",
        QByteArray("live_start_index=-" + QByteArray::number(segmentsBack))
            .constData());

    auto urlBytes = url.toUtf8();
    const char *cmd[] = {"loadfile", urlBytes.constData(), "replace", nullptr};
    api->commandAsync(this->mpv_, 0, cmd);
}

void MpvWidget::stop()
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }

    this->stopping_ = true;
    const char *cmd[] = {"stop", nullptr};
    api->commandAsync(this->mpv_, 0, cmd);
}

void MpvWidget::setPaused(bool paused)
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }
    api->setPropertyString(this->mpv_, "pause", paused ? "yes" : "no");
}

namespace {

/// Kept between the play position and the newest video after a jump to live,
/// so playback doesn't stall straight away waiting for the next segment.

}  // namespace

bool MpvWidget::doubleProperty(const char *name, double &value) const
{
    const auto *api = mpvApi();
    return api != nullptr && this->mpv_ != nullptr &&
           api->getProperty != nullptr &&
           api->getProperty(this->mpv_, name, MPV_FORMAT_DOUBLE, &value) >= 0;
}

bool MpvWidget::intProperty(const char *name, qint64 &value) const
{
    const auto *api = mpvApi();
    int64_t v = 0;
    if (api == nullptr || this->mpv_ == nullptr ||
        api->getProperty == nullptr ||
        api->getProperty(this->mpv_, name, MPV_FORMAT_INT64, &v) < 0)
    {
        return false;
    }
    value = v;
    return true;
}

QString MpvWidget::captionTrack() const
{
    qint64 count = 0;
    if (!this->intProperty("track-list/count", count))
    {
        return {};
    }
    for (qint64 i = 0; i < count; i++)
    {
        const auto base = "track-list/" + QByteArray::number(i);
        if (this->stringProperty(QByteArray(base + "/type").constData()) ==
            "sub")
        {
            return this->stringProperty(QByteArray(base + "/id").constData());
        }
    }
    return {};
}

void MpvWidget::showCaptions(const QString &trackId)
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }
    const QString wanted = trackId.isEmpty() ? QString("no") : trackId;
    // mpv can pick up a captions track on its own when it first appears,
    // and a reload resets it, so this is checked again every second.
    if (this->stringProperty("sid") != wanted)
    {
        api->setPropertyString(this->mpv_, "sid", wanted.toUtf8().constData());
    }
}

QString MpvWidget::stringProperty(const char *name) const
{
    const auto *api = mpvApi();
    char *v = nullptr;
    if (api == nullptr || this->mpv_ == nullptr ||
        api->getProperty == nullptr || api->free == nullptr ||
        api->getProperty(this->mpv_, name, MPV_FORMAT_STRING, &v) < 0 ||
        v == nullptr)
    {
        return {};
    }
    QString result = QString::fromUtf8(v);
    api->free(v);
    return result;
}

void MpvWidget::setLogMessages(bool enabled)
{
    const auto *api = mpvApi();
    if (api != nullptr && this->mpv_ != nullptr &&
        api->requestLogMessages != nullptr)
    {
        api->requestLogMessages(this->mpv_, enabled ? "warn" : "no");
    }
}

bool MpvWidget::liveTimes(double &position, double &cacheEnd) const
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr || api->getProperty == nullptr)
    {
        return false;
    }
    return api->getProperty(this->mpv_, "time-pos", MPV_FORMAT_DOUBLE,
                            &position) >= 0 &&
           api->getProperty(this->mpv_, "demuxer-cache-time", MPV_FORMAT_DOUBLE,
                            &cacheEnd) >= 0;
}

double MpvWidget::behindLive() const
{
    double position = 0;
    double cacheEnd = 0;
    if (!this->liveTimes(position, cacheEnd))
    {
        return -1;
    }
    return std::max(0.0, cacheEnd - position);
}

void MpvWidget::setRefillSeconds(double seconds)
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }
    api->setPropertyString(this->mpv_, "cache-pause-wait",
                           QByteArray::number(seconds, 'f', 1).constData());
}

bool MpvWidget::seekToLive(double margin)
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr || api->getProperty == nullptr)
    {
        return false;
    }
    double cacheEnd = 0;
    if (api->getProperty(this->mpv_, "demuxer-cache-time", MPV_FORMAT_DOUBLE,
                         &cacheEnd) < 0 ||
        cacheEnd <= 0)
    {
        return false;
    }
    const auto target =
        QByteArray::number(std::max(0.0, cacheEnd - margin), 'f', 3);
    const char *args[] = {"seek", target.constData(), "absolute", nullptr};
    return api->command(this->mpv_, args) >= 0;
}

void MpvWidget::setVolume(int volume)
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }
    api->setPropertyString(
        this->mpv_, "volume",
        QByteArray::number(std::clamp(volume, 0, 100)).constData());
}

void MpvWidget::setMuted(bool muted)
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }
    api->setPropertyString(this->mpv_, "mute", muted ? "yes" : "no");
}

void MpvWidget::initializeGL()
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr || this->render_ != nullptr)
    {
        return;
    }

    // The GL context is recreated when the widget is moved to another
    // window (e.g. when the Watch layout changes). The render context
    // belongs to the old GL context, so it has to go with it.
    QObject::connect(
        this->context(), &QOpenGLContext::aboutToBeDestroyed, this,
        [this] {
            this->makeCurrent();
            this->destroyRenderContext();
            this->doneCurrent();
        },
        Qt::DirectConnection);

    mpv_opengl_init_params glInit{&getProcAddress, nullptr};
    int advancedControl = 1;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE,
         const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glInit},
        {MPV_RENDER_PARAM_ADVANCED_CONTROL, &advancedControl},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };

    if (api->renderContextCreate(&this->render_, this->mpv_, params) < 0)
    {
        this->render_ = nullptr;
        return;
    }
    api->renderContextSetUpdateCallback(this->render_, &MpvWidget::onUpdate,
                                        this);

    // libmpv turns video off when a stream needs a picture while there is
    // no render context: when the stream opened before this pane was ever
    // shown (a new pane in a bigger layout), or when Qt recreated our GL
    // context (layout changes). The sound keeps playing over a black pane.
    // There can't be a working picture without a render context, so if a
    // stream is loaded, select its video again ("no" then "auto" makes sure
    // mpv sees a change even when the option still reads "auto").
    if (!this->stringProperty("path").isEmpty())
    {
        api->setPropertyString(this->mpv_, "vid", "no");
        api->setPropertyString(this->mpv_, "vid", "auto");
        Q_EMIT this->videoRestored();
    }
}

void MpvWidget::paintGL()
{
    const auto *api = mpvApi();
    if (api == nullptr || this->render_ == nullptr)
    {
        auto *f = this->context()->functions();
        f->glClearColor(0, 0, 0, 1);
        f->glClear(GL_COLOR_BUFFER_BIT);
        return;
    }

    const auto dpr = this->devicePixelRatioF();
    mpv_opengl_fbo fbo{
        static_cast<int>(this->defaultFramebufferObject()),
        static_cast<int>(this->width() * dpr),
        static_cast<int>(this->height() * dpr),
        0,
    };
    int flipY = 1;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &fbo},
        {MPV_RENDER_PARAM_FLIP_Y, &flipY},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    api->renderContextRender(this->render_, params);
}

void MpvWidget::destroyRenderContext()
{
    const auto *api = mpvApi();
    if (api != nullptr && this->render_ != nullptr)
    {
        api->renderContextFree(this->render_);
    }
    this->render_ = nullptr;
}

void MpvWidget::onWakeup(void *ctx)
{
    // Called from an mpv thread.
    auto *self = static_cast<MpvWidget *>(ctx);
    QMetaObject::invokeMethod(
        self,
        [self] {
            self->handleEvents();
        },
        Qt::QueuedConnection);
}

void MpvWidget::onUpdate(void *ctx)
{
    // Called from an mpv thread.
    auto *self = static_cast<MpvWidget *>(ctx);
    QMetaObject::invokeMethod(
        self,
        [self] {
            self->requestRepaint();
        },
        Qt::QueuedConnection);
}

void MpvWidget::requestRepaint()
{
    const auto *api = mpvApi();
    if (api == nullptr || this->render_ == nullptr)
    {
        return;
    }
    if ((api->renderContextUpdate(this->render_) & MPV_RENDER_UPDATE_FRAME) !=
        0)
    {
        this->update();
    }
}

void MpvWidget::handleEvents()
{
    const auto *api = mpvApi();
    if (api == nullptr || this->mpv_ == nullptr)
    {
        return;
    }

    while (true)
    {
        auto *event = api->waitEvent(this->mpv_, 0);
        if (event == nullptr || event->event_id == MPV_EVENT_NONE)
        {
            break;
        }

        switch (event->event_id)
        {
            case MPV_EVENT_FILE_LOADED:
                Q_EMIT this->playbackStarted();
                break;

            case MPV_EVENT_END_FILE: {
                const auto *end =
                    static_cast<mpv_event_end_file *>(event->data);
                if (this->stopping_ || end == nullptr)
                {
                    break;
                }
                if (end->reason == MPV_END_FILE_REASON_ERROR)
                {
                    Q_EMIT this->playbackFailed(
                        QString::fromUtf8(api->errorString(end->error)));
                }
                else if (end->reason == MPV_END_FILE_REASON_EOF)
                {
                    Q_EMIT this->playbackEnded();
                }
                break;
            }

            case MPV_EVENT_PROPERTY_CHANGE: {
                const auto *prop =
                    static_cast<mpv_event_property *>(event->data);
                if (prop != nullptr && prop->format == MPV_FORMAT_FLAG &&
                    qstrcmp(prop->name, "paused-for-cache") == 0)
                {
                    Q_EMIT this->bufferingChanged(
                        *static_cast<int *>(prop->data) != 0);
                }
                break;
            }

            case MPV_EVENT_LOG_MESSAGE: {
                const auto *msg =
                    static_cast<mpv_event_log_message *>(event->data);
                if (msg != nullptr)
                {
                    Q_EMIT this->logMessage(
                        QString::fromUtf8(msg->level),
                        QStringLiteral("[%1] %2").arg(
                            QString::fromUtf8(msg->prefix),
                            QString::fromUtf8(msg->text).trimmed()));
                }
                break;
            }

            default:
                break;
        }
    }
}

void MpvWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        Q_EMIT this->clicked();
    }
    else if (event->button() == Qt::RightButton)
    {
        Q_EMIT this->contextMenuRequested(event->globalPosition().toPoint());
        event->accept();
        return;
    }
    QOpenGLWidget::mousePressEvent(event);
}

void MpvWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        Q_EMIT this->doubleClicked();
    }
    QOpenGLWidget::mouseDoubleClickEvent(event);
}

void MpvWidget::wheelEvent(QWheelEvent *event)
{
    Q_EMIT this->wheelVolume(event->angleDelta().y() > 0 ? 5 : -5);
    event->accept();
}

}  // namespace chatterino::watch
