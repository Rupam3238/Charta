/*
    SPDX-FileCopyrightText: 2026 Rupam3238

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef OKULAR_LATENCYSYSTEM_H
#define OKULAR_LATENCYSYSTEM_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>

namespace Okular::LatencyLog
{
/** Measures what the whole machine did since the previous call, for the latency log. Linux only. */
class SystemSampler
{
public:
    struct Line {
        const char *category;
        QString text;
    };
    QList<Line> sample();

private:
    QElapsedTimer m_since;
    QHash<QByteArray, QList<qint64>> m_cpus;
    QHash<qint64, qint64> m_processTicks;
    QHash<qint64, qint64> m_threadTicks;
    QHash<QByteArray, QList<qint64>> m_disks;
    QHash<QByteArray, qint64> m_counters;
};
}

#endif
