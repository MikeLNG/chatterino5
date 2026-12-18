// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/WatchPane.hpp"

#include "Application.hpp"
#include "common/Channel.hpp"
#include "providers/twitch/TwitchChannel.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Settings.hpp"
#include "widgets/helper/ChannelView.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/watch/AdHistory.hpp"
#include "widgets/watch/FollowingFeed.hpp"
#include "widgets/watch/JumpSlider.hpp"
#include "widgets/watch/MpvLoader.hpp"
#include "widgets/watch/MpvWidget.hpp"
#include "widgets/watch/PlayButton.hpp"
#include "widgets/watch/StreamPicker.hpp"
#include "widgets/watch/WatchAuth.hpp"
#include "widgets/watch/WatchDiagnostics.hpp"
#include "widgets/watch/WatchDialog.hpp"

#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QScreen>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <numbers>

namespace chatterino::watch {

namespace {

/// "Backup video swap android/autoplay" for a backup's label ("backup
/// android/autoplay"), as Xtra5s's ad log writes it.
QString swapLogName(const QString &label)
{
    return QStringLiteral("Backup video swap %1").arg(label.section(' ', 1));
}

/// "Ad settings: player=web/site · hide ads=on · video swap=on (1 backup) ·
/// sources: eu.luminous.dev, direct" (the same as Xtra5s's ad log).
QString adSettingsLine(const QList<StreamSource> &sources)
{
    auto *s = getSettings();
    QStringList labels;
    for (const auto &source : sources)
    {
        labels << source.label;
    }
    int backups = 0;
    for (auto line : s->watchVideoSwapPlayers.getValue().split('\n'))
    {
        line = line.trimmed();
        backups += line.isEmpty() || line.startsWith('#') ? 0 : 1;
    }
    return QStringLiteral("Ad settings: player=web/site · hide ads=%1 · video "
                          "swap=%2 (%3 backup%4) · sources: %5")
        .arg(QString(s->watchHideAds ? "on" : "off"),
             QString(s->watchVideoSwap ? "on" : "off"),
             QString::number(backups), backups == 1 ? "" : "s",
             labels.join(", "));
}

constexpr int HEADER_HEIGHT = 26;
/// The player bar under the video.
constexpr int CONTROLS_HEIGHT = 26;
constexpr int OFFLINE_RETRY_MS = 60 * 1000;
constexpr int ENDED_RETRY_MS = 3 * 1000;

QToolButton *makeButton(QWidget *parent, const QString &text,
                        const QString &tooltip)
{
    auto *b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tooltip);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}

/// A faint vertical line between the purple bar's items.
class BarSeparator : public QWidget
{
public:
    explicit BarSeparator(QWidget *parent)
        : QWidget(parent)
    {
        this->setFixedWidth(11);
        this->setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent * /*event*/) override
    {
        QPainter p(this);
        p.setPen(QColor(255, 255, 255, 60));
        const int x = this->width() / 2;
        const int h = this->height();
        p.drawLine(x, h * 3 / 10, x, h * 7 / 10);
    }
};

/// How close (px) a dragged chat divider must get to lock onto a size.
constexpr int SNAP_DISTANCE = 12;

/// The video/chat divider. Dragging it with the left button snaps the chat
/// to other chats' sizes (see WatchPane::snapChatDivider); with the right
/// button (or Shift held) it moves freely. Purple while snapped.
class ChatSplitterHandle : public QSplitterHandle
{
public:
    ChatSplitterHandle(Qt::Orientation o, QSplitter *parent,
                       std::function<void()> onReset)
        : QSplitterHandle(o, parent)
        , onReset_(std::move(onReset))
    {
    }

    bool freeDrag() const
    {
        return this->rightDrag_ ||
               QGuiApplication::keyboardModifiers().testFlag(Qt::ShiftModifier);
    }

    void setSnapped(bool snapped)
    {
        if (this->snapped_ != snapped)
        {
            this->snapped_ = snapped;
            this->update();
        }
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (this->snapped_)
        {
            QPainter(this).fillRect(this->rect(), QColor("#9147ff"));
            return;
        }
        QSplitterHandle::paintEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::RightButton)
        {
            this->rightDrag_ = true;
            this->offset_ = this->pick(event->position().toPoint());
            event->accept();
            return;
        }
        QSplitterHandle::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (this->rightDrag_)
        {
            const QPoint inParent = this->parentWidget()->mapFromGlobal(
                event->globalPosition().toPoint());
            this->moveSplitter(this->pick(inParent) - this->offset_);
            event->accept();
            return;
        }
        QSplitterHandle::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        this->setSnapped(false);
        if (event->button() == Qt::RightButton && this->rightDrag_)
        {
            this->rightDrag_ = false;
            event->accept();
            return;
        }
        QSplitterHandle::mouseReleaseEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        // Right-drag moves the divider; no menu.
        event->accept();
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        // Back to the 16:9 fit.
        if (event->button() == Qt::LeftButton && this->onReset_)
        {
            this->onReset_();
            event->accept();
            return;
        }
        QSplitterHandle::mouseDoubleClickEvent(event);
    }

private:
    int pick(const QPoint &p) const
    {
        return this->orientation() == Qt::Horizontal ? p.x() : p.y();
    }

    std::function<void()> onReset_;
    bool rightDrag_ = false;
    bool snapped_ = false;
    int offset_ = 0;
};

class ChatSplitter : public QSplitter
{
public:
    ChatSplitter(QWidget *parent, std::function<void()> onReset)
        : QSplitter(parent)
        , onReset_(std::move(onReset))
    {
    }

protected:
    QSplitterHandle *createHandle() override
    {
        return new ChatSplitterHandle(this->orientation(), this,
                                      this->onReset_);
    }

private:
    std::function<void()> onReset_;
};

QList<WatchPane *> &allPanes()
{
    static QList<WatchPane *> panes;
    return panes;
}

/// The safe buffer behind the newest video: where streams start, jump to
/// live and resume. Raised after a stutter, up to MAX_MARGIN.
constexpr double SAFE_MARGIN = 4.0;
constexpr double MARGIN_STEP = 2.0;
constexpr double MAX_MARGIN = 8.0;
/// After an ad, mpv's "seconds behind live" is only trusted up to this: the
/// stream's timestamps reset after an ad and it can read hours.
constexpr double MAX_AD_RETURN_BEHIND = 20.0;
/// The stream is shown again at the latest this long after the ad is over.
constexpr int AD_RETURN_GUARD_MS = 30 * 1000;
/// Behind live by more than this (past the margin) turns the ⏱ orange.
constexpr double DRIFT_SECONDS = 3.0;
/// How visible the play button is while the mouse is over the video but
/// outside its ring: a hint of where the middle is.
constexpr double PLAY_HINT_LEVEL = 0.25;

}  // namespace

QJsonObject PaneConfig::toJson() const
{
    return {
        {"channel", this->channel},
        {"quality", this->quality},
        {"volume", this->volume},
        {"muted", this->muted},
    };
}

PaneConfig PaneConfig::fromJson(const QJsonObject &obj)
{
    PaneConfig c;
    c.channel = obj["channel"].toString();
    c.quality = obj["quality"].toString(QUALITY_SOURCE);
    if (!qualityNames().contains(c.quality))
    {
        c.quality = QUALITY_SOURCE;
    }
    c.volume = std::clamp(obj["volume"].toInt(100), 0, 100);
    c.muted = obj["muted"].toBool(false);
    return c;
}

