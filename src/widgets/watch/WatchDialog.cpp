// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/WatchDialog.hpp"

#include "Application.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "singletons/Settings.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QStringListModel>
#include <QVBoxLayout>

namespace chatterino::watch {

namespace {

constexpr int MAX_RECENT = 40;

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
    this->build(true, 4);

    for (int i = 0; i < this->rows_.size(); i++)
    {
        auto &row = this->rows_[i];
        auto config = prefill.panes.value(i);
        row.channel->setText(config.channel);
        row.mute->setChecked(config.muted);
        row.volume->setValue(config.volume);
    }

    this->setLayoutChoice(prefill.layout);
}

WatchDialog::WatchDialog(int paneIndex, const PaneConfig &current,
                         QWidget *parent)
    : QDialog(parent)
    , replaceMode_(true)
{
    this->setWindowTitle(QStringLiteral("Replace pane %1").arg(paneIndex + 1));
    this->build(false, 1);

    auto &row = this->rows_[0];
    row.label->setText(QStringLiteral("Pane %1").arg(paneIndex + 1));
    row.channel->setText(current.channel);
    row.channel->selectAll();
    row.quality->setCurrentText(current.quality);
    row.qualityTouched = true;
    row.mute->setChecked(current.muted);
    row.volume->setValue(current.volume);
}

void WatchDialog::build(bool withLayoutPicker, int rows)
{
    auto *root = new QVBoxLayout(this);

    if (withLayoutPicker)
    {
        auto *title = new QLabel("<b>Layout</b>");
        root->addWidget(title);

        auto *layoutRow = new QHBoxLayout;
        this->layoutGroup_ = new QButtonGroup(this);
        for (auto l :
             {WatchLayout::Single, WatchLayout::SingleSide, WatchLayout::Dual,
              WatchLayout::DualStacked, WatchLayout::Triple, WatchLayout::Quad})
        {
            auto *radio = new QRadioButton(layoutName(l));
            this->layoutGroup_->addButton(radio, static_cast<int>(l));
            layoutRow->addWidget(radio);
        }
        layoutRow->addStretch(1);
        root->addLayout(layoutRow);

        QObject::connect(
            this->layoutGroup_, &QButtonGroup::idClicked, this, [this](int id) {
                this->setLayoutChoice(static_cast<WatchLayout>(id));
            });

        root->addSpacing(8);
        root->addWidget(new QLabel("<b>Streams</b>"));
    }

    this->completionModel_ = new QStringListModel(recentChannels(), this);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->addWidget(new QLabel("Channel"), 0, 1);
    grid->addWidget(new QLabel("Quality"), 0, 2);
    grid->addWidget(new QLabel("Volume"), 0, 4);

    for (int i = 0; i < rows; i++)
    {
        Row row;
        row.label = new QLabel(QStringLiteral("Pane %1").arg(i + 1));
        row.channel = new QLineEdit;
        row.channel->setPlaceholderText("channel name");
        row.channel->setMinimumWidth(200);
        auto *completer = new QCompleter(this->completionModel_, row.channel);
        completer->setCaseSensitivity(Qt::CaseInsensitive);
        completer->setFilterMode(Qt::MatchContains);
        row.channel->setCompleter(completer);

        row.quality = new QComboBox;
        row.quality->addItems(qualityNames());
        row.mute = new QCheckBox("Mute");
        row.volume = new QSlider(Qt::Horizontal);
        row.volume->setRange(0, 100);
        row.volume->setValue(100);
        row.volume->setMinimumWidth(100);

        grid->addWidget(row.label, i + 1, 0);
        grid->addWidget(row.channel, i + 1, 1);
        grid->addWidget(row.quality, i + 1, 2);
        grid->addWidget(row.mute, i + 1, 3);
        grid->addWidget(row.volume, i + 1, 4);

        this->rows_.append(row);
        QObject::connect(row.quality, &QComboBox::activated, this, [this, i] {
            this->rows_[i].qualityTouched = true;
        });
    }
    root->addLayout(grid);

    this->hint_ = new QLabel;
    this->hint_->setWordWrap(true);
    this->hint_->setStyleSheet("color: gray;");
    root->addWidget(this->hint_);

    auto *buttons = new QDialogButtonBox;
    auto *watch = buttons->addButton("Watch", QDialogButtonBox::AcceptRole);
    watch->setDefault(true);
    buttons->addButton(QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this,
                     &WatchDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this,
                     &WatchDialog::reject);
    root->addWidget(buttons);

    this->loadFollowedChannels();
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

    const int count = paneCount(layout);
    for (int i = 0; i < this->rows_.size(); i++)
    {
        const bool visible = i < count;
        auto &row = this->rows_[i];
        for (QWidget *w : std::initializer_list<QWidget *>{
                 row.label, row.channel, row.quality, row.mute, row.volume})
        {
            w->setVisible(visible);
        }
    }

    if (layout == WatchLayout::Triple)
    {
        this->hint_->setText(
            "Panes 1 and 2 sit side by side with their chats underneath. "
            "Pane 3 gets a wide row with its chat beside it. Use \"Flip rows\" "
            "and \"Flip side\" in the Watch window to move them.");
    }
    else if (count > 1)
    {
        this->hint_->setText(
            "With more than one stream every pane starts at 720p. Changes here "
            "only apply to this session.");
    }
    else
    {
        this->hint_->setText(
            "Single stream quality is remembered for next time.");
    }

    this->applyDefaultQualities();
    this->adjustSize();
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
    for (auto &row : this->rows_)
    {
        if (!row.qualityTouched)
        {
            row.quality->setCurrentText(
                qualityNames().contains(quality) ? quality : QUALITY_SOURCE);
        }
    }
}

void WatchDialog::loadFollowedChannels()
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (account->isAnon())
    {
        return;
    }

