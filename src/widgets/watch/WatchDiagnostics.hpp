#pragma once

#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QTimer;

namespace chatterino::watch {

class MpvWidget;

/// Records a pane's playback to a text file while switched on (⋯ → Record
/// diagnostics): one line a second (frames, buffer, network, CPU) plus a
/// line for each event, to find out what causes stutters.
class WatchDiagnostics : public QObject
{
public:
    WatchDiagnostics(MpvWidget *video, const QString &channel, QObject *parent);
    ~WatchDiagnostics() override;

    /// Where the logs go (in Chatterino's settings folder).
    static QString folder();

    QString filePath() const;

    /// Opens the folder in File Explorer with the file highlighted.
    static void reveal(const QString &file);

    /// Writes a timestamped line.
    void event(const QString &text);

    /// What's playing, e.g. "1080p60 · via eu.luminous.dev", for each line.
    std::function<QString()> context;
    /// The pane's downloaded total (bytes), for each line.
    std::function<double()> downloaded;

private:
    void sample();
    void checkStall();
    void write(const QString &line);

    QPointer<MpvWidget> video_;
    QFile file_;
    QTimer *sampleTimer_;
    QTimer *stallTimer_;
    QElapsedTimer sinceStallCheck_;
    QElapsedTimer sinceSample_;

    // Counters at the previous sample, for "+n" per second
    qint64 lastDecoderDrops_ = -1;
    qint64 lastOutputDrops_ = -1;
    qint64 lastDelayed_ = -1;
    qint64 lastMistimed_ = -1;
    qint64 lastCpuMs_ = -1;
    bool buffering_ = false;
};

}  // namespace chatterino::watch
