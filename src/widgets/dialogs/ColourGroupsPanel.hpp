// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <pajlada/signals/signalholder.hpp>
#include <QColor>
#include <QDialog>
#include <QSet>
#include <QString>

#include <functional>
#include <optional>

class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace chatterino {

class ColourPreview;

/// "Colours": highlight groups (folders with a shared colour), ungrouped
/// users and the special message colours, like Xtra5s's "Chat colors".
class ColourGroupsPanel : public QDialog
{
    Q_OBJECT

public:
    /// Shows the panel (one at a time), next to parent's window.
    static void showPanel(QWidget *parent);

    /// Adds login to the default group, or takes it out, and says so in a
    /// tooltip at the mouse.
    static void toggleDefaultGroup(const QString &login);

    /// Opens a colour picker. preview is called while picking (for live
    /// changes in chat); done gets the chosen colour, or nothing if cancelled.
    static void pickColour(QWidget *parent, const QColor &initial,
                           const QString &title,
                           std::function<void(const QColor &)> preview,
                           std::function<void(std::optional<QColor>)> done);

private:
    explicit ColourGroupsPanel(QWidget *parent);

    QWidget *buildUsersTab();
    QWidget *buildSpecialTab();

    void refresh();
    void onItemClicked(QTreeWidgetItem *item, int column);
    void showItemMenu(const QPoint &pos);
    void changeColour(QTreeWidgetItem *item);
    void renameItem(QTreeWidgetItem *item);
    void addUser();
    void newGroup();
    void deleteGroup(const QString &id);

    QLineEdit *filter_;
    QTreeWidget *tree_;
    ColourPreview *preview_;
    QSet<QString> collapsed_;
    pajlada::Signals::SignalHolder signals_;
};

}  // namespace chatterino
