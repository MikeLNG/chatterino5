// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/WatchWindow.hpp"

#include "Application.hpp"
#include "singletons/Settings.hpp"
#include "singletons/WindowManager.hpp"
#include "util/WindowsHelper.hpp"
#include "widgets/buttons/LabelButton.hpp"
#include "widgets/dialogs/ColourGroupsPanel.hpp"
#include "widgets/dialogs/SettingsDialog.hpp"
#include "widgets/watch/FollowingView.hpp"
#include "widgets/watch/WatchPane.hpp"
#include "widgets/Window.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QShortcut>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#ifdef USEWINSDK
#    include <Windows.h>
#endif

#include <algorithm>
#include <array>
#include <functional>

namespace chatterino::watch {

namespace {

QPointer<WatchWindow> &instanceRef()
{
    static QPointer<WatchWindow> window;
    return window;
}

/// The divider between streams: a visible line, purple while hovered;
/// double-click puts it back.
class StreamSplitterHandle : public QSplitterHandle
{
public:
    StreamSplitterHandle(Qt::Orientation o, QSplitter *parent,
                         std::function<void(QSplitter *)> onReset)
        : QSplitterHandle(o, parent)
        , onReset_(std::move(onReset))
    {
        this->setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent * /*event*/) override
    {
        QPainter painter(this);
        painter.fillRect(this->rect(), QColor("#0e0e10"));
        const QColor line(this->underMouse() ? "#9147ff" : "#4a4a55");
        if (this->orientation() == Qt::Horizontal)
        {
            painter.fillRect(QRect(this->width() / 2 - 1, 0, 2, this->height()),
                             line);
        }
        else
        {
            painter.fillRect(QRect(0, this->height() / 2 - 1, this->width(), 2),
                             line);
        }
    }

    void enterEvent(QEnterEvent *event) override
    {
        this->update();
        QSplitterHandle::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        this->update();
        QSplitterHandle::leaveEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && this->onReset_)
        {
            this->onReset_(this->splitter());
            event->accept();
            return;
        }
        QSplitterHandle::mouseDoubleClickEvent(event);
    }

private:
    std::function<void(QSplitter *)> onReset_;
};

class StreamSplitter : public QSplitter
{
public:
    StreamSplitter(Qt::Orientation o, std::function<void(QSplitter *)> onReset)
        : QSplitter(o)
        , onReset_(std::move(onReset))
    {
    }

protected:
    QSplitterHandle *createHandle() override
    {
        return new StreamSplitterHandle(this->orientation(), this,
                                        this->onReset_);
    }

private:
    std::function<void(QSplitter *)> onReset_;
};

QSplitter *makeSplitter(Qt::Orientation o,
                        std::function<void(QSplitter *)> onReset)
{
    auto *s = new StreamSplitter(o, std::move(onReset));
    s->setChildrenCollapsible(false);
    s->setHandleWidth(8);
    // Dragged by hand: window resizes keep its proportions.
    QObject::connect(s, &QSplitter::splitterMoved, s, [s] {
        s->setProperty("manual", true);
    });
    return s;
}

QToolButton *toolButton(const QString &text, const QString &tooltip)
{
    auto *b = new QToolButton;
    b->setText(text);
    b->setToolTip(tooltip);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}

/// Minimises the main Chatterino window when a stream starts, so it doesn't
/// sit half-visible behind the Watch window.
void minimiseMainWindow(const WatchRequest &request)
{
    const bool hasStream = std::any_of(
        request.panes.begin(), request.panes.end(), [](const PaneConfig &p) {
            return !p.channel.isEmpty();
        });
    if (!hasStream)
    {
        return;
    }
    auto &main = getApp()->getWindows()->getMainWindow();
    if (main.isVisible() && !main.isMinimized())
    {
        main.showMinimized();
    }
}

/// When the last Watch window closes, brings the main window back from
/// minimised, at its normal size and without focus. Not while Chatterino
/// is quitting.
void restoreMainWindow(const WatchWindow *closing)
{
    if (isAppAboutToQuit())
    {
        return;
    }
    for (auto *w : QApplication::topLevelWidgets())
    {
        if (w != closing && w->isVisible() &&
            qobject_cast<const WatchWindow *>(w) != nullptr)
        {
            return;  // another Watch window is still open
        }
    }
    auto &main = getApp()->getWindows()->getMainWindow();
    if (!main.isVisible() || !main.isMinimized())
    {
        return;
    }
#ifdef USEWINSDK
    // Back at its normal size, without taking focus from what you're
    // using now.
    ::ShowWindow(reinterpret_cast<HWND>(main.winId()), SW_SHOWNOACTIVATE);
#else
    main.setWindowState(main.windowState() & ~Qt::WindowMinimized);
#endif
}

}  // namespace

WatchWindow::WatchWindow()
    : BaseWindow({BaseWindow::EnableCustomFrame, BaseWindow::DisableLayoutSave})
    , area_(new QWidget)
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    // A thin resize edge, so the player bar's buttons near the bottom
    // don't turn into a resize grip.
    this->setResizeBorderWidth(4);
    this->setWindowTitle("Chatterino - Watch");