WatchPane::WatchPane(int index, QWidget *parent)
    : QWidget(parent)
    , index_(index)
    , splitter_(new ChatSplitter(this,
                                 [this] {
                                     this->fitWindowToVideo();
                                 }))
    , videoColumn_(new QWidget)
    , header_(new QWidget(this->videoColumn_))
    , channelButton_(makeButton(this->header_, {}, "Change channel"))
    , liveLabel_(new QLabel(this->header_))
    , categoryLabel_(new QLabel(this->header_))
    , infoLabel_(new QLabel(this->header_))
    , statusLabel_(new QLabel(this->header_))
    , qualityButton_(makeButton(this->header_, {}, "Quality"))
    , pauseButton_(makeButton(this->header_, "⏸", "Pause"))
    , reloadButton_(makeButton(this->header_, "⟳", "Reload stream"))
    , muteButton_(makeButton(this->header_, {}, "Mute"))
    , volumeSlider_(new JumpSlider(Qt::Horizontal, this->header_))
    , moreButton_(makeButton(this->header_, "⋯", "More"))
    , stack_(new QStackedWidget(this->videoColumn_))
    , video_(new MpvWidget)
    , message_(new QLabel)
    , emptyPage_(new QWidget)
    , chat_(new Split(static_cast<QWidget *>(nullptr)))
    , resolver_(new StreamResolver(this))
    , retryTimer_(new QTimer(this))
    , playButton_(new PlayButton(this->video_))
    , hoverTimer_(new QTimer(this))
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(this->splitter_);
    this->splitter_->setChildrenCollapsible(false);
    QObject::connect(this->splitter_, &QSplitter::splitterMoved, this, [this] {
        const auto sizes = this->splitter_->sizes();
        const auto i = this->splitter_->indexOf(this->chat_);
        this->chatCollapsed_ = i >= 0 && i < sizes.size() && sizes[i] == 0;
        this->snapChatDivider();
        // From now on a window resize keeps this chat size.
        if (const int size = this->chatSize(); size > 0)
        {
            this->manualChatSize_ = size;
        }
    });
    this->splitter_->setHandleWidth(4);

    // Header
    this->header_->setObjectName("watchPaneHeader");
    this->header_->setFixedHeight(HEADER_HEIGHT);
    auto *hl = new QHBoxLayout(this->header_);
    hl->setContentsMargins(6, 0, 4, 0);
    hl->setSpacing(4);
    this->channelButton_->setStyleSheet("font-weight: bold;");
    // Purple bar: 🔴 uptime · viewers, name, category, then the title (if
    // shown) right next to the quality.
    this->liveLabel_->setStyleSheet("color: #d8d8e0;");
    this->liveLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
    this->categoryLabel_->setStyleSheet("color: #d8d8e0;");
    this->categoryLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
    // Narrow panes clip these instead of refusing to shrink.
    this->liveLabel_->setMinimumWidth(1);
    this->categoryLabel_->setMinimumWidth(1);
    this->infoLabel_->setStyleSheet("color: #d8d8e0;");
    this->infoLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    this->infoLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
    this->infoLabel_->setMinimumWidth(0);
    this->infoLabel_->setSizePolicy(QSizePolicy::Ignored,
                                    QSizePolicy::Preferred);
    this->infoLabel_->installEventFilter(this);
    this->statusLabel_->setStyleSheet("color: #a0a0a8;");
    this->statusLabel_->setTextInteractionFlags(Qt::NoTextInteraction);
    this->volumeSlider_->setRange(0, 100);
    this->volumeSlider_->setFixedWidth(80);
    this->volumeSlider_->setFocusPolicy(Qt::NoFocus);
    allPanes().append(this);
    // The proxy name opens the proxy settings (with each proxy's status).
    this->statusLabel_->setCursor(Qt::PointingHandCursor);
    this->statusLabel_->setToolTip("Proxy settings and status");
    this->statusLabel_->installEventFilter(this);
    this->latencyButton_ = makeButton(this->header_, {}, {});
    this->latencyButton_->hide();
    this->viewersLabel_ = new QLabel(this->header_);
    this->viewersLabel_->setStyleSheet("color: #d8d8e0;");
    this->viewersLabel_->setMinimumWidth(1);
    // ⏱ delay │ 🔴 uptime │ viewers │ name │ category │ title … Source ▾ │
    // quality · proxy │ ⚑ ⋯   (player controls are in the bar under the video)
    this->latencyButton_->setMinimumWidth(
        this->latencyButton_->fontMetrics().horizontalAdvance("⏱ 88.88s") + 12);
    hl->addWidget(this->latencyButton_);
    auto addItem = [this, hl](QWidget *item, int stretch = 0) {
        auto *line = new BarSeparator(this->header_);
        hl->addWidget(line);
        hl->addWidget(item, stretch);
        this->separators_.append({line, item});
    };
    addItem(this->liveLabel_);
    addItem(this->viewersLabel_);
    addItem(this->channelButton_);
    addItem(this->categoryLabel_);
    addItem(this->infoLabel_, 1);
    // ▸ Watch: hover for your live follows, click one to play it here.
    this->watchButton_ = makeButton(this->header_, "▸ Watch", {});
    this->watchButton_->installEventFilter(this);
    addItem(this->watchButton_);
    this->pickerOpenTimer_ = new QTimer(this);
    this->pickerOpenTimer_->setSingleShot(true);
    this->pickerOpenTimer_->setInterval(250);
    QObject::connect(this->pickerOpenTimer_, &QTimer::timeout, this, [this] {
        if (this->watchButton_->underMouse())
        {
            this->openPicker(false);
        }
    });
    QObject::connect(this->watchButton_, &QToolButton::clicked, this, [this] {
        this->pickerOpenTimer_->stop();
        if (this->picker_ != nullptr && this->picker_->isVisible() &&
            this->picker_->isPinned())
        {
            this->picker_->hide();
            return;
        }
        this->openPicker(true);
    });
    // Data downloaded, left of the quality.
    this->dataLabel_ = new QLabel(this->header_);
    this->dataLabel_->setStyleSheet("color: #d8d8e0;");
    addItem(this->dataLabel_);
    addItem(this->qualityButton_);
    addItem(this->statusLabel_);
    this->subLoginButton_ = makeButton(
        this->header_, "Sub · log in for no ads",
        "You're subbed to this channel, but the ad-free login isn't set up, "
        "so the stream comes through the proxies (with ads).\n"
        "Click to log in (Settings → Chatterino5 has it too).");
    this->subLoginButton_->setStyleSheet("QToolButton { color: #ffcf5c; }");
    this->subLoginButton_->hide();
    this->hadWatchLogin_ = hasWatchLogin();
    QObject::connect(this->subLoginButton_, &QToolButton::clicked, this,
                     [this] {
                         WatchLoginDialog dialog(this->window());
                         dialog.exec();
                         // Every pane notices the login within a second.
                         this->updateSubLoginHint();
                     });
    addItem(this->subLoginButton_);
    this->recLabel_ = new QLabel(this->header_);
    this->recLabel_->setStyleSheet("color: #ff4d4d; font-weight: bold;");
    this->recLabel_->setToolTip("Recording diagnostics (⋯ to stop)");
    this->recLabel_->hide();
    addItem(this->recLabel_);
    this->markButton_ = makeButton(
        this->header_, "⚑",
        "Mark a stutter in the diagnostics log (start recording in ⋯)");
    this->markButton_->setEnabled(false);
    addItem(this->markButton_);
    hl->addWidget(this->moreButton_);
    QObject::connect(this->markButton_, &QToolButton::clicked, this, [this] {
        this->logEvent(QStringLiteral("⚑ MARK (you saw a stutter)"));
        this->markButton_->setText("⚑ marked");
        QTimer::singleShot(1000, this->markButton_, [this] {
            this->markButton_->setText("⚑");
        });
    });

    // Player bar under the video, like a normal video player:
    // ⏸ ⟳ ………… 🔊 volume │ ⛶
    this->controls_ = new QWidget(this->videoColumn_);
    this->controls_->setObjectName("watchPaneControls");
    this->controls_->setAttribute(Qt::WA_StyledBackground);
    this->controls_->setFixedHeight(CONTROLS_HEIGHT);
    this->controls_->setStyleSheet(
        "#watchPaneControls { background: #2b2b30; "
        "border-top: 1px solid #3c3c44; }"
        "#watchPaneControls QToolButton { border: none; padding: 1px 5px; "
        "border-radius: 3px; }"
        "#watchPaneControls QToolButton:hover { background: #3a3a42; }"
        "#watchPaneControls QToolButton#ccButton { font-weight: bold; }"
        "#watchPaneControls QToolButton#ccButton:checked { background: "
        "#9147ff; color: white; }");
    this->ccButton_ =
        makeButton(this->controls_, "CC", "Captions (sent by the streamer)");
    this->ccButton_->setObjectName("ccButton");
    this->ccButton_->setCheckable(true);
    this->ccButton_->hide();
    QObject::connect(this->ccButton_, &QToolButton::clicked, this,
                     [this](bool checked) {
                         this->captionsOn_ = checked;
                         this->updateCaptions();
                     });
    this->fullscreenButton_ = makeButton(
        this->controls_, "⛶", "Full screen (or double-click the video)");
    {
        auto *cl = new QHBoxLayout(this->controls_);
        cl->setContentsMargins(4, 1, 6, 0);
        cl->setSpacing(2);
        cl->addWidget(this->pauseButton_);
        cl->addWidget(this->reloadButton_);
        cl->addStretch(1);
        cl->addWidget(this->ccButton_);
        cl->addWidget(this->muteButton_);
        cl->addWidget(this->volumeSlider_);
        cl->addWidget(new BarSeparator(this->controls_));
        cl->addWidget(this->fullscreenButton_);
    }
    QObject::connect(this->fullscreenButton_, &QToolButton::clicked, this,
                     [this] {
                         Q_EMIT this->fullscreenRequested();
                     });

    // Video
    this->message_->setAlignment(Qt::AlignCenter);
    this->message_->setWordWrap(true);
    this->message_->setStyleSheet(
        "background: black; color: #c8c8d0; padding: 12px;");
    this->stack_->addWidget(this->video_);
    this->stack_->addWidget(this->message_);

    // Empty pane: a big + to add a stream
    {
        auto *el = new QVBoxLayout(this->emptyPage_);
        el->setAlignment(Qt::AlignCenter);
        el->setSpacing(10);
        auto *add = new QToolButton;
        add->setText("+");
        add->setToolTip("Add a stream: your live follows, or type any channel");
        add->setCursor(Qt::PointingHandCursor);
        add->setFixedSize(120, 120);
        add->setStyleSheet(
            "QToolButton { color: #bf94ff; font-size: 64px; "
            "background: #1f1f23; border: 2px dashed #9146ff; "
            "border-radius: 60px; }"
            "QToolButton:hover { background: #2c2240; color: white; }");
        auto *label = new QLabel("Add a stream");
        label->setStyleSheet("color: #adadb8;");
        label->setAlignment(Qt::AlignCenter);
        el->addWidget(add, 0, Qt::AlignHCenter);
        el->addWidget(label, 0, Qt::AlignHCenter);
        QObject::connect(add, &QToolButton::clicked, this, [this] {
            Q_EMIT this->addRequested(this->index_);
        });
    }
    this->stack_->addWidget(this->emptyPage_);
    this->stack_->setStyleSheet("background: black;");

    auto *vl = new QVBoxLayout(this->videoColumn_);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(0);
    vl->addWidget(this->header_);
    vl->addWidget(this->stack_, 1);
    vl->addWidget(this->controls_);
    // No player bar on an empty pane (just the big +).
    QObject::connect(
        this->stack_, &QStackedWidget::currentChanged, this, [this] {
            this->controls_->setVisible(this->stack_->currentWidget() !=
                                        this->emptyPage_);
        });

    this->splitter_->addWidget(this->videoColumn_);
    this->splitter_->addWidget(this->chat_);
    this->videoColumn_->installEventFilter(this);

    // Chat synced to the video: other people's messages wait for the ⏱
    // delay, so they line up with what's on screen.
    this->syncChat_ = getSettings()->watchSyncChat;
    this->chat_->getChannelView().setMessageDelay([this] {
        return this->syncChat_ ? this->chatDelayMs_ : 0;
    });
    this->chatDelayLabel_ = new QLabel(this->chat_);
    this->chatDelayLabel_->setAttribute(Qt::WA_TransparentForMouseEvents);
    this->chatDelayLabel_->setStyleSheet(
        "QLabel { color: #b8b8c4; background: rgba(24, 24, 27, 200); "
        "border-radius: 3px; padding: 1px 5px; font-size: 11px; }");
    this->chatDelayLabel_->setToolTip("Chat is held back to match the video");
    this->chatDelayLabel_->hide();
    this->chat_->installEventFilter(this);
    // Channel info lives in the purple bar, so the chat needs no header.
    this->chat_->setHeaderVisible(false);
    // Without this the splitter stops at the width the message box and its
    // buttons ask for, then snaps straight to hidden. A small explicit
    // minimum lets the chat be dragged to any size in between (messages
    // just wrap more).
    this->chat_->setMinimumSize(60, 60);
    this->setChatPlacement(ChatPlacement::Below);
    this->setActive(false);

    getSettings()->watchShowTitle.connect(
        [this] {
            this->updateStreamInfo();
        },
        this->settingSignals_, false);
    // Chatter names at their own size (Settings → Chatterino5 → Chat)
    getSettings()->watchUsernameFontSize.connect(
        [this](int pointSize) {
            this->chat_->getChannelView().setUsernamePointSize(pointSize);
        },
        this->settingSignals_, true);

    // Latency: the ⏱ button updates every second; the stream delay (from the
    // playlist's timestamps) every few seconds.
    this->nam_ = new QNetworkAccessManager(this);
    this->latencyTimer_ = new QTimer(this);
    this->latencyTimer_->setInterval(250);
    QObject::connect(this->latencyTimer_, &QTimer::timeout, this, [this] {
        this->updateLatency();
    });
    this->latencyTimer_->start();
    // Data downloaded: mpv's download speed, added up every second.
    this->countingSince_.start();
    this->dataTimer_ = new QTimer(this);
    this->dataTimer_->setInterval(1000);
    QObject::connect(this->dataTimer_, &QTimer::timeout, this, [this] {
        this->updateCaptions();
        this->updateSubLoginHint();
        qint64 speed = 0;
        if (this->video_ != nullptr && !this->config_.channel.isEmpty() &&
            this->video_->intProperty("cache-speed", speed) && speed > 0)
        {
            this->bytesDownloaded_ += double(speed);
            Q_EMIT this->downloadedChanged();
        }
        if (this->bytesDownloaded_ <= 0)
        {
            return;
        }
        this->dataLabel_->setText("⇣ " + formatBytes(this->bytesDownloaded_));
        double bitrate = -1;
        if (this->video_ != nullptr)
        {
            this->video_->doubleProperty("video-bitrate", bitrate);
        }
        const auto minutes = this->countingSince_.elapsed() / 60000;
        this->dataLabel_->setToolTip(
            QStringLiteral("Downloaded by this pane since the Watch window "
                           "opened (video + audio, estimated)\n"
                           "Now: %1 Mb/s\nStream bitrate: %2\n"
                           "Counting for %3 h %4 min")
                .arg(double(speed) * 8 / 1e6, 0, 'f', 1)
                .arg(bitrate > 0
                         ? QString::number(bitrate / 1e6, 'f', 1) + " Mb/s"
                         : QString("-"))
                .arg(minutes / 60)
                .arg(minutes % 60));
        this->updateSeparators();
    });
    this->dataTimer_->start();
    this->edgeTimer_ = new QTimer(this);
    this->edgeTimer_->setInterval(4000);
    QObject::connect(this->edgeTimer_, &QTimer::timeout, this, [this] {
        this->pollPlaylistEdge();
    });
    this->edgeTimer_->start();

    this->adNam_ = new QNetworkAccessManager(this);
    this->swapNam_ = new QNetworkAccessManager(this);
    this->swapResolver_ = new StreamResolver(this);
    this->adTimer_ = new QTimer(this);
    this->adTimer_->setInterval(2000);
    QObject::connect(this->adTimer_, &QTimer::timeout, this, [this] {
        this->pollAds();
    });
    this->adTimer_->start();
    this->swapLimit_ = new QTimer(this);
    this->swapLimit_->setSingleShot(true);
    this->swapLimit_->setInterval(3 * 60 * 1000);
    QObject::connect(this->swapLimit_, &QTimer::timeout, this, [this] {
        if (this->adMode_ != AdMode::Swap)
        {
            return;
        }
        this->logEvent(QStringLiteral("Ad: backup stream for 3 minutes, "
                                      "going back"));
        this->giveUpOnAd(-1);
    });
    this->adReturnGuard_ = new QTimer(this);
    this->adReturnGuard_->setSingleShot(true);
    this->adReturnGuard_->setInterval(AD_RETURN_GUARD_MS);
    QObject::connect(this->adReturnGuard_, &QTimer::timeout, this, [this] {
        // Safety net: the ad is over but the stream didn't come back.
        if (!this->adInMain_ && this->adMode_ != AdMode::None)
        {
            this->endAdHandling(
                QStringLiteral(" (didn't come back by itself)"));
        }
    });
    QObject::connect(this->latencyButton_, &QToolButton::clicked, this, [this] {
        if (this->paused_)
        {
            this->setPaused(false);  // plays at live
            return;
        }
        this->jumpToLive();
    });

    // "⏸ Paused" fades in and out about once a second.
    this->pausedPulse_ = new QVariantAnimation(this);
    this->pausedPulse_->setStartValue(0.0);
    this->pausedPulse_->setEndValue(1.0);
    this->pausedPulse_->setDuration(1200);
    this->pausedPulse_->setLoopCount(-1);
    QObject::connect(
        this->pausedPulse_, &QVariantAnimation::valueChanged, this,
        [this](const QVariant &v) {
            if (auto *effect = qobject_cast<QGraphicsOpacityEffect *>(
                    this->latencyButton_->graphicsEffect()))
            {
                // 1 → 0.3 → 1
                const double t = v.toDouble();
                effect->setOpacity(0.65 +
                                   0.35 * std::cos(t * 2 * std::numbers::pi));
            }
        });

    // Wiring
    QObject::connect(this->channelButton_, &QToolButton::clicked, this, [this] {
        Q_EMIT this->replaceRequested(this->index_);
    });
    QObject::connect(this->qualityButton_, &QToolButton::clicked, this, [this] {
        this->showQualityMenu();
    });
    QObject::connect(this->pauseButton_, &QToolButton::clicked, this, [this] {
        this->setPaused(!this->paused_);
    });
    QObject::connect(this->reloadButton_, &QToolButton::clicked, this, [this] {
        this->reload();
    });
    QObject::connect(this->muteButton_, &QToolButton::clicked, this, [this] {
        this->setMuted(!this->config_.muted);
        Q_EMIT this->configChanged();
    });
    QObject::connect(this->volumeSlider_, &QSlider::valueChanged, this,
                     [this](int v) {
                         this->setVolume(v);
                     });
    QObject::connect(this->volumeSlider_, &QSlider::sliderPressed, this,
                     [this] {
                         this->dragStartVolume_ =
                             this->config_.muted ? 0 : this->config_.volume;
                     });
    QObject::connect(this->volumeSlider_, &QSlider::sliderReleased, this,
                     [this] {
                         Q_EMIT this->configChanged();
                     });
    QObject::connect(this->moreButton_, &QToolButton::clicked, this, [this] {
        this->showMenu(this->moreButton_->mapToGlobal(
                           this->moreButton_->rect().bottomLeft()),
                       false);
    });

    // The round button in the middle pauses / plays (instantly). A click
    // elsewhere on the video only selects the pane; a double-click goes full
    // screen; a right-click opens the pane's menu.
    this->playButton_->onClick = [this] {
        Q_EMIT this->activated(this->index_);
        this->setPaused(!this->paused_);
    };
    this->hoverTimer_->setSingleShot(true);
    this->hoverTimer_->setInterval(1200);
    QObject::connect(this->hoverTimer_, &QTimer::timeout, this, [this] {
        this->updatePlayButton();
    });
    QObject::connect(this->video_, &MpvWidget::clicked, this, [this] {
        Q_EMIT this->activated(this->index_);
    });
    QObject::connect(this->video_, &MpvWidget::doubleClicked, this, [this] {
        Q_EMIT this->fullscreenRequested();
    });
    QObject::connect(this->video_, &MpvWidget::contextMenuRequested, this,
                     [this](const QPoint &pos) {
                         Q_EMIT this->activated(this->index_);
                         this->showMenu(pos, true);
                     });

    this->video_->installEventFilter(this);
    QObject::connect(
        this->video_, &MpvWidget::wheelVolume, this, [this](int delta) {
            this->volumeSlider_->setValue(this->config_.volume + delta);
            Q_EMIT this->configChanged();
        });
    QObject::connect(this->video_, &MpvWidget::playbackStarted, this, [this] {
        this->logEvent(
            QStringLiteral("Playback started via %1 (playlist from %2)")
                .arg(this->adMode_ == AdMode::Swap ? this->swapLabel_
                                                   : this->mainSourceLabel(),
                     QUrl(this->adMode_ == AdMode::Swap ? this->swapUrl_
                                                        : this->variantUrl_)
                         .host()));
        if (this->adMode_ != AdMode::Hidden)
        {
            this->showVideo();
        }
        this->updateHeader();
    });
    QObject::connect(
        this->video_, &MpvWidget::playbackFailed, this,
        [this](const QString &reason) {
            this->logAd(QStringLiteral("Playback failed: %1").arg(reason));
            if (this->adMode_ == AdMode::Swap)
            {
                // The backup broke: try the next one.
                this->swapIndex_++;
                this->trySwap();
                return;
            }
            if (this->paused_)
            {
                // Reloaded at the live edge on play.
                this->failedWhilePaused_ = true;
                return;
            }
            this->sourceFailed(reason);
        });
    QObject::connect(this->video_, &MpvWidget::playbackEnded, this, [this] {
        this->logAd(QStringLiteral("Stream ended (offline or proxy cut off)"));
        if (this->adMode_ == AdMode::Swap)
        {
            this->swapIndex_++;
            this->trySwap();
            return;
        }
        // A live stream "ends" when it goes offline or a proxy drops it.
        if (this->paused_)
        {
            this->failedWhilePaused_ = true;
            return;
        }
        this->statusLabel_->setText("Stream ended, reconnecting…");
        this->requestReason_ = QStringLiteral("reconnect after the stream "
                                              "ended");
        this->retryTimer_->start(ENDED_RETRY_MS);
    });
    QObject::connect(this->video_, &MpvWidget::videoRestored, this, [this] {
        this->logEvent(
            QStringLiteral("Video output restarted (new GL context)"));
    });
    QObject::connect(
        this->video_, &MpvWidget::bufferingChanged, this,
        [this](bool buffering) {
            this->logEvent(buffering ? QStringLiteral("Buffering started")
                                     : QStringLiteral("Buffering ended"));
            // A stall while playing steadily is a stutter: keep a bigger
            // buffer from now on. mpv refills up to it before playing again,
            // so this one pause pays for it.
            if (buffering && !this->paused_ && this->steadyFor_.isValid() &&
                this->steadyFor_.elapsed() > 8000 &&
                this->liveMargin_ < MAX_MARGIN)
            {
                this->liveMargin_ =
                    std::min(MAX_MARGIN, this->liveMargin_ + MARGIN_STEP);
                this->video_->setRefillSeconds(this->liveMargin_ - 1.0);
                this->logEvent(QStringLiteral("Stutter: buffer raised to %1 s")
                                   .arg(this->liveMargin_));
            }
            if (buffering)
            {
                this->statusLabel_->setText("Buffering…");
            }
            else
            {
                this->updateHeader();
            }
        });

    this->retryTimer_->setSingleShot(true);
    QObject::connect(this->retryTimer_, &QTimer::timeout, this, [this] {
        this->startPlayback();
    });

    this->updateMuteButton();
    this->updateHeader();
}

