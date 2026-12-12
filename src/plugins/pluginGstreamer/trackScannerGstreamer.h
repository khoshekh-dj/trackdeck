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

#ifndef N_TRACK_SCANNER_GSTREAMER_H
#define N_TRACK_SCANNER_GSTREAMER_H

#include <gst/gst.h>

#include <QElapsedTimer>
#include <QMutex>
#include <QObject>
#include <QTimer>

#include "analysisThrottle.h"
#include "bpmDetector.h"
#include "trackAnalyzer.h"

// Decodes one file in its own pipeline (no playback, no waveform) and measures it. One file
// at a time; the caller queues.
// BPM is only detected in tracks shorter than this
#define N_BPM_MAX_SECONDS (15 * 60)
// a file that delivers no audio for this long (a cloud file that never downloads, a drive that
// went away mid-read) is given up on, so one file can't stall the whole queue
#define N_SCAN_STALL_SECONDS 30

class NTrackScanner : public QObject
{
    Q_OBJECT

public:
    explicit NTrackScanner(QObject *parent = NULL);
    ~NTrackScanner();

    bool isBusy() const { return m_pipeline != NULL; }
    // detect: N_DETECT_TEMPO and/or N_DETECT_KEY, or 0
    bool start(const QString &file, int detect);
    void cancel();
    // for tests: give up sooner than N_SCAN_STALL_SECONDS
    void setStallLimitMs(int ms) { m_stallLimitMs = ms; }

    // called on GStreamer's streaming thread
    void handleBuffer(gint16 *pcm, int channels, int frames, int rate);

signals:
    // ok is false if the file couldn't be decoded
    void finished(const QString &file, const NTrackAnalysis &analysis, qreal bpm, const QString &key, bool ok);

private slots:
    void poll();

private:
    void teardown();
    void finish(bool ok);

    GstElement *m_pipeline;
    QTimer m_timer;
    QString m_file;
    bool m_wantBpm;
    QMutex m_mutex; // guards the two detectors, which the streaming thread feeds
    NTrackAnalyzer m_analyzer;
    NBpmDetector m_bpmDetector;
    NAnalysisThrottle m_throttle;
    QElapsedTimer m_sinceAudio; // guarded by m_mutex
    int m_stallLimitMs = N_SCAN_STALL_SECONDS * 1000;
};

#endif
