#include "widgets/watch/WatchDiagnostics.hpp"

#include "Application.hpp"
#include "common/Version.hpp"
#include "singletons/Paths.hpp"
#include "widgets/watch/MpvWidget.hpp"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSysInfo>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <algorithm>

#ifdef Q_OS_WIN
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <Windows.h>
#else
#    include <sys/resource.h>
#endif

namespace chatterino::watch {

namespace {

/// The UI timer runs every 100 ms; a gap this much longer is a freeze.
constexpr int STALL_INTERVAL_MS = 100;
constexpr int STALL_REPORT_MS = 150;

/// CPU time this process has used, in ms (all threads).
qint64 processCpuMs()
{
#ifdef Q_OS_WIN
    FILETIME created;
    FILETIME exited;
    FILETIME kernel;
    FILETIME user;
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel,
                        &user) == 0)
    {
        return -1;
    }
    auto toMs = [](const FILETIME &t) {
        ULARGE_INTEGER v;
        v.LowPart = t.dwLowDateTime;
        v.HighPart = t.dwHighDateTime;
        return static_cast<qint64>(v.QuadPart / 10000);  // 100 ns units
    };
    return toMs(kernel) + toMs(user);
#else
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0)
    {
        return -1;
    }
    return (usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000 +
           (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1000;
#endif
}

QString mbps(double bitsPerSecond)
{
    return QString::number(bitsPerSecond / 1e6, 'f', 1) + " Mbps";
}

/// "3 (+1)" for a counter, or "-" if mpv doesn't report it.
QString counter(qint64 now, qint64 &last)
{
    if (now < 0)
    {
        return QStringLiteral("-");
    }
    const qint64 delta = last < 0 ? 0 : now - last;
    last = now;
    return delta > 0 ? QStringLiteral("%1 (+%2)").arg(now).arg(delta)
                     : QString::number(now);
}

}  // namespace

WatchDiagnostics::WatchDiagnostics(MpvWidget *video, const QString &channel,
                                   QObject *parent)
    : QObject(parent)
    , video_(video)
    , sampleTimer_(new QTimer(this))
    , stallTimer_(new QTimer(this))
{
    QDir().mkpath(folder());
    const auto stamp =
        QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
    this->file_.setFileName(QDir(folder()).filePath(
        QStringLiteral("%1_%2.txt")
            .arg(stamp,
                 channel.isEmpty() ? QStringLiteral("empty") : channel)));
    (void)this->file_.open(QIODevice::WriteOnly | QIODevice::Text);

    this->write(
        QStringLiteral("Chatterino5 Watch diagnostics: %1").arg(channel));
    this->write(
        QStringLiteral("Started %1 · Chatterino %2 · %3 · %4 CPU threads")
            .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                 Version::instance().fullVersion(),
                 QSysInfo::prettyProductName())
            .arg(QThread::idealThreadCount()));
    this->write(QStringLiteral("mpv %1 · hwdec %2 · vo %3")
                    .arg(video->stringProperty("mpv-version"),
                         video->stringProperty("hwdec"),
                         video->stringProperty("current-vo")));
    this->write(QStringLiteral(
        "Each second: buffer ahead · download speed · stream bitrate · "
        "fps shown/stream · dropped frames (decoder / display) · late "
        "frames · A/V sync · hardware decoder · app CPU (whole PC = 100%) "
        "· what's playing"));
    this->write({});

    video->setLogMessages(true);
    QObject::connect(
        video, &MpvWidget::logMessage, this,
        [this](const QString &level, const QString &text) {
            this->event(QStringLiteral("mpv %1: %2").arg(level, text));
        });

    QObject::connect(video, &MpvWidget::bufferingChanged, this,
                     [this](bool buffering) {
                         this->buffering_ = buffering;
                     });

    this->sinceSample_.start();
    this->lastCpuMs_ = processCpuMs();
    this->sampleTimer_->setInterval(1000);
    QObject::connect(this->sampleTimer_, &QTimer::timeout, this, [this] {
        this->sample();
    });
    this->sampleTimer_->start();

    this->sinceStallCheck_.start();
    this->stallTimer_->setInterval(STALL_INTERVAL_MS);
    this->stallTimer_->setTimerType(Qt::PreciseTimer);
    QObject::connect(this->stallTimer_, &QTimer::timeout, this, [this] {
        this->checkStall();
    });
    this->stallTimer_->start();
}

WatchDiagnostics::~WatchDiagnostics()
{
    this->event(QStringLiteral("Recording stopped"));
    if (this->video_ != nullptr)
    {
        this->video_->setLogMessages(false);
    }
}

QString WatchDiagnostics::folder()
{
    return QDir(getApp()->getPaths().settingsDirectory)
        .filePath("Watch diagnostics");
}