WatchPane::~WatchPane()
{
    // Before the video it records goes away. Closing the pane or the Watch
    // window shows the log; quitting Chatterino doesn't.
    this->setRecording(false, !isAppAboutToQuit());
    this->setAdInMain(false);
    this->adHistory_.reset();
    allPanes().removeAll(this);
    this->resolver_->cancel();
    // It belongs to the window (it's a top-level popup), not the pane.
    delete this->picker_.data();
}

const QList<WatchPane *> &WatchPane::all()
{
    return allPanes();
}

bool WatchPane::isKnownOffline(const QString &login)
{
    const auto name = login.toLower();
    return std::any_of(allPanes().begin(), allPanes().end(),
                       [&](const WatchPane *p) {
                           return !p->offlineChannel_.isEmpty() &&
                                  p->offlineChannel_ == name &&
                                  p->config_.channel.toLower() == name;
                       });
}

QString WatchPane::mainSourceLabel() const
{
    if (this->sourceIndex_ >= this->sources_.size())
    {
        return {};
    }
    return this->sources_.at(this->sourceIndex_).label;
}

QString WatchPane::currentSourceLabel() const
{
    if (this->adMode_ == AdMode::Swap)
    {
        return this->swapLabel_;
    }
    if (this->currentVariantName_.isEmpty() ||
        this->sourceIndex_ >= this->sources_.size() ||
        this->stack_->currentWidget() != this->video_)
    {
        return {};
    }
    return this->sources_.at(this->sourceIndex_).label;
}

int WatchPane::index() const
{
    return this->index_;
}

void WatchPane::setIndex(int index)
{
    this->index_ = index;
}

void WatchPane::setPaneCount(int count)
{
    this->paneCount_ = count;
}

const PaneConfig &WatchPane::config() const
{
    return this->config_;
}

void WatchPane::setConfig(const PaneConfig &config)
{
    const bool channelChanged =
        config.channel.compare(this->config_.channel, Qt::CaseInsensitive) != 0;
    this->config_ = config;
    this->config_.channel = config.channel.trimmed().toLower();
    if (this->config_.volume <= 0)
    {
        // Saved before muting kept the level: 0 now means muted.
        this->config_.muted = true;
        this->config_.volume = 50;
    }

    {
        QSignalBlocker block(this->volumeSlider_);
        this->volumeSlider_->setValue(
            this->config_.muted ? 0 : this->config_.volume);
    }
    this->video_->setVolume(this->config_.volume);
    this->video_->setMuted(this->config_.muted);
    this->updateMuteButton();

    if (channelChanged)
    {
        // Captions are on only for the stream they were turned on for.
        this->captionsOn_ = false;
    }
    else if (this->requestReason_.isEmpty())
    {
        this->requestReason_ = QStringLiteral("pane settings changed");
    }
    if (channelChanged || this->chat_->getChannel()->isEmpty())
    {
        if (this->config_.channel.isEmpty())
        {
            this->chat_->setChannel(Channel::getEmpty());
        }
        else
        {
            this->chat_->setChannel(
                getApp()->getTwitch()->getOrAddChannel(this->config_.channel));
        }
        this->watchStreamStatus();
    }

    this->startPlayback();
}

void WatchPane::watchStreamStatus()
{
    this->statusSignals_.clear();
    this->statusChannel_ = this->chat_->getChannel();

    if (auto *tc = dynamic_cast<TwitchChannel *>(this->statusChannel_.get()))
    {
        this->statusSignals_.managedConnect(tc->streamStatusChanged, [this] {
            this->updateStreamInfo();
        });
        this->statusSignals_.managedConnect(tc->userStateChanged, [this] {
            this->updateSubscriberState();
        });
    }
    this->updateStreamInfo();
    this->updateSubscriberState();
}

