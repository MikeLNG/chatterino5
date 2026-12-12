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
const QSize LAYOUT_PICTURE(120, 75);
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
    if (session.contains("flipRows"))
    {
        req.flipRows = session["flipRows"].toBool();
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

    // The 3-stream flip: what the window has now if it's in that layout,
    // else what was last used for it.
    if (prefill.layout == WatchLayout::Triple && prefill.flipRows)
    {
        this->flipRows_ = *prefill.flipRows;
    }
    else
    {
        this->flipRows_ =
            loadWatchSession()["layoutStates"]
                .toObject()[QString::number(int(WatchLayout::Triple))]
                .toObject()["flipRows"]
                .toBool(false);
    }

    for (int i = 0; i < prefill.panes.size() && i < MAX_POSITIONS; i++)
    {
        const auto &config = prefill.panes[i];
        const auto login = config.channel.toLower();
        if (login.isEmpty())
        {
            continue;
        }
        this->assigned_[i + 1] = login;
        StreamSettings settings;
        settings.muted = config.muted;
        settings.volume = config.volume;
        this->settings_.insert(login, settings);
    }

    this->build(true);
    this->setLayoutChoice(prefill.layout);
    this->resize(940, 720);
}

WatchDialog::WatchDialog(int paneIndex, const PaneConfig &current,
                         QWidget *parent)
    : QDialog(parent)
    , replaceMode_(true)
    , replaceIndex_(paneIndex)
{
    this->setWindowTitle(QStringLiteral("Replace pane %1").arg(paneIndex + 1));
    this->replaceQuality_ = current.quality;

    const auto login = current.channel.toLower();
    if (!login.isEmpty())
    {
        this->assigned_[1] = login;
        StreamSettings settings;
        settings.quality = current.quality;
        settings.qualityTouched = true;
        settings.muted = current.muted;
        settings.volume = current.volume;
        this->settings_.insert(login, settings);
    }

    this->build(false);
    this->setLayoutChoice(WatchLayout::Single);
    this->resize(820, 620);
}

