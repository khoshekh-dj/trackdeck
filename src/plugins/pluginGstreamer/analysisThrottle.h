/********************************************************************
**  TrackDeck, https://github.com/khoshekh-dj/trackdeck
**  Copyright (C) 2026 Khoshekh
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.  Please review the
**  following information to ensure the GNU General Public License
**  version 3.0 requirements will be met:
**
**  http://www.gnu.org/licenses/gpl-3.0.html
**
*********************************************************************/

#ifndef N_ANALYSIS_THROTTLE_H
#define N_ANALYSIS_THROTTLE_H

#include <QElapsedTimer>
#include <QThread>

// The decoder hands audio over as fast as it can, so measuring a track (loudness, tempo, key)
// would keep a CPU core at 100% for as long as it takes. Sleeping a little after each buffer
// spreads the same work over more time, so the player and other programs stay responsive.
// With a factor of 1 the analysis uses about half a core: a 7-minute track takes about 6 seconds,
// not 3.
class NAnalysisThrottle
{
public:
    NAnalysisThrottle() { m_timer.start(); }

    // Around the work on a buffer: start() before, stop() after.
    void start() { m_timer.restart(); }
    void stop() { m_busyNs += m_timer.nsecsElapsed(); }

    // Then, with no lock held: sleeps once about 10 ms of work has added up, because a sleep of
    // less than a few milliseconds lasts much longer than asked.
    void sleepIfDue(double factor = 1.0)
    {
        if (m_busyNs >= 10000000) {
            QThread::usleep((unsigned long)(m_busyNs / 1000 * factor));
            m_busyNs = 0;
        }
    }

    // stop() and sleepIfDue() together, for callers that hold no lock
    void pace(double factor = 1.0)
    {
        stop();
        sleepIfDue(factor);
    }

private:
    QElapsedTimer m_timer;
    qint64 m_busyNs = 0;
};

#endif