void WatchPane::updateStreamInfo()
{
    auto *tc = dynamic_cast<TwitchChannel *>(this->statusChannel_.get());
    if (tc == nullptr)
    {
        this->infoText_.clear();
        this->liveLabel_->clear();
        this->viewersLabel_->clear();
        this->categoryLabel_->clear();
        this->infoLabel_->setToolTip({});
        this->updateInfoElide();
        return;
    }

    QString tooltip;
    {
        auto status = tc->accessStreamStatus();
        this->liveLabel_->setText(
            status->live ? QStringLiteral("🔴 %1").arg(status->uptime)
                         : QStringLiteral("offline"));
        this->viewersLabel_->setText(
            status->live ? QStringLiteral("%1 viewers")
                               .arg(QLocale().toString(status->viewerCount))
                         : QString());
        this->categoryLabel_->setText(status->game);
        this->infoText_ =
            getSettings()->watchShowTitle ? status->title : QString();
        tooltip = status->title;
        if (!status->game.isEmpty())
        {
            tooltip += QStringLiteral("\n") + status->game;
        }
    }

    this->infoLabel_->setToolTip(tooltip);
    this->liveLabel_->setToolTip(tooltip);
    this->categoryLabel_->setToolTip(tooltip);
    this->channelButton_->setToolTip(
        tooltip.isEmpty() ? QStringLiteral("Change channel")
                          : tooltip + QStringLiteral("\n\nClick to change "
                                                     "channel"));
    this->updateInfoElide();
}

void WatchPane::updateInfoElide()
{
    const auto width = this->infoLabel_->width();
    this->infoLabel_->setText(this->infoLabel_->fontMetrics().elidedText(
        this->infoText_, Qt::ElideRight, std::max(0, width)));
    this->updateSeparators();
}

