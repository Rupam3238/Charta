/*
    SPDX-FileCopyrightText: 2026 Rupam3238

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "latencysystem.h"

#include <QDir>
#include <QFile>
#include <QStringList>

#include <algorithm>

#ifdef Q_OS_LINUX
#include <unistd.h>
#endif

namespace Okular::LatencyLog
{
namespace
{
QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

struct Task {
    QByteArray name;
    qint64 ticks = 0;
    qint64 majorFaults = 0;
    qint64 residentPages = 0;
    char state = '?';
};

// /proc/<pid>/stat: "pid (name) state ..."; the name may contain spaces and brackets
bool readTask(const QString &path, Task &task)
{
    const QByteArray stat = readAll(path);
    const qsizetype open = stat.indexOf('(');
    const qsizetype close = stat.lastIndexOf(')');
    if (open < 0 || close < open) {
        return false;
    }
    const QList<QByteArray> fields = stat.mid(close + 2).split(' ');
    if (fields.size() < 22) {
        return false;
    }
    task.name = stat.mid(open + 1, close - open - 1);
    task.state = fields[0].isEmpty() ? '?' : fields[0][0];
    task.majorFaults = fields[9].toLongLong();
    task.ticks = fields[11].toLongLong() + fields[12].toLongLong();
    task.residentPages = fields[21].toLongLong();
    return true;
}
}

QList<SystemSampler::Line> SystemSampler::sample()
{
    QList<Line> lines;
#ifdef Q_OS_LINUX
    const bool first = !m_since.isValid();
    const double seconds = first ? 1.0 : std::max<qint64>(m_since.elapsed(), 1) / 1000.0;
    m_since.start();
    const double ticksPerSecond = sysconf(_SC_CLK_TCK);
    const double pageMb = sysconf(_SC_PAGESIZE) / 1048576.0;
    const auto percent = [&](qint64 ticks) { return int(100.0 * ticks / ticksPerSecond / seconds + 0.5); };

    // each core: busy, waiting for disk, taken by a hypervisor
    QStringList cores;
    const QList<QByteArray> statLines = readAll(QStringLiteral("/proc/stat")).split('\n');
    for (const QByteArray &line : statLines) {
        if (!line.startsWith("cpu")) {
            continue;
        }
        const QList<QByteArray> fields = line.simplified().split(' ');
        if (fields.size() < 9) {
            continue;
        }
        qint64 total = 0;
        for (int i = 1; i <= 8; ++i) {
            total += fields[i].toLongLong();
        }
        const QList<qint64> now {total, fields[4].toLongLong(), fields[5].toLongLong(), fields[8].toLongLong()};
        const QList<qint64> old = m_cpus.value(fields[0]);
        if (old.size() == 4 && total > old[0]) {
            const double span = total - old[0];
            cores << QStringLiteral("%1 busy=%2% iowait=%3% steal=%4%")
                         .arg(QString::fromLatin1(fields[0]))
                         .arg(int(100 * (span - (now[1] - old[1]) - (now[2] - old[2])) / span))
                         .arg(int(100 * (now[2] - old[2]) / span))
                         .arg(int(100 * (now[3] - old[3]) / span));
        }
        m_cpus.insert(fields[0], now);
    }

    // the busiest programs, processes of the same name added together. Names only: no arguments or window titles.
    struct Program {
        qint64 ticks = 0;
        double residentMb = 0;
        int processes = 0;
        int waitingForDisk = 0;
    };
    QHash<QByteArray, Program> programs;
    QHash<qint64, qint64> processTicks;
    const QStringList entries = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        bool isNumber = false;
        const qint64 pid = entry.toLongLong(&isNumber);
        Task task;
        if (!isNumber || !readTask(QStringLiteral("/proc/%1/stat").arg(pid), task)) {
            continue;
        }
        processTicks.insert(pid, task.ticks);
        Program &program = programs[task.name];
        program.ticks += m_processTicks.contains(pid) ? task.ticks - m_processTicks.value(pid) : 0;
        program.residentMb += task.residentPages * pageMb;
        ++program.processes;
        program.waitingForDisk += task.state == 'D';
    }
    m_processTicks = processTicks;

    QList<QByteArray> names = programs.keys();
    const auto list = [&](auto better, int count) {
        std::sort(names.begin(), names.end(), [&](const QByteArray &a, const QByteArray &b) { return better(programs[a], programs[b]); });
        QStringList result;
        for (const QByteArray &name : names.mid(0, count)) {
            const Program &p = programs[name];
            result << QStringLiteral("%1 x%2 cpu=%3% ram=%4MB%5")
                          .arg(QString::fromUtf8(name))
                          .arg(p.processes)
                          .arg(percent(p.ticks))
                          .arg(int(p.residentMb))
                          .arg(p.waitingForDisk ? QStringLiteral(" waitingForDisk=%1").arg(p.waitingForDisk) : QString());
        }
        return result.join(QStringLiteral(" | "));
    };
    if (!first) {
        lines.append({"CORES", cores.join(QStringLiteral(" | "))});
        lines.append({"TOP-CPU", list([](const Program &a, const Program &b) { return a.ticks > b.ticks; }, 8)});
        lines.append({"TOP-RAM", list([](const Program &a, const Program &b) { return a.residentMb > b.residentMb; }, 5)});
    }

    // Charta's own threads
    QStringList threads;
    QHash<qint64, qint64> threadTicks;
    qint64 majorFaults = 0;
    const QStringList tids = QDir(QStringLiteral("/proc/self/task")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &tid : tids) {
        Task task;
        if (!readTask(QStringLiteral("/proc/self/task/%1/stat").arg(tid), task)) {
            continue;
        }
        const qint64 id = tid.toLongLong();
        threadTicks.insert(id, task.ticks);
        majorFaults += task.majorFaults;
        const int used = percent(task.ticks - m_threadTicks.value(id, task.ticks));
        if (used > 0 || task.state == 'D') {
            threads << QStringLiteral("%1(%2) cpu=%3% state=%4").arg(QString::fromUtf8(task.name), tid).arg(used).arg(QLatin1Char(task.state));
        }
    }
    m_threadTicks = threadTicks;
    if (!threads.isEmpty()) {
        lines.append({"THREADS", threads.join(QStringLiteral(" | "))});
    }

    // disks: MB read and written per second, and how much of the time they were busy
    QStringList io;
    const QList<QByteArray> diskLines = readAll(QStringLiteral("/proc/diskstats")).split('\n');
    for (const QByteArray &line : diskLines) {
        const QList<QByteArray> f = line.simplified().split(' ');
        if (f.size() < 14 || f[2].startsWith("loop") || f[2].startsWith("ram") || !QFile::exists(QStringLiteral("/sys/block/") + QString::fromLatin1(f[2]))) {
            continue;
        }
        const QList<qint64> now {f[5].toLongLong(), f[9].toLongLong(), f[12].toLongLong()};
        const QList<qint64> old = m_disks.value(f[2]);
        if (old.size() == 3) {
            io << QStringLiteral("%1 read=%2MB/s write=%3MB/s busy=%4%")
                      .arg(QString::fromLatin1(f[2]))
                      .arg((now[0] - old[0]) / 2048.0 / seconds, 0, 'f', 1)
                      .arg((now[1] - old[1]) / 2048.0 / seconds, 0, 'f', 1)
                      .arg(std::min(100, int((now[2] - old[2]) / 10.0 / seconds)));
        }
        m_disks.insert(f[2], now);
    }

    // counts since the last sample
    const auto delta = [&](const QByteArray &name, qint64 now) {
        const qint64 change = now - m_counters.value(name, now);
        m_counters.insert(name, now);
        return change;
    };
    const QList<QByteArray> vmstat = readAll(QStringLiteral("/proc/vmstat")).split('\n');
    for (const QByteArray &line : vmstat) {
        const QList<QByteArray> f = line.split(' ');
        if (f.size() == 2 && (f[0] == "pgmajfault" || f[0] == "pswpin" || f[0] == "pswpout")) {
            io << QStringLiteral("%1=%2").arg(QString::fromLatin1(f[0])).arg(delta(f[0], f[1].toLongLong()));
        }
    }
    io << QStringLiteral("chartaMajorFaults=%1").arg(delta("self-faults", majorFaults));
    const QList<QByteArray> selfIo = readAll(QStringLiteral("/proc/self/io")).split('\n');
    for (const QByteArray &line : selfIo) {
        if (line.startsWith("read_bytes:") || line.startsWith("write_bytes:")) {
            const QByteArray name = line.left(line.indexOf(':'));
            io << QStringLiteral("charta_%1=%2").arg(QString::fromLatin1(name)).arg(delta(name, line.mid(name.size() + 1).trimmed().toLongLong()));
        }
    }
    const QStringList cards = QDir(QStringLiteral("/sys/class/drm")).entryList({QStringLiteral("card?")}, QDir::Dirs);
    for (const QString &card : cards) {
        const QString base = QStringLiteral("/sys/class/drm/") + card;
        for (const char *file : {"/gt_cur_freq_mhz", "/gt_max_freq_mhz", "/device/gpu_busy_percent"}) {
            const QByteArray value = readAll(base + QLatin1String(file)).trimmed();
            if (!value.isEmpty()) {
                io << QStringLiteral("%1%2=%3").arg(card, QLatin1String(file), QString::fromLatin1(value));
            }
        }
    }
    if (!first) {
        lines.append({"IO", io.join(QStringLiteral(" | "))});
    }
#endif
    return lines;
}
}
