// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/dialogs/ColourGroupsPanel.hpp"

#include "Application.hpp"
#include "controllers/highlights/ColourGroups.hpp"
#include "controllers/highlights/types/AnyHighlight.hpp"
#include "controllers/highlights/types/Common.hpp"
#include "controllers/highlights/types/UserHighlight.hpp"
#include "singletons/Fonts.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "widgets/dialogs/ColorPickerDialog.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QStyle>
#include <QTabWidget>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace chatterino {

namespace {

enum ItemKind {
    GroupItem = 1,
    MemberItem = 2,
    UngroupedHeader = 3,
    UngroupedItem = 4,
};

constexpr int KIND_ROLE = Qt::UserRole + 1;
constexpr int KEY_ROLE = Qt::UserRole + 2;  // group id or login
constexpr int GROUP_ROLE = Qt::UserRole + 3;

const QString UNGROUPED_KEY = QStringLiteral("\x01ungrouped");

QIcon swatch(const QColor &color)
{
    const int size = 18;
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(128, 128, 128), 1));
    // Show the colour the way it looks in chat: over the chat background.
    p.setBrush(getTheme()->messages.backgrounds.regular);
    p.drawEllipse(QRectF(1.5, 1.5, size - 3, size - 3));
    p.setBrush(color);
    p.drawEllipse(QRectF(1.5, 1.5, size - 3, size - 3));
    return QIcon(pm);
}

QPointer<ColourGroupsPanel> &panelRef()
{
    static QPointer<ColourGroupsPanel> panel;
    return panel;
}