bool WatchPane::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == this->watchButton_)
    {
        if (event->type() == QEvent::Enter)
        {
            // Ask Twitch for who's live now, so the list is fresh by the
            // time the popup opens.
            auto &feed = FollowingFeed::instance();
            if (!feed.isLoading())
            {
                feed.refresh();
            }
            if (this->picker_ == nullptr || !this->picker_->isVisible())
            {
                this->pickerOpenTimer_->start();
            }
        }
        else if (event->type() == QEvent::Leave)
        {
            this->pickerOpenTimer_->stop();
        }
    }
    if (watched == this->infoLabel_ && event->type() == QEvent::Resize)
    {
        this->updateInfoElide();
    }
    if (watched == this->statusLabel_ &&
        event->type() == QEvent::MouseButtonRelease)
    {
        Q_EMIT this->proxySettingsRequested();
        return true;
    }
    if (watched == this->chat_ && event->type() == QEvent::Resize)
    {
        this->updateChatDelayLabel();
    }
    if (watched == this->videoColumn_ &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Move))
    {
        Q_EMIT this->videoGeometryChanged();
    }
    if (watched == this->video_)
    {
        switch (event->type())
        {
            case QEvent::Resize:
                this->playButton_->move(
                    (this->video_->width() - this->playButton_->width()) / 2,
                    (this->video_->height() - this->playButton_->height()) / 2);
                break;
            case QEvent::MouseMove:
                // Shown while the mouse moves; fades after it rests.
                this->hoverTimer_->start();
                this->updatePlayButton();
                break;
            case QEvent::Leave:
                this->hoverTimer_->stop();
                this->updatePlayButton();
                break;
            default:
                break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void WatchPane::setQuality(const QString &quality)
{
    if (this->config_.quality == quality)
    {
        return;
    }
    this->config_.quality = quality;
    this->logAd(QStringLiteral("Quality → %1").arg(quality));
    if (this->paneCount_ == 1)
    {
        // Single stream quality is remembered; multi-stream is per session.
        getSettings()->watchSingleQuality.setValue(quality);
    }
    // While paused, the new quality is picked up when playing again.
    if (!this->paused_ && !this->resolved_.variants.isEmpty())
    {
        this->playSelectedVariant();
    }
    this->updateHeader();
    Q_EMIT this->configChanged();
}

void WatchPane::setMuted(bool muted)
{
    this->config_.muted = muted;
    // During a hidden ad it stays muted; the choice applies afterwards.
    this->video_->setMuted(muted || this->adMode_ == AdMode::Hidden);
    // Muted shows as 0; the level is kept for unmuting.
    {
        QSignalBlocker block(this->volumeSlider_);
        this->volumeSlider_->setValue(muted ? 0 : this->config_.volume);
    }
    this->updateMuteButton();
}

void WatchPane::setVolume(int volume)
{
    volume = std::clamp(volume, 0, 100);
    if (volume == 0)
    {
        // Down to 0 mutes. Unmuting brings back the level from before
        // the drag (or the click / scroll that got here).
        if (!this->config_.muted)
        {
            if (this->volumeSlider_->isSliderDown() &&
                this->dragStartVolume_ > 0)
            {
                this->config_.volume = this->dragStartVolume_;
            }
            this->video_->setVolume(this->config_.volume);
            this->setMuted(true);
        }
        return;
    }
    this->config_.volume = volume;
    this->video_->setVolume(volume);
    if (this->config_.muted)
    {
        this->setMuted(false);
    }
}

void WatchPane::reload()
{
    this->logEvent(QStringLiteral("Reload"));
    this->requestReason_ = QStringLiteral("reload");
    this->startPlayback();
}

void WatchPane::stopPlayback()
{
    this->retryTimer_->stop();
    this->resolver_->cancel();
    this->resetAdState();
    this->video_->stop();
    this->adHistory_.reset();
}

void WatchPane::setPaused(bool paused)
{
    if (this->paused_ == paused)
    {
        return;
    }
    this->paused_ = paused;
    this->logEvent(paused ? QStringLiteral("Paused") : QStringLiteral("Play"));
    this->pauseButton_->setText(paused ? "▶" : "⏸");
    this->pauseButton_->setToolTip(paused ? "Play (jumps back to live)"
                                          : "Pause");

    this->playButton_->setPaused(paused);
    this->updatePlayButton();

    if (paused)
    {
        this->retryTimer_->stop();
        this->video_->setPaused(true);
        this->statusLabel_->setText("Paused");
        this->pausedFor_.start();
        this->failedWhilePaused_ = false;
        this->updateLatency();
        return;
    }

    // Resume at the live edge, not where we paused. mpv keeps downloading
    // while paused, so normally that's an instant jump within what's
    // downloaded. If it stopped (buffer full after a long pause) or the
    // connection dropped, reload the rendition instead.
    const double behind = this->video_->behindLive();
    const double pausedSecs =
        this->pausedFor_.isValid() ? this->pausedFor_.elapsed() / 1000.0 : 0;
    const bool keptUp = !this->failedWhilePaused_ && behind >= 0 &&
                        behind + DRIFT_SECONDS >= pausedSecs;
    this->video_->setPaused(false);
    if (keptUp && this->video_->seekToLive(this->liveMargin_))
    {
        this->steadyFor_.start();
        this->updateHeader();
        this->updateLatency();
        return;
    }
    if (!this->resolved_.variants.isEmpty())
    {
        this->playSelectedVariant();
    }
    else
    {
        this->requestReason_ = QStringLiteral("play after pause");
        this->startPlayback();
    }
}

void WatchPane::updateSubLoginHint()
{
    const bool loggedIn = hasWatchLogin();
    if (loggedIn != this->hadWatchLogin_)
    {
        this->hadWatchLogin_ = loggedIn;
        if (loggedIn && !this->paused_ && !this->config_.channel.isEmpty() &&
            isSubscribedTo(this->config_.channel))
        {
            // Just logged in: switch to the ad-free stream.
            this->requestReason_ = QStringLiteral("logged in");
            this->startPlayback();
        }
    }
    const bool show = !loggedIn && !this->config_.channel.isEmpty() &&
                      isSubscribedTo(this->config_.channel);
    if (show == this->subLoginButton_->isHidden())
    {
        this->subLoginButton_->setVisible(show);
        this->updateSeparators();
    }
}

void WatchPane::updateSubscriberState()
{
    auto *tc = dynamic_cast<TwitchChannel *>(this->statusChannel_.get());
    if (tc == nullptr || this->config_.channel.isEmpty())
    {
        this->updateSubLoginHint();
        return;
    }
    const auto sub = tc->isSubscriber();
    if (!sub.has_value() || *sub == isSubscribedTo(this->config_.channel))
    {
        this->updateSubLoginHint();
        return;
    }

    setSubscribedTo(this->config_.channel, *sub);
    this->updateSubLoginHint();
    if (hasWatchLogin() && !this->paused_)
    {
        // Switch between direct (subbed, no ads) and the proxies.
        this->requestReason_ = *sub ? QStringLiteral("subscribed")
                                    : QStringLiteral("not subscribed any more");
        this->startPlayback();
    }
}

void WatchPane::startPlayback()
{
    this->logEvent(QStringLiteral("Opening %1").arg(this->config_.channel));
    if (this->marginChannel_ != this->config_.channel)
    {
        // A new stream starts with the normal safe buffer.
        this->marginChannel_ = this->config_.channel;
        this->liveMargin_ = SAFE_MARGIN;
        // Until the new stream's delay is measured, chat isn't held back.
        this->chatDelayMs_ = 0;
        this->updateChatDelayLabel();
        this->video_->setRefillSeconds(2.0);
    }
    this->retryTimer_->stop();
    if (this->paused_)
    {
        this->paused_ = false;
        this->playButton_->setPaused(false);
        this->updatePlayButton();
        this->pauseButton_->setText("⏸");
        this->pauseButton_->setToolTip("Pause");
        this->video_->setPaused(false);
    }
    this->resolver_->cancel();
    this->resetAdState();
    if (this->adHistory_ != nullptr &&
        this->adHistory_->channel() != this->config_.channel)
    {
        this->adHistory_.reset();  // writes "=== Closed …"
    }
    this->resolved_ = {};
    this->currentVariantName_.clear();
    this->variantUrl_.clear();
    this->wallOffsets_.clear();
    this->latencyButton_->hide();
    this->updateSeparators();
    this->lastError_.clear();

    if (this->config_.channel.isEmpty())
    {
        this->video_->stop();
        this->stack_->setCurrentWidget(this->emptyPage_);
        this->updateHeader();
        return;
    }

    if (!this->video_->isAvailable())
    {
        this->showMessage(mpvLoadError().isEmpty()
                              ? QStringLiteral("The video player could not "
                                               "start.")
                              : mpvLoadError());
        this->updateHeader();
        return;
    }

    this->sources_ = buildStreamSources(this->config_.channel);
    this->sourceIndex_ = 0;
    if (this->adHistory_ == nullptr)
    {
        // A new channel: its ad log starts with the settings that matter.
        this->adHistory_ = std::make_unique<AdHistory>(this->config_.channel);
        this->logAd(adSettingsLine(this->sources_));
        this->requestReason_ = QStringLiteral("opening");
    }
    this->tryCurrentSource();
}

void WatchPane::tryCurrentSource()
{
    if (this->sourceIndex_ >= this->sources_.size())
    {
        this->video_->stop();
        this->logAd(QStringLiteral("Couldn't load the stream from any source"));
        this->showMessage(QStringLiteral("Couldn't load %1.\n%2")
                              .arg(this->config_.channel, this->lastError_));
        this->statusLabel_->setText("Failed");
        return;
    }

    const auto &source = this->sources_.at(this->sourceIndex_);
    this->statusLabel_->setText(
        QStringLiteral("Loading via %1…").arg(source.label));

    this->resolver_->resolve(
        this->config_.channel, source,
        [this](const StreamResolver::Result &result) {
            switch (result.outcome)
            {
                case StreamResolver::Outcome::Ok:
                    this->offlineChannel_.clear();
                    this->resolved_ = result.stream;
                    this->streamOpened_.start();
                    this->adMarkersSeen_.clear();
                    this->lastDiscontinuities_ = -1;
                    this->lastPrefetch_ = -1;
                    this->logStreamRequest(this->requestReason_.isEmpty()
                                               ? QStringLiteral("restart")
                                               : this->requestReason_,
                                           true);
                    this->requestReason_.clear();
                    this->playSelectedVariant();
                    break;

                case StreamResolver::Outcome::Offline:
                    if (this->offlineChannel_ !=
                        this->config_.channel.toLower())
                    {
                        this->logAd(QStringLiteral("Channel is offline"));
                    }
                    this->offlineChannel_ = this->config_.channel.toLower();
                    this->requestReason_ = QStringLiteral("back online");
                    this->video_->stop();
                    this->showMessage(QStringLiteral("%1 is offline.\nChecking "
                                                     "again every minute.")
                                          .arg(this->config_.channel));
                    this->statusLabel_->setText("Offline");
                    this->retryTimer_->start(OFFLINE_RETRY_MS);
                    break;

                case StreamResolver::Outcome::Failed:
                    this->logAd(
                        QStringLiteral("Stream request failed: via %1: %2")
                            .arg(this->mainSourceLabel(), result.error));
                    this->sourceFailed(result.error);
                    break;
            }
        });
}

void WatchPane::logStreamRequest(const QString &why, bool toAdHistory)
{
    auto log = [&](const QString &text) {
        if (toAdHistory)
        {
            this->logAd(text);
        }
        else
        {
            this->logEvent(text);
        }
    };
    const auto host = this->resolved_.variants.isEmpty()
                          ? QStringLiteral("?")
                          : QUrl(this->resolved_.variants.first().url).host();
    log(QStringLiteral("Stream request (%1): via %2 · quality %3 · playlist "
                       "from %4")
            .arg(why, this->mainSourceLabel(), this->config_.quality, host));
    log(QStringLiteral("Token: %1")
            .arg(this->resolved_.tokenFlags.isEmpty()
                     ? QStringLiteral("not in the playlist address (proxy)")
                     : this->resolved_.tokenFlags));
    if (!this->resolved_.twitchInfo.isEmpty())
    {
        log(QStringLiteral("Twitch info: %1").arg(this->resolved_.twitchInfo));
    }
}

void WatchPane::sourceFailed(const QString &reason)
{
    this->logEvent(QStringLiteral("Source failed: %1").arg(reason));
    if (this->sourceIndex_ < this->sources_.size())
    {
        this->lastError_ = QStringLiteral("%1: %2").arg(
            this->sources_.at(this->sourceIndex_).label, reason);
    }
    this->sourceIndex_++;
    this->resolved_ = {};
    if (this->requestReason_.isEmpty())
    {
        this->requestReason_ = QStringLiteral("previous source failed");
    }
    this->tryCurrentSource();
}

void WatchPane::playSelectedVariant()
{
    if (this->adMode_ == AdMode::Swap && !this->swapUrl_.isEmpty())
    {
        // During an ad the backup copy stands in for the stream.
        this->video_->play(this->swapUrl_, {}, this->liveMargin_);
        this->steadyFor_.start();
        this->updateHeader();
        return;
    }
    const auto *variant =
        pickVariant(this->resolved_.variants, this->config_.quality);
    if (variant == nullptr)
    {
        this->sourceFailed("No playable rendition");
        return;
    }
    this->currentVariantName_ = variant->name;
    if (this->variantUrl_ != variant->url)
    {
        this->variantUrl_ = variant->url;
        this->wallOffsets_.clear();
        QTimer::singleShot(3000, this, [this] {
            this->pollPlaylistEdge();
        });
    }
    this->video_->play(variant->url, this->resolved_.mpvHttpProxy,
                       this->liveMargin_);
    this->steadyFor_.start();
    this->updateHeader();
}

void WatchPane::updateLatency()
{
    if (this->paused_)
    {
        // No point counting while paused; pulse "Paused" instead.
        if (this->latencyButton_->graphicsEffect() == nullptr)
        {
            this->latencyButton_->setGraphicsEffect(
                new QGraphicsOpacityEffect(this->latencyButton_));
            this->pausedPulse_->start();
        }
        const QString text = QStringLiteral("⏸ Paused");
        if (this->latencyButton_->text() != text)
        {
            this->latencyButton_->setText(text);
            this->latencyButton_->setToolTip(
                "Paused. Click to play (jumps back to live)");
            this->latencyButton_->setStyleSheet(
                "color: #d8d8e0; font-weight: bold;");
            this->latencyButton_->setCursor(Qt::PointingHandCursor);
        }
        if (this->latencyButton_->isHidden())
        {
            this->latencyButton_->show();
            this->updateSeparators();
        }
        return;
    }
    if (this->latencyButton_->graphicsEffect() != nullptr)
    {
        this->pausedPulse_->stop();
        this->latencyButton_->setGraphicsEffect(nullptr);
    }

    const bool playing = this->stack_->currentWidget() == this->video_ &&
                         !this->variantUrl_.isEmpty();
    double position = 0;
    double cacheEnd = 0;
    if (!playing || !this->video_->liveTimes(position, cacheEnd))
    {
        if (!this->latencyButton_->isHidden())
        {
            this->latencyButton_->hide();
            this->updateSeparators();
        }
        return;
    }

    const double behind = std::max(0.0, cacheEnd - position);
    const double extra = std::max(0.0, behind - this->liveMargin_);
    const bool drifted = extra > DRIFT_SECONDS;

    QString text = QStringLiteral("⏱ …");
    QString tooltip = QStringLiteral("Measuring the delay…");
    if (!this->wallOffsets_.isEmpty())
    {
        // The real time the frame on screen was made, from Twitch's segment
        // timestamps, against your clock.
        const double latency = (QDateTime::currentMSecsSinceEpoch() -
                                (this->wallOffset_ + qint64(position * 1000))) /
                               1000.0;
        if (latency > -2 && latency < 600)
        {
            const int delayMs = std::clamp(int(latency * 1000), 0, 20000);
            if (std::abs(delayMs - this->chatDelayMs_) >= 50)
            {
                this->chatDelayMs_ = delayMs;
                this->updateChatDelayLabel();
            }
            text =
                QStringLiteral("⏱ %1s").arg(std::max(0.0, latency), 0, 'f', 2);
            tooltip = QStringLiteral("Delay to the streamer: %1s\n%2s "
                                     "behind the newest video downloaded")
                          .arg(std::max(0.0, latency), 0, 'f', 2)
                          .arg(behind, 0, 'f', 2);
        }
        else
        {
            text = QStringLiteral("⏱ ?");
            tooltip = QStringLiteral("Can't measure the delay: your PC's "
                                     "clock looks wrong");
        }
    }
    tooltip += drifted ? QStringLiteral("\nClick to jump to live")
                       : QStringLiteral("\nAt live");

    if (this->latencyButton_->text() != text)
    {
        this->latencyButton_->setText(text);
    }
    if (this->latencyButton_->toolTip() != tooltip)
    {
        this->latencyButton_->setToolTip(tooltip);
    }
    const auto style =
        drifted ? QStringLiteral("color: #ffa94d; font-weight: bold;")
                : QStringLiteral("color: #b8b8c4;");
    if (this->latencyButton_->styleSheet() != style)
    {
        this->latencyButton_->setStyleSheet(style);
        this->latencyButton_->setCursor(drifted ? Qt::PointingHandCursor
                                                : Qt::ArrowCursor);
    }
    if (this->latencyButton_->isHidden())
    {
        this->latencyButton_->show();
        this->updateSeparators();
    }
}

void WatchPane::updateSeparators()
{
    bool anyBefore = !this->latencyButton_->isHidden();
    for (const auto &[line, item] : this->separators_)
    {
        bool shown = !item->isHidden();
        if (item == this->infoLabel_)
        {
            shown = shown && !this->infoText_.isEmpty();
        }
        else if (auto *label = qobject_cast<QLabel *>(item))
        {
            shown = shown && !label->text().isEmpty();
        }
        line->setVisible(shown && anyBefore);
        anyBefore = anyBefore || shown;
    }
}

void WatchPane::jumpToLive()
{
    if (this->paused_)
    {
        this->setPaused(false);  // resumes at live
        return;
    }
    this->logEvent(QStringLiteral("Jump to live"));
    this->steadyFor_.start();
    if (!this->video_->seekToLive(this->liveMargin_))
    {
        // Nothing downloaded to jump into: reopen the rendition.
        this->logEvent(
            QStringLiteral("Nothing buffered to jump into: reopening"));
        this->playSelectedVariant();
    }
    this->updateLatency();
}

void WatchPane::pollPlaylistEdge()
{
    if (this->variantUrl_.isEmpty() || !this->isVisible() ||
        this->stack_->currentWidget() != this->video_)
    {
        return;
    }

    // Twitch stamps every segment with the time it was made
    // (#EXT-X-PROGRAM-DATE-TIME). Now minus the end of the newest one is
    // the stream delay; the ⏱ adds how far behind that we're playing.
    const auto &proxy = this->resolved_.mpvHttpProxy;
    if (proxy.isEmpty())
    {
        this->nam_->setProxy(QNetworkProxy(QNetworkProxy::DefaultProxy));
    }
    else
    {
        // Fetch it the same way mpv does.
        QUrl p(proxy);
        this->nam_->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, p.host(),
                                           quint16(p.port(8080)), p.userName(),
                                           p.password()));
    }

    QNetworkRequest req{QUrl(this->variantUrl_)};
    req.setTransferTimeout(5000);
    auto *reply = this->nam_->get(req);
    const auto url = this->variantUrl_;
    QElapsedTimer took;
    took.start();
    QObject::connect(
        reply, &QNetworkReply::finished, this, [this, reply, url, took] {
            reply->deleteLater();
            this->lastPlaylistMs_ = took.elapsed();
            if (reply->error() != QNetworkReply::NoError)
            {
                this->logEvent(
                    QStringLiteral("Playlist check failed after %1 ms: %2")
                        .arg(this->lastPlaylistMs_)
                        .arg(reply->errorString()));
            }
            else if (this->lastPlaylistMs_ > 2000)
            {
                this->logEvent(QStringLiteral("Slow playlist check: %1 ms")
                                   .arg(this->lastPlaylistMs_));
            }
            if (reply->error() != QNetworkReply::NoError ||
                url != this->variantUrl_)
            {
                return;
            }
            QDateTime pending;
            QDateTime newest;
            double duration = 0;
            double newestDuration = 0;
            const auto lines = QString::fromUtf8(reply->readAll()).split('\n');
            for (auto line : lines)
            {
                line = line.trimmed();
                if (line.startsWith("#EXT-X-PROGRAM-DATE-TIME:"))
                {
                    pending =
                        QDateTime::fromString(line.mid(25), Qt::ISODateWithMs);
                }
                else if (line.startsWith("#EXTINF:"))
                {
                    duration = line.mid(8).section(',', 0, 0).toDouble();
                }
                else if (!line.isEmpty() && !line.startsWith('#'))
                {
                    if (pending.isValid())
                    {
                        newest = pending;
                        newestDuration = duration;
                    }
                    pending = {};
                }
            }
            if (!newest.isValid())
            {
                return;
            }
            // The newest segment's end is the newest video there is; when mpv
            // has it, its end in the stream's timeline is the buffer's end.
            double position = 0;
            double cacheEnd = 0;
            if (!this->video_->liveTimes(position, cacheEnd) || cacheEnd <= 0)
            {
                return;
            }
            const qint64 edgeEnd =
                newest.toMSecsSinceEpoch() + qint64(newestDuration * 1000);
            this->wallOffsets_.append(edgeEnd - qint64(cacheEnd * 1000));
            while (this->wallOffsets_.size() > 7)
            {
                this->wallOffsets_.removeFirst();
            }
            // The median shrugs off a poll that caught a segment mpv hadn't
            // downloaded yet.
            auto sorted = this->wallOffsets_;
            std::sort(sorted.begin(), sorted.end());
            this->wallOffset_ = sorted.at(sorted.size() / 2);
            this->updateLatency();
        });
}

