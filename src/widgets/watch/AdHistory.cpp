// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/watch/AdHistory.hpp"

#include "Application.hpp"
#include "common/Version.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Settings.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringList>
#include <QSysInfo>

#include <cmath>
#include <cstdlib>

namespace chatterino::watch {

namespace {

constexpr int KEEP_DAYS = 7;
constexpr int MAX_VALUE = 80;
const char *const TIME_FORMAT = "yyyy-MM-dd HH:mm:ss.zzz";

/// Sessions open in this process, per channel (two panes can show the same
/// channel): a file isn't pruned while another session is writing to it.
QHash<QString, int> &openSessions()
{
    static QHash<QString, int> sessions;
    return sessions;
}

QString shortened(const QString &value)
{
    return value.size() > MAX_VALUE
               ? value.left(MAX_VALUE) +
                     QStringLiteral("…(%1)").arg(value.size())
               : value;
}

/// ms as seconds with 1 or 3 decimals, rounded half up in whole numbers (so
/// Xtra5s prints exactly the same).
QString decimal(qint64 ms, int decimals)
{
    const bool negative = ms < 0;
    ms = std::llabs(ms);
    QString digits;
    if (decimals == 1)
    {
        const auto tenths = (ms + 50) / 100;
        digits = QStringLiteral("%1.%2").arg(tenths / 10).arg(tenths % 10);
    }
    else
    {
        digits = QStringLiteral("%1.%2").arg(ms / 1000).arg(ms % 1000, 3, 10,
                                                            QChar('0'));
    }
    return negative ? "-" + digits : digits;
}

/// Deletes the files of channels not watched for 7 days (once per run).
void removeOldFiles(const QString &folder)
{
    static bool done = false;
    if (done)
    {
        return;
    }
    done = true;
    const auto cutoff = QDateTime::currentDateTime().addDays(-KEEP_DAYS);
    const auto files = QDir(folder).entryInfoList({"*.txt"}, QDir::Files);
    for (const auto &info : files)
    {
        if (info.lastModified() < cutoff &&
            !openSessions().contains(info.completeBaseName()))
        {
            QFile::remove(info.absoluteFilePath());
        }
    }
}

/// Drops the lines older than 7 days from a channel's file.
void pruneFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }
    const auto contents = file.readAll();
    file.close();
    const auto kept = pruneAdHistory(
        contents, QDateTime::currentDateTime().addDays(-KEEP_DAYS));
    if (kept.size() != contents.size() &&
        file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        file.write(kept);
    }
}

}  // namespace

// ---- Shared line format (the same in Xtra5s's AdHistory.kt) ----

QString adHistoryLine(const QDateTime &when, const QString &text)
{
    auto flat = text;
    flat.replace('\n', QStringLiteral(" / "));
    return when.toString(TIME_FORMAT) + QStringLiteral("  C5   ") + flat;
}

QByteArray pruneAdHistory(const QByteArray &contents, const QDateTime &cutoff)
{
    QByteArray out;
    out.reserve(contents.size());
    bool keep = true;
    const auto lines = contents.split('\n');
    for (int i = 0; i < lines.size(); i++)
    {
        const auto &line = lines.at(i);
        if (i == lines.size() - 1 && line.isEmpty())
        {
            break;  // the file's last newline
        }
        const auto when = QDateTime::fromString(
            QString::fromLatin1(line.left(23)), TIME_FORMAT);
        if (when.isValid())
        {
            keep = when >= cutoff;
        }
        if (keep)
        {
            out += line;
            out += '\n';
        }
    }
    return out;
}