/// Index of a built-in highlight (e.g. "subscriptions"), or -1.
int builtInIndex(QStringView id)
{
    const auto &items = getSettings()->sharedHighlights.raw();
    for (size_t i = 0; i < items.size(); i++)
    {
        if (highlights::getID(items[i]) == id)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

/// Replaces sharedHighlights[index] with a changed copy.
void updateBuiltIn(int index,
                   const std::function<void(highlights::AnyHighlight &)> &fn)
{
    auto &list = getSettings()->sharedHighlights;
    if (index < 0 || index >= static_cast<int>(list.raw().size()))
    {
        return;
    }
    auto copy = list.raw()[static_cast<size_t>(index)];
    fn(copy);
    list.removeAt(index);
    list.insert(copy, index);
}

void setBuiltInColor(highlights::AnyHighlight &h, const QColor &color)
{
    std::visit(
        [&](auto &x) {
            if constexpr (requires { x.outcome.setBackgroundColor(color); })
            {
                x.outcome.setBackgroundColor(color);
            }
        },
        h);
}

void setBuiltInEnabled(highlights::AnyHighlight &h, bool enabled)
{
    std::visit(
        [&](auto &x) {
            if constexpr (requires { x.enabled = enabled; })
            {
                x.enabled = enabled;
            }
        },
        h);
}

}  // namespace

/// Xtra-style preview: a normal message, the highlighted one and another
/// normal one, on the chat background with the chat font.
class ColourPreview : public QWidget
{
public:
    ColourPreview()
    {
        this->setMinimumHeight(84);
        this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setSample(const QString &name, const QColor &colour)
    {
        this->name_ = name;
        this->colour_ = colour;
        this->update();
    }

    void setColour(const QColor &colour)
    {
        this->colour_ = colour;
        this->update();
    }

protected:
    void paintEvent(QPaintEvent * /*event*/) override
    {
        QPainter p(this);
        const auto *theme = getTheme();
        const auto regular = theme->messages.backgrounds.regular;
        const auto alternate = getSettings()->alternateMessages
                                   ? theme->messages.backgrounds.alternate
                                   : regular;

        QFont font = this->font();
        if (auto *app = tryGetApp();
            app != nullptr && app->getFonts() != nullptr)
        {
            font = app->getFonts()->getFont(FontStyle::ChatMedium, 1.0);
        }
        QFont nameFont = font;
        nameFont.setBold(getSettings()->boldUsernames);

        struct Row {
            QString name;
            QColor nameColour;
            QString text;
            QColor background;
        };
        const QString name = this->name_.isEmpty() ? "someone" : this->name_;
        const Row rows[] = {
            {"viewer", QColor("#5f9ea0"), "a normal message above", regular},
            {name, QColor("#b28bff"), "this is what it looks like in chat",
             blend(alternate, this->colour_)},
            {"another_viewer", QColor("#ff7f50"), "and a normal one below",
             regular},
        };

        const int rowHeight = this->height() / 3;
        for (int i = 0; i < 3; i++)
        {
            const QRect r(0, i * rowHeight, this->width(),
                          i == 2 ? this->height() - 2 * rowHeight : rowHeight);
            p.fillRect(r, rows[i].background);
            const auto textRect = r.adjusted(8, 0, -8, 0);
            p.setFont(nameFont);
            p.setPen(rows[i].nameColour);
            const QString label = rows[i].name + ":";
            p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, label);
            const int nameWidth =
                QFontMetrics(nameFont).horizontalAdvance(label + " ");
            p.setFont(font);
            p.setPen(theme->messages.textColors.regular);
            p.drawText(textRect.adjusted(nameWidth, 0, 0, 0),
                       Qt::AlignVCenter | Qt::AlignLeft, rows[i].text);
        }
    }

private:
    static QColor blend(const QColor &base, const QColor &apply)
    {
        if (!apply.isValid())
        {
            return base;
        }
        // Same blend as the chat (MessageLayout).
        const qreal a = apply.alphaF();
        QColor out;
        out.setRgbF(base.redF() * (1 - a) + apply.redF() * a,
                    base.greenF() * (1 - a) + apply.greenF() * a,
                    base.blueF() * (1 - a) + apply.blueF() * a);
        return out;
    }

    QString name_;
    QColor colour_;
};

namespace {

/// Asks for a user: their name and where to put them.
class AddUserDialog : public QDialog
{
public:
    AddUserDialog(QWidget *parent, const QString &login,
                  const QString &preselectGroup)
        : QDialog(parent)
        , name_(new QLineEdit(login))
        , target_(new QComboBox)
        , colourButton_(new QPushButton("Colour…"))
        , colour_(highlights::UserHighlight::BACKGROUND_COLOR_DEFAULT)
    {
        this->setWindowTitle("Add user");
        auto *form = new QFormLayout(this);
        this->name_->setPlaceholderText("Twitch username");
        form->addRow("User", this->name_);

        const auto &groups = ColourGroups::instance();
        for (const auto &g : groups.groups())
        {
            this->target_->addItem(swatch(*g.color),
                                   g.id == groups.defaultGroupId()
                                       ? g.name + " (default)"
                                       : g.name,
                                   g.id);
        }
        this->target_->addItem("Ungrouped (own colour)", UNGROUPED_KEY);
        auto select =
            preselectGroup.isEmpty() ? groups.defaultGroupId() : preselectGroup;
        auto index = this->target_->findData(select);
        this->target_->setCurrentIndex(index >= 0 ? index
                                                  : this->target_->count() - 1);
        form->addRow("Add to", this->target_);

        this->colourButton_->setIcon(swatch(this->colour_));
        form->addRow("Colour", this->colourButton_);

        auto *box = new QDialogButtonBox(QDialogButtonBox::Ok |
                                         QDialogButtonBox::Cancel);
        form->addRow(box);
        QObject::connect(box, &QDialogButtonBox::accepted, this,
                         &QDialog::accept);
        QObject::connect(box, &QDialogButtonBox::rejected, this,
                         &QDialog::reject);

        auto update = [this] {
            this->colourButton_->setEnabled(this->target_->currentData() ==
                                            UNGROUPED_KEY);
        };
        update();
        QObject::connect(this->target_, &QComboBox::currentIndexChanged, this,
                         update);
        QObject::connect(
            this->colourButton_, &QPushButton::clicked, this, [this] {
                ColourGroupsPanel::pickColour(
                    this, this->colour_, "User colour", {},
                    [this](std::optional<QColor> c) {
                        if (c)
                        {
                            this->colour_ = *c;
                            this->colourButton_->setIcon(swatch(*c));
                        }
                    });
            });
    }

    QString login() const
    {
        auto text = this->name_->text().trimmed();
        if (text.startsWith('@'))
        {
            text.remove(0, 1);
        }
        return text.toLower();
    }
    QString target() const
    {
        return this->target_->currentData().toString();
    }
    QColor colour() const
    {
        return this->colour_;
    }

private:
    QLineEdit *name_;
    QComboBox *target_;
    QPushButton *colourButton_;
    QColor colour_;
};

}  // namespace

void ColourGroupsPanel::showPanel(QWidget *parent)
{
    auto &panel = panelRef();
    if (panel == nullptr)
    {
        panel = new ColourGroupsPanel(parent != nullptr ? parent->window()
                                                        : nullptr);
    }
    panel->show();
    panel->raise();
    panel->activateWindow();
}

void ColourGroupsPanel::toggleDefaultGroup(const QString &login)
{
    auto &groups = ColourGroups::instance();
    QString text;
    switch (groups.toggleDefaultGroup(login))
    {
        case ColourGroups::ToggleResult::Added:
            text = QStringLiteral("Added %1 to %2")
                       .arg(login, groups.group(groups.defaultGroupId())->name);
            break;
        case ColourGroups::ToggleResult::Removed:
            text = QStringLiteral("Removed %1 from %2")
                       .arg(login, groups.group(groups.defaultGroupId())->name);
            break;
        case ColourGroups::ToggleResult::NoDefaultGroup:
            text = QStringLiteral(
                "No default group set (🎨 Colours → a group's menu → Set as "
                "default group)");
            break;
    }
    QToolTip::showText(QCursor::pos(), text);
}

void ColourGroupsPanel::pickColour(
    QWidget *parent, const QColor &initial, const QString &title,
    std::function<void(const QColor &)> preview,
    std::function<void(std::optional<QColor>)> done)
{
    auto *dialog = new ColorPickerDialog(initial, parent);
    dialog->setWindowTitle(title);

    // Done once: with the colour on OK, or with nothing when closed.
    auto finished = std::make_shared<bool>(false);
    if (preview)
    {
        QObject::connect(dialog, &ColorPickerDialog::colorChanged, dialog,
                         [preview](const QColor &c) {
                             preview(c);
                         });
    }
    QObject::connect(
        dialog, &ColorPickerDialog::colorConfirmed, dialog,
        [done, finished](const QColor &c) {
            if (!*finished)
            {
                *finished = true;
                if (done)
                {
                    done(c.isValid() ? std::optional(c) : std::nullopt);
                }
            }
        });
    QObject::connect(dialog, &QObject::destroyed, [done, finished] {
        if (!*finished)
        {
            *finished = true;
            if (done)
            {
                done(std::nullopt);
            }
        }
    });
    dialog->show();
}

ColourGroupsPanel::ColourGroupsPanel(QWidget *parent)
    : QDialog(parent, Qt::Tool)
    , filter_(new QLineEdit)
    , tree_(new QTreeWidget)
    , preview_(new ColourPreview)
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle("Colours");
    this->resize(460, 620);

    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget;
    tabs->addTab(this->buildUsersTab(), "Users");
    tabs->addTab(this->buildSpecialTab(), "Special messages");
    layout->addWidget(tabs);
    auto *previewLabel = new QLabel("Preview");
    previewLabel->setStyleSheet("color: gray;");
    layout->addWidget(previewLabel);
    layout->addWidget(this->preview_);

    QObject::connect(&ColourGroups::instance(), &ColourGroups::changed, this,
                     [this] {
                         this->refresh();
                     });
    // Edits made in Settings → Highlights.
    this->signals_.managedConnect(
        getSettings()->sharedHighlights.delayedItemsChanged, [this] {
            this->refresh();
        });

    this->refresh();
}