void WatchPane::openPicker(bool pinned)
{
    if (this->picker_ == nullptr)
    {
        this->picker_ = new StreamPicker(this->watchButton_);
        QObject::connect(this->picker_, &StreamPicker::channelChosen, this,
                         [this](const QString &login) {
                             if (login == this->config_.channel)
                             {
                                 return;
                             }
                             // Same position, quality and volume; new
                             // channel (and chat).
                             auto config = this->config_;
                             config.channel = login;
                             this->setConfig(config);
                             WatchDialog::rememberChannels({login});
                             Q_EMIT this->configChanged();
                         });
    }
    this->picker_->setCurrentChannel(this->config_.channel);
    this->picker_->open(pinned);
}

void WatchPane::pollAds()
{
    auto *s = getSettings();
    if (this->variantUrl_.isEmpty() || this->config_.channel.isEmpty() ||
        this->adPollInFlight_)
    {
        return;
    }
    if (!s->watchVideoSwap && !s->watchHideAds)
    {
        if (this->adMode_ != AdMode::None)
        {
            this->endAdHandling();
        }
        return;
    }
    if (this->sourceIndex_ < this->sources_.size() &&
        this->sources_.at(this->sourceIndex_).kind ==
            StreamSource::Kind::DirectSub)
    {
        return;  // subbed: no ads
    }

    // The normal stream's playlist, fetched the way mpv fetches it.
    const auto &proxy = this->resolved_.mpvHttpProxy;
    if (proxy.isEmpty())
    {
        this->adNam_->setProxy(QNetworkProxy(QNetworkProxy::DefaultProxy));
    }
    else
    {
        QUrl p(proxy);
        this->adNam_->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, p.host(),
                                             quint16(p.port(8080)),
                                             p.userName(), p.password()));
    }
    QNetworkRequest req{QUrl(this->variantUrl_)};
    req.setTransferTimeout(5000);
    auto *reply = this->adNam_->get(req);
    this->adPollInFlight_ = true;
    const auto url = this->variantUrl_;
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        this->adPollInFlight_ = false;
        if (reply->error() != QNetworkReply::NoError ||
            url != this->variantUrl_)
        {
            return;
        }
        const auto check = checkPlaylistForAds(reply->readAll());
        // Diagnostics: every ad marker as it first appears (with how far
        // ahead of the newest segment it starts), stream breaks and
        // prefetch segments.
        for (const auto &marker : check.markers)
        {
            const auto key = marker.id.isEmpty() ? marker.line : marker.id;
            if (this->adMarkersSeen_.contains(key))
            {
                continue;
            }
            this->adMarkersSeen_.insert(key);
            const auto lead = adMarkerLead(check.newestSegment, marker.start);
            this->logAd(
                QStringLiteral("Ad marker appeared%1: %2")
                    .arg(lead.isEmpty() ? lead : " " + lead, marker.line));
        }
        if (this->lastDiscontinuities_ >= 0 &&
            check.discontinuities != this->lastDiscontinuities_)
        {
            this->logEvent(
                QStringLiteral("Stream breaks (DISCONTINUITY) in the playlist: "
                               "%1")
                    .arg(check.discontinuities));
        }
        this->lastDiscontinuities_ = check.discontinuities;
        if (check.prefetch != this->lastPrefetch_ &&
            (this->lastPrefetch_ < 0 || this->adInMain_ || check.ad))
        {
            this->logEvent(
                QStringLiteral("Prefetch segments: %1").arg(check.prefetch));
        }
        this->lastPrefetch_ = check.prefetch;
        if (check.ad)
        {
            if (!this->adInMain_)
            {
                // Where the ad came from: the source this stream was opened
                // through, and the host its playlist is fetched from.
                this->logAd(QStringLiteral("Ad break started: via %1 · "
                                           "playlist from %2 · %3")
                                .arg(this->mainSourceLabel(), QUrl(url).host(),
                                     check.reason));
                this->logEvent(
                    QStringLiteral("Ad context: quality %1 · %2 s after "
                                   "opening the stream")
                        .arg(this->currentVariantName_)
                        .arg(this->streamOpened_.isValid()
                                 ? this->streamOpened_.elapsed() / 1000
                                 : -1));
                // Drops a pending "ad over" from a break that came back.
                this->swapGeneration_++;
            }
            this->setAdInMain(true);
            if (this->adMode_ == AdMode::None && !this->adGaveUp_)
            {
                this->handleAdStart(check.secondsLeft);
            }
            else if (this->adMode_ == AdMode::Hidden)
            {
                this->hideForAd(check.secondsLeft);  // updates the countdown
            }
            return;
        }
        if (!this->adInMain_)
        {
            return;
        }
        // We play a few seconds behind the newest video: wait until the ad
        // has played out there too before switching back. mpv's measure is
        // only used when it's sensible (it can read hours right after an
        // ad); otherwise our own delay.
        int waitMs = -1;
        QString note;
        if (this->adMode_ != AdMode::None)
        {
            double behind = this->video_->behindLive();
            if (behind < 0 || behind > MAX_AD_RETURN_BEHIND)
            {
                behind = this->liveMargin_;
            }
            waitMs = int((std::max(this->liveMargin_, behind) + 2.0) * 1000);
            note = QStringLiteral(" · %1 in %2 s")
                       .arg(this->adMode_ == AdMode::Hidden
                                ? QStringLiteral("showing the stream")
                                : QStringLiteral("back to the stream"))
                       .arg((waitMs + 500) / 1000);
        }
        this->setAdInMain(false, note);
        this->adGaveUp_ = false;
        if (this->adMode_ == AdMode::None)
        {
            return;
        }
        this->adReturnGuard_->start();
        const int generation = ++this->swapGeneration_;
        QTimer::singleShot(waitMs, this, [this, generation] {
            if (generation == this->swapGeneration_ && !this->adInMain_)
            {
                this->endAdHandling();
            }
        });
    });

    // While swapped: the backup can start showing ads too.
    if (this->adMode_ == AdMode::Swap && !this->swapUrl_.isEmpty())
    {
        QNetworkRequest swapReq{QUrl(this->swapUrl_)};
        swapReq.setTransferTimeout(5000);
        auto *swapReply = this->swapNam_->get(swapReq);
        const auto swapUrl = this->swapUrl_;
        QObject::connect(
            swapReply, &QNetworkReply::finished, this,
            [this, swapReply, swapUrl] {
                swapReply->deleteLater();
                if (swapReply->error() != QNetworkReply::NoError ||
                    this->adMode_ != AdMode::Swap || swapUrl != this->swapUrl_)
                {
                    return;
                }
                const auto swapCheck =
                    checkPlaylistForAds(swapReply->readAll());
                if (swapCheck.ad)
                {
                    this->logAd(QStringLiteral("%1: has ads too (%2)")
                                    .arg(swapLogName(this->swapLabel_),
                                         swapCheck.reason));
                    this->swapIndex_++;
                    this->trySwap();
                }
            });
    }
}

void WatchPane::handleAdStart(double secondsLeft)
{
    auto *s = getSettings();
    if (s->watchVideoSwap)
    {
        this->swapSources_.clear();
        for (auto line : s->watchVideoSwapPlayers.getValue().split('\n'))
        {
            line = line.trimmed();
            if (!line.isEmpty() && !line.startsWith('#'))
            {
                this->swapSources_.append(videoSwapSource(line));
            }
        }
        if (!this->swapSources_.isEmpty())
        {
            this->swapIndex_ = 0;
            this->trySwap();
            return;
        }
    }
    this->giveUpOnAd(secondsLeft);
}

void WatchPane::trySwap()
{
    if (!this->adInMain_)
    {
        return;  // already over
    }
    if (this->swapIndex_ >= this->swapSources_.size())
    {
        this->logAd(QStringLiteral("No ad-free backup"));
        this->giveUpOnAd(-1);
        return;
    }

    const int generation = ++this->swapGeneration_;
    const auto source = this->swapSources_.at(this->swapIndex_);
    this->swapResolver_->resolve(
        this->config_.channel, source,
        [this, generation, source](const StreamResolver::Result &result) {
            if (generation != this->swapGeneration_ || !this->adInMain_)
            {
                return;
            }
            const StreamVariant *variant =
                result.outcome == StreamResolver::Outcome::Ok
                    ? pickVariant(result.stream.variants, this->config_.quality)
                    : nullptr;
            if (variant == nullptr)
            {
                this->logAd(QStringLiteral("%1: failed (%2)")
                                .arg(swapLogName(source.label), result.error));
                this->swapIndex_++;
                this->trySwap();
                return;
            }

            // Only switch to it if it's ad-free right now.
            QNetworkRequest req{QUrl(variant->url)};
            req.setTransferTimeout(5000);
            auto *reply = this->swapNam_->get(req);
            const auto url = variant->url;
            QElapsedTimer asked;
            asked.start();
            if (!result.stream.tokenFlags.isEmpty())
            {
                this->logEvent(
                    QStringLiteral("Ad: %1 token: %2")
                        .arg(source.label, result.stream.tokenFlags));
            }
            QObject::connect(
                reply, &QNetworkReply::finished, this,
                [this, reply, url, generation, asked, label = source.label] {
                    reply->deleteLater();
                    this->logEvent(QStringLiteral("Ad: %1 playlist answered in "
                                                  "%2 ms")
                                       .arg(label)
                                       .arg(asked.elapsed()));
                    if (generation != this->swapGeneration_ || !this->adInMain_)
                    {
                        return;
                    }
                    if (reply->error() != QNetworkReply::NoError)
                    {
                        this->logAd(
                            QStringLiteral("%1: failed (%2)")
                                .arg(swapLogName(label), reply->errorString()));
                        this->swapIndex_++;
                        this->trySwap();
                        return;
                    }
                    const auto check = checkPlaylistForAds(reply->readAll());
                    if (check.ad)
                    {
                        this->logAd(QStringLiteral("%1: has ads too (%2)")
                                        .arg(swapLogName(label), check.reason));
                        this->swapIndex_++;
                        this->trySwap();
                        return;
                    }
                    this->startSwap(url, label);
                });
        });
}

void WatchPane::startSwap(const QString &url, const QString &label)
{
    if (this->adMode_ == AdMode::Hidden)
    {
        this->video_->setMuted(this->config_.muted);
        this->showVideo();
    }
    this->adMode_ = AdMode::Swap;
    this->swapUrl_ = url;
    this->swapLabel_ = label;
    this->logAd(QStringLiteral("%1: playing").arg(swapLogName(label)));
    if (!this->swapLimit_->isActive())
    {
        this->swapLimit_->start();
    }
    this->noteAdState();
    this->playSelectedVariant();
}

void WatchPane::giveUpOnAd(double secondsLeft)
{
    this->logAd(getSettings()->watchHideAds
                    ? QStringLiteral("Hiding the stream until the ad is over")
                    : QStringLiteral("Playing the ad (hiding ads is off)"));
    this->adGaveUp_ = true;
    this->swapLimit_->stop();
    const bool wasSwapped = this->adMode_ == AdMode::Swap;
    if (getSettings()->watchHideAds)
    {
        this->hideForAd(secondsLeft);
    }
    else
    {
        this->adMode_ = AdMode::None;
    }
    this->swapUrl_.clear();
    this->noteAdState();
    if (wasSwapped)
    {
        // Back to the normal stream (hidden, if hiding ads).
        this->playSelectedVariant();
    }
    this->updateHeader();
}