#ifdef USEWINSDK
    {
        // Its own taskbar button (one per Watch window), so it can be
        // minimised / restored with one click instead of sharing the main
        // window's button.
        static int nextWatchId = 1;
        setWindowAppUserModelID(
            reinterpret_cast<HWND>(this->winId()),
            QString("Chatterino5.Watch.%1").arg(nextWatchId++));
    }
#endif

    const QString hintText =
        "Click a video to pause / play · double-click for full screen";

    auto *layout = new QVBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    if (this->hasCustomWindowFrame())
    {
        // Everything goes in the title bar. Each label is inserted left of
        // the previous one, so they are added right-to-left.
        auto addLabel = [this](const QString &text, const QString &tooltip,
                               std::function<void()> onClick) {
            auto *label = this->addTitleBarLabel(std::move(onClick));
            label->setText(text);
            label->setToolTip(tooltip);
            return label;
        };

        // Gap between the labels and minimise / maximise / close: as wide as
        // a chat on the right, so the labels stay above the video.
        this->titleSpacer_ = this->addTitleBarSpacer();

        addLabel("⛶ Full screen", "Full screen (F11)\n" + hintText, [this] {
            this->toggleFullscreen();
        });
        addLabel("🎨 Colours", "User colour groups and special message colours",
                 [this] {
                     ColourGroupsPanel::showPanel(this);
                 });
        this->flipSideControl_ =
            addLabel("⇆ Flip side",
                     "Move chat to the other side (Ctrl+Shift+F)", [this] {
                         this->flipSide();
                     });
        this->flipRowsControl_ =
            addLabel("⇅ Flip rows", "Swap top and bottom (Ctrl+F)", [this] {
                this->flipRows();
            });
        auto *layoutLabel =
            addLabel({}, "Change layout or streams (Ctrl+N)", [this] {
                WatchWindow::openDialog(this);
            });
        this->setLayoutText_ = [layoutLabel](const QString &text) {
            layoutLabel->setText(text);
        };
        addLabel("▦ Layouts",
                 "Layout and streams (Ctrl+N)\n"
                 "Hover ▸ Watch in a stream's bar to switch just that "
                 "stream.\n" +
                     hintText,
                 [this] {
                     WatchWindow::openDialog(this);
                 });
        auto *dataLabel =
            addLabel({},
                     "Downloaded by all streams since this window opened "
                     "(video + audio, estimated)",
                     [] {});
        dataLabel->hide();
        this->setDataText_ = [dataLabel](const QString &text) {
            dataLabel->setText(text);
            dataLabel->setVisible(!text.isEmpty());
        };
    }
    else
    {
        auto *toolbar = new QWidget;
        auto *tl = new QHBoxLayout(toolbar);
        tl->setContentsMargins(6, 2, 6, 2);
        auto *watchButton =
            toolButton("▦ Layouts", "Layout and streams (Ctrl+N)");
        auto *layoutLabel = new QLabel;
        auto *flipRows =
            toolButton("⇅ Flip rows", "Swap top and bottom (Ctrl+F)");
        auto *flipSide = toolButton(
            "⇆ Flip side", "Move chat to the other side (Ctrl+Shift+F)");
        auto *fullscreenButton =
            toolButton("⛶ Full screen", "Full screen (F11)");
        auto *coloursButton = toolButton(
            "🎨 Colours", "User colour groups and special message colours");
        auto *hint = new QLabel(hintText);
        hint->setStyleSheet("color: gray;");

        auto *dataLabel = new QLabel;
        dataLabel->setToolTip("Downloaded by all streams since this window "
                              "opened (video + audio, estimated)");
        this->setDataText_ = [dataLabel](const QString &text) {
            dataLabel->setText(text);
        };
        tl->addWidget(dataLabel);
        tl->addSpacing(12);
        tl->addWidget(watchButton);
        tl->addSpacing(12);
        tl->addWidget(layoutLabel);
        tl->addSpacing(12);
        tl->addWidget(flipRows);
        tl->addWidget(flipSide);
        tl->addStretch(1);
        tl->addWidget(hint);
        tl->addSpacing(12);
        tl->addWidget(coloursButton);
        tl->addWidget(fullscreenButton);
        layout->addWidget(toolbar);

        this->flipRowsControl_ = flipRows;
        this->flipSideControl_ = flipSide;
        this->setLayoutText_ = [layoutLabel](const QString &text) {
            layoutLabel->setText(text);
        };

        QObject::connect(watchButton, &QToolButton::clicked, this, [this] {
            WatchWindow::openDialog(this);
        });
        QObject::connect(fullscreenButton, &QToolButton::clicked, this, [this] {
            this->toggleFullscreen();
        });
        QObject::connect(coloursButton, &QToolButton::clicked, this, [this] {
            ColourGroupsPanel::showPanel(this);
        });
        QObject::connect(flipRows, &QToolButton::clicked, this, [this] {
            this->flipRows();
        });
        QObject::connect(flipSide, &QToolButton::clicked, this, [this] {
            this->flipSide();
        });
    }

    auto *areaLayout = new QVBoxLayout(this->area_);
    areaLayout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(this->area_, 1);
    this->getLayoutContainer()->setLayout(layout);

    auto session = loadWatchSession();
    this->flipRows_ = session["flipRows"].toBool(false);
    this->chatLeft_ = session["chatLeft"].toBool(false);

    // The last Watch window's place (layouts with their own remembered
    // place move there once a stream is applied).
    const auto saved = getSettings()->watchWindowGeometry.getValue();
    bool placed = false;
    if (saved.startsWith('{'))
    {
        placed = this->restoreBounds(
            QJsonDocument::fromJson(saved.toUtf8()).object());
    }
    else if (!saved.isEmpty())
    {
        // Older format.
        placed =
            this->restoreGeometry(QByteArray::fromBase64(saved.toLatin1()));
    }
    if (!placed)
    {
        this->resize(1280, 1440);
    }

    this->installShortcuts();
}

