/*
    SPDX-FileCopyrightText: 2026 Rupam3238

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "latencylog.h"
#include "latencysystem.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QMutex>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>

#include <QRegularExpression>
#include <QSysInfo>

#include <algorithm>
#include <atomic>
#include <limits>
#include <vector>

#ifdef Q_OS_LINUX
#include <sys/syscall.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#endif
#endif

namespace Okular::LatencyLog
{
namespace
{
constexpr qint64 KeepSeconds = 30 * 60;
constexpr qint64 PruneEveryMs = 2 * 60 * 1000;
constexpr qint64 HeartbeatMs = 100;
constexpr qint64 StallMs = 300;
constexpr qsizetype MaxPendingBytes = 8 * 1024 * 1024;

struct Stroke {
    int number = 0;
    int page = -1;
    quint64 revision = 0;
    qint64 released = 0;
    bool delivered = false;
    bool reportedMissing = false;
};

struct Metric {
    qint64 count = 0;
    qint64 total = 0;
    qint64 max = 0;
    qint64 over50 = 0;
};

struct State {
    std::atomic<bool> running {false};
    std::atomic<qint64> heartbeat {0};
    std::atomic<quint64> beats {0};
    qint64 guiTid = 0;
    QtMessageHandler previousHandler = nullptr;
    QString environment;
    qint64 messageSecond = 0;
    int messagesThisSecond = 0;
    QElapsedTimer clock;
    QString path;

    QMutex mutex; // guards everything below; never held while doing I/O
    QWaitCondition wake;
    QByteArray pending;
    int dropped = 0;
    std::vector<const char *> guiScopes;
    QString lockHolder;
    qint64 lockHeldSince = 0;
    QString guiLockWait;

    // the stroke being drawn
    int strokeCount = 0;
    bool down = false;
    qint64 pressed = 0;
    qint64 released = 0;
    qint64 lastMove = 0;
    qint64 maxGap = 0;
    qint64 maxDelay = 0;
    int moves = 0;
    bool awaitPressPaint = false;
    bool awaitReleasePaint = false;
    qint64 clockOffset = std::numeric_limits<qint64>::max();
    std::vector<Stroke> strokes; // finished, not yet seen on screen

    QMap<QByteArray, Metric> metrics;
    const char *inputKind = nullptr;
    qint64 inputAt = 0;
    QByteArray view;
    int viewPage = -1;
    qint64 viewAt = 0;
    bool viewAwaitsPaint = false;
    bool viewAwaitsImage = false;

    QThread *thread = nullptr;
    QTimer *heartbeatTimer = nullptr;
};

State &state()
{
    static State *s = new State; // deliberately leaked: render threads may log during shutdown
    return *s;
}

bool isGuiThread()
{
    return QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread();
}

// caller holds state().mutex
void appendLocked(const char *category, const QString &message)
{
    State &s = state();
    if (s.pending.size() > MaxPendingBytes) {
        ++s.dropped;
        return;
    }
    const char *thread = isGuiThread() ? "gui" : "bg";
    s.pending += QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz")).toLatin1() + ' ' + QByteArray::number(QCoreApplication::applicationPid()) + ' ' + thread + ' ' + category + ' '
        + message.toUtf8() + '\n';
}

// caller holds state().mutex
void measureLocked(const QByteArray &name, qint64 milliseconds)
{
    Metric &m = state().metrics[name];
    ++m.count;
    m.total += milliseconds;
    m.max = std::max(m.max, milliseconds);
    m.over50 += milliseconds > 50;
}

// Where the GUI thread is while it is frozen. The signal handler writes its own call stack into a pipe.
#ifdef __GLIBC__
int stackPipe[2] = {-1, -1};

void stackHandler(int)
{
    const int savedErrno = errno;
    void *frames[48];
    const int count = backtrace(frames, 48);
    backtrace_symbols_fd(frames, count, stackPipe[1]);
    errno = savedErrno;
}

void prepareStacks()
{
    if (qgetenv("CHARTA_LATENCY_STACKS") == "0" || pipe2(stackPipe, O_NONBLOCK | O_CLOEXEC) != 0) {
        return;
    }
    void *frame[1];
    backtrace(frame, 1); // loads what backtrace() needs now, which would not be safe inside the handler
    struct sigaction action = {};
    action.sa_handler = stackHandler;
    action.sa_flags = SA_RESTART;
    sigemptyset(&action.sa_mask);
    sigaction(SIGRTMIN + 5, &action, nullptr);
}

QList<QByteArray> guiStack()
{
    if (stackPipe[0] < 0 || syscall(SYS_tgkill, getpid(), pid_t(state().guiTid), SIGRTMIN + 5) != 0) {
        return {};
    }
    QThread::msleep(50);
    QByteArray data;
    char buffer[4096];
    for (ssize_t n; (n = read(stackPipe[0], buffer, sizeof buffer)) > 0;) {
        data.append(buffer, n);
    }
    QList<QByteArray> frames = data.split('\n');
    for (QByteArray &frame : frames) {
        const qsizetype bracket = frame.indexOf('(');
        const qsizetype slash = frame.lastIndexOf('/', bracket < 0 ? -1 : bracket);
        frame = frame.mid(slash + 1); // library name without its folder
    }
    frames.removeAll(QByteArray());
    return frames;
}
#else
void prepareStacks()
{
}
QList<QByteArray> guiStack()
{
    return {};
}
#endif

QByteArray procValue(const char *file, const QByteArray &key)
{
    QFile f(QString::fromLatin1(file));
    if (!f.open(QIODevice::ReadOnly)) {
        return "?";
    }
    const QList<QByteArray> lines = f.readAll().split('\n');
    for (const QByteArray &line : lines) {
        if (line.startsWith(key)) {
            return line.mid(key.size()).simplified();
        }
    }
    return "?";
}

QString systemSnapshot()
{
    const auto text = [](const QByteArray &b) { return QString::fromLatin1(b); };
    return QStringLiteral("rss=%1 swap=%2 memAvailable=%3 load=[%4] pressureCpu=[%5] pressureIo=[%6] pressureMem=[%7]")
        .arg(text(procValue("/proc/self/status", "VmRSS:")),
             text(procValue("/proc/self/status", "VmSwap:")),
             text(procValue("/proc/meminfo", "MemAvailable:")),
             text(procValue("/proc/loadavg", "")),
             text(procValue("/proc/pressure/cpu", "some ")),
             text(procValue("/proc/pressure/io", "some ")),
             text(procValue("/proc/pressure/memory", "some ")));
}

QByteArray readSmall(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(512).simplified() : QByteArray("?");
}

// Things that make a machine slow without Charta doing anything: power saving, heat, other load
QString machineState()
{
    const auto text = [](const QString &path) { return QString::fromLatin1(readSmall(path)); };
    QString result = QStringLiteral(" threads=%1 cpuKHz=%2 governor=%3 tempMilliC=%4")
                         .arg(QString::fromLatin1(procValue("/proc/self/status", "Threads:")),
                              text(QStringLiteral("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")),
                              text(QStringLiteral("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor")),
                              text(QStringLiteral("/sys/class/thermal/thermal_zone0/temp")));
    const QDir supplies(QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString base = supplies.filePath(name);
        result += QStringLiteral(" power[%1 online=%2 status=%3 capacity=%4]")
                      .arg(name, text(base + QStringLiteral("/online")), text(base + QStringLiteral("/status")), text(base + QStringLiteral("/capacity")));
    }
    // utime and stime of this process, in clock ticks: the difference between two lines is its CPU use
    const QList<QByteArray> stat = readSmall(QStringLiteral("/proc/self/stat")).split(' ');
    if (stat.size() > 14) {
        result += QStringLiteral(" cpuTicks=%1").arg(stat[13].toLongLong() + stat[14].toLongLong());
    }
    return result;
}

// What the kernel says the frozen GUI thread is doing: R computing, D waiting for disk, S sleeping or waiting
QString guiThreadState()
{
    const QString base = QStringLiteral("/proc/self/task/%1/").arg(state().guiTid);
    const QByteArray stat = readSmall(base + QStringLiteral("stat"));
    const QByteArray letter = stat.mid(stat.lastIndexOf(')') + 2, 1);
    return QStringLiteral("threadState=%1 kernelWait=%2").arg(QString::fromLatin1(letter), QString::fromLatin1(readSmall(base + QStringLiteral("wchan"))));
}

void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    State &s = state();
    if (type != QtDebugMsg && type != QtInfoMsg && s.running) {
        static const QRegularExpression paths(QStringLiteral("(file:)?/[^\\s\"']+[^\"']*"));
        QString safe = message.left(400);
        safe.replace(paths, QStringLiteral("<path>")); // file names are private
        QMutexLocker locker(&s.mutex);
        const qint64 second = s.clock.elapsed() / 1000;
        if (second != s.messageSecond) {
            s.messageSecond = second;
            s.messagesThisSecond = 0;
        }
        if (++s.messagesThisSecond <= 10) {
            appendLocked("QT-WARNING", QStringLiteral("%1: %2").arg(QString::fromLatin1(context.category ? context.category : ""), safe));
        }
    }
    if (s.previousHandler) {
        s.previousHandler(type, context, message);
    }
}

// A marker file per running process; one left behind by a process that is gone means it crashed or was killed
void markRunning(const QString &directory)
{
#ifdef Q_OS_LINUX
    const QStringList markers = QDir(directory).entryList({QStringLiteral("running-*")}, QDir::Files);
    for (const QString &marker : markers) {
        if (!QFileInfo::exists(QStringLiteral("/proc/") + marker.mid(8))) {
            appendLocked("CRASH", QStringLiteral("process %1 ended without closing cleanly (crash, kill or power loss)").arg(marker.mid(8)));
            QFile::remove(directory + QLatin1Char('/') + marker);
        }
    }
    QFile own(directory + QStringLiteral("/running-%1").arg(QCoreApplication::applicationPid()));
    own.open(QIODevice::WriteOnly);
#else
    Q_UNUSED(directory)
#endif
}

// caller holds state().mutex
QString guiActivityLocked()
{
    State &s = state();
    QStringList scopes;
    for (const char *name : s.guiScopes) {
        scopes << QString::fromLatin1(name);
    }
    QString activity = QStringLiteral("guiIn=[%1]").arg(scopes.join(QStringLiteral(" > ")));
    if (!s.guiLockWait.isEmpty()) {
        activity += QStringLiteral(" guiWaitingForLockIn=[%1]").arg(s.guiLockWait);
    }
    if (!s.lockHolder.isEmpty()) {
        activity += QStringLiteral(" lockHeldBy=[%1] for %2ms").arg(s.lockHolder).arg(s.clock.elapsed() - s.lockHeldSince);
    }
    return activity;
}

void appendToFile(const QByteArray &data)
{
    State &s = state();
    QLockFile guard(s.path + QStringLiteral(".lock")); // several Charta processes share the file
    if (!guard.tryLock(2000)) {
        return;
    }
    QFile file(s.path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        file.write(data);
    }
}

void prune()
{
    State &s = state();
    QLockFile guard(s.path + QStringLiteral(".lock"));
    if (!guard.tryLock(2000)) {
        return;
    }
    QFile in(s.path);
    QSaveFile out(s.path);
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) {
        return;
    }
    // ISO timestamps sort as text
    const QByteArray cutoff = QDateTime::currentDateTime().addSecs(-KeepSeconds).toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz")).toLatin1();
    bool keep = false;
    while (!in.atEnd()) {
        const QByteArray line = in.readLine();
        keep = keep || line.left(cutoff.size()) >= cutoff;
        if (keep) {
            out.write(line);
        }
    }
    out.commit();
}

void writerLoop()
{
    State &s = state();
    qint64 lastPrune = 0;
    qint64 lastSnapshot = 0;
    qint64 stallSince = 0;
    qint64 lastStallReport = 0;
    qint64 lastEnvironment = 0;
    qint64 lastSample = -5000;
    qint64 lastSummary = 0;
    SystemSampler sampler;
    prune();
    while (true) {
        const qint64 now = s.clock.elapsed();
        const bool running = s.running;

        // the GUI thread watchdog
        const qint64 beat = s.heartbeat;
        const bool stalled = running && beat > 0 && now - beat > StallMs;
        QString snapshot;
        if ((stalled && (!stallSince || now - lastStallReport > 1000)) || now - lastSnapshot > 30000) {
            snapshot = systemSnapshot() + machineState(); // read /proc without holding the mutex
            if (stalled) {
                snapshot += QLatin1Char(' ') + guiThreadState();
            }
        }

        // taken without holding the mutex, which the GUI thread needs
        QList<QByteArray> stack;
        if (stalled && !stallSince) {
            stack = guiStack();
        }
        QList<SystemSampler::Line> sampled;
        if (running && (now - lastSample >= 5000 || (stalled && !stallSince && now - lastSample >= 1000))) {
            lastSample = now;
            sampled = sampler.sample();
        }

        QByteArray batch;
        {
            QMutexLocker locker(&s.mutex);
            if (stalled && (!stallSince || now - lastStallReport > 1000)) {
                stallSince = stallSince ? stallSince : beat;
                lastStallReport = now;
                appendLocked("STALL", QStringLiteral("GUI thread unresponsive for %1ms %2 %3").arg(now - beat).arg(guiActivityLocked(), snapshot));
            } else if (!stalled && stallSince) {
                appendLocked("STALL-END", QStringLiteral("GUI thread was unresponsive for about %1ms").arg(beat - stallSince));
                stallSince = 0;
            }
            for (const QByteArray &frame : std::as_const(stack)) {
                appendLocked("STACK", QString::fromUtf8(frame));
            }
            for (const SystemSampler::Line &line : std::as_const(sampled)) {
                appendLocked(line.category, line.text);
            }
            if (now - lastSummary >= 30000) {
                lastSummary = now;
                for (auto it = s.metrics.cbegin(); it != s.metrics.cend(); ++it) {
                    appendLocked("SUMMARY",
                                 QStringLiteral("%1: n=%2 avg=%3ms max=%4ms over50ms=%5")
                                     .arg(QString::fromLatin1(it.key()))
                                     .arg(it->count)
                                     .arg(it->total / it->count)
                                     .arg(it->max)
                                     .arg(it->over50));
                }
                s.metrics.clear();
            }
            if (now - lastEnvironment > 10 * 60 * 1000 && !s.environment.isEmpty()) {
                lastEnvironment = now;
                appendLocked("ENVIRONMENT", s.environment);
            }
            if (now - lastSnapshot > 30000) {
                lastSnapshot = now;
                appendLocked("SYSTEM", snapshot);
            }
            for (Stroke &stroke : s.strokes) {
                if (!stroke.delivered && !stroke.reportedMissing && now - stroke.released > 2000) {
                    stroke.reportedMissing = true;
                    appendLocked("LATE", QStringLiteral("stroke #%1 page %2 still not in the page image 2s after pen up %3").arg(stroke.number).arg(stroke.page).arg(guiActivityLocked()));
                }
            }
            std::erase_if(s.strokes, [now](const Stroke &stroke) { return now - stroke.released > 60000; });
            if (s.dropped) {
                const int dropped = std::exchange(s.dropped, 0);
                batch = std::exchange(s.pending, {});
                appendLocked("LOG", QStringLiteral("%1 lines dropped (logging faster than the disk)").arg(dropped));
            }
            batch += std::exchange(s.pending, {});
        }

        if (!batch.isEmpty()) {
            appendToFile(batch);
        }
        if (!running) {
            return;
        }
        if (now - lastPrune > PruneEveryMs) {
            lastPrune = now;
            prune();
        }

        QMutexLocker locker(&s.mutex);
        if (s.running) {
            s.wake.wait(&s.mutex, HeartbeatMs);
        }
    }
}

void stop()
{
    State &s = state();
    if (!s.running.exchange(false)) {
        return;
    }
    delete std::exchange(s.heartbeatTimer, nullptr);
    {
        QMutexLocker locker(&s.mutex);
        appendLocked("LOG", QStringLiteral("Charta closing"));
        s.wake.wakeAll();
    }
    s.thread->wait();
    delete std::exchange(s.thread, nullptr);
    QFile::remove(QFileInfo(s.path).path() + QStringLiteral("/running-%1").arg(QCoreApplication::applicationPid()));
}
}

void start()
{
    State &s = state();
    if (s.running || !isGuiThread() || qgetenv("CHARTA_LATENCY_LOG") == "0") {
        return;
    }
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/charta");
    if (!QDir().mkpath(directory)) {
        return;
    }
    s.path = directory + QStringLiteral("/latency.log");
    s.clock.start();
    s.running = true;
#ifdef Q_OS_LINUX
    s.guiTid = syscall(SYS_gettid);
#endif
    {
        QMutexLocker locker(&s.mutex);
        appendLocked("LOG", QStringLiteral("Charta started, Qt %1, platform %2, cpus %3").arg(QString::fromLatin1(qVersion()), qEnvironmentVariable("XDG_SESSION_TYPE")).arg(QThread::idealThreadCount()));
    }
    s.heartbeatTimer = new QTimer;
    QObject::connect(s.heartbeatTimer, &QTimer::timeout, s.heartbeatTimer, [] {
        State &s = state();
        const qint64 now = s.clock.elapsed();
        const qint64 previous = s.heartbeat.exchange(now);
        ++s.beats;
        if (previous > 0) {
            // how late the event loop was: the plainest measure of the window feeling sluggish
            QMutexLocker locker(&s.mutex);
            measureLocked("event loop lag", std::max<qint64>(0, now - previous - HeartbeatMs));
        }
    });
    s.heartbeatTimer->start(HeartbeatMs);
    {
        QMutexLocker locker(&s.mutex);
        markRunning(directory);
    }
    s.previousHandler = qInstallMessageHandler(messageHandler);
    prepareStacks();
    s.thread = QThread::create(writerLoop);
    s.thread->start(QThread::LowPriority);
    qAddPostRoutine(stop);
}

bool enabled()
{
    return state().running;
}

QString filePath()
{
    return state().path;
}

quint64 heartbeatCount()
{
    return state().beats;
}

void setEnvironment(const QString &description)
{
    QMutexLocker locker(&state().mutex);
    state().environment = description;
    if (state().running) {
        appendLocked("ENVIRONMENT", description);
    }
}

QString exportReport()
{
    State &s = state();
    if (!s.running) {
        return {};
    }
    QByteArray pending;
    {
        QMutexLocker locker(&s.mutex);
        appendLocked("USER-MARK", QStringLiteral("report requested: the problem was noticed shortly before this line %1").arg(guiActivityLocked()));
        appendLocked("ENVIRONMENT", s.environment);
        pending = std::exchange(s.pending, {});
    }
    appendToFile(pending);

    const QString directory = QDir::homePath() + QStringLiteral("/charta-reports");
    const QString target = directory + QStringLiteral("/charta-%1.log").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    QLockFile guard(s.path + QStringLiteral(".lock"));
    if (!QDir().mkpath(directory) || !guard.tryLock(2000) || !QFile::copy(s.path, target)) {
        return {};
    }
    return target;
}

void write(const char *category, const QString &message)
{
    if (!enabled()) {
        return;
    }
    QMutexLocker locker(&state().mutex);
    appendLocked(category, message);
}

void penEvent(const char *device, QEvent::Type type, quint64 timestamp)
{
    if (!enabled()) {
        return;
    }
    State &s = state();
    const bool press = type == QEvent::TabletPress || type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick;
    const bool release = type == QEvent::TabletRelease || type == QEvent::MouseButtonRelease;
    const qint64 now = s.clock.elapsed();

    QMutexLocker locker(&s.mutex);
    if (!press && !release && !s.down) {
        return; // hovering
    }
    // Event timestamps use the window system's clock. The smallest difference ever seen stands for "no delay".
    qint64 delay = 0;
    if (timestamp) {
        const qint64 difference = now - qint64(timestamp);
        s.clockOffset = std::min(s.clockOffset, difference);
        delay = difference - s.clockOffset;
        measureLocked("pen event delay", delay);
    }

    if (press) {
        ++s.strokeCount;
        s.down = true;
        s.pressed = s.lastMove = now;
        s.moves = 0;
        s.maxGap = 0;
        s.maxDelay = delay;
        s.awaitPressPaint = true;
        s.awaitReleasePaint = false;
        appendLocked("PEN-DOWN", QStringLiteral("stroke #%1 %2 eventDelay=%3ms").arg(s.strokeCount).arg(QString::fromLatin1(device)).arg(delay));
    } else if (release) {
        if (!s.down) {
            return;
        }
        s.down = false;
        s.released = now;
        s.awaitReleasePaint = true;
        appendLocked("PEN-UP",
                     QStringLiteral("stroke #%1 eventDelay=%2ms duration=%3ms moves=%4 longestGapBetweenMoves=%5ms worstEventDelay=%6ms")
                         .arg(s.strokeCount)
                         .arg(delay)
                         .arg(now - s.pressed)
                         .arg(s.moves)
                         .arg(s.maxGap)
                         .arg(std::max(s.maxDelay, delay)));
    } else {
        const qint64 gap = now - s.lastMove;
        s.lastMove = now;
        ++s.moves;
        s.maxGap = std::max(s.maxGap, gap);
        s.maxDelay = std::max(s.maxDelay, delay);
        // only unusual moves get a line of their own
        if (gap > 60 || delay > 40) {
            appendLocked("PEN-MOVE-LATE", QStringLiteral("stroke #%1 gap=%2ms eventDelay=%3ms").arg(s.strokeCount).arg(gap).arg(delay));
        }
    }
}

void strokeCommitted(int page, quint64 revision)
{
    if (!enabled()) {
        return;
    }
    State &s = state();
    QMutexLocker locker(&s.mutex);
    const qint64 now = s.clock.elapsed();
    const qint64 released = s.down ? now : s.released;
    s.strokes.push_back({s.strokeCount, page, revision, released, false, false});
    appendLocked("COMMITTED", QStringLiteral("stroke #%1 page %2 revision %3, %4ms after pen up").arg(s.strokeCount).arg(page).arg(revision).arg(now - released));
}

void pageImageDelivered(int page, quint64 revision)
{
    if (!enabled()) {
        return;
    }
    State &s = state();
    QMutexLocker locker(&s.mutex);
    const qint64 now = s.clock.elapsed();
    if (s.viewAwaitsImage && (s.viewPage < 0 || s.viewPage == page)) {
        s.viewAwaitsImage = false;
        if (now - s.viewAt < 10000) {
            appendLocked("VIEW", QStringLiteral("%1: new image of page %2 after %3ms").arg(QString::fromLatin1(s.view)).arg(page).arg(now - s.viewAt));
        }
    }
    for (Stroke &stroke : s.strokes) {
        if (!stroke.delivered && stroke.page == page && stroke.revision <= revision) {
            stroke.delivered = true;
            measureLocked("pen up to page image", now - stroke.released);
            appendLocked("IN-PAGE-IMAGE", QStringLiteral("stroke #%1 page %2, %3ms after pen up").arg(stroke.number).arg(page).arg(now - stroke.released));
        }
    }
}

void painted(qint64 milliseconds)
{
    if (!enabled()) {
        return;
    }
    State &s = state();
    QMutexLocker locker(&s.mutex);
    const qint64 now = s.clock.elapsed();
    measureLocked("page view paint", milliseconds);
    if (const char *kind = std::exchange(s.inputKind, nullptr)) {
        const qint64 latency = now - s.inputAt;
        if (latency < 2000) { // later than that, the paint was surely for something else
            measureLocked(QByteArray(kind) + " to paint", latency);
            if (latency > 100) {
                appendLocked("SLOW-INPUT", QStringLiteral("%1 took %2ms to reach the screen").arg(QString::fromLatin1(kind)).arg(latency));
            }
        }
    }
    if (std::exchange(s.viewAwaitsPaint, false)) {
        appendLocked("VIEW", QStringLiteral("%1: first paint after %2ms").arg(QString::fromLatin1(s.view)).arg(now - s.viewAt));
    }
    if (milliseconds > 30) {
        appendLocked("SLOW-PAINT", QStringLiteral("page view paint took %1ms").arg(milliseconds));
    }
    if (std::exchange(s.awaitPressPaint, false)) {
        appendLocked("PAINT", QStringLiteral("stroke #%1 first paint %2ms after pen down").arg(s.strokeCount).arg(now - s.pressed));
    }
    if (std::exchange(s.awaitReleasePaint, false)) {
        appendLocked("PAINT", QStringLiteral("stroke #%1 first paint %2ms after pen up").arg(s.strokeCount).arg(now - s.released));
    }
    std::erase_if(s.strokes, [now](const Stroke &stroke) {
        if (stroke.delivered) {
            appendLocked("ON-SCREEN", QStringLiteral("stroke #%1 page image painted %2ms after pen up").arg(stroke.number).arg(now - stroke.released));
        }
        return stroke.delivered;
    });
}

void measure(const char *metric, qint64 milliseconds)
{
    if (!enabled()) {
        return;
    }
    QMutexLocker locker(&state().mutex);
    measureLocked(metric, milliseconds);
}

void inputReceived(const char *kind)
{
    if (!enabled()) {
        return;
    }
    State &s = state();
    const qint64 now = s.clock.elapsed();
    QMutexLocker locker(&s.mutex);
    if (!s.inputKind || now - s.inputAt > 1000) {
        s.inputKind = kind;
        s.inputAt = now;
    }
}

void viewChanged(const char *what, int page)
{
    if (!enabled()) {
        return;
    }
    State &s = state();
    QMutexLocker locker(&s.mutex);
    s.view = what;
    s.viewPage = page;
    s.viewAt = s.clock.elapsed();
    s.viewAwaitsPaint = s.viewAwaitsImage = true;
}

Scope::Scope(const char *name, int reportAboveMs)
    : m_name(name)
    , m_reportAboveMs(reportAboveMs)
{
    if (!enabled()) {
        return;
    }
    m_timer.start();
    if (isGuiThread()) {
        QMutexLocker locker(&state().mutex);
        state().guiScopes.push_back(name);
        m_pushed = true;
    }
}

Scope::~Scope()
{
    if (!m_timer.isValid() || !enabled()) {
        return;
    }
    const qint64 elapsed = m_timer.elapsed();
    QMutexLocker locker(&state().mutex);
    if (m_pushed && !state().guiScopes.empty()) {
        state().guiScopes.pop_back();
    }
    if (elapsed >= m_reportAboveMs) {
        appendLocked("SLOW", QStringLiteral("%1 took %2ms").arg(QString::fromLatin1(m_name)).arg(elapsed));
    }
}

void lock(QMutex *mutex, const QString &who)
{
    if (!enabled()) {
        mutex->lock();
        return;
    }
    State &s = state();
    const bool gui = isGuiThread();
    QElapsedTimer timer;
    timer.start();
    QString holder;
    if (!mutex->tryLock()) {
        {
            QMutexLocker locker(&s.mutex);
            holder = s.lockHolder.isEmpty() ? QStringLiteral("unknown") : s.lockHolder;
            if (gui) {
                s.guiLockWait = who;
            }
        }
        mutex->lock();
    }
    QMutexLocker locker(&s.mutex);
    if (gui) {
        s.guiLockWait.clear();
    }
    measureLocked(gui ? "GUI wait for PDF lock" : "background wait for PDF lock", timer.elapsed());
    s.lockHolder = who;
    s.lockHeldSince = s.clock.elapsed();
    if (timer.elapsed() >= 5) {
        appendLocked(gui ? "GUI-BLOCKED" : "LOCK-WAIT", QStringLiteral("%1 waited %2ms for the PDF lock, held by [%3]").arg(who).arg(timer.elapsed()).arg(holder));
    }
}

void unlock(QMutex *mutex)
{
    if (enabled()) {
        State &s = state();
        QMutexLocker locker(&s.mutex);
        const qint64 held = s.clock.elapsed() - s.lockHeldSince;
        const QString &who = s.lockHolder;
        measureLocked(who.startsWith(QLatin1String("render")) ? "page render" : who.startsWith(QLatin1String("text")) ? "text extraction" : "other PDF work", held);
        if (held >= 50) {
            appendLocked("LOCK-HELD", QStringLiteral("%1 held the PDF lock for %2ms").arg(s.lockHolder).arg(held));
        }
        s.lockHolder.clear();
    }
    mutex->unlock();
}
}