void WatchPane::hideForAd(double secondsLeft)
{
    this->adMode_ = AdMode::Hidden;
    this->video_->setMuted(true);
    QString text = QStringLiteral("Ad break\nThe stream comes back when "
                                  "it's over");
    if (secondsLeft > 0)
    {
        text +=
            QStringLiteral(" (about %1 s)").arg(int(std::ceil(secondsLeft)));
    }
    // Which source the ad came through (a proxy, or Twitch directly).
    if (const auto source = this->mainSourceLabel(); !source.isEmpty())
    {
        text += QStringLiteral("\nvia %1").arg(source);
    }
    this->showMessage(text);
    this->noteAdState();
    this->updateHeader();
}

void WatchPane::endAdHandling(const QString &why)
{
    const auto mode = this->adMode_;
    this->adReturnGuard_->stop();
    this->swapGeneration_++;
    this->swapResolver_->cancel();
    this->swapLimit_->stop();
    this->adMode_ = AdMode::None;
    this->adGaveUp_ = false;
    this->swapUrl_.clear();
    if (mode == AdMode::Hidden)
    {
        this->video_->setMuted(this->config_.muted);
        this->showVideo();
        this->logAd(QStringLiteral("Showing the stream again%1").arg(why));
    }
    else if (mode == AdMode::Swap)
    {
        this->logAd(QStringLiteral("Back to the stream%1").arg(why));
        this->playSelectedVariant();
    }
    this->noteAdState();
    this->updateHeader();
}

void WatchPane::resetAdState()
{
    if (this->swapResolver_ == nullptr)
    {
        return;  // not set up yet
    }
    this->swapGeneration_++;
    this->swapResolver_->cancel();
    this->swapLimit_->stop();
    if (this->adReturnGuard_ != nullptr)
    {
        this->adReturnGuard_->stop();
    }
    if (this->adMode_ == AdMode::Hidden)
    {
        this->video_->setMuted(this->config_.muted);
    }
    this->adMode_ = AdMode::None;
    this->setAdInMain(false);
    this->adGaveUp_ = false;
    this->swapUrl_.clear();
    this->noteAdState();
}

void WatchPane::showMessage(const QString &text)
{
    this->message_->setText(text);
    this->stack_->setCurrentWidget(this->message_);
}

void WatchPane::showVideo()
{
    this->stack_->setCurrentWidget(this->video_);
}

void WatchPane::updateHeader()
{
    this->channelButton_->setText(this->config_.channel.isEmpty()
                                      ? QStringLiteral("Pick channel…")
                                      : this->config_.channel);
    this->qualityButton_->setText(this->config_.quality + " ▾");

    if (this->adMode_ == AdMode::Swap)
    {
        this->statusLabel_->setText(
            QStringLiteral("Ad · playing %1").arg(this->swapLabel_));
        this->statusLabel_->setToolTip(
            "Twitch is showing an ad, so this pane plays a backup copy of the "
            "stream (asked for as another Twitch player) until it's over.");
    }
    else if (this->adMode_ == AdMode::Hidden)
    {
        this->statusLabel_->setText(QStringLiteral("Ad break · hidden"));
        this->statusLabel_->setToolTip(
            "Twitch is showing an ad: the video is hidden and muted until "
            "it's over.");
    }
    else if (!this->currentVariantName_.isEmpty() &&
             this->sourceIndex_ < this->sources_.size())
    {
        this->statusLabel_->setToolTip("Proxy settings and status");
        this->statusLabel_->setText(
            QStringLiteral("%1 · via %2")
                .arg(this->currentVariantName_,
                     this->sources_.at(this->sourceIndex_).label));
    }
    this->updateSeparators();
}

void WatchPane::updateCaptions()
{
    if (this->video_ == nullptr)
    {
        return;
    }
    const QString track = this->config_.channel.isEmpty()
                              ? QString()
                              : this->video_->captionTrack();
    const bool has = !track.isEmpty();
    if (this->ccButton_->isHidden() == has)
    {
        this->ccButton_->setVisible(has);
    }
    if (this->ccButton_->isChecked() != this->captionsOn_)
    {
        this->ccButton_->setChecked(this->captionsOn_);
    }
    this->ccButton_->setToolTip(this->captionsOn_ ? "Hide captions"
                                                  : "Show captions");
    this->video_->showCaptions(this->captionsOn_ ? track : QString());
}

void WatchPane::updateMuteButton()
{
    this->muteButton_->setText(this->config_.muted ? "🔇" : "🔊");
    this->muteButton_->setToolTip(this->config_.muted ? "Unmute" : "Mute");
}

void WatchPane::showQualityMenu()
{
    QMenu menu(this);
    QStringList available;
    for (const auto &v : this->resolved_.variants)
    {
        available << v.name;
    }

    for (const auto &q : qualityNames())
    {
        auto *action = menu.addAction(q, this, [this, q] {
            this->setQuality(q);
        });
        action->setCheckable(true);
        action->setChecked(q == this->config_.quality);
    }
    if (!available.isEmpty())
    {
        menu.addSeparator();
        auto *info = menu.addAction("Stream has: " + available.join(", "));
        info->setEnabled(false);
    }
    menu.exec(this->qualityButton_->mapToGlobal(
        this->qualityButton_->rect().bottomLeft()));
}

void WatchPane::logEvent(const QString &text)
{
    if (this->diagnostics_ != nullptr)
    {
        this->diagnostics_->event(text);
    }
}

void WatchPane::logAd(const QString &text)
{
    this->logEvent(text);
    if (this->adHistory_ != nullptr)
    {
        this->adHistory_->event(text);
    }
}

void WatchPane::setAdInMain(bool inAd, const QString &note)
{
    if (inAd == this->adInMain_)
    {
        return;
    }
    this->adInMain_ = inAd;
    if (inAd)
    {
        this->adBreakTimer_.start();
        if (this->adReturnGuard_ != nullptr)
        {
            this->adReturnGuard_->stop();
        }
    }
    else
    {
        this->logAd(QStringLiteral("Ad break over (%1 s)%2")
                        .arg((this->adBreakTimer_.elapsed() + 500) / 1000)
                        .arg(note));
    }
    this->noteAdState();
}

void WatchPane::noteAdState()
{
    if (this->adHistory_ == nullptr)
    {
        return;
    }
    this->adHistory_->setAdState(
        this->adInMain_,
        this->adMode_ == AdMode::Swap     ? AdHistory::Display::Backup
        : this->adMode_ == AdMode::Hidden ? AdHistory::Display::Hidden
                                          : AdHistory::Display::Shown);
}

void WatchPane::setRecording(bool recording, bool reveal)
{
    if (recording == (this->diagnostics_ != nullptr))
    {
        return;
    }
    if (recording)
    {
        this->diagnostics_ =
            new WatchDiagnostics(this->video_, this->config_.channel, this);
        this->diagnostics_->downloaded = [this] {
            return this->bytesDownloaded_;
        };
        this->diagnostics_->context = [this] {
            QString text = this->statusLabel_->text();
            if (this->lastPlaylistMs_ >= 0)
            {
                text += QStringLiteral(" · playlist %1 ms")
                            .arg(this->lastPlaylistMs_);
            }
            return text;
        };
        this->diagnostics_->event(
            QStringLiteral("Recording started · %1 · volume %2%3")
                .arg(this->config_.quality)
                .arg(this->config_.volume)
                .arg(this->config_.muted ? " (muted)" : ""));
        {
            // Diagnostics: the ad settings and the stream as it is now.
            this->diagnostics_->event(adSettingsLine(this->sources_));
            this->diagnostics_->event(QStringLiteral(
                "Streamer ad breaks: not recorded here (Chatterino has no "
                "Twitch live-events connection for them)"));
            if (!this->resolved_.variants.isEmpty())
            {
                this->logStreamRequest(
                    QStringLiteral("already playing when recording started"),
                    false);
            }
        }
        this->recLabel_->setText("● REC");
        this->recLabel_->show();
        this->markButton_->setEnabled(true);
        this->markButton_->setToolTip(
            "Click when you see a stutter: writes MARK into the log");
    }
    else
    {
        const QString file = this->diagnostics_->filePath();
        delete this->diagnostics_;
        this->diagnostics_ = nullptr;
        if (reveal)
        {
            WatchDiagnostics::reveal(file);
        }
        this->recLabel_->hide();
        this->markButton_->setEnabled(false);
        this->markButton_->setToolTip(
            "Mark a stutter in the diagnostics log (start recording in ⋯)");
    }
    this->updateSeparators();
}

void WatchPane::updateChatDelayLabel()
{
    const bool show = this->syncChat_ && this->chatDelayMs_ > 0;
    if (show)
    {
        this->chatDelayLabel_->setText(
            QStringLiteral("chat −%1s")
                .arg(this->chatDelayMs_ / 1000.0, 0, 'f', 1));
        this->chatDelayLabel_->adjustSize();
        // Top right of the chat, clear of the scrollbar.
        this->chatDelayLabel_->move(
            this->chat_->width() - this->chatDelayLabel_->width() - 14, 4);
        this->chatDelayLabel_->raise();
    }
    this->chatDelayLabel_->setVisible(show);
}

void WatchPane::updatePlayButton()
{
    // Solid while paused (so you can tell) or while the mouse moves inside
    // the ring around the middle; a faint hint while it moves anywhere else
    // over the video; hidden once the mouse rests or leaves.
    const QPoint offset = this->video_->mapFromGlobal(QCursor::pos()) -
                          this->video_->rect().center();
    const int ring = PlayButton::RING_RADIUS;
    const bool inRing =
        offset.x() * offset.x() + offset.y() * offset.y() <= ring * ring;
    const bool moving =
        this->video_->underMouse() &&
        (this->hoverTimer_->isActive() || this->playButton_->isHovered());
    double level = 0;
    if (this->video_->isVisible())
    {
        if (this->paused_ ||
            (moving && (inRing || this->playButton_->isHovered())))
        {
            level = 1;
        }
        else if (moving)
        {
            level = PLAY_HINT_LEVEL;
        }
    }
    this->playButton_->setLevel(level);
}

