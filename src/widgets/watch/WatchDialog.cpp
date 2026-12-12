// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/WatchDialog.hpp"

#include "Application.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "singletons/Settings.hpp"
#include "widgets/watch/FollowingFeed.hpp"
#include "widgets/watch/JumpSlider.hpp"
#include "widgets/watch/LayoutPicker.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace chatterino::watch {

namespace {

constexpr int MAX_RECENT = 40;
constexpr int MAX_POSITIONS = 4;
constexpr int SLOT_STRIP_HEIGHT = 26;
constexpr int SEARCH_DELAY_MS = 300;
constexpr int SEARCH_RESULTS = 20;

}  // namespace

int paneCount(WatchLayout layout)
{
    switch (layout)
    {
        case WatchLayout::Single:
        case WatchLayout::SingleSide:
            return 1;
        case WatchLayout::Dual:
        case WatchLayout::DualStacked:
            return 2;
        case WatchLayout::Triple:
            return 3;
        case WatchLayout::Quad:
            return 4;
    }
    return 1;
}

QString layoutName(WatchLayout layout)
{
    switch (layout)
    {
        case WatchLayout::Single:
            return QStringLiteral("1 stream · chat below");
        case WatchLayout::SingleSide:
            return QStringLiteral("1 stream · chat beside");
        case WatchLayout::Dual:
            return QStringLiteral("2 side by side");
        case WatchLayout::DualStacked:
            return QStringLiteral("2 stacked · chat beside");
        case WatchLayout::Triple:
            return QStringLiteral("3 streams");
        case WatchLayout::Quad:
            return QStringLiteral("4 streams (2×2)");
    }
    return {};
}

QJsonObject loadWatchSession()
{
    return QJsonDocument::fromJson(
               getSettings()->watchLastSession.getValue().toUtf8())
        .object();
}

void saveWatchSession(const QJsonObject &session)
{
    getSettings()->watchLastSession.setValue(QString::fromUtf8(
        QJsonDocument(session).toJson(QJsonDocument::Compact)));
}

WatchRequest requestFromSession(const QJsonObject &session)
{
    WatchRequest req;
    req.layout =
        static_cast<WatchLayout>(std::clamp(session["layout"].toInt(0), 0, 5));
    for (const auto &v : session["panes"].toArray())
    {
        req.panes.append(PaneConfig::fromJson(v.toObject()));
    }
    return req;
}

QStringList WatchDialog::recentChannels()
{
    QStringList out;
    for (const auto &v : loadWatchSession()["recent"].toArray())
    {
        out << v.toString();
    }
    return out;
}

void WatchDialog::rememberChannels(const QStringList &channels)
{
    auto recent = recentChannels();
    for (auto it = channels.rbegin(); it != channels.rend(); ++it)
    {
        auto name = it->trimmed().toLower();
        if (name.isEmpty())
        {
            continue;
        }
        recent.removeAll(name);
        recent.prepend(name);
    }
    while (recent.size() > MAX_RECENT)
    {
        recent.removeLast();
    }

    auto session = loadWatchSession();
    session["recent"] = QJsonArray::fromStringList(recent);
    saveWatchSession(session);
}

WatchDialog::WatchDialog(const WatchRequest &prefill, QWidget *parent)
    : QDialog(parent)
    , layout_(prefill.layout)
{
    this->setWindowTitle("Watch");
    this->build(true);

    for (int i = 0; i < prefill.panes.size() && i < MAX_POSITIONS; i++)
    {
        const auto &config = prefill.panes[i];
        if (!config.channel.isEmpty())
        {
            this->assigned_[i + 1] = config.channel.toLower();
        }
        auto &slot = this->slotControls_[i + 1];
        slot.mute->setChecked(config.muted);
        slot.volume->setValue(config.volume);
    }

    this->setLayoutChoice(prefill.layout);
    this->resize(940, 700);
}