QWidget *ColourGroupsPanel::buildUsersTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);

    this->filter_->setPlaceholderText("Find a user or group");
    this->filter_->setClearButtonEnabled(true);
    layout->addWidget(this->filter_);
    QObject::connect(this->filter_, &QLineEdit::textChanged, this, [this] {
        this->refresh();
    });

    this->tree_->setColumnCount(2);
    this->tree_->setHeaderHidden(true);
    this->tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    this->tree_->header()->setSectionResizeMode(1,
                                                QHeaderView::ResizeToContents);
    this->tree_->header()->setStretchLastSection(false);
    this->tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    this->tree_->setIconSize({18, 18});
    layout->addWidget(this->tree_, 1);

    QObject::connect(
        this->tree_, &QTreeWidget::currentItemChanged, this,
        [this](QTreeWidgetItem *item) {
            if (item == nullptr)
            {
                return;
            }
            auto &groups = ColourGroups::instance();
            const auto kind = item->data(0, KIND_ROLE).toInt();
            const auto key = item->data(0, KEY_ROLE).toString();
            if (kind == GroupItem)
            {
                if (const auto *g = groups.group(key))
                {
                    const auto name =
                        g->members.isEmpty() ? g->name : g->members.first();
                    this->preview_->setSample(name, *g->color);
                }
            }
            else if (kind == MemberItem)
            {
                if (const auto *g =
                        groups.group(item->data(0, GROUP_ROLE).toString()))
                {
                    this->preview_->setSample(key, *g->color);
                }
            }
            else if (kind == UngroupedItem)
            {
                if (auto u = groups.ungroupedUser(key))
                {
                    this->preview_->setSample(key, *u->color);
                }
            }
        });
    QObject::connect(this->tree_, &QTreeWidget::itemClicked, this,
                     [this](QTreeWidgetItem *item, int column) {
                         this->onItemClicked(item, column);
                     });
    QObject::connect(this->tree_, &QTreeWidget::itemDoubleClicked, this,
                     [this](QTreeWidgetItem *item, int column) {
                         if (column == 0)
                         {
                             this->renameItem(item);
                         }
                     });
    QObject::connect(this->tree_, &QTreeWidget::customContextMenuRequested,
                     this, [this](const QPoint &pos) {
                         this->showItemMenu(pos);
                     });
    QObject::connect(
        this->tree_, &QTreeWidget::itemCollapsed, this,
        [this](QTreeWidgetItem *item) {
            this->collapsed_.insert(item->data(0, KEY_ROLE).toString());
        });
    QObject::connect(
        this->tree_, &QTreeWidget::itemExpanded, this,
        [this](QTreeWidgetItem *item) {
            this->collapsed_.remove(item->data(0, KEY_ROLE).toString());
        });

    auto *hint = new QLabel(
        "Click a colour circle to change it · right-click for more. "
        "In chat: Alt+click a name (or right-click a message) to add them to "
        "the default group or take them out.");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: gray;");
    layout->addWidget(hint);

    auto *buttons = new QHBoxLayout;
    auto *addUser = new QPushButton("Add user");
    auto *newGroup = new QPushButton("New group");
    buttons->addWidget(addUser);
    buttons->addWidget(newGroup);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    QObject::connect(addUser, &QPushButton::clicked, this, [this] {
        this->addUser();
    });
    QObject::connect(newGroup, &QPushButton::clicked, this, [this] {
        this->newGroup();
    });

    return page;
}