void WatchPane::showMenu(const QPoint &globalPos, bool quickControls)
{
    QMenu menu(this);
    if (quickControls)
    {
        menu.addAction(this->paused_ ? "▶  Play" : "⏸  Pause", this, [this] {
            this->setPaused(!this->paused_);
        });
        menu.addAction("⏱  Jump to live", this, [this] {
            this->jumpToLive();
        });
        menu.addAction(this->config_.muted ? "🔊  Unmute" : "🔇  Mute", this,
                       [this] {
                           this->setMuted(!this->config_.muted);
                           Q_EMIT this->configChanged();
                       });
        menu.addAction("⟳  Reload", this, [this] {
            this->reload();
        });
        menu.addSeparator();
    }
    menu.addAction("Change channel / quality…", this, [this] {
        Q_EMIT this->replaceRequested(this->index_);
    });

    if (this->paneCount_ > 1)
    {
        auto *swap = menu.addMenu("Swap with");
        for (int i = 0; i < this->paneCount_; i++)
        {
            if (i == this->index_)
            {
                continue;
            }
            swap->addAction(QStringLiteral("Pane %1").arg(i + 1), this,
                            [this, i] {
                                Q_EMIT this->swapRequested(this->index_, i);
                            });
        }
    }

    auto *chatActions = menu.addMenu("Chat");
    auto *sync = chatActions->addAction("Sync chat to the video", this, [this] {
        this->syncChat_ = !this->syncChat_;
        this->logEvent(this->syncChat_ ? QStringLiteral("Chat sync on")
                                       : QStringLiteral("Chat sync off"));
        this->updateChatDelayLabel();
    });
    sync->setCheckable(true);
    sync->setChecked(this->syncChat_);
    chatActions->addSeparator();
    chatActions->addAction("Search…", this, [this] {
        this->chat_->showSearch(true);
    });
    chatActions->addAction("Chatters", this, [this] {
        this->chat_->openChatterList();
    });
    chatActions->addAction("Pop out chat", this, [this] {
        this->chat_->popup();
    });
    chatActions->addAction("Open channel in browser", this, [this] {
        this->chat_->openInBrowser();
    });
    chatActions->addSeparator();
    auto *modMode = chatActions->addAction("Moderation mode", this, [this] {
        this->chat_->setModerationMode(!this->chat_->getModerationMode());
    });
    modMode->setCheckable(true);
    modMode->setChecked(this->chat_->getModerationMode());
    chatActions->addAction("Reload emotes", this, [this] {
        this->chat_->reloadEmotes();
    });
    chatActions->addAction("Clear messages", this, [this] {
        this->chat_->clear();
    });
    chatActions->addAction("Reconnect", this, [this] {
        this->chat_->reconnect();
    });

    auto *chatMenu = menu.addMenu("Chat position");
    auto addPlacement = [&](const QString &name, ChatPlacement p) {
        auto *a = chatMenu->addAction(name, this, [this, p] {
            this->setChatPlacement(p);
            this->fitVideo();
        });
        a->setCheckable(true);
        a->setChecked(this->placement_ == p);
    };
    addPlacement("Below video", ChatPlacement::Below);
    addPlacement("Right of video", ChatPlacement::Right);
    addPlacement("Left of video", ChatPlacement::Left);

    menu.addAction("Fit video to 16:9 (shows chat again)", this, [this] {
        this->chatCollapsed_ = false;
        this->fitVideo();
    });
    if (!quickControls)
    {
        menu.addAction("Reload", this, [this] {
            this->reload();
        });
    }
    menu.addSeparator();
    auto *record = menu.addAction("Record diagnostics", this, [this] {
        this->setRecording(this->diagnostics_ == nullptr);
    });
    record->setCheckable(true);
    record->setChecked(this->diagnostics_ != nullptr);
    menu.addAction("Open diagnostics folder", this, [] {
        QDir().mkpath(WatchDiagnostics::folder());
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(WatchDiagnostics::folder()));
    });
    menu.addAction("Open ad logs folder", this, [] {
        QDir().mkpath(AdHistory::folder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(AdHistory::folder()));
    });
    menu.addSeparator();
    menu.addAction("Full screen (double-click video)", this, [this] {
        Q_EMIT this->fullscreenRequested();
    });

    menu.exec(globalPos);
}

void WatchPane::setChatPlacement(ChatPlacement placement)
{
    this->placement_ = placement;
    if (placement == ChatPlacement::Below)
    {
        this->splitter_->setOrientation(Qt::Vertical);
        this->splitter_->insertWidget(0, this->videoColumn_);
    }
    else
    {
        this->splitter_->setOrientation(Qt::Horizontal);
        if (placement == ChatPlacement::Right)
        {
            this->splitter_->insertWidget(0, this->videoColumn_);
        }
        else
        {
            this->splitter_->insertWidget(0, this->chat_);
        }
    }
    this->splitter_->setStretchFactor(
        this->splitter_->indexOf(this->videoColumn_), 0);
    this->splitter_->setStretchFactor(this->splitter_->indexOf(this->chat_), 1);

    // The chat can be dragged all the way to the edge (hidden); the video
    // cannot. Indexes change with the order, so set this every time.
    this->splitter_->setCollapsible(
        this->splitter_->indexOf(this->videoColumn_), false);
    this->splitter_->setCollapsible(this->splitter_->indexOf(this->chat_),
                                    true);
}

ChatPlacement WatchPane::chatPlacement() const
{
    return this->placement_;
}

double WatchPane::bytesDownloaded() const
{
    return this->bytesDownloaded_;
}

QString WatchPane::formatBytes(double bytes)
{
    const double mb = bytes / 1e6;
    if (mb >= 1000)
    {
        return QString::number(mb / 1000, 'f', 1) + " GB";
    }
    return QString::number(mb, 'f', mb < 10 ? 1 : 0) + " MB";
}

QJsonObject WatchPane::dividerState() const
{
    return {
        {"chat", this->manualChatSize_},
        {"collapsed", this->chatCollapsed_},
    };
}

void WatchPane::restoreDividerState(const QJsonObject &state)
{
    this->chatCollapsed_ = state["collapsed"].toBool(false);
    this->manualChatSize_ = state["chat"].toInt(-1);
    this->applySizes();
}

int WatchPane::handleSpace() const
{
    // setSizes() shares out the splitter minus its handle; sizes that add up
    // to more get scaled down, which shrank the chat a little on every
    // resize.
    return this->splitter_->count() > 1 ? this->splitter_->handleWidth() : 0;
}

QList<int> WatchPane::fitSizes() const
{
    const bool below = this->placement_ == ChatPlacement::Below;
    const int w = this->splitter_->width() - (below ? 0 : this->handleSpace());
    const int h = this->splitter_->height() - (below ? this->handleSpace() : 0);
    const int minChat = 160;
    QList<int> sizes;
    if (this->placement_ == ChatPlacement::Below)
    {
        int videoH = w * 9 / 16 + HEADER_HEIGHT + CONTROLS_HEIGHT;
        videoH = std::clamp(videoH, 90, std::max(90, h - minChat));
        sizes = {videoH, h - videoH};
    }
    else
    {
        // 16:9 for the height, but leave chat at least a quarter of the
        // width (on a DualUp: 1920px video, 640px chat).
        int videoW = (h - HEADER_HEIGHT - CONTROLS_HEIGHT) * 16 / 9;
        videoW = std::min(videoW, w * 3 / 4);
        videoW = std::clamp(videoW, 160, std::max(160, w - minChat));
        sizes = {videoW, w - videoW};
        if (this->placement_ == ChatPlacement::Left)
        {
            std::swap(sizes[0], sizes[1]);
        }
    }
    return sizes;
}

void WatchPane::fitVideo()
{
    this->manualChatSize_ = -1;
    this->applySizes();
}

void WatchPane::refit()
{
    this->applySizes();
}

void WatchPane::applySizes()
{
    const int w = this->splitter_->width();
    const int h = this->splitter_->height();
    if (w <= 0 || h <= 0)
    {
        return;
    }

    const int total = (this->placement_ == ChatPlacement::Below ? h : w) -
                      this->handleSpace();
    QList<int> sizes;
    if (this->chatCollapsed_)
    {
        // Keep the chat hidden if it was dragged away.
        sizes = {total, 0};
    }
    else if (this->manualChatSize_ > 0)
    {
        // Your chat size; the video takes whatever the window gained/lost.
        const int chat =
            std::clamp(this->manualChatSize_, 60, std::max(60, total - 90));
        sizes = {total - chat, chat};
    }
    else
    {
        this->splitter_->setSizes(this->fitSizes());
        return;
    }
    if (this->placement_ == ChatPlacement::Left)
    {
        std::swap(sizes[0], sizes[1]);
    }
    this->splitter_->setSizes(sizes);
}

int WatchPane::videoRightInWindow() const
{
    if (!this->isVisible())
    {
        return 0;
    }
    return this->videoColumn_
        ->mapTo(this->window(), QPoint(this->videoColumn_->width(), 0))
        .x();
}

void WatchPane::fitWindowToVideo(int attempt, double share)
{
    auto *win = this->window();
    const bool canResize = win != nullptr && !win->isMaximized() &&
                           !win->isFullScreen() && attempt < 5;
    if (!canResize)
    {
        if (attempt == 0)
        {
            // Can't change the window: move the divider instead.
            this->chatCollapsed_ = false;
            this->fitVideo();
        }
        return;
    }

    // The chat keeps its size when the window changes.
    this->chatCollapsed_ = false;
    if (const int size = this->chatSize(); size > 0)
    {
        this->manualChatSize_ = size;
    }

    const int have = this->stack_->height();
    const int need = this->videoColumn_->width() * 9 / 16;
    const int missing = need - have;
    if (std::abs(missing) <= 1)
    {
        return;
    }

    // With several rows, only part of the window's extra height reaches
    // this pane (share); ask for that much more, and check again after.
    int delta = int(std::lround(missing / std::max(0.1, share)));
    const QRect frame = win->frameGeometry();
    if (auto *screen = win->screen())
    {
        const QRect avail = screen->availableGeometry();
        delta = std::min(delta, avail.bottom() - frame.bottom());
    }
    const int newHeight = std::max(win->minimumHeight(), win->height() + delta);
    delta = newHeight - win->height();
    if (delta == 0)
    {
        return;
    }
    win->resize(win->width(), newHeight);

    // Let the splitters settle, then measure how much this pane gained.
    QTimer::singleShot(80, this, [this, attempt, share, have, delta] {
        const int gained = this->stack_->height() - have;
        const double observed = double(gained) / double(delta);
        this->fitWindowToVideo(attempt + 1, observed > 0.05 ? observed : share);
    });
}

bool WatchPane::chatBelow() const
{
    return this->placement_ == ChatPlacement::Below;
}

int WatchPane::chatSize() const
{
    if (this->chatCollapsed_ || !this->chat_->isVisible())
    {
        return -1;
    }
    const auto sizes = this->splitter_->sizes();
    const auto i = this->splitter_->indexOf(this->chat_);
    if (i < 0 || i >= sizes.size() || sizes[i] <= 0)
    {
        return -1;
    }
    return sizes[i];
}

void WatchPane::snapChatDivider()
{
    auto *handle =
        dynamic_cast<ChatSplitterHandle *>(this->splitter_->handle(1));
    if (handle == nullptr)
    {
        return;
    }
    const int current = this->chatSize();
    if (handle->freeDrag() || current < 0)
    {
        handle->setSnapped(false);
        return;
    }

    // Candidates: this pane's 16:9 fit, and the chats of the other streams
    // in this window that sit on the same kind of side.
    const auto chatIndex = this->splitter_->indexOf(this->chat_);
    QList<int> targets;
    const auto fit = this->fitSizes();
    if (chatIndex >= 0 && chatIndex < fit.size())
    {
        targets.append(fit[chatIndex]);
    }
    for (auto *other : allPanes())
    {
        if (other != this && other->window() == this->window() &&
            other->isVisible() && other->chatBelow() == this->chatBelow())
        {
            const int size = other->chatSize();
            if (size > 0)
            {
                targets.append(size);
            }
        }
    }

    int best = -1;
    for (int t : targets)
    {
        if (std::abs(t - current) <= SNAP_DISTANCE &&
            (best < 0 || std::abs(t - current) < std::abs(best - current)))
        {
            best = t;
        }
    }
    handle->setSnapped(best >= 0);
    if (best < 0 || best == current)
    {
        return;
    }

    auto sizes = this->splitter_->sizes();
    if (sizes.size() != 2)
    {
        return;
    }
    const int total = sizes[0] + sizes[1];
    sizes[chatIndex] = best;
    sizes[1 - chatIndex] = total - best;
    this->splitter_->setSizes(sizes);
}

void WatchPane::setActive(bool active)
{
    this->active_ = active;
    // Every bar is purple; the active pane (Ctrl+R / Ctrl+M) isn't marked.
    this->header_->setStyleSheet("#watchPaneHeader { background: #3a2a5c; }");
}

}  // namespace chatterino::watch
