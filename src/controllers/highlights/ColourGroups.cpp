// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/highlights/ColourGroups.hpp"

#include "Application.hpp"
#include "controllers/highlights/HighlightResult.hpp"
#include "controllers/highlights/Sounds.hpp"
#include "controllers/highlights/types/AnyHighlight.hpp"
#include "controllers/highlights/types/Common.hpp"
#include "controllers/highlights/types/UserHighlight.hpp"
#include "messages/Message.hpp"
#include "singletons/Settings.hpp"
#include "singletons/WindowManager.hpp"

#include <pajlada/signals/signalholder.hpp>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace chatterino {

namespace {

constexpr QStringView GROUP_SOUND = u"001-ping2";

QString norm(const QString &login)
{
    return login.trimmed().toLower();
}

QColor parseColor(const QString &text, const QColor &fallback)
{
    QColor c(text);
    return c.isValid() ? c : fallback;
}

pajlada::Signals::SignalHolder &settingConnections()
{
    static pajlada::Signals::SignalHolder holder;
    return holder;
}

/// Index of the user highlight for login in sharedHighlights, or -1.
int findUserHighlight(const QString &login)
{
    const auto &items = getSettings()->sharedHighlights.raw();
    for (size_t i = 0; i < items.size(); i++)
    {
        if (const auto *u = std::get_if<highlights::UserHighlight>(&items[i]))
        {
            if (u->getUsername().compare(login, Qt::CaseInsensitive) == 0)
            {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

}  // namespace

ColourGroups &ColourGroups::instance()
{
    static ColourGroups *groups = new ColourGroups;
    return *groups;
}

ColourGroups::ColourGroups()
    : cheerColor_(std::make_shared<QColor>())
    , botColor_(std::make_shared<QColor>())
{
    this->load();

    auto *s = getSettings();
    s->cheerHighlightColor.connect(
        [this](const QString &value) {
            *this->cheerColor_ =
                parseColor(value, QColor(0x91, 0x46, 0xff, 0x7f));
            ColourGroups::repaintChats();
        },
        settingConnections());
    s->botHighlightColor.connect(
        [this](const QString &value) {
            *this->botColor_ =
                parseColor(value, QColor(0x80, 0x80, 0x80, 0x40));
            ColourGroups::repaintChats();
        },
        settingConnections());

    // Cheer and bot checks are rebuilt by the highlight controller.
    auto notify = [this] {
        Q_EMIT this->changed();
    };
    s->cheerHighlightEnabled.connect(notify, settingConnections(), false);
    s->cheerHighlightMinBits.connect(notify, settingConnections(), false);
    s->botHighlightEnabled.connect(notify, settingConnections(), false);
    s->botAccounts.connect(notify, settingConnections(), false);
}

void ColourGroups::load()
{
    this->groups_.clear();
    const auto doc =
        QJsonDocument::fromJson(getSettings()->colourGroups.getValue().toUtf8())
            .object();
    for (const auto &v : doc["groups"].toArray())
    {
        const auto o = v.toObject();
        ColourGroup g;
        g.id = o["id"].toString();
        if (g.id.isEmpty())
        {
            continue;
        }
        g.name = o["name"].toString();
        g.color = std::make_shared<QColor>(
            parseColor(o["color"].toString(),
                       highlights::UserHighlight::BACKGROUND_COLOR_DEFAULT));
        g.alert = o["alert"].toBool(false);
        g.sound = o["sound"].toBool(false);
        g.showInMentions = o["showInMentions"].toBool(false);
        for (const auto &m : o["members"].toArray())
        {
            const auto login = norm(m.toString());
            if (!login.isEmpty() && !g.members.contains(login))
            {
                g.members.append(login);
            }
        }
        this->groups_.push_back(std::move(g));
    }
    this->defaultGroupId_ = doc["default"].toString();
    if (this->group(this->defaultGroupId_) == nullptr)
    {
        this->defaultGroupId_.clear();
    }
}

void ColourGroups::save()
{
    QJsonArray groups;
    for (const auto &g : this->groups_)
    {
        QJsonArray members;
        for (const auto &m : g.members)
        {
            members.append(m);
        }
        groups.append(QJsonObject{
            {"id", g.id},
            {"name", g.name},
            {"color", g.color->name(QColor::HexArgb)},
            {"alert", g.alert},
            {"sound", g.sound},
            {"showInMentions", g.showInMentions},
            {"members", members},
        });
    }
    QJsonObject doc{
        {"groups", groups},
        {"default", this->defaultGroupId_},
    };
    getSettings()->colourGroups.setValue(
        QString::fromUtf8(QJsonDocument(doc).toJson(QJsonDocument::Compact)));
    Q_EMIT this->changed();
}

const std::vector<ColourGroup> &ColourGroups::groups() const
{
    return this->groups_;
}

const ColourGroup *ColourGroups::group(const QString &id) const
{
    for (const auto &g : this->groups_)
    {
        if (g.id == id)
        {
            return &g;
        }
    }
    return nullptr;
}

ColourGroup *ColourGroups::findGroup(const QString &id)
{
    for (auto &g : this->groups_)
    {
        if (g.id == id)
        {
            return &g;
        }
    }
    return nullptr;
}

const ColourGroup *ColourGroups::groupOf(const QString &login) const
{
    const auto name = norm(login);
    for (const auto &g : this->groups_)
    {
        if (g.members.contains(name))
        {
            return &g;
        }
    }
    return nullptr;
}

QString ColourGroups::defaultGroupId() const
{
    return this->defaultGroupId_;
}

void ColourGroups::setDefaultGroup(const QString &id)
{
    this->defaultGroupId_ = this->group(id) != nullptr ? id : QString();
    this->save();
}

QString ColourGroups::createGroup(const QString &name, const QColor &color)
{
    ColourGroup g;
    g.id = highlights::generateID();
    g.name = name.trimmed();
    g.color = std::make_shared<QColor>(color);
    this->groups_.push_back(g);
    this->save();
    return g.id;
}

void ColourGroups::renameGroup(const QString &id, const QString &name)
{
    if (auto *g = this->findGroup(id))
    {
        // Renaming the default group keeps it the default (ids don't change).
        g->name = name.trimmed();
        this->save();
    }
}

void ColourGroups::deleteGroup(const QString &id, bool keepMembers)
{
    auto it = std::find_if(this->groups_.begin(), this->groups_.end(),
                           [&](const auto &g) {
                               return g.id == id;
                           });
    if (it == this->groups_.end())
    {
        return;
    }

    const auto members = it->members;
    const auto color = *it->color;
    this->groups_.erase(it);
    if (this->defaultGroupId_ == id)
    {
        this->defaultGroupId_.clear();
    }
    this->save();

    if (keepMembers)
    {
        for (const auto &m : members)
        {
            this->setUngrouped(m, color);
        }
    }
}

void ColourGroups::setGroupColor(const QString &id, const QColor &color)
{
    if (auto *g = this->findGroup(id))
    {
        *g->color = color;
        this->save();
        ColourGroups::repaintChats();
    }
}

void ColourGroups::setGroupFlags(const QString &id, bool alert, bool sound,
                                 bool showInMentions)
{
    if (auto *g = this->findGroup(id))
    {
        g->alert = alert;
        g->sound = sound;
        g->showInMentions = showInMentions;
        this->save();
    }
}

void ColourGroups::takeOutOfGroups(const QString &login)
{
    const auto name = norm(login);
    for (auto &g : this->groups_)
    {
        g.members.removeAll(name);
    }
}

void ColourGroups::removeUngrouped(const QString &login)
{
    auto &highlights = getSettings()->sharedHighlights;
    for (int i = findUserHighlight(login); i >= 0; i = findUserHighlight(login))
    {
        highlights.removeAt(i);
    }
}

void ColourGroups::addToGroup(const QString &id, const QString &login)
{
    const auto name = norm(login);
    auto *g = this->findGroup(id);
    if (g == nullptr || name.isEmpty())
    {
        return;
    }
    this->removeUngrouped(name);
    this->takeOutOfGroups(name);
    g->members.append(name);
    this->save();
}

void ColourGroups::setUngrouped(const QString &login, const QColor &color)
{
    const auto name = norm(login);
    if (name.isEmpty())
    {
        return;
    }

    const bool wasGrouped = this->groupOf(name) != nullptr;
    this->takeOutOfGroups(name);
    if (wasGrouped)
    {
        this->save();
    }

    auto &highlights = getSettings()->sharedHighlights;
    const int index = findUserHighlight(name);
    if (index >= 0)
    {
        // Keep its alert/sound/mention settings, just change the colour. The
        // colour is shared with its messages, so they change too.
        auto copy = highlights.raw()[static_cast<size_t>(index)];
        std::get<highlights::UserHighlight>(copy).outcome.setBackgroundColor(
            color);
        highlights.removeAt(index);
        highlights.insert(copy, index);
    }
    else
    {
        highlights::UserHighlight h{highlights::generateID()};
        h.setUsername(name);
        h.outcome.setBackgroundColor(color);
        // Colour only, like the groups' defaults.
        h.outcome.alert = false;
        h.outcome.showInMentions = false;
        h.outcome.setSound("");
        highlights.append(h);
    }
    Q_EMIT this->changed();
    ColourGroups::repaintChats();
}

void ColourGroups::removeUser(const QString &login)
{
    const bool wasGrouped = this->groupOf(login) != nullptr;
    this->takeOutOfGroups(login);
    this->removeUngrouped(login);
    if (wasGrouped)
    {
        this->save();
    }
    else
    {
        Q_EMIT this->changed();
    }
}

void ColourGroups::renameUser(const QString &login, const QString &newLogin)
{
    const auto from = norm(login);
    const auto to = norm(newLogin);
    if (to.isEmpty() || from == to)
    {
        return;
    }

    for (auto &g : this->groups_)
    {
        const auto i = g.members.indexOf(from);
        if (i >= 0)
        {
            // Stays in the same group.
            this->removeUngrouped(to);
            this->takeOutOfGroups(to);
            g.members[g.members.indexOf(from)] = to;
            this->save();
            return;
        }
    }

    auto &highlights = getSettings()->sharedHighlights;
    const int index = findUserHighlight(from);
    if (index >= 0)
    {
        // Keeps the same colour.
        const bool wasGrouped = this->groupOf(to) != nullptr;
        this->takeOutOfGroups(to);
        if (wasGrouped)
        {
            this->save();
        }
        const int other = findUserHighlight(to);
        if (other >= 0)
        {
            highlights.removeAt(other);
        }
        const int i = findUserHighlight(from);
        auto copy = highlights.raw()[static_cast<size_t>(i)];
        std::get<highlights::UserHighlight>(copy).setUsername(to);
        highlights.removeAt(i);
        highlights.insert(copy, i);
        Q_EMIT this->changed();
    }
}

std::vector<UngroupedUser> ColourGroups::ungroupedUsers() const
{
    std::vector<UngroupedUser> out;
    for (const auto &h : getSettings()->sharedHighlights.raw())
    {
        if (const auto *u = std::get_if<highlights::UserHighlight>(&h))
        {
            if (this->groupOf(u->getUsername()) != nullptr)
            {
                continue;  // the group wins
            }
            out.push_back({
                .username = u->getUsername(),
                .color = u->outcome.getBackgroundColor(),
            });
        }
    }
    return out;
}

std::optional<UngroupedUser> ColourGroups::ungroupedUser(
    const QString &login) const
{
    const int index = findUserHighlight(login);
    if (index < 0 || this->groupOf(login) != nullptr)
    {
        return std::nullopt;
    }
    const auto &u = std::get<highlights::UserHighlight>(
        getSettings()->sharedHighlights.raw()[static_cast<size_t>(index)]);
    return UngroupedUser{
        .username = u.getUsername(),
        .color = u.outcome.getBackgroundColor(),
    };
}

ColourGroups::ToggleResult ColourGroups::toggleDefaultGroup(
    const QString &login)
{
    if (this->group(this->defaultGroupId_) == nullptr)
    {
        return ToggleResult::NoDefaultGroup;
    }
    if (this->isInDefaultGroup(login))
    {
        this->removeUser(login);
        return ToggleResult::Removed;
    }
    this->addToGroup(this->defaultGroupId_, login);
    return ToggleResult::Added;
}

bool ColourGroups::isInDefaultGroup(const QString &login) const
{
    const auto *g = this->groupOf(login);
    return g != nullptr && g->id == this->defaultGroupId_;
}

std::shared_ptr<QColor> ColourGroups::cheerColor() const
{
    return this->cheerColor_;
}

std::shared_ptr<QColor> ColourGroups::botColor() const
{
    return this->botColor_;
}

QStringList ColourGroups::builtInBots()
{
    return {
        "nightbot",
        "streamelements",
        "moobot",
        "fossabot",
        "streamlabs",
        "wizebot",
        "sery_bot",
        "soundalerts",
        "botrixoficial",
        "kofistreambot",
        "streamlootsbot",
        "own3d",
        "blerp",
        "songlistbot",
        "frostytoolsdotcom",
        "pokemoncommunitygame",
        "deepbot",
        "coebot",
        "phantombot",
        "ankhbot",
        "stay_hydrated_bot",
        "tangiabot",
        "creatisbot",
        "lumiastream",
    };
}

QStringList ColourGroups::botAccounts() const
{
    const auto text = getSettings()->botAccounts.getValue();
    if (text.trimmed().isEmpty())
    {
        return ColourGroups::builtInBots();
    }
    QStringList out;
    for (const auto &line : text.split('\n', Qt::SkipEmptyParts))
    {
        const auto login = norm(line);
        if (!login.isEmpty())
        {
            out.append(login);
        }
    }
    return out;
}

void ColourGroups::buildGroupChecks(std::vector<HighlightCheck> &checks) const
{
    QUrl soundUrl;
    if (auto sound = highlights::resolveDefaultSound(GROUP_SOUND))
    {
        soundUrl = QUrl(sound->resourcePath);
    }

    for (const auto &g : this->groups_)
    {
        if (g.members.isEmpty())
        {
            continue;
        }
        QSet<QString> members(g.members.begin(), g.members.end());
        HighlightResult result{
            .alert = g.alert,
            .sound = g.sound ? soundUrl : QUrl(),
            .color = g.color,
            .showInMentions = g.showInMentions,
        };
        checks.emplace_back([members = std::move(members),
                             result](const HighlightCheckParams &p)
                                -> std::optional<HighlightResult> {
            if (!members.contains(p.senderName.toLower()))
            {
                return std::nullopt;
            }
            return result;
        });
    }
}

std::optional<HighlightCheck> ColourGroups::buildCheerCheck() const
{
    if (!getSettings()->cheerHighlightEnabled)
    {
        return std::nullopt;
    }
    const auto minBits = static_cast<uint32_t>(
        std::max(1, getSettings()->cheerHighlightMinBits.getValue()));
    HighlightResult result = HighlightResult::emptyResult();
    result.color = this->cheerColor_;
    return HighlightCheck{
        [minBits, result](
            const HighlightCheckParams &p) -> std::optional<HighlightResult> {
            if (p.runContext.message.bits < minBits)
            {
                return std::nullopt;
            }
            return result;
        },
    };
}

std::optional<HighlightCheck> ColourGroups::buildBotCheck() const
{
    if (!getSettings()->botHighlightEnabled)
    {
        return std::nullopt;
    }
    const auto list = this->botAccounts();
    QSet<QString> bots(list.begin(), list.end());
    HighlightResult result = HighlightResult::emptyResult();
    result.color = this->botColor_;
    return HighlightCheck{
        [bots = std::move(bots), result](
            const HighlightCheckParams &p) -> std::optional<HighlightResult> {
            if (!bots.contains(p.senderName.toLower()))
            {
                return std::nullopt;
            }
            return result;
        },
    };
}

void ColourGroups::repaintChats()
{
    if (auto *app = tryGetApp())
    {
        if (auto *windows = app->getWindows())
        {
            windows->invalidateChannelViewBuffers();
            windows->repaintVisibleChatWidgets();
        }
    }
}

}  // namespace chatterino