QWidget *ColourGroupsPanel::buildSpecialTab()
{
    auto *page = new QWidget;
    auto *outer = new QVBoxLayout(page);
    auto *grid = new QGridLayout;
    outer->addLayout(grid);
    int row = 0;

    auto colourButton = [this](const QColor &color) {
        auto *b = new QToolButton;
        b->setIcon(swatch(color));
        b->setIconSize({22, 22});
        b->setAutoRaise(true);
        b->setToolTip("Change colour");
        return b;
    };

    // Chatterino's built-in highlights.
    struct BuiltIn {
        QStringView id;
        QString label;
    };
    const BuiltIn builtIns[] = {
        {highlights::SubscriptionsHighlight::ID, "Subs and resubs"},
        {highlights::AnnouncementsHighlight::ID, "Announcements"},
        {highlights::WatchStreakHighlight::ID, "Watch streaks"},
        {highlights::FirstMessageHighlight::ID, "First-time chatters"},
        {highlights::ChannelPointsHighlight::ID, "Channel point rewards"},
        {highlights::YourUsernameHighlight::ID, "Mentions of you"},
    };

    auto *heading = new QLabel("<b>Messages</b>");
    grid->addWidget(heading, row++, 0, 1, 3);

    for (const auto &b : builtIns)
    {
        const QString id = b.id.toString();
        const int index = builtInIndex(id);
        if (index < 0)
        {
            continue;
        }
        const auto &h = getSettings()->sharedHighlights.raw()[index];
        auto *enabled = new QCheckBox(b.label);
        enabled->setChecked(highlights::isEnabled(h));
        auto *button = colourButton(*highlights::getBackgroundColor(h));
        grid->addWidget(button, row, 0);
        grid->addWidget(enabled, row, 1, 1, 2);
        row++;

        QObject::connect(enabled, &QCheckBox::toggled, this, [id](bool on) {
            updateBuiltIn(builtInIndex(id), [on](auto &h) {
                setBuiltInEnabled(h, on);
            });
        });
        QObject::connect(
            button, &QToolButton::clicked, this,
            [this, id, button, label = b.label] {
                const int i = builtInIndex(id);
                if (i < 0)
                {
                    return;
                }
                auto ptr = highlights::getBackgroundColor(
                    getSettings()->sharedHighlights.raw()[i]);
                const QColor old = *ptr;
                this->preview_->setSample(label, old);
                pickColour(
                    this, old, label,
                    [this, ptr](const QColor &c) {
                        this->preview_->setColour(c);
                        *ptr = c;
                        ColourGroups::repaintChats();
                    },
                    [this, ptr, old, id, button](std::optional<QColor> c) {
                        *ptr = old;
                        this->preview_->setColour(c.value_or(old));
                        if (c)
                        {
                            updateBuiltIn(builtInIndex(id), [&](auto &h) {
                                setBuiltInColor(h, *c);
                            });
                            button->setIcon(swatch(*c));
                        }
                        ColourGroups::repaintChats();
                    });
            });
    }

    auto *s = getSettings();
    auto &groups = ColourGroups::instance();

    // Cheers
    grid->addWidget(new QLabel("<b>Cheers and bots</b>"), row++, 0, 1, 3);
    {
        auto *enabled = new QCheckBox("Cheers (bits)");
        enabled->setChecked(s->cheerHighlightEnabled);
        auto *button = colourButton(*groups.cheerColor());
        auto *minBits = new QSpinBox;
        minBits->setRange(1, 1000000);
        minBits->setPrefix("from ");
        minBits->setSuffix(" bits");
        minBits->setValue(s->cheerHighlightMinBits);
        minBits->setToolTip("Only cheers of at least this many bits (e.g. 200 "
                            "for TTS-sized cheers)");
        grid->addWidget(button, row, 0);
        grid->addWidget(enabled, row, 1);
        grid->addWidget(minBits, row, 2);
        row++;

        QObject::connect(enabled, &QCheckBox::toggled, this, [](bool on) {
            getSettings()->cheerHighlightEnabled = on;
        });
        QObject::connect(minBits, &QSpinBox::valueChanged, this, [](int v) {
            getSettings()->cheerHighlightMinBits = v;
        });
        QObject::connect(button, &QToolButton::clicked, this, [this, button] {
            auto ptr = ColourGroups::instance().cheerColor();
            const QColor old = *ptr;
            this->preview_->setSample("Cheers", old);
            pickColour(
                this, old, "Cheers",
                [this, ptr](const QColor &c) {
                    this->preview_->setColour(c);
                    *ptr = c;
                    ColourGroups::repaintChats();
                },
                [this, ptr, old, button](std::optional<QColor> c) {
                    *ptr = old;
                    this->preview_->setColour(c.value_or(old));
                    if (c)
                    {
                        getSettings()->cheerHighlightColor =
                            c->name(QColor::HexArgb);
                        button->setIcon(swatch(*c));
                    }
                    ColourGroups::repaintChats();
                });
        });
    }

    // Bots
    {
        auto *enabled = new QCheckBox("Bot messages");
        enabled->setChecked(s->botHighlightEnabled);
        auto *button = colourButton(*groups.botColor());
        auto *edit = new QPushButton("Bot accounts…");
        grid->addWidget(button, row, 0);
        grid->addWidget(enabled, row, 1);
        grid->addWidget(edit, row, 2);
        row++;

        QObject::connect(enabled, &QCheckBox::toggled, this, [](bool on) {
            getSettings()->botHighlightEnabled = on;
        });
        QObject::connect(button, &QToolButton::clicked, this, [this, button] {
            auto ptr = ColourGroups::instance().botColor();
            const QColor old = *ptr;
            this->preview_->setSample("Bot messages", old);
            pickColour(
                this, old, "Bot messages",
                [this, ptr](const QColor &c) {
                    this->preview_->setColour(c);
                    *ptr = c;
                    ColourGroups::repaintChats();
                },
                [this, ptr, old, button](std::optional<QColor> c) {
                    *ptr = old;
                    this->preview_->setColour(c.value_or(old));
                    if (c)
                    {
                        getSettings()->botHighlightColor =
                            c->name(QColor::HexArgb);
                        button->setIcon(swatch(*c));
                    }
                    ColourGroups::repaintChats();
                });
        });
        QObject::connect(edit, &QPushButton::clicked, this, [this] {
            QDialog dialog(this);
            dialog.setWindowTitle("Bot accounts");
            auto *l = new QVBoxLayout(&dialog);
            auto *label = new QLabel(
                "One per line. Your own user highlights and groups take "
                "priority over the bot colour.");
            label->setWordWrap(true);
            l->addWidget(label);
            auto *text = new QPlainTextEdit(
                ColourGroups::instance().botAccounts().join('\n'));
            text->setMinimumHeight(260);
            l->addWidget(text);
            auto *box = new QDialogButtonBox(QDialogButtonBox::Ok |
                                             QDialogButtonBox::Cancel);
            auto *reset = box->addButton("Reset to built-in list",
                                         QDialogButtonBox::ResetRole);
            l->addWidget(box);
            QObject::connect(reset, &QPushButton::clicked, &dialog, [text] {
                text->setPlainText(ColourGroups::builtInBots().join('\n'));
            });
            QObject::connect(box, &QDialogButtonBox::accepted, &dialog,
                             &QDialog::accept);
            QObject::connect(box, &QDialogButtonBox::rejected, &dialog,
                             &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted)
            {
                return;
            }
            QStringList lines;
            for (const auto &line :
                 text->toPlainText().split('\n', Qt::SkipEmptyParts))
            {
                if (!line.trimmed().isEmpty())
                {
                    lines.append(line.trimmed().toLower());
                }
            }
            getSettings()->botAccounts = lines == ColourGroups::builtInBots()
                                             ? QString()
                                             : lines.join('\n');
        });
    }

    grid->setColumnStretch(1, 1);
    auto *note = new QLabel(
        "Changes show in chat straight away. More options for these are in "
        "Settings → Highlights.");
    note->setWordWrap(true);
    note->setStyleSheet("color: gray;");
    outer->addSpacing(8);
    outer->addWidget(note);
    outer->addStretch(1);
    return page;
}