WatchDialog::WatchDialog(int paneIndex, const PaneConfig &current,
                         QWidget *parent)
    : QDialog(parent)
    , replaceMode_(true)
    , replaceIndex_(paneIndex)
{
    this->setWindowTitle(QStringLiteral("Replace pane %1").arg(paneIndex + 1));
    this->build(false);

    if (!current.channel.isEmpty())
    {
        this->assigned_[1] = current.channel.toLower();
    }
    auto &slot = this->slotControls_[1];
    slot.quality->setCurrentText(current.quality);
    slot.qualityTouched = true;
    slot.mute->setChecked(current.muted);
    slot.volume->setValue(current.volume);

    this->setLayoutChoice(WatchLayout::SingleSide);
    this->resize(860, 600);
}

void WatchDialog::build(bool withLayoutPicker)
{
    auto *root = new QVBoxLayout(this);

    if (withLayoutPicker)
    {
        auto *title = new QLabel("<b>Layout</b>");
        root->addWidget(title);

        auto *layoutRow = new QHBoxLayout;
        this->layoutGroup_ = new QButtonGroup(this);
        for (auto l : allLayouts())
        {
            // A small picture of the layout, its name underneath.
            QIcon icon;
            icon.addPixmap(layoutIcon(l, QSize(72, 45), false, 2.0),
                           QIcon::Normal, QIcon::Off);
            icon.addPixmap(layoutIcon(l, QSize(72, 45), true, 2.0),
                           QIcon::Normal, QIcon::On);
            auto *button = new QToolButton;
            button->setIcon(icon);
            button->setIconSize(QSize(72, 45));
            button->setText(layoutName(l));
            button->setToolTip(layoutName(l));
            button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            button->setCheckable(true);
            button->setCursor(Qt::PointingHandCursor);
            button->setStyleSheet(
                "QToolButton { border: 2px solid transparent; "
                "border-radius: 6px; padding: 4px; font-size: 11px; }"
                "QToolButton:hover { background: rgba(255, 255, 255, 18); }"
                "QToolButton:checked { border-color: #9147ff; "
                "background: rgba(145, 71, 255, 40); }");
            this->layoutGroup_->addButton(button, static_cast<int>(l));
            layoutRow->addWidget(button);
        }
        layoutRow->addStretch(1);
        root->addLayout(layoutRow);

        this->makeDefault_ = new QCheckBox(
            "Make this layout my default (for clicks in the Following tab)");
        root->addWidget(this->makeDefault_);

        QObject::connect(
            this->layoutGroup_, &QButtonGroup::idClicked, this, [this](int id) {
                this->setLayoutChoice(static_cast<WatchLayout>(id));
            });
        root->addSpacing(6);
    }

    auto *columns = new QHBoxLayout;
    root->addLayout(columns, 1);

    // Left: streams to pick from.
    auto *left = new QVBoxLayout;
    columns->addLayout(left, 3);

    auto scrollFor = [](CardGrid *grid) {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(grid);
        return scroll;
    };

    auto *liveTitle = new QHBoxLayout;
    liveTitle->addWidget(new QLabel("<b>Live now</b> · channels you follow"));
    liveTitle->addStretch(1);
    this->liveStatus_ = new QLabel;
    this->liveStatus_->setStyleSheet("color: gray;");
    liveTitle->addWidget(this->liveStatus_);
    left->addLayout(liveTitle);

    this->liveGrid_ = new CardGrid;
    this->liveGrid_->onCardCreated = [this](StreamCard *card) {
        this->setupCard(card);
    };
    left->addWidget(scrollFor(this->liveGrid_), 3);

    left->addSpacing(4);
    left->addWidget(new QLabel("<b>Other channels</b>"));
    this->searchBox_ = new QLineEdit;
    this->searchBox_->setPlaceholderText(
        "Type a channel name (Enter puts the first match in a position)");
    this->searchBox_->setClearButtonEnabled(true);
    left->addWidget(this->searchBox_);

    this->searchGrid_ = new CardGrid;
    this->searchGrid_->setEmptyText(
        "Channels you don't follow: type a name to search.");
    this->searchGrid_->onCardCreated = [this](StreamCard *card) {
        this->setupCard(card);
    };
    left->addWidget(scrollFor(this->searchGrid_), 2);

    this->searchTimer_ = new QTimer(this);
    this->searchTimer_->setSingleShot(true);
    this->searchTimer_->setInterval(SEARCH_DELAY_MS);
    QObject::connect(this->searchTimer_, &QTimer::timeout, this,
                     &WatchDialog::search);
    QObject::connect(this->searchBox_, &QLineEdit::textEdited, this, [this] {
        this->searchTimer_->start();
    });
    QObject::connect(this->searchBox_, &QLineEdit::returnPressed, this, [this] {
        // Search now if the timer hasn't fired yet, so Enter right after
        // typing still uses the typed name.
        if (this->searchTimer_->isActive())
        {
            this->searchTimer_->stop();
            this->search();
        }
        auto cards = this->searchGrid_->cards();
        if (!cards.isEmpty())
        {
            this->placeSomewhere(cards.first()->info().login);
        }
    });

    // Right: where they go.
    auto *right = new QVBoxLayout;
    columns->addSpacing(8);
    columns->addLayout(right, 2);

    right->addWidget(new QLabel(
        this->replaceMode_
            ? QStringLiteral("<b>Pane %1</b>").arg(this->replaceIndex_ + 1)
            : QStringLiteral("<b>Positions</b>")));
    this->diagram_ = new LayoutDiagram;
    this->diagram_->setClickable(true);
    this->diagram_->setPositionColours(true);
    this->diagram_->setBottomReserve(SLOT_STRIP_HEIGHT + 4);
    this->diagram_->setMinimumSize(340, 260);
    this->diagram_->installEventFilter(this);
    right->addWidget(this->diagram_, 1);

    QObject::connect(this->diagram_, &LayoutDiagram::positionClicked, this,
                     &WatchDialog::positionClicked);
    QObject::connect(this->diagram_, &LayoutDiagram::positionRightClicked, this,
                     &WatchDialog::clearPosition);

    for (int position = 1; position <= MAX_POSITIONS; position++)
    {
        Slot slot;
        slot.strip = new QWidget(this->diagram_);
        slot.strip->setObjectName("slotStrip");
        slot.strip->setStyleSheet(
            "#slotStrip { background: rgba(0, 0, 0, 120); "
            "border-radius: 4px; }");
        auto *row = new QHBoxLayout(slot.strip);
        row->setContentsMargins(3, 2, 3, 2);
        row->setSpacing(3);

        slot.quality = new QComboBox;
        slot.quality->addItems(qualityNames());
        slot.quality->setToolTip("Quality");
        slot.quality->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        row->addWidget(slot.quality);

        slot.mute = new QToolButton;
        slot.mute->setCheckable(true);
        slot.mute->setAutoRaise(true);
        slot.mute->setText("🔊");
        slot.mute->setToolTip("Mute");
        QObject::connect(slot.mute, &QToolButton::toggled, slot.mute,
                         [mute = slot.mute](bool muted) {
                             mute->setText(muted ? "🔇" : "🔊");
                         });
        row->addWidget(slot.mute);

        slot.volume = new JumpSlider(Qt::Horizontal);
        slot.volume->setRange(0, 100);
        slot.volume->setValue(100);
        slot.volume->setToolTip("Volume");
        row->addWidget(slot.volume, 1);

        slot.clear = new QToolButton(this->diagram_);
        slot.clear->setText("✕");
        slot.clear->setAutoRaise(true);
        slot.clear->setCursor(Qt::PointingHandCursor);
        slot.clear->setToolTip("Empty this position (or right-click it)");
        slot.clear->setStyleSheet(
            "QToolButton { background: rgba(0, 0, 0, 140); color: white; "
            "border-radius: 4px; padding: 0 4px; }"
            "QToolButton:hover { background: rgba(0, 0, 0, 210); }");
        QObject::connect(slot.clear, &QToolButton::clicked, this,
                         [this, position] {
                             this->clearPosition(position);
                         });

        QObject::connect(
            slot.quality, &QComboBox::activated, this, [this, position] {
                this->slotControls_[position].qualityTouched = true;
            });
        this->slotControls_.insert(position, slot);
    }

    this->hint_ = new QLabel;
    this->hint_->setWordWrap(true);
    right->addWidget(this->hint_);

    this->qualityHint_ = new QLabel;
    this->qualityHint_->setWordWrap(true);
    this->qualityHint_->setStyleSheet("color: gray;");
    right->addWidget(this->qualityHint_);

    auto *buttons = new QDialogButtonBox;
    auto *watch = buttons->addButton("Watch", QDialogButtonBox::AcceptRole);
    watch->setDefault(false);
    watch->setAutoDefault(false);
    auto *cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setAutoDefault(false);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this,
                     &WatchDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this,
                     &WatchDialog::reject);
    root->addWidget(buttons);

    auto &feed = FollowingFeed::instance();
    QObject::connect(&feed, &FollowingFeed::updated, this, [this] {
        this->fillLive();
    });
    QObject::connect(&feed, &FollowingFeed::imagesChanged, this, [this] {
        this->updateLiveImages();
    });
    this->fillLive();

    this->searchBox_->setFocus();
}

