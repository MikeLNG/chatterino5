// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "controllers/highlights/HighlightCheck.hpp"

#include <QColor>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <vector>

namespace chatterino {

/// A named group of users sharing one highlight colour (and alert, sound and
/// "show in mentions"), like the highlight groups in Xtra5s.
///
/// Members use the group's settings. A user is in one place at a time: in a
/// group, or "ungrouped" (an ordinary user highlight with its own colour), or
/// not highlighted at all.
struct ColourGroup {
    QString id;
    QString name;
    /// Shared with every message highlighted by this group, so changing the
    /// colour recolours messages already in chat.
    std::shared_ptr<QColor> color;
    bool alert = false;
    bool sound = false;
    bool showInMentions = false;
    /// Lowercase logins
    QStringList members;
};

/// An ungrouped user highlight (stored as an ordinary user highlight).
struct UngroupedUser {
    QString username;
    std::shared_ptr<QColor> color;
};

class ColourGroups : public QObject
{
    Q_OBJECT

public:
    static ColourGroups &instance();

    const std::vector<ColourGroup> &groups() const;
    const ColourGroup *group(const QString &id) const;
    /// The group a user is in, or nullptr.
    const ColourGroup *groupOf(const QString &login) const;

    QString defaultGroupId() const;
    void setDefaultGroup(const QString &id);  // empty to unset

    QString createGroup(const QString &name, const QColor &color);
    void renameGroup(const QString &id, const QString &name);
    /// keepMembers: they become ungrouped with the group's colour.
    void deleteGroup(const QString &id, bool keepMembers);
    /// Commits a group colour (also saved).
    void setGroupColor(const QString &id, const QColor &color);
    void setGroupFlags(const QString &id, bool alert, bool sound,
                       bool showInMentions);

    /// Puts login in the group, taking it out of anywhere else.
    void addToGroup(const QString &id, const QString &login);
    /// Makes login ungrouped with its own colour.
    void setUngrouped(const QString &login, const QColor &color);
    /// Stops highlighting login (group or ungrouped).
    void removeUser(const QString &login);
    void renameUser(const QString &login, const QString &newLogin);

    std::vector<UngroupedUser> ungroupedUsers() const;
    std::optional<UngroupedUser> ungroupedUser(const QString &login) const;

    enum class ToggleResult { Added, Removed, NoDefaultGroup };
    /// Adds login to the default group, or takes it out if it is in it.
    ToggleResult toggleDefaultGroup(const QString &login);
    bool isInDefaultGroup(const QString &login) const;

    /// Live colours for cheers and bots (follow their settings).
    std::shared_ptr<QColor> cheerColor() const;
    std::shared_ptr<QColor> botColor() const;
    static QStringList builtInBots();
    QStringList botAccounts() const;

    /// Checks for the highlight controller.
    void buildGroupChecks(std::vector<HighlightCheck> &checks) const;
    std::optional<HighlightCheck> buildCheerCheck() const;
    std::optional<HighlightCheck> buildBotCheck() const;

    /// Repaints every chat (after changing a colour in place).
    static void repaintChats();

Q_SIGNALS:
    /// Groups, members or the default changed (not for live colour previews)
    void changed();

private:
    ColourGroups();

    void load();
    void save();
    ColourGroup *findGroup(const QString &id);
    /// Takes login out of every group (does not save).
    void takeOutOfGroups(const QString &login);
    /// Removes the ungrouped user highlight for login, if any.
    void removeUngrouped(const QString &login);

    std::vector<ColourGroup> groups_;
    QString defaultGroupId_;
    std::shared_ptr<QColor> cheerColor_;
    std::shared_ptr<QColor> botColor_;
};

}  // namespace chatterino