void ColourGroupsPanel::refresh()
{
    const auto &groups = ColourGroups::instance();
    const auto filter = this->filter_->text().trimmed().toLower();
    const auto folderIcon = this->style()->standardIcon(QStyle::SP_DirIcon);

    auto *selected = this->tree_->currentItem();
    const auto selectedKey = selected != nullptr
                                 ? selected->data(0, KEY_ROLE).toString()
                                 : QString();

    this->tree_->clear();

    auto matches = [&](const QString &text) {
        return filter.isEmpty() || text.toLower().contains(filter);
    };

    QTreeWidgetItem *reselect = nullptr;
    auto addUserItem = [&](QTreeWidgetItem *parent, const QString &login,
                           const QColor &color, ItemKind kind,
                           const QString &groupId) {
        auto *item = new QTreeWidgetItem(parent);
        item->setText(0, login);
        item->setIcon(1, swatch(color));
        item->setToolTip(1, "Change colour");
        item->setData(0, KIND_ROLE, kind);
        item->setData(0, KEY_ROLE, login);
        item->setData(0, GROUP_ROLE, groupId);
        if (login == selectedKey)
        {
            reselect = item;
        }
    };

    for (const auto &g : groups.groups())
    {
        const bool groupMatches = matches(g.name);
        QStringList members;
        for (const auto &m : g.members)
        {
            if (groupMatches || matches(m))
            {
                members.append(m);
            }
        }
        if (!groupMatches && members.isEmpty())
        {
            continue;
        }
        members.sort();

        auto *item = new QTreeWidgetItem(this->tree_);
        QString title = g.name;
        if (g.id == groups.defaultGroupId())
        {
            title += " (default)";
        }
        title += QStringLiteral("  ·  %1").arg(g.members.size());
        item->setText(0, title);
        item->setIcon(0, folderIcon);
        item->setIcon(1, swatch(*g.color));
        item->setToolTip(1, "Change the group's colour");
        QStringList flags;
        if (g.alert)
        {
            flags << "flashes taskbar";
        }
        if (g.sound)
        {
            flags << "plays sound";
        }
        if (g.showInMentions)
        {
            flags << "shows in mentions";
        }
        item->setToolTip(
            0, flags.isEmpty() ? "Colour only" : "Also " + flags.join(", "));
        auto font = item->font(0);
        font.setBold(true);
        item->setFont(0, font);
        item->setData(0, KIND_ROLE, GroupItem);
        item->setData(0, KEY_ROLE, g.id);
        if (g.id == selectedKey)
        {
            reselect = item;
        }

        for (const auto &m : members)
        {
            addUserItem(item, m, *g.color, MemberItem, g.id);
        }
        item->setExpanded(!filter.isEmpty() ||
                          !this->collapsed_.contains(g.id));
    }

    auto ungrouped = groups.ungroupedUsers();
    std::sort(ungrouped.begin(), ungrouped.end(), [](auto &a, auto &b) {
        return a.username.compare(b.username, Qt::CaseInsensitive) < 0;
    });
    auto *header = new QTreeWidgetItem(this->tree_);
    header->setText(0,
                    QStringLiteral("Ungrouped  ·  %1").arg(ungrouped.size()));
    auto font = header->font(0);
    font.setItalic(true);
    header->setFont(0, font);
    header->setData(0, KIND_ROLE, UngroupedHeader);
    header->setData(0, KEY_ROLE, UNGROUPED_KEY);
    header->setToolTip(0, "Users with their own colour");
    for (const auto &u : ungrouped)
    {
        if (matches(u.username))
        {
            addUserItem(header, u.username, *u.color, UngroupedItem, {});
        }
    }
    header->setExpanded(!filter.isEmpty() ||
                        !this->collapsed_.contains(UNGROUPED_KEY));

    if (reselect != nullptr)
    {
        this->tree_->setCurrentItem(reselect);
    }
}