    CancellationToken token(false);
    this->followedToken_ = token;
    QPointer self(this);
    auto collected = std::make_shared<QStringList>();

    getHelix()->getFollowedChannels(
        account->getUserId(),
        [self, collected](const auto &channels, const auto &state) {
            for (const auto &channel : channels)
            {
                collected->append(channel.broadcasterLogin);
            }
            if (state.done && self != nullptr)
            {
                auto list = self->completionModel_->stringList();
                for (const auto &name : *collected)
                {
                    if (!list.contains(name))
                    {
                        list.append(name);
                    }
                }
                self->completionModel_->setStringList(list);
            }
        },
        [](const QString & /*error*/) {
            // Suggestions are a convenience; recent channels still work.
        },
        std::move(token));
}

void WatchDialog::accept()
{
    const int count = this->replaceMode_ ? 1 : paneCount(this->layout_);
    for (int i = 0; i < count; i++)
    {
        if (this->rows_[i].channel->text().trimmed().isEmpty())
        {
            QMessageBox::information(
                this, "Watch",
                QStringLiteral("Enter a channel for pane %1.").arg(i + 1));
            this->rows_[i].channel->setFocus();
            return;
        }
    }

    auto req = this->result();
    if (!this->replaceMode_ && req.panes.size() == 1)
    {
        getSettings()->watchSingleQuality.setValue(req.panes[0].quality);
    }

    QStringList names;
    for (const auto &p : req.panes)
    {
        names << p.channel;
    }
    rememberChannels(names);

    this->followedToken_.cancel();
    QDialog::accept();
}

WatchRequest WatchDialog::result() const
{
    WatchRequest req;
    req.layout = this->layout_;
    const int count = this->replaceMode_ ? 1 : paneCount(this->layout_);
    for (int i = 0; i < count; i++)
    {
        const auto &row = this->rows_[i];
        PaneConfig c;
        auto name = row.channel->text().trimmed().toLower();
        // Accept pasted links like twitch.tv/name
        if (name.contains('/'))
        {
            name = name.section('/', -1);
        }
        c.channel = name;
        c.quality = row.quality->currentText();
        c.muted = row.mute->isChecked();
        c.volume = row.volume->value();
        req.panes.append(c);
    }
    return req;
}

}  // namespace chatterino::watch