int WatchDialog::positionCount() const
{
    return this->replaceMode_ ? 1 : paneCount(this->layout_);
}

void WatchDialog::showEvent(QShowEvent *event)
{
    FollowingFeed::instance().setViewVisible(this, true);
    QDialog::showEvent(event);
}

void WatchDialog::hideEvent(QHideEvent *event)
{
    FollowingFeed::instance().setViewVisible(this, false);
    QDialog::hideEvent(event);
}

bool WatchDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == this->diagram_ && event->type() == QEvent::Resize)
    {
        this->placeSlotControls();
    }
    return QDialog::eventFilter(watched, event);
}

void WatchDialog::setLayoutChoice(WatchLayout layout)
{
    this->layout_ = layout;
    if (this->layoutGroup_ != nullptr)
    {
        if (auto *b = this->layoutGroup_->button(static_cast<int>(layout)))
        {
            b->setChecked(true);
        }
    }
    this->diagram_->setLayoutKind(layout);

    const int count = this->positionCount();
    if (this->replaceMode_)
    {
        this->qualityHint_->clear();
    }
    else if (layout == WatchLayout::Triple)
    {
        this->qualityHint_->setText(
            "Positions 1 and 2 sit side by side with their chats underneath. "
            "Position 3 gets a wide row with its chat beside it. Every pane "
            "starts at 720p.");
    }
    else if (count > 1)
    {
        this->qualityHint_->setText(
            "With more than one stream every pane starts at 720p. Changes here "
            "only apply to this session.");
    }
    else
    {
        this->qualityHint_->setText(
            "Single stream quality is remembered for next time.");
    }
    if (this->selectedPosition_ > count)
    {
        this->selectedPosition_ = 0;
    }

    this->applyDefaultQualities();
    this->placeSlotControls();
    this->refresh();
}