void ColourGroupsPanel::onItemClicked(QTreeWidgetItem *item, int column)
{
    if (column == 1)
    {
        this->changeColour(item);
    }
}

void ColourGroupsPanel::changeColour(QTreeWidgetItem *item)
{
    auto &groups = ColourGroups::instance();
    const auto kind = item->data(0, KIND_ROLE).toInt();
    const auto key = item->data(0, KEY_ROLE).toString();

    if (kind == GroupItem)
    {
        const auto *g = groups.group(key);
        if (g == nullptr)
        {
            return;
        }
        auto ptr = g->color;
        const QColor old = *ptr;
        pickColour(
            this, old, g->name + " colour",
            [this, ptr](const QColor &c) {
                this->preview_->setColour(c);
                // Recolours every member's messages while picking.
                *ptr = c;
                ColourGroups::repaintChats();
            },
            [this, ptr, old, key](std::optional<QColor> c) {
                *ptr = old;
                this->preview_->setColour(c.value_or(old));
                if (c)
                {
                    ColourGroups::instance().setGroupColor(key, *c);
                }
                ColourGroups::repaintChats();
            });
    }
    else if (kind == MemberItem)
    {
        // The group colour is master: an own colour moves them to Ungrouped.
        const auto *g = groups.group(item->data(0, GROUP_ROLE).toString());
        const QColor initial = g != nullptr ? *g->color : QColor();
        pickColour(
            this, initial, key + " colour",
            [this](const QColor &c) {
                this->preview_->setColour(c);
            },
            [this, key, initial](std::optional<QColor> c) {
                this->preview_->setColour(c.value_or(initial));
                if (!c)
                {
                    return;
                }
                auto answer = QMessageBox::question(
                    this, "Own colour",
                    QStringLiteral("%1 will be moved to Ungrouped.").arg(key),
                    QMessageBox::Ok | QMessageBox::Cancel);
                if (answer == QMessageBox::Ok)
                {
                    ColourGroups::instance().setUngrouped(key, *c);
                }
            });
    }
    else if (kind == UngroupedItem)
    {
        auto user = groups.ungroupedUser(key);
        if (!user)
        {
            return;
        }
        auto ptr = user->color;
        const QColor old = *ptr;
        pickColour(
            this, old, key + " colour",
            [this, ptr](const QColor &c) {
                this->preview_->setColour(c);
                *ptr = c;
                ColourGroups::repaintChats();
            },
            [this, ptr, old, key](std::optional<QColor> c) {
                *ptr = old;
                this->preview_->setColour(c.value_or(old));
                if (c)
                {
                    ColourGroups::instance().setUngrouped(key, *c);
                }
                ColourGroups::repaintChats();
            });
    }
}