QString adHistoryDuration(qint64 seconds)
{
    const auto h = seconds / 3600;
    const auto m = (seconds / 60) % 60;
    const auto s = seconds % 60;
    return h > 0 ? QStringLiteral("%1:%2:%3")
                       .arg(h)
                       .arg(m, 2, 10, QChar('0'))
                       .arg(s, 2, 10, QChar('0'))
                 : QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

QString adHistoryTotals(int breaks, qint64 adMs, qint64 backupMs,
                        qint64 hiddenMs, qint64 shownMs)
{
    if (breaks <= 0)
    {
        return QStringLiteral("no ad breaks");
    }
    auto secs = [](qint64 ms) {
        return QString::number((ms + 500) / 1000);
    };
    return QStringLiteral("%1 ad break%2 · ads %3 s (on a backup %4 s · "
                          "hidden %5 s · shown %6 s)")
        .arg(QString::number(breaks), breaks == 1 ? "" : "s", secs(adMs),
             secs(backupMs), secs(hiddenMs), secs(shownMs));
}

QString adMarkerText(const QMap<QString, QString> &attributes,
                     const QDateTime &start, const QDateTime &end)
{
    QStringList parts;
    parts << QStringLiteral("ID=%1").arg(shortened(attributes.value("ID")));
    if (const auto cls = attributes.value("CLASS"); !cls.isEmpty())
    {
        parts << QStringLiteral("CLASS=%1").arg(shortened(cls));
    }
    parts << QStringLiteral("START=%1")
                 .arg(start.isValid()
                          ? start.toLocalTime().toString("HH:mm:ss.zzz")
                          : QStringLiteral("?"));
    parts << QStringLiteral("LENGTH=%1")
                 .arg(start.isValid() && end.isValid()
                          ? decimal(start.msecsTo(end), 3) + "s"
                          : QStringLiteral("?"));
    for (auto it = attributes.begin(); it != attributes.end(); ++it)
    {
        if (it.key().startsWith(QStringLiteral("X-")))
        {
            parts << QStringLiteral("%1=%2").arg(it.key(),
                                                 shortened(it.value()));
        }
    }
    return parts.join(' ');
}

QString adMarkerLead(const QDateTime &newestSegment, const QDateTime &start)
{
    if (!newestSegment.isValid() || !start.isValid())
    {
        return {};
    }
    const auto ms = newestSegment.msecsTo(start);
    return QStringLiteral("(starts %1 s %2 the newest segment)")
        .arg(decimal(std::llabs(ms), 1),
             ms >= 0 ? QStringLiteral("after") : QStringLiteral("before"));
}

// ---- The log ----

AdHistory::AdHistory(const QString &channel)
    : channel_(channel.toLower())
{
    this->opened_.start();
    const auto dir = folder();
    this->file_ = QDir(dir).filePath(this->channel_ + ".txt");
    if (enabled())
    {
        QDir().mkpath(dir);
        removeOldFiles(dir);
        if (!openSessions().contains(this->channel_))
        {
            pruneFile(this->file_);
        }
    }
    openSessions()[this->channel_]++;
    this->event(QStringLiteral("=== Opened %1 · Chatterino5 %2 · %3")
                    .arg(this->channel_,
                         Version::instance().commitHash().left(7),
                         QSysInfo::prettyProductName()));
}

AdHistory::~AdHistory()
{
    this->tick();
    this->event(
        QStringLiteral("=== Closed %1 after %2 · %3")
            .arg(this->channel_,
                 adHistoryDuration(this->opened_.elapsed() / 1000),
                 adHistoryTotals(this->breaks_, this->adMs_, this->backupMs_,
                                 this->hiddenMs_, this->shownMs_)));
    auto &sessions = openSessions();
    if (--sessions[this->channel_] <= 0)
    {
        sessions.remove(this->channel_);
    }
}

QString AdHistory::folder()
{
    return QDir(getApp()->getPaths().settingsDirectory)
        .filePath("Watch ad logs");
}

bool AdHistory::enabled()
{
    return getSettings()->watchAdHistory;
}

const QString &AdHistory::channel() const
{
    return this->channel_;
}

void AdHistory::event(const QString &text) const
{
    if (!enabled())
    {
        return;
    }
    // Opened for each line: another pane can write to the same file.
    QFile file(this->file_);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append))
    {
        file.write((adHistoryLine(QDateTime::currentDateTime(), text) + '\n')
                       .toUtf8());
    }
}

void AdHistory::setAdState(bool inBreak, Display display)
{
    this->tick();
    if (inBreak && !this->inBreak_)
    {
        this->breaks_++;
    }
    this->inBreak_ = inBreak;
    this->display_ = display;
}

void AdHistory::tick()
{
    if (this->inBreak_ && this->sinceTick_.isValid())
    {
        const auto ms = this->sinceTick_.elapsed();
        this->adMs_ += ms;
        switch (this->display_)
        {
            case Display::Backup:
                this->backupMs_ += ms;
                break;
            case Display::Hidden:
                this->hiddenMs_ += ms;
                break;
            case Display::Shown:
                this->shownMs_ += ms;
                break;
        }
    }
    this->sinceTick_.start();
}

}  // namespace chatterino::watch