void WatchDialog::applyDefaultQualities()
{
    if (this->replaceMode_)
    {
        return;
    }

    const bool single = paneCount(this->layout_) == 1;
    const auto quality = single ? getSettings()->watchSingleQuality.getValue()
                                : QUALITY_MULTI_DEFAULT;
    for (auto &slot : this->slotControls_)
    {
        if (!slot.qualityTouched)
        {
            slot.quality->setCurrentText(
                qualityNames().contains(quality) ? quality : QUALITY_SOURCE);
        }
    }
}

void WatchDialog::placeSlotControls()
{
    const int count = this->positionCount();
    for (auto it = this->slotControls_.begin(); it != this->slotControls_.end();
         ++it)
    {
        const int position = it.key();
        auto &slot = it.value();
        const auto box = this->diagram_->videoRect(position);
        const bool visible = position <= count && !box.isEmpty();
        slot.strip->setVisible(visible);
        if (!visible)
        {
            slot.clear->hide();
            continue;
        }
        slot.strip->setGeometry(box.x() + 4,
                                box.bottom() - SLOT_STRIP_HEIGHT - 3,
                                box.width() - 8, SLOT_STRIP_HEIGHT);
        const auto clearSize = slot.clear->sizeHint();
        slot.clear->setGeometry(box.right() - clearSize.width() - 4,
                                box.y() + 4, clearSize.width(),
                                clearSize.height());
        slot.clear->setVisible(this->assigned_.contains(position));
        slot.clear->raise();
    }
}