void WatchDialog::build(bool withLayoutPicker)
{
    auto *root = new QVBoxLayout(this);

    if (withLayoutPicker)
    {
        root->addWidget(
            new QLabel("<b>Layout</b> · click a stream, then the box for it"));

        auto *layoutRow = new QHBoxLayout;
        layoutRow->setSpacing(6);
        for (auto l : allLayouts())
        {
            // A picture of the layout (its boxes are the positions), its
            // name underneath.
            LayoutTile t;
            t.layout = l;
            t.tile = new QWidget;
            t.tile->setObjectName("layoutTile");
            t.tile->setCursor(Qt::PointingHandCursor);
            t.tile->setToolTip(layoutName(l));
            t.tile->installEventFilter(this);
            auto *v = new QVBoxLayout(t.tile);
            v->setContentsMargins(6, 6, 6, 4);
            v->setSpacing(3);

            t.diagram = new LayoutDiagram;
            t.diagram->setFixedSize(LAYOUT_PICTURE);
            t.diagram->setLayoutKind(l);
            t.diagram->setCompact(true);
            t.diagram->setClickable(true);
            t.diagram->setPositionColours(true);
            t.diagram->setRemovable(true);
            v->addWidget(t.diagram, 0, Qt::AlignHCenter);

            auto *name = new QLabel(layoutName(l));
            name->setAlignment(Qt::AlignCenter);
            name->setStyleSheet("font-size: 11px;");
            if (l == WatchLayout::Triple)
            {
                // The name centred, with ⇅ in the bottom-right corner.
                t.diagram->setFlipRows(this->flipRows_);
                auto *nameRow = new QGridLayout;
                nameRow->setContentsMargins(0, 0, 0, 0);
                nameRow->addWidget(name, 0, 0, Qt::AlignCenter);
                t.flip = new QToolButton;
                t.flip->setText("⇅");
                t.flip->setAutoRaise(true);
                t.flip->setCursor(Qt::PointingHandCursor);
                t.flip->setToolTip("Flip: the wide stream on top or bottom");
                t.flip->setFixedSize(20, 18);
                nameRow->addWidget(t.flip, 0, 0, Qt::AlignRight);
                v->addLayout(nameRow);
                auto *diagram = t.diagram;
                QObject::connect(t.flip, &QToolButton::clicked, this,
                                 [this, diagram] {
                                     this->flipRows_ = !this->flipRows_;
                                     diagram->setFlipRows(this->flipRows_);
                                 });
            }
            else
            {
                v->addWidget(name);
            }

            QObject::connect(t.diagram, &LayoutDiagram::positionClicked, this,
                             [this, l](int position) {
                                 this->positionClicked(l, position);
                             });
            QObject::connect(t.diagram, &LayoutDiagram::backgroundClicked, this,
                             [this, l] {
                                 this->setLayoutChoice(l);
                             });
            QObject::connect(t.diagram, &LayoutDiagram::positionRightClicked,
                             this, [this, l](int position) {
                                 if (l == this->layout_)
                                 {
                                     this->clearPosition(position);
                                 }
                             });
            QObject::connect(t.diagram, &LayoutDiagram::positionRemoveClicked,
                             this, [this](int position) {
                                 this->clearPosition(position);
                             });

            layoutRow->addWidget(t.tile);
            this->layoutTiles_.append(t);
        }
        layoutRow->addStretch(1);
        root->addLayout(layoutRow);

        this->hint_ = new QLabel;
        this->hint_->setWordWrap(true);
        root->addWidget(this->hint_);

        this->makeDefault_ = new QCheckBox(
            "Make this layout my default (for clicks in the Following tab)");
        root->addWidget(this->makeDefault_);
        root->addSpacing(4);
    }
    else
    {
        this->hint_ = new QLabel;
        this->hint_->setWordWrap(true);
        root->addWidget(this->hint_);
    }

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
    root->addLayout(liveTitle);

    this->liveGrid_ = new CardGrid;
    this->liveGrid_->onCardCreated = [this](StreamCard *card) {
        this->setupCard(card);
    };
    root->addWidget(scrollFor(this->liveGrid_), 3);

    root->addSpacing(4);
    root->addWidget(new QLabel("<b>Other channels</b>"));
    this->searchBox_ = new QLineEdit;
    this->searchBox_->setPlaceholderText(
        "Type a channel name (Enter puts the first match in a position)");
    this->searchBox_->setClearButtonEnabled(true);
    root->addWidget(this->searchBox_);

    this->searchGrid_ = new CardGrid;
    this->searchGrid_->setEmptyText(
        "Channels you don't follow: type a name to search.");
    this->searchGrid_->onCardCreated = [this](StreamCard *card) {
        this->setupCard(card);
    };
    root->addWidget(scrollFor(this->searchGrid_), 2);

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

    auto *bottom = new QHBoxLayout;
    this->qualityHint_ = new QLabel;
    this->qualityHint_->setWordWrap(true);
    this->qualityHint_->setStyleSheet("color: gray;");
    bottom->addWidget(this->qualityHint_, 1);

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
    bottom->addWidget(buttons);
    root->addLayout(bottom);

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
    // A click on a layout's name or margin picks that layout.
    if (event->type() == QEvent::MouseButtonPress)
    {
        for (const auto &t : this->layoutTiles_)
        {
            if (watched == t.tile)
            {
                this->setLayoutChoice(t.layout);
                return true;
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void WatchDialog::setLayoutChoice(WatchLayout layout)
{
    this->layout_ = layout;
    for (const auto &t : this->layoutTiles_)
    {
        const bool selected = t.layout == layout;
        t.tile->setStyleSheet(
            selected ? "#layoutTile { border: 2px solid #9147ff; "
                       "border-radius: 6px; background: rgba(145, 71, 255, "
                       "40); }"
                     : "#layoutTile { border: 2px solid transparent; "
                       "border-radius: 6px; }"
                       "#layoutTile:hover { background: rgba(255, 255, 255, "
                       "18); }");
        t.diagram->setDimmed(!selected);
        if (t.flip != nullptr)
        {
            t.flip->setVisible(selected);
        }
    }

    const int count = this->positionCount();
    if (this->replaceMode_)
    {
        this->qualityHint_->clear();
    }
    else if (layout == WatchLayout::Triple)
    {
        this->qualityHint_->setText(
            "Positions 1 and 2 sit side by side with their chats underneath; "
            "3 gets a wide row with its chat beside it (⇅ puts it on top). "
            "Every pane starts at 720p.");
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

    this->applyDefaultQualities();
    this->refresh();
}

QString WatchDialog::defaultQuality() const
{
    // Replacing: a new stream starts at the pane's current quality.
    const auto quality = this->replaceMode_ ? this->replaceQuality_
                         : paneCount(this->layout_) == 1
                             ? getSettings()->watchSingleQuality.getValue()
                             : QUALITY_MULTI_DEFAULT;
    return qualityNames().contains(quality) ? quality : QUALITY_SOURCE;
}

void WatchDialog::applyDefaultQualities()
{
    if (this->replaceMode_)
    {
        return;
    }
    const auto quality = this->defaultQuality();
    for (auto &settings : this->settings_)
    {
        if (!settings.qualityTouched)
        {
            settings.quality = quality;
        }
    }
    for (auto *grid : {this->liveGrid_, this->searchGrid_})
    {
        for (auto *card : grid->cards())
        {
            this->loadCardSettings(card);
        }
    }
}

WatchDialog::StreamSettings WatchDialog::settingsFor(const QString &login) const
{
    auto settings = this->settings_.value(login);
    if (settings.quality.isEmpty())
    {
        settings.quality = this->defaultQuality();
    }
    return settings;
}

void WatchDialog::loadCardSettings(StreamCard *card)
{
    const auto settings = this->settingsFor(card->info().login);
    QSignalBlocker b1(card->quality());
    QSignalBlocker b2(card->mute());
    QSignalBlocker b3(card->volume());
    card->quality()->setCurrentText(settings.quality);
    card->mute()->setChecked(settings.muted);
    card->mute()->setText(settings.muted ? "🔇" : "🔊");
    card->volume()->setValue(settings.volume);
}

void WatchDialog::setupCard(StreamCard *card)
{
    card->quality()->addItems(qualityNames());
    this->loadCardSettings(card);

    card->onClick = [this, card] {
        this->cardClicked(card->info().login);
    };
    card->onDoubleClick = [this, card] {
        this->cardDoubleClicked(card->info().login);
    };
    card->onRemove = [this, card] {
        this->removeStream(card->info().login);
    };

    QObject::connect(card->quality(), &QComboBox::activated, this,
                     [this, card] {
                         auto settings = this->settingsFor(card->info().login);
                         settings.quality = card->quality()->currentText();
                         settings.qualityTouched = true;
                         this->settings_.insert(card->info().login, settings);
                     });
    QObject::connect(card->mute(), &QToolButton::toggled, this,
                     [this, card](bool muted) {
                         auto settings = this->settingsFor(card->info().login);
                         settings.muted = muted;
                         this->settings_.insert(card->info().login, settings);
                     });
    QObject::connect(card->volume(), &QSlider::valueChanged, this,
                     [this, card](int volume) {
                         auto settings = this->settingsFor(card->info().login);
                         settings.volume = volume;
                         this->settings_.insert(card->info().login, settings);
                     });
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
        QStringLiteral("Every position is taken: click the box <b>%1</b> "
                       "should replace.")
            .arg(login));
}

void WatchDialog::positionClicked(WatchLayout layout, int position)
{
    if (layout != this->layout_)
    {
        this->setLayoutChoice(layout);
    }
    if (!this->picked_.isEmpty())
    {
        const auto login = this->picked_;
        this->picked_.clear();
        this->place(position, login);
        return;
    }
    // No stream picked: a click only chooses the layout.
    this->refresh();
}

void WatchDialog::place(int position, const QString &login)
{
    placeInSlots(this->assigned_, position, login);
    this->picked_.clear();
    this->refresh();
}

void WatchDialog::clearPosition(int position)
{
    this->assigned_.remove(position);
    this->refresh();
}

void WatchDialog::removeStream(const QString &login)
{
    for (auto it = this->assigned_.begin(); it != this->assigned_.end();)
    {
        if (it.value() == login)
        {
            it = this->assigned_.erase(it);
        }
        else
        {
            ++it;
        }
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
    for (const auto &t : this->layoutTiles_)
    {
        const bool selected = t.layout == this->layout_;
        t.diagram->setSlots(selected ? shown : QMap<int, QString>{});
        t.diagram->setPlacing(this->picked_);
    }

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

    if (this->replaceMode_)
    {
        this->hint_->setText(
            shown.isEmpty()
                ? QString("Click a stream to put it in pane %1.")
                      .arg(this->replaceIndex_ + 1)
                : QStringLiteral("<b>%1</b> goes in pane %2. Click another "
                                 "stream to change it.")
                      .arg(shown.value(1))
                      .arg(this->replaceIndex_ + 1));
    }
    else if (!this->picked_.isEmpty())
    {
        this->hint_->setText(
            QStringLiteral("Now click the box for <b>%1</b> in a layout "
                           "above.")
                .arg(this->picked_));
    }
    else
    {
        this->hint_->setText(
            "<span style='color: gray;'>Click a stream, then its box in a "
            "layout. Double-click a stream to fill the next empty box. Hover a "
            "box and press the red ✕ (or the ✕ "
            "on the thumbnail) to take a stream out.</span>");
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
    req.layout = this->replaceMode_ ? WatchLayout::Single : this->layout_;
    if (req.layout == WatchLayout::Triple)
    {
        req.flipRows = this->flipRows_;
    }
    const int count = this->positionCount();
    for (int position = 1; position <= count; position++)
    {
        PaneConfig c;
        c.channel = this->assigned_.value(position);
        const auto settings = this->settingsFor(c.channel);
        c.quality = settings.quality;
        c.muted = settings.muted;
        c.volume = settings.volume;
        req.panes.append(c);
    }
    return req;
}

}  // namespace chatterino::watch