WatchWindow::~WatchWindow()
{
    this->saveLayoutState();
#ifdef USEWINSDK
    if (this->internalWinId() != 0)
    {
        setWindowAppUserModelID(reinterpret_cast<HWND>(this->internalWinId()),
                                {});
    }
#endif
    for (auto *p : this->panes_)
    {
        p->stopPlayback();
    }
}

WatchWindow *WatchWindow::instance()
{
    if (auto *window = instanceRef().data())
    {
        return window;
    }
    // The last used one was closed; any other open one will do.
    for (auto *widget : QApplication::topLevelWidgets())
    {
        auto *window = qobject_cast<WatchWindow *>(widget);
        if (window != nullptr && window->isVisible())
        {
            return window;
        }
    }
    return nullptr;
}

void WatchWindow::openDialog(QWidget *parent, const QString &channel)
{
    auto *existing = instance();
    WatchRequest prefill = existing != nullptr
                               ? existing->currentRequest()
                               : requestFromSession(loadWatchSession());

    auto name = channel.trimmed().toLower();
    if (!name.isEmpty())
    {
        auto it = std::find_if(prefill.panes.begin(), prefill.panes.end(),
                               [&](const PaneConfig &p) {
                                   return p.channel == name;
                               });
        if (it == prefill.panes.end())
        {
            // Into the first empty pane, else in front.
            auto empty =
                std::find_if(prefill.panes.begin(), prefill.panes.end(),
                             [](const PaneConfig &p) {
                                 return p.channel.isEmpty();
                             });
            if (empty != prefill.panes.end())
            {
                empty->channel = name;
            }
            else
            {
                PaneConfig p;
                p.channel = name;
                prefill.panes.prepend(p);
            }
        }
    }

    WatchDialog dialog(prefill, existing != nullptr ? existing : parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    auto *window = instance();
    if (window == nullptr)
    {
        window = new WatchWindow;
        instanceRef() = window;
    }
    window->show();
    window->raise();
    window->activateWindow();
    window->apply(dialog.result());
    minimiseMainWindow(dialog.result());
}

WatchWindow *WatchWindow::openNew(const WatchRequest &request)
{
    auto *previous = instance();
    auto *window = new WatchWindow;
    if (previous != nullptr && previous->isVisible() &&
        !previous->isMaximized() && !previous->isFullScreen())
    {
        // Cascade from the last one so it doesn't hide it exactly.
        window->resize(previous->size());
        window->move(previous->pos() + QPoint(40, 40));
    }
    instanceRef() = window;
    window->show();
    window->raise();
    window->activateWindow();
    window->apply(request);
    minimiseMainWindow(request);
    return window;
}

bool WatchWindow::openDialogNew(QWidget *parent, const WatchRequest &prefill)
{
    WatchDialog dialog(prefill, parent);
    if (dialog.exec() != QDialog::Accepted)
    {
        return false;
    }
    WatchWindow::openNew(dialog.result());
    return true;
}

void WatchWindow::changeEvent(QEvent *event)
{
    BaseWindow::changeEvent(event);
    // "The" Watch window (for Add to Watch… and Ctrl+N) is the one last used.
    if (event->type() == QEvent::ActivationChange && this->isActiveWindow())
    {
        instanceRef() = this;
    }
}

void WatchWindow::addToPane(int index)
{
    if (index < 0 || index >= this->panes_.size())
    {
        return;
    }
    auto login = pickStream(this);
    if (login.isEmpty())
    {
        return;
    }
    auto config = this->panes_[index]->config();
    config.channel = login;
    this->panes_[index]->setConfig(config);
    WatchDialog::rememberChannels({login});
    this->saveSession();
}

WatchPane *WatchWindow::pane(int index)
{
    while (this->panes_.size() <= index)
    {
        auto *p = new WatchPane(static_cast<int>(this->panes_.size()));
        QObject::connect(p, &WatchPane::videoGeometryChanged, this, [this] {
            this->scheduleTitleSpacer();
        });
        QObject::connect(p, &WatchPane::activated, this, [this](int i) {
            this->setActivePane(i);
        });
        QObject::connect(p, &WatchPane::replaceRequested, this, [this](int i) {
            this->replacePane(i);
        });
        QObject::connect(p, &WatchPane::addRequested, this, [this](int i) {
            this->addToPane(i);
        });
        QObject::connect(p, &WatchPane::proxySettingsRequested, this, [this] {
            SettingsDialog::showDialog(
                this, SettingsDialogPreference::Chatterino5Proxies);
        });
        QObject::connect(p, &WatchPane::swapRequested, this,
                         [this](int from, int to) {
                             this->swapPanes(from, to);
                         });
        QObject::connect(p, &WatchPane::fullscreenRequested, this, [this] {
            this->toggleFullscreen();
        });
        QObject::connect(p, &WatchPane::configChanged, this, [this] {
            this->saveSession();
        });
        QObject::connect(p, &WatchPane::downloadedChanged, this, [this] {
            double total = 0;
            for (auto *pane : this->panes_)
            {
                total += pane->bytesDownloaded();
            }
            if (this->setDataText_)
            {
                this->setDataText_("⇣ " + WatchPane::formatBytes(total) +
                                   " total");
            }
        });
        this->panes_.append(p);
    }
    return this->panes_[index];
}

void WatchWindow::apply(const WatchRequest &request)
{
    // Switching layout (or the first one in a new window): remember the old
    // layout's window and dividers, and bring back the new one's.
    const bool switching =
        !this->layoutApplied_ || request.layout != this->layout_;
    if (this->layoutApplied_ && switching)
    {
        this->saveLayoutState();
    }
    QJsonObject state;
    if (switching)
    {
        state = loadWatchSession()["layoutStates"]
                    .toObject()[QString::number(int(request.layout))]
                    .toObject();
        if (!state.isEmpty())
        {
            this->flipRows_ = state["flipRows"].toBool(this->flipRows_);
            this->chatLeft_ = state["chatLeft"].toBool(this->chatLeft_);
        }
    }
    if (request.layout == WatchLayout::Triple && request.flipRows)
    {
        // Chosen in the Watch dialog.
        this->flipRows_ = *request.flipRows;
    }

    this->layout_ = request.layout;
    this->layoutApplied_ = true;
    const int count = paneCount(this->layout_);

    for (int i = 0; i < count; i++)
    {
        auto *p = this->pane(i);
        p->setPaneCount(count);
        p->setConfig(request.panes.value(i));
    }
    for (int i = count; i < this->panes_.size(); i++)
    {
        // Unused panes stop playing and leave their chat.
        this->panes_[i]->setConfig({});
    }

    this->rebuildLayout();

    // Audio starts on the first unmuted pane with a stream.
    int active = 0;
    for (int i = 0; i < count; i++)
    {
        const auto config = request.panes.value(i);
        if (!config.muted && !config.channel.isEmpty())
        {
            active = i;
            break;
        }
    }
    this->activePane_ = -1;
    for (int i = 0; i < count; i++)
    {
        this->panes_[i]->setActive(i == active);
    }
    this->activePane_ = active;

    if (!state.isEmpty())
    {
        this->restoreLayoutState(state);
    }

    this->saveSession();
}

QJsonObject WatchWindow::captureLayoutState() const
{
    QJsonObject state;
    // Full screen isn't kept: the layout keeps the window it had before.
    if (!this->isFullScreen())
    {
        state["bounds"] = this->boundsState();
    }
    else
    {
        state["bounds"] = loadWatchSession()["layoutStates"]
                              .toObject()[QString::number(int(this->layout_))]
                              .toObject()["bounds"];
    }
    state["flipRows"] = this->flipRows_;
    state["chatLeft"] = this->chatLeft_;

    // Dividers between streams (the same order fitAll walks them).
    QJsonArray splitters;
    if (this->root_ != nullptr)
    {
        QList<QSplitter *> all{this->root_};
        all += this->root_->findChildren<QSplitter *>(
            QString(), Qt::FindDirectChildrenOnly);
        for (auto *s : all)
        {
            QJsonArray sizes;
            for (int size : s->sizes())
            {
                sizes.append(size);
            }
            splitters.append(QJsonObject{
                {"manual", s->property("manual").toBool()},
                {"sizes", sizes},
            });
        }
    }
    state["splitters"] = splitters;

    // Each stream's video/chat divider.
    QJsonArray panes;
    const int n = paneCount(this->layout_);
    for (int i = 0; i < n && i < this->panes_.size(); i++)
    {
        panes.append(this->panes_[i]->dividerState());
    }
    state["panes"] = panes;
    return state;
}

QJsonObject WatchWindow::boundsState() const
{
    QRect r = this->getBounds();
    if (!r.isValid())
    {
        r = this->isMaximized() ? this->normalGeometry() : this->geometry();
    }
    QJsonObject out{
        {"x", r.x()},
        {"y", r.y()},
        {"w", r.width()},
        {"h", r.height()},
        {"maximized", this->isMaximized()},
    };
#ifdef USEWINSDK
    // Windows' own rectangle (physical pixels). Qt's geometry goes through
    // its guess of the frame size, which is wrong for the custom title bar
    // until the window has been shown, so a restored window landed a title
    // bar's height too low.
    const_cast<WatchWindow *>(this)->trackNativeBounds();
    if (this->lastNativeBounds_.isValid())
    {
        const auto &n = this->lastNativeBounds_;
        out["native"] = QJsonObject{
            {"x", n.x()},
            {"y", n.y()},
            {"w", n.width()},
            {"h", n.height()},
        };
    }
#endif
    return out;
}

bool WatchWindow::restoreBounds(const QJsonObject &bounds)
{
    const bool wantMaximized = bounds["maximized"].toBool(false);
#ifdef USEWINSDK
    if (bounds.contains("native"))
    {
        const auto n = bounds["native"].toObject();
        RECT target{n["x"].toInt(), n["y"].toInt(),
                    n["x"].toInt() + n["w"].toInt(),
                    n["y"].toInt() + n["h"].toInt()};
        // Only if it's still on a monitor.
        if (n["w"].toInt() >= 200 && n["h"].toInt() >= 150 &&
            ::MonitorFromRect(&target, MONITOR_DEFAULTTONULL) != nullptr)
        {
            if (!this->isVisible())
            {
                this->pendingBounds_ = bounds;
                return true;
            }
            auto hwnd = reinterpret_cast<HWND>(this->winId());
            if (this->isMaximized() && !wantMaximized)
            {
                this->showNormal();
            }
            auto place = [hwnd, target] {
                RECT now;
                if (::GetWindowRect(hwnd, &now) && ::EqualRect(&now, &target))
                {
                    return;
                }
                ::SetWindowPos(hwnd, nullptr, target.left, target.top,
                               target.right - target.left,
                               target.bottom - target.top,
                               SWP_NOZORDER | SWP_NOACTIVATE);
            };
            if (!this->isMaximized())
            {
                place();
                // Once more after Qt has finished showing it.
                QTimer::singleShot(0, this, [this, place] {
                    if (!this->isMaximized() && !this->isFullScreen())
                    {
                        place();
                    }
                });
            }
            if (wantMaximized && !this->isMaximized())
            {
                this->showMaximized();
            }
            return true;
        }
    }
#endif

    QRect r(bounds["x"].toInt(), bounds["y"].toInt(), bounds["w"].toInt(),
            bounds["h"].toInt());
    if (r.width() < 200 || r.height() < 150)
    {
        return false;
    }

    // A monitor that's gone: bring it back to the main screen.
    bool onScreen = false;
    for (auto *screen : QGuiApplication::screens())
    {
        if (screen->availableGeometry().intersects(
                r.adjusted(40, 0, -40, -r.height() + 40)))
        {
            onScreen = true;
            break;
        }
    }
    if (!onScreen)
    {
        if (auto *primary = QGuiApplication::primaryScreen())
        {
            r.moveCenter(primary->availableGeometry().center());
        }
    }

    const bool maximized = wantMaximized;
    if (!this->isVisible())
    {
        this->setInitialBounds(r, widgets::BoundsChecking::Off);
        return true;
    }
    if (maximized)
    {
        if (!this->isMaximized())
        {
            this->setGeometry(r);
            this->showMaximized();
        }
        return true;
    }
    if (this->isMaximized())
    {
        this->showNormal();
    }
    this->setGeometry(r);
    return true;
}

void WatchWindow::saveLayoutState()
{
    if (!this->layoutApplied_)
    {
        return;
    }
    auto session = loadWatchSession();
    auto states = session["layoutStates"].toObject();
    states[QString::number(int(this->layout_))] = this->captureLayoutState();
    session["layoutStates"] = states;
    saveWatchSession(session);
}

void WatchWindow::restoreLayoutState(const QJsonObject &state)
{
    if (!this->isFullScreen())
    {
        if (state.contains("bounds"))
        {
            this->restoreBounds(state["bounds"].toObject());
        }
        else
        {
            // Older format (saved before "bounds").
            const auto geometry =
                QByteArray::fromBase64(state["geometry"].toString().toLatin1());
            if (!geometry.isEmpty())
            {
                this->restoreGeometry(geometry);
            }
        }
    }

    // The dividers go back once the new layout and window size have
    // settled (rebuildLayout and the resize fit everything first).
    QTimer::singleShot(150, this, [this, state] {
        if (this->root_ == nullptr)
        {
            return;
        }
        // A fit still queued from opening the window must not undo these
        // (opening can take longer than the wait above).
        this->restoreGen_++;
        QList<QSplitter *> all{this->root_};
        all += this->root_->findChildren<QSplitter *>(
            QString(), Qt::FindDirectChildrenOnly);
        const auto splitters = state["splitters"].toArray();
        for (int i = 0; i < all.size() && i < splitters.size(); i++)
        {
            const auto saved = splitters[i].toObject();
            if (!saved["manual"].toBool())
            {
                continue;  // fitted: already right for this window
            }
            QList<int> sizes;
            for (const auto &v : saved["sizes"].toArray())
            {
                sizes.append(v.toInt());
            }
            if (sizes.size() == all[i]->count())
            {
                all[i]->setSizes(sizes);
                all[i]->setProperty("manual", true);
            }
        }

        const auto panes = state["panes"].toArray();
        const int n = paneCount(this->layout_);
        for (int i = 0; i < n && i < this->panes_.size() && i < panes.size();
             i++)
        {
            this->panes_[i]->restoreDividerState(panes[i].toObject());
        }
        this->scheduleTitleSpacer();
    });
}

WatchRequest WatchWindow::currentRequest() const
{
    WatchRequest req;
    req.layout = this->layout_;
    req.flipRows = this->flipRows_;
    const int count = paneCount(this->layout_);
    for (int i = 0; i < count && i < this->panes_.size(); i++)
    {
        req.panes.append(this->panes_[i]->config());
    }
    return req;
}

void WatchWindow::rebuildLayout()
{
    const int count = paneCount(this->layout_);

    // Detach every pane before the old splitter tree is deleted.
    for (auto *p : this->panes_)
    {
        p->hide();
        p->setParent(this->area_);
    }
    if (this->root_ != nullptr)
    {
        this->root_->deleteLater();
        this->root_ = nullptr;
    }

    const auto side =
        this->chatLeft_ ? ChatPlacement::Left : ChatPlacement::Right;
    QSplitter *root = nullptr;
    auto split = [this](Qt::Orientation o) {
        return makeSplitter(o, [this](QSplitter *s) {
            this->resetSplitter(s);
        });
    };

    switch (this->layout_)
    {
        case WatchLayout::Single:
        case WatchLayout::SingleSide: {
            root = split(Qt::Vertical);
            auto *p = this->pane(0);
            p->setChatPlacement(this->layout_ == WatchLayout::Single
                                    ? ChatPlacement::Below
                                    : side);
            root->addWidget(p);
            break;
        }

        case WatchLayout::Dual: {
            root = split(Qt::Horizontal);
            for (int i = 0; i < 2; i++)
            {
                this->pane(i)->setChatPlacement(ChatPlacement::Below);
                root->addWidget(this->pane(i));
            }
            break;
        }

        case WatchLayout::DualStacked: {
            // Two rows, each a video with its chat beside it.
            root = split(Qt::Vertical);
            for (int i : this->flipRows_ ? std::array{1, 0} : std::array{0, 1})
            {
                this->pane(i)->setChatPlacement(side);
                root->addWidget(this->pane(i));
            }
            break;
        }

        case WatchLayout::Triple: {
            root = split(Qt::Vertical);
            auto *pair = split(Qt::Horizontal);
            for (int i = 0; i < 2; i++)
            {
                this->pane(i)->setChatPlacement(ChatPlacement::Below);
                pair->addWidget(this->pane(i));
            }
            auto *wide = this->pane(2);
            wide->setChatPlacement(side);
            if (this->flipRows_)
            {
                root->addWidget(wide);
                root->addWidget(pair);
            }
            else
            {
                root->addWidget(pair);
                root->addWidget(wide);
            }
            break;
        }

        case WatchLayout::Quad: {
            root = split(Qt::Vertical);
            auto *top = split(Qt::Horizontal);
            auto *bottom = split(Qt::Horizontal);
            for (int i = 0; i < 4; i++)
            {
                this->pane(i)->setChatPlacement(ChatPlacement::Below);
                (i < 2 ? top : bottom)->addWidget(this->pane(i));
            }
            root->addWidget(this->flipRows_ ? bottom : top);
            root->addWidget(this->flipRows_ ? top : bottom);
            break;
        }
    }

    for (int i = 0; i < count; i++)
    {
        this->pane(i)->show();
    }

    this->root_ = root;
    this->area_->layout()->addWidget(root);
    this->updateToolbar();

    // Sizes are only known once the new tree has been laid out. If saved
    // dividers were put back meanwhile, keep them.
    const int gen = this->restoreGen_;
    QTimer::singleShot(0, this, [this, gen] {
        this->fitAll(gen != this->restoreGen_);
    });
}

void WatchWindow::fitAll(bool keepManual)
{
    if (this->root_ == nullptr)
    {
        return;
    }

    // A divider between streams you dragged scales with the window instead
    // (QSplitter keeps the proportions).
    auto fit = [&](QSplitter *s) {
        if (!keepManual || !s->property("manual").toBool())
        {
            this->resetSplitter(s);
        }
    };
    fit(this->root_);
    for (auto *child : this->root_->findChildren<QSplitter *>(
             QString(), Qt::FindDirectChildrenOnly))
    {
        fit(child);
    }

    // Let the splitters apply, then make every video 16:9 (unless saved
    // chat sizes were put back in the meantime).
    const int gen = this->restoreGen_;
    QTimer::singleShot(0, this, [this, keepManual, gen] {
        const int n = paneCount(this->layout_);
        for (int i = 0; i < n && i < this->panes_.size(); i++)
        {
            if (keepManual || gen != this->restoreGen_)
            {
                this->panes_[i]->refit();
            }
            else
            {
                this->panes_[i]->fitVideo();
            }
        }
    });
}

void WatchWindow::scheduleTitleSpacer()
{
    if (this->titleSpacer_ == nullptr || this->titleSpacerPending_)
    {
        return;
    }
    this->titleSpacerPending_ = true;
    QTimer::singleShot(0, this, [this] {
        this->titleSpacerPending_ = false;
        this->updateTitleSpacer();
    });
}

void WatchWindow::updateTitleSpacer()
{
    if (this->titleSpacer_ == nullptr)
    {
        return;
    }
    // Where the rightmost video ends; anything right of it is chat.
    int videoRight = 0;
    const int n = paneCount(this->layout_);
    for (int i = 0; i < n && i < this->panes_.size(); i++)
    {
        videoRight =
            std::max(videoRight, this->panes_[i]->videoRightInWindow());
    }
    // Room between the video's right edge and minimise / maximise / close.
    // The spacer gets at most that (less if the labels need the room), so
    // the labels end where the video ends.
    const int target =
        videoRight > 0
            ? std::max(
                  0, this->width() - this->titleBarControlsWidth() - videoRight)
            : 0;
    if (target != this->titleSpacer_->maximumWidth())
    {
        this->titleSpacer_->setMaximumWidth(target);
    }

    // Safety net: once the bar is laid out, minimise / maximise / close must
    // be inside the window. If they still stick out, give up that much of
    // the gap (this only ever shrinks it, so it can't run away).
    QTimer::singleShot(0, this, [this] {
        if (this->titleSpacer_ == nullptr)
        {
            return;
        }
        const int overflow = this->titleBarOverflow();
        if (overflow > 0)
        {
            this->titleSpacer_->setMaximumWidth(
                std::max(0, std::min(this->titleSpacer_->maximumWidth(),
                                     this->titleSpacer_->width()) -
                                overflow));
        }
    });
}

void WatchWindow::resetSplitter(QSplitter *splitter)
{
    if (splitter == nullptr || splitter->count() < 2)
    {
        return;
    }
    splitter->setProperty("manual", false);

    const int w = splitter->width();
    const int h = splitter->height();
    const int count = splitter->count();

    if (splitter == this->root_ && this->layout_ == WatchLayout::Triple &&
        count == 2)
    {
        // The wide row: its video takes ~2/3 of the width at 16:9.
        // + the purple bar and the player bar
        int wideH = (w * 2 / 3) * 9 / 16 + 52;
        wideH = std::clamp(wideH, 120, std::max(120, h - 300));
        QList<int> sizes{h - wideH, wideH};
        if (this->flipRows_)
        {
            std::swap(sizes[0], sizes[1]);
        }
        splitter->setSizes(sizes);
        return;
    }

    const int total = splitter->orientation() == Qt::Vertical ? h : w;
    splitter->setSizes(QList<int>(count, total / count));
}

void WatchWindow::setActivePane(int index)
{
    const int count = paneCount(this->layout_);
    if (index < 0 || index >= count)
    {
        return;
    }

    // The active pane is the one Ctrl+R / Ctrl+M act on. Sound is only
    // changed with the volume controls.
    this->activePane_ = index;
    for (int i = 0; i < count; i++)
    {
        this->panes_[i]->setActive(i == index);
    }
    this->saveSession();
}

void WatchWindow::swapPanes(int from, int to)
{
    const int count = paneCount(this->layout_);
    if (from < 0 || to < 0 || from >= count || to >= count || from == to)
    {
        return;
    }

    auto a = this->panes_[from]->config();
    auto b = this->panes_[to]->config();
    this->panes_[from]->setConfig(b);
    this->panes_[to]->setConfig(a);
    this->saveSession();
}

void WatchWindow::replacePane(int index)
{
    if (index < 0 || index >= this->panes_.size())
    {
        return;
    }

    WatchDialog dialog(index, this->panes_[index]->config(), this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    auto req = dialog.result();
    if (!req.panes.isEmpty())
    {
        this->panes_[index]->setConfig(req.panes.first());
        this->saveSession();
    }
}

void WatchWindow::flipRows()
{
    if (this->layout_ != WatchLayout::Triple &&
        this->layout_ != WatchLayout::Quad &&
        this->layout_ != WatchLayout::DualStacked)
    {
        return;
    }
    this->flipRows_ = !this->flipRows_;
    this->rebuildLayout();
    this->saveSession();
}

void WatchWindow::flipSide()
{
    if (this->layout_ != WatchLayout::Triple &&
        this->layout_ != WatchLayout::SingleSide &&
        this->layout_ != WatchLayout::DualStacked)
    {
        return;
    }
    this->chatLeft_ = !this->chatLeft_;
    this->rebuildLayout();
    this->saveSession();
}

void WatchWindow::toggleFullscreen()
{
    if (this->isFullScreen())
    {
        this->showNormal();
    }
    else
    {
        this->showFullScreen();
    }
}

void WatchWindow::updateToolbar()
{
    const auto l = this->layout_;
    if (this->setLayoutText_)
    {
        this->setLayoutText_(layoutName(l));
    }
    if (this->flipRowsControl_ != nullptr)
    {
        this->flipRowsControl_->setVisible(l == WatchLayout::Triple ||
                                           l == WatchLayout::Quad ||
                                           l == WatchLayout::DualStacked);
    }
    if (this->flipSideControl_ != nullptr)
    {
        this->flipSideControl_->setVisible(l == WatchLayout::Triple ||
                                           l == WatchLayout::SingleSide ||
                                           l == WatchLayout::DualStacked);
    }
}

void WatchWindow::saveSession()
{
    auto session = loadWatchSession();
    session["layout"] = static_cast<int>(this->layout_);
    session["flipRows"] = this->flipRows_;
    session["chatLeft"] = this->chatLeft_;
    QJsonArray panes;
    for (const auto &p : this->currentRequest().panes)
    {
        panes.append(p.toJson());
    }
    session["panes"] = panes;
    saveWatchSession(session);
}

void WatchWindow::installShortcuts()
{
    auto add = [this](const QKeySequence &seq, auto fn) {
        auto *s = new QShortcut(seq, this);
        s->setContext(Qt::WindowShortcut);
        QObject::connect(s, &QShortcut::activated, this, fn);
    };

    auto openWith = [this](WatchLayout layout) {
        return [this, layout] {
            // Same flow as Xtra: choose streams and quality before watching.
            auto prefill = this->currentRequest();
            prefill.layout = layout;
            WatchDialog dialog(prefill, this);
            if (dialog.exec() == QDialog::Accepted)
            {
                this->apply(dialog.result());
            }
        };
    };

    add(QKeySequence("Ctrl+N"), [this] {
        WatchWindow::openDialog(this);
    });
    add(QKeySequence("Ctrl+1"), openWith(WatchLayout::Single));
    add(QKeySequence("Ctrl+Shift+1"), openWith(WatchLayout::SingleSide));
    add(QKeySequence("Ctrl+2"), openWith(WatchLayout::Dual));
    add(QKeySequence("Ctrl+Shift+2"), openWith(WatchLayout::DualStacked));
    add(QKeySequence("Ctrl+3"), openWith(WatchLayout::Triple));
    add(QKeySequence("Ctrl+4"), openWith(WatchLayout::Quad));
    add(QKeySequence("Ctrl+F"), [this] {
        this->flipRows();
    });
    add(QKeySequence("Ctrl+Shift+F"), [this] {
        this->flipSide();
    });
    add(QKeySequence("F11"), [this] {
        this->toggleFullscreen();
    });
    add(QKeySequence("Ctrl+R"), [this] {
        if (this->activePane_ >= 0 && this->activePane_ < this->panes_.size())
        {
            this->panes_[this->activePane_]->reload();
        }
    });
    add(QKeySequence("Ctrl+M"), [this] {
        if (this->activePane_ >= 0 && this->activePane_ < this->panes_.size())
        {
            auto *p = this->panes_[this->activePane_];
            p->setMuted(!p->config().muted);
            this->saveSession();
        }
    });
}

void WatchWindow::moveEvent(QMoveEvent *event)
{
    BaseWindow::moveEvent(event);
    this->trackNativeBounds();
}

void WatchWindow::showEvent(QShowEvent *event)
{
    BaseWindow::showEvent(event);
    if (!this->pendingBounds_.isEmpty())
    {
        const auto bounds = this->pendingBounds_;
        this->pendingBounds_ = {};
        this->restoreBounds(bounds);
    }
}

void WatchWindow::trackNativeBounds()
{
#ifdef USEWINSDK
    if (!this->testAttribute(Qt::WA_WState_Created) || !this->isVisible())
    {
        return;
    }
    auto hwnd = reinterpret_cast<HWND>(this->winId());
    RECT r;
    if (!::IsZoomed(hwnd) && !::IsIconic(hwnd) && !this->isFullScreen() &&
        ::GetWindowRect(hwnd, &r))
    {
        this->lastNativeBounds_ =
            QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
    }
#endif
}

void WatchWindow::resizeEvent(QResizeEvent *event)
{
    BaseWindow::resizeEvent(event);
    this->trackNativeBounds();
    QTimer::singleShot(0, this, [this] {
        this->fitAll(true);
    });
    this->scheduleTitleSpacer();
}

void WatchWindow::closeEvent(QCloseEvent *event)
{
    this->saveSession();
    this->saveLayoutState();
    if (!this->isFullScreen())
    {
        getSettings()->watchWindowGeometry.setValue(QString::fromUtf8(
            QJsonDocument(this->boundsState()).toJson(QJsonDocument::Compact)));
    }
    for (auto *p : this->panes_)
    {
        p->stopPlayback();
    }
    BaseWindow::closeEvent(event);
    if (event->isAccepted())
    {
        restoreMainWindow(this);
    }
}

}  // namespace chatterino::watch