void WatchDialog::setupCard(StreamCard *card)
{
    card->onClick = [this, card] {
        this->cardClicked(card->info().login);
    };
    card->onDoubleClick = [this, card] {
        this->cardDoubleClicked(card->info().login);
    };
}

void WatchDialog::fillLive()
{
    auto &feed = FollowingFeed::instance();

    if (!feed.isLoggedIn())
    {
        this->liveStatus_->clear();
        this->liveGrid_->setEmptyText(
            "Log in to Twitch in Chatterino to see the channels you follow.");
    }
    else if (!feed.errorText().isEmpty())
    {
        this->liveStatus_->setText("Couldn't refresh");
        this->liveGrid_->setEmptyText(feed.errorText());
    }
    else if (feed.isLoading() && feed.streams().isEmpty())
    {
        this->liveStatus_->setText("Loading…");
        this->liveGrid_->setEmptyText("Loading…");
    }
    else
    {
        this->liveStatus_->setText(
            feed.streams().isEmpty()
                ? QString()
                : QStringLiteral("%1 live").arg(feed.streams().size()));
        this->liveGrid_->setEmptyText(
            "None of the channels you follow are live right now.");
    }

    // Favourites first, then by viewers (the feed's order).
    QList<CardInfo> favourites;
    QList<CardInfo> others;
    for (const auto &s : feed.streams())
    {
        CardInfo info;
        info.login = s.login;
        info.displayName = s.displayName;
        info.title = s.title;
        info.game = s.game;
        info.live = true;
        info.viewers = s.viewers;
        (isFavouriteChannel(s.login) ? favourites : others).append(info);
    }
    this->liveGrid_->setEntries(favourites + others);
    this->updateLiveImages();
    this->refresh();
}

void WatchDialog::updateLiveImages()
{
    auto &feed = FollowingFeed::instance();
    for (auto *card : this->liveGrid_->cards())
    {
        auto pixmap = feed.thumbnail(card->info().login);
        if (!pixmap.isNull())
        {
            card->setImage(pixmap);
        }
    }
}

void WatchDialog::search()
{
    auto query = this->searchBox_->text().trimmed().toLower();
    // Accept pasted links like twitch.tv/name
    if (query.contains('/'))
    {
        query = query.section('/', -1);
    }
    const int generation = ++this->searchGeneration_;

    if (query.isEmpty())
    {
        this->searchGrid_->setEmptyText(
            "Channels you don't follow: type a name to search.");
        this->searchGrid_->setEntries({});
        return;
    }

    // Until Twitch answers (or if it can't), offer the name as typed.
    CardInfo typed;
    typed.login = query;
    typed.typed = true;
    this->showSearchResults({typed});

    QPointer self(this);
    getHelix()->searchChannels(
        query, SEARCH_RESULTS,
        [self, generation, query](const auto &channels) {
            if (self == nullptr || generation != self->searchGeneration_)
            {
                return;
            }
            QList<CardInfo> live;
            QList<CardInfo> offline;
            bool exact = false;
            QHash<QString, QString> avatars;
            for (const auto &c : channels)
            {
                CardInfo info;
                info.login = c.login.toLower();
                info.displayName = c.displayName;
                info.title = c.title;
                info.game = c.gameName;
                info.live = c.isLive;
                exact = exact || info.login == query;
                auto avatar = c.profileImageUrl;
                avatar.replace("300x300", "150x150");
                avatars.insert(info.login, avatar);
                (info.live ? live : offline).append(info);
            }
            auto results = live + offline;
            if (!exact)
            {
                CardInfo typed;
                typed.login = query;
                typed.typed = true;
                results.prepend(typed);
            }
            self->showSearchResults(results);

            // Pictures: the stream preview for live channels, the profile
            // picture for the rest.
            const auto minute =
                QString::number(QDateTime::currentSecsSinceEpoch() / 60);
            for (const auto &info : results)
            {
                if (info.typed)
                {
                    continue;
                }
                const auto url =
                    info.live
                        ? QStringLiteral("https://static-cdn.jtvnw.net/"
                                         "previews-ttv/live_user_%1-320x180."
                                         "jpg?t=%2")
                              .arg(info.login, minute)
                        : avatars.value(info.login);
                if (url.isEmpty())
                {
                    continue;
                }
                if (self->images_.contains(url))
                {
                    if (auto *card = self->searchGrid_->card(info.login))
                    {
                        card->setImage(self->images_.value(url));
                    }
                    continue;
                }
                const auto login = info.login;
                FollowingFeed::instance().download(
                    url, [self, url, login](const QPixmap &pixmap) {
                        if (self == nullptr)
                        {
                            return;
                        }
                        self->images_.insert(url, pixmap);
                        if (auto *card = self->searchGrid_->card(login))
                        {
                            card->setImage(pixmap);
                        }
                    });
            }

            // Viewer counts for the live ones.
            QStringList liveLogins;
            for (const auto &info : live)
            {
                liveLogins << info.login;
            }
            if (liveLogins.isEmpty())
            {
                return;
            }
            getHelix()->fetchStreams(
                {}, liveLogins,
                [self, generation](const std::vector<HelixStream> &streams) {
                    if (self == nullptr ||
                        generation != self->searchGeneration_)
                    {
                        return;
                    }
                    for (const auto &stream : streams)
                    {
                        if (auto *card = self->searchGrid_->card(
                                stream.userLogin.toLower()))
                        {
                            auto info = card->info();
                            info.viewers = stream.viewerCount;
                            card->setInfo(info);
                        }
                    }
                },
                [] {}, [] {});
        },
        [self, generation](const QString &error) {
            if (self == nullptr || generation != self->searchGeneration_)
            {
                return;
            }
            self->searchGrid_->setEmptyText("Search failed: " + error);
        });
}