void ColourGroupsPanel::renameItem(QTreeWidgetItem *item)
{
    auto &groups = ColourGroups::instance();
    const auto kind = item->data(0, KIND_ROLE).toInt();
    const auto key = item->data(0, KEY_ROLE).toString();

    if (kind == GroupItem)
    {
        const auto *g = groups.group(key);
        if (g == nullptr)
        {
            return;
        }
        bool ok = false;
        auto name = QInputDialog::getText(this, "Rename group", "Name",
                                          QLineEdit::Normal, g->name, &ok);
        if (ok && !name.trimmed().isEmpty())
        {
            groups.renameGroup(key, name);
        }
    }
    else if (kind == MemberItem || kind == UngroupedItem)
    {
        bool ok = false;
        auto name = QInputDialog::getText(this, "Rename user", "Username",
                                          QLineEdit::Normal, key, &ok);
        if (ok && !name.trimmed().isEmpty())
        {
            groups.renameUser(key, name);
        }
    }
}

void ColourGroupsPanel::showItemMenu(const QPoint &pos)
{
    auto *item = this->tree_->itemAt(pos);
    if (item == nullptr)
    {
        return;
    }
    auto &groups = ColourGroups::instance();
    const auto kind = item->data(0, KIND_ROLE).toInt();
    const auto key = item->data(0, KEY_ROLE).toString();

    QMenu menu(this);

    if (kind == GroupItem)
    {
        const auto *g = groups.group(key);
        if (g == nullptr)
        {
            return;
        }
        menu.addAction("Change colour…", this, [this, item] {
            this->changeColour(item);
        });
        menu.addAction("Rename…", this, [this, item] {
            this->renameItem(item);
        });
        menu.addAction("Add user…", this, [this, key] {
            AddUserDialog dialog(this, {}, key);
            if (dialog.exec() == QDialog::Accepted && !dialog.login().isEmpty())
            {
                ColourGroups::instance().addToGroup(key, dialog.login());
            }
        });
        menu.addSeparator();

        const bool alert = g->alert;
        const bool sound = g->sound;
        const bool mentions = g->showInMentions;
        auto *a = menu.addAction("Flash taskbar", this,
                                 [key, alert, sound, mentions] {
                                     ColourGroups::instance().setGroupFlags(
                                         key, !alert, sound, mentions);
                                 });
        a->setCheckable(true);
        a->setChecked(alert);
        a = menu.addAction("Play sound", this, [key, alert, sound, mentions] {
            ColourGroups::instance().setGroupFlags(key, alert, !sound,
                                                   mentions);
        });
        a->setCheckable(true);
        a->setChecked(sound);
        a = menu.addAction("Show in mentions", this,
                           [key, alert, sound, mentions] {
                               ColourGroups::instance().setGroupFlags(
                                   key, alert, sound, !mentions);
                           });
        a->setCheckable(true);
        a->setChecked(mentions);
        menu.addSeparator();

        if (groups.defaultGroupId() == key)
        {
            menu.addAction("Unset default group", this, [] {
                ColourGroups::instance().setDefaultGroup({});
            });
        }
        else
        {
            menu.addAction("Set as default group", this, [key] {
                ColourGroups::instance().setDefaultGroup(key);
            });
        }
        menu.addSeparator();
        menu.addAction("Delete group…", this, [this, key] {
            this->deleteGroup(key);
        });
    }
    else if (kind == MemberItem || kind == UngroupedItem)
    {
        const auto currentGroup = item->data(0, GROUP_ROLE).toString();
        menu.addAction("Change colour…", this, [this, item] {
            this->changeColour(item);
        });
        menu.addAction("Rename…", this, [this, item] {
            this->renameItem(item);
        });
        auto *move = menu.addMenu("Move to");
        for (const auto &g : groups.groups())
        {
            if (g.id == currentGroup)
            {
                continue;
            }
            move->addAction(swatch(*g.color), g.name, this, [key, id = g.id] {
                ColourGroups::instance().addToGroup(id, key);
            });
        }
        if (kind == MemberItem)
        {
            move->addSeparator();
            move->addAction("Ungrouped (keeps the group's colour)", this,
                            [key, currentGroup] {
                                auto &groups = ColourGroups::instance();
                                const auto *g = groups.group(currentGroup);
                                groups.setUngrouped(
                                    key, g != nullptr ? *g->color : QColor());
                            });
        }
        move->setEnabled(!move->actions().isEmpty());
        menu.addSeparator();
        menu.addAction("Remove", this, [key] {
            ColourGroups::instance().removeUser(key);
        });
    }
    else
    {
        menu.addAction("Add user…", this, [this] {
            this->addUser();
        });
    }

    menu.exec(this->tree_->viewport()->mapToGlobal(pos));
}