void WatchDiagnostics::reveal(const QString &file)
{
#ifdef Q_OS_WIN
    QProcess explorer;
    explorer.setProgram("explorer.exe");
    explorer.setNativeArguments(
        QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(file)));
    if (explorer.startDetached())
    {
        return;
    }
#endif
    QDesktopServices::openUrl(
        QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
}

QString WatchDiagnostics::filePath() const
{
    return this->file_.fileName();
}

void WatchDiagnostics::write(const QString &line)
{
    if (!this->file_.isOpen())
    {
        return;
    }
    this->file_.write(line.toUtf8());
    this->file_.write("\n");
    this->file_.flush();
}

void WatchDiagnostics::event(const QString &text)
{
    this->write(QDateTime::currentDateTime().toString("HH:mm:ss.zzz") +
                "  >> " + text);
}

void WatchDiagnostics::checkStall()
{
    // If the app's main thread was busy (chat, layout, painting), this timer
    // fires late; the video stutters with it.
    const qint64 gap = this->sinceStallCheck_.restart();
    if (gap > STALL_INTERVAL_MS + STALL_REPORT_MS)
    {
        this->event(QStringLiteral("UI stalled %1 ms (the app was busy)")
                        .arg(gap - STALL_INTERVAL_MS));
    }
}

void WatchDiagnostics::sample()
{
    auto *v = this->video_.data();
    if (v == nullptr)
    {
        return;
    }
    double buffer = -1;
    double avsync = 0;
    double fps = -1;
    double streamFps = -1;
    double bitrate = -1;
    qint64 speed = -1;
    qint64 decoderDrops = -1;
    qint64 outputDrops = -1;
    qint64 delayed = -1;
    qint64 mistimed = -1;
    v->doubleProperty("demuxer-cache-duration", buffer);
    const bool haveSync = v->doubleProperty("avsync", avsync);
    v->doubleProperty("estimated-vf-fps", fps);
    v->doubleProperty("container-fps", streamFps);
    v->doubleProperty("video-bitrate", bitrate);
    v->intProperty("cache-speed", speed);
    v->intProperty("decoder-frame-drop-count", decoderDrops);
    v->intProperty("frame-drop-count", outputDrops);
    v->intProperty("vo-delayed-frame-count", delayed);
    v->intProperty("mistimed-frame-count", mistimed);

    const qint64 elapsed = std::max<qint64>(1, this->sinceSample_.restart());
    QString cpu = QStringLiteral("-");
    const qint64 cpuMs = processCpuMs();
    if (cpuMs >= 0 && this->lastCpuMs_ >= 0)
    {
        const double share =
            100.0 * double(cpuMs - this->lastCpuMs_) /
            (double(elapsed) * std::max(1, QThread::idealThreadCount()));
        cpu = QString::number(share, 'f', 0) + "%";
    }
    this->lastCpuMs_ = cpuMs;

    QString hw = v->stringProperty("hwdec-current");
    if (hw.isEmpty() || hw == "no")
    {
        hw = QStringLiteral("software");
    }

    QStringList parts{
        QDateTime::currentDateTime().toString("HH:mm:ss"),
        buffer >= 0 ? QStringLiteral("buf %1s").arg(buffer, 0, 'f', 1)
                    : QStringLiteral("buf -"),
        speed >= 0 ? "dl " + mbps(double(speed) * 8) : "dl -",
        bitrate > 0 ? "br " + mbps(bitrate) : "br -",
        this->downloaded ? QStringLiteral("total %1 MB")
                               .arg(this->downloaded() / 1e6, 0, 'f', 1)
                         : QStringLiteral("total -"),
        QStringLiteral("fps %1/%2")
            .arg(fps > 0 ? QString::number(fps, 'f', 1) : "-",
                 streamFps > 0 ? QString::number(streamFps, 'f', 0) : "-"),
        "drop " + counter(decoderDrops, this->lastDecoderDrops_) + " / " +
            counter(outputDrops, this->lastOutputDrops_),
        "late " + counter(delayed, this->lastDelayed_) + " / " +
            counter(mistimed, this->lastMistimed_),
        haveSync ? QStringLiteral("sync %1%2ms")
                       .arg(avsync >= 0 ? "+" : "")
                       .arg(avsync * 1000, 0, 'f', 0)
                 : QStringLiteral("sync -"),
        "hw " + hw,
        "cpu " + cpu,
    };
    if (this->buffering_)
    {
        parts.append(QStringLiteral("BUFFERING"));
    }
    if (this->context)
    {
        parts.append("[" + this->context() + "]");
    }
    this->write(parts.join("  "));
}

}  // namespace chatterino::watch