void WatchDialog::showSearchResults(QList<CardInfo> results)
{
    this->searchGrid_->setEntries(results);
    this->refresh();
}

void WatchDialog::cardClicked(const QString &login)
{
    if (this->replaceMode_)
    {
        this->place(1, login);
        return;
    }
    if (this->selectedPosition_ != 0)
    {
        const int position = this->selectedPosition_;
        this->selectedPosition_ = 0;
        this->place(position, login);
        return;
    }
    this->picked_ = this->picked_ == login ? QString() : login;
    this->refresh();
}

void WatchDialog::cardDoubleClicked(const QString &login)
{
    if (this->replaceMode_)
    {
        this->place(1, login);
        return;
    }
    // The first click of the double-click picked it (or placed it, if a
    // position was waiting); now drop it in the next empty position (no-op
    // if it's already in one).
    this->picked_.clear();
    this->placeSomewhere(login);
}

void WatchDialog::placeSomewhere(const QString &login)
{
    if (this->replaceMode_)
    {
        this->place(1, login);
        return;
    }
    if (this->selectedPosition_ != 0)
    {
        const int position = this->selectedPosition_;
        this->selectedPosition_ = 0;
        this->place(position, login);
        return;
    }
    for (int position = 1; position <= this->positionCount(); position++)
    {
        if (this->assigned_.value(position) == login)
        {
            return;  // already in
        }
    }
    for (int position = 1; position <= this->positionCount(); position++)
    {
        if (!this->assigned_.contains(position))
        {
            this->place(position, login);
            return;
        }
    }
    // All full: let them pick which one to replace.
    this->picked_ = login;
    this->refresh();
    this->hint_->setText(
        QStringLiteral("Every position is taken: click the one <b>%1</b> "
                       "should replace.")
            .arg(login));
}

void WatchDialog::positionClicked(int position)
{
    if (!this->picked_.isEmpty())
    {
        const auto login = this->picked_;
        this->picked_.clear();
        this->place(position, login);
        return;
    }
    this->selectedPosition_ =
        this->selectedPosition_ == position ? 0 : position;
    this->refresh();
}

void WatchDialog::place(int position, const QString &login)
{
    placeInSlots(this->assigned_, position, login);
    this->picked_.clear();
    this->selectedPosition_ = 0;
    this->refresh();
}

void WatchDialog::clearPosition(int position)
{
    this->assigned_.remove(position);
    if (this->selectedPosition_ == position)
    {
        this->selectedPosition_ = 0;
    }
    this->refresh();
}