void ColourGroupsPanel::addUser()
{
    AddUserDialog dialog(this, {}, {});
    if (dialog.exec() != QDialog::Accepted || dialog.login().isEmpty())
    {
        return;
    }
    auto &groups = ColourGroups::instance();
    if (dialog.target() == UNGROUPED_KEY)
    {
        groups.setUngrouped(dialog.login(), dialog.colour());
    }
    else
    {
        groups.addToGroup(dialog.target(), dialog.login());
    }
}

void ColourGroupsPanel::newGroup()
{
    bool ok = false;
    auto name = QInputDialog::getText(this, "New group", "Group name",
                                      QLineEdit::Normal, {}, &ok);
    if (!ok || name.trimmed().isEmpty())
    {
        return;
    }
    pickColour(
        this, highlights::UserHighlight::BACKGROUND_COLOR_DEFAULT,
        name.trimmed() + " colour", {}, [name](std::optional<QColor> c) {
            ColourGroups::instance().createGroup(
                name, c.value_or(
                          highlights::UserHighlight::BACKGROUND_COLOR_DEFAULT));
        });
}

void ColourGroupsPanel::deleteGroup(const QString &id)
{
    const auto *g = ColourGroups::instance().group(id);
    if (g == nullptr)
    {
        return;
    }
    QMessageBox box(this);
    box.setWindowTitle("Delete group");
    box.setText(QStringLiteral("Delete %1?").arg(g->name));
    box.setInformativeText(
        QStringLiteral("It has %1 user(s).").arg(g->members.size()));
    auto *keep =
        box.addButton("Keep users (ungrouped)", QMessageBox::AcceptRole);
    auto *remove =
        box.addButton("Remove users too", QMessageBox::DestructiveRole);
    box.addButton(QMessageBox::Cancel);
    box.exec();

    if (box.clickedButton() == keep)
    {
        ColourGroups::instance().deleteGroup(id, true);
    }
    else if (box.clickedButton() == remove)
    {
        ColourGroups::instance().deleteGroup(id, false);
    }
}

}  // namespace chatterino
