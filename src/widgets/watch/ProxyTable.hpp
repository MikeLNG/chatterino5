// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common/ChatterinoSetting.hpp"

#include <QHash>
#include <QString>
#include <QWidget>

class QTableWidget;

namespace chatterino::watch {
struct StreamSource;
}  // namespace chatterino::watch

namespace chatterino::watch {

/// A proxy list as a table: on/off, the proxy, and its live status, with
/// add / remove / reorder. Saved to the same one-per-line setting as before
/// (a leading '#' means off).
class ProxyTable : public QWidget
{
    Q_OBJECT

public:
    /// VideoSwap: the backup players used during ads ("android autoplay").
    enum class Kind { Playlist, Http, VideoSwap };

    ProxyTable(Kind kind, QStringSetting &setting, QWidget *parent = nullptr);

    /// Tests every proxy (on or off) by loading channel's stream through it.
    /// channel must be live for the result to mean anything.
    void check(const QString &channel);

    /// Marks the proxies Watch panes are playing through right now.
    void refreshInUse();

private:
    struct Status {
        enum class State { Checking, Ok, Failed, Offline };
        State state = State::Checking;
        qint64 ms = 0;
        QString error;
    };

    void load();
    void save();
    int addRow(bool enabled, const QString &text);
    void moveSelected(int delta);
    QString labelOf(const QString &text) const;
    StreamSource sourceOf(const QString &text) const;
    void renderStatus(int row);
    void renderAll();

    Kind kind_;
    QStringSetting &setting_;
    QTableWidget *table_;
    bool loading_ = false;
    int generation_ = 0;
    /// By proxy text, so a result follows its row when rows move.
    QHash<QString, Status> results_;
    /// By label ("eu.luminous.dev"): the channels playing through it.
    QHash<QString, QStringList> inUse_;
};

}  // namespace chatterino::watch