void WatchDialog::refresh()
{
    const int count = this->positionCount();
    QMap<int, QString> shown;
    for (auto it = this->assigned_.begin(); it != this->assigned_.end(); ++it)
    {
        if (it.key() <= count)
        {
            shown.insert(it.key(), it.value());
        }
    }
    this->diagram_->setSlots(shown);
    this->diagram_->setHighlighted(this->selectedPosition_);
    this->diagram_->setPlacing(this->picked_);

    auto positionOf = [&](const QString &login) {
        for (auto it = shown.begin(); it != shown.end(); ++it)
        {
            if (it.value() == login)
            {
                return it.key();
            }
        }
        return 0;
    };
    for (auto *grid : {this->liveGrid_, this->searchGrid_})
    {
        for (auto *card : grid->cards())
        {
            const auto &login = card->info().login;
            card->setPosition(positionOf(login));
            card->setPicked(login == this->picked_);
        }
    }

    for (auto it = this->slotControls_.begin(); it != this->slotControls_.end();
         ++it)
    {
        it->clear->setVisible(it.key() <= count && shown.contains(it.key()) &&
                              !it->strip->isHidden());
    }

    if (this->replaceMode_)
    {
        this->hint_->setText(
            shown.isEmpty()
                ? QString("Click a stream to put it in this pane.")
                : QStringLiteral("<b>%1</b> goes in this pane. Click another "
                                 "stream to change it.")
                      .arg(shown.value(1)));
    }
    else if (!this->picked_.isEmpty())
    {
        this->hint_->setText(
            QStringLiteral("Now click the position for <b>%1</b>.")
                .arg(this->picked_));
    }
    else if (this->selectedPosition_ != 0)
    {
        this->hint_->setText(
            QStringLiteral("Now click the stream for position <b>%1</b>.")
                .arg(this->selectedPosition_));
    }
    else
    {
        this->hint_->setText(
            "Click a stream, then a position (or a position, then a stream). "
            "Double-click a stream to fill the next empty position. "
            "Right-click a position to empty it.");
    }
}

void WatchDialog::accept()
{
    // Empty panes open with a + to pick a stream later, but at least one
    // needs a channel.
    const auto req = this->result();
    bool any = false;
    for (const auto &p : req.panes)
    {
        any = any || !p.channel.isEmpty();
    }
    if (!any)
    {
        QMessageBox::information(this, "Watch",
                                 "Pick at least one stream: click its "
                                 "thumbnail, then a position.");
        return;
    }

    if (this->makeDefault_ != nullptr && this->makeDefault_->isChecked())
    {
        getSettings()->watchDefaultLayout = static_cast<int>(this->layout_);
    }

    if (!this->replaceMode_ && req.panes.size() == 1)
    {
        getSettings()->watchSingleQuality.setValue(req.panes[0].quality);
    }

    QStringList names;
    for (const auto &p : req.panes)
    {
        if (!p.channel.isEmpty())
        {
            names << p.channel;
        }
    }
    rememberChannels(names);

    QDialog::accept();
}

WatchRequest makeWatchRequest(WatchLayout layout,
                              const QMap<int, QString> &channels)
{
    WatchRequest req;
    req.layout = layout;
    const int count = paneCount(layout);
    const auto quality = count == 1
                             ? getSettings()->watchSingleQuality.getValue()
                             : QUALITY_MULTI_DEFAULT;
    for (int i = 1; i <= count; i++)
    {
        PaneConfig c;
        c.channel = channels.value(i).trimmed().toLower();
        c.quality = qualityNames().contains(quality) ? quality : QUALITY_SOURCE;
        req.panes.append(c);
    }
    return req;
}

WatchRequest WatchDialog::result() const
{
    WatchRequest req;
    req.layout = this->layout_;
    const int count = this->positionCount();
    for (int position = 1; position <= count; position++)
    {
        const auto &slot = this->slotControls_[position];
        PaneConfig c;
        c.channel = this->assigned_.value(position);
        c.quality = slot.quality->currentText();
        c.muted = slot.mute->isChecked();
        c.volume = slot.volume->value();
        req.panes.append(c);
    }
    return req;
}

}  // namespace chatterino::watch
