/*
    SPDX-FileCopyrightText: 2026 Rupam3238

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef OKULAR_LATENCYLOG_H
#define OKULAR_LATENCYLOG_H

#include "chartacore_export.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QString>

class QMutex;

/**
 * A rolling "flight recorder" for diagnosing strokes that appear late.
 *
 * It keeps the last 30 minutes in <generic data dir>/charta/latency.log. Lines are written by a separate thread, so
 * they reach the disk even while the GUI thread is stuck. Nothing from the document (text, file name, coordinates)
 * is recorded. Every call is a no-op until start() has been called, and CHARTA_LATENCY_LOG=0 disables it.
 */
namespace Okular::LatencyLog
{
CHARTACORE_EXPORT void start();
CHARTACORE_EXPORT bool enabled();
CHARTACORE_EXPORT QString filePath();
/** Copies the log to a new file in ~/charta-reports and returns its path, or an empty string on failure. */
CHARTACORE_EXPORT QString exportReport();
/** Goes up while the GUI event loop runs; unchanged across a slow event means the window really was frozen. */
CHARTACORE_EXPORT quint64 heartbeatCount();
/** A line describing the machine and build, repeated in the log because old lines are pruned. */
CHARTACORE_EXPORT void setEnvironment(const QString &description);
CHARTACORE_EXPORT void write(const char *category, const QString &message);

/** A pen or mouse event that reached the drawing tool. @p timestamp is QInputEvent::timestamp(). */
CHARTACORE_EXPORT void penEvent(const char *device, QEvent::Type type, quint64 timestamp);
/** The stroke just finished is now in the document; a page image with revision >= @p revision contains it. */
CHARTACORE_EXPORT void strokeCommitted(int page, quint64 revision);
/** The page view received a new page image. */
CHARTACORE_EXPORT void pageImageDelivered(int page, quint64 revision);
/** The page view finished painting. */
CHARTACORE_EXPORT void painted(qint64 milliseconds);

/** Adds a duration to the statistics that are summarised every 30 seconds. */
CHARTACORE_EXPORT void measure(const char *metric, qint64 milliseconds);
/** A scroll or key press arrived; the time until the page view next paints is measured. */
CHARTACORE_EXPORT void inputReceived(const char *kind);
/** The view was asked to show something else; times the next paint and the new image of @p page (-1: any page). */
CHARTACORE_EXPORT void viewChanged(const char *what, int page);

/** Names what the GUI thread is doing (shown in stall reports) and logs it if it takes too long. */
class CHARTACORE_EXPORT Scope
{
public:
    explicit Scope(const char *name, int reportAboveMs = 20);
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    const char *m_name;
    int m_reportAboveMs;
    bool m_pushed = false;
    QElapsedTimer m_timer;
};

/** lock() and unlock() of the generator mutex, recording who waited for it, for how long, and who held it. */
CHARTACORE_EXPORT void lock(QMutex *mutex, const QString &who);
CHARTACORE_EXPORT void unlock(QMutex *mutex);

class MutexLocker
{
public:
    MutexLocker(QMutex *mutex, const char *who)
        : m_mutex(mutex)
    {
        lock(m_mutex, QString::fromLatin1(who));
    }
    ~MutexLocker()
    {
        unlock();
    }
    void unlock()
    {
        if (m_mutex) {
            LatencyLog::unlock(m_mutex);
            m_mutex = nullptr;
        }
    }
    MutexLocker(const MutexLocker &) = delete;
    MutexLocker &operator=(const MutexLocker &) = delete;

private:
    QMutex *m_mutex;
};
}

#endif
