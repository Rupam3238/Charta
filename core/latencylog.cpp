/*
    SPDX-FileCopyrightText: 2026 Rupam3238

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "latencylog.h"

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

#include <algorithm>
#include <atomic>
#include <limits>
#include <vector>

namespace Okular::LatencyLog
{
namespace
{
constexpr qint64 KeepSeconds = 30 * 60;
constexpr qint64 PruneEveryMs = 2 * 60 * 1000;
constexpr qint64 HeartbeatMs = 200;
constexpr qint64 StallMs = 400;
constexpr qsizetype MaxPendingBytes = 8 * 1024 * 1024;

struct Stroke {
    int number = 0;
    int page = -1;
    quint64 revision = 0;
    qint64 released = 0;
    bool delivered = false;
    bool reportedMissing = false;
};

struct State {
    std::atomic<bool> running {false};
    std::atomic<qint64> heartbeat {0};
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
    prune();
    while (true) {
        const qint64 now = s.clock.elapsed();
        const bool running = s.running;

        // the GUI thread watchdog
        const qint64 beat = s.heartbeat;
        const bool stalled = running && beat > 0 && now - beat > StallMs;
        QString snapshot;
        if ((stalled && (!stallSince || now - lastStallReport > 1000)) || now - lastSnapshot > 30000) {
            snapshot = systemSnapshot(); // read /proc without holding the mutex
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
    {
        QMutexLocker locker(&s.mutex);
        appendLocked("LOG", QStringLiteral("Charta started, Qt %1, platform %2, cpus %3").arg(QString::fromLatin1(qVersion()), qEnvironmentVariable("XDG_SESSION_TYPE")).arg(QThread::idealThreadCount()));
    }
    s.heartbeatTimer = new QTimer;
    QObject::connect(s.heartbeatTimer, &QTimer::timeout, s.heartbeatTimer, [] { state().heartbeat = state().clock.elapsed(); });
    s.heartbeatTimer->start(HeartbeatMs);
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
    for (Stroke &stroke : s.strokes) {
        if (!stroke.delivered && stroke.page == page && stroke.revision <= revision) {
            stroke.delivered = true;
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
        if (held >= 50) {
            appendLocked("LOCK-HELD", QStringLiteral("%1 held the PDF lock for %2ms").arg(s.lockHolder).arg(held));
        }
        s.lockHolder.clear();
    }
    mutex->unlock();
}
}
