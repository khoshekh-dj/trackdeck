/********************************************************************
**  Nulloy Music Player, http://nulloy.com
**  Copyright (C) 2010-2024 Sergey Vlasov <sergey@vlasov.me>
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

#ifndef N_WAVEFORM_BUILDER_INTERFACE_H
#define N_WAVEFORM_BUILDER_INTERFACE_H

#include <QtCore>

#include "trackAnalyzer.h"
#include "waveformPeaks.h"

#define WAVEFORM_INTERFACE "Nulloy/NWaveformBuilderInterface/0.8"

// what to detect besides the waveform (see setBpmDetection)
#define N_DETECT_TEMPO 1
#define N_DETECT_KEY 2

class NWaveformBuilderInterface : public QThread
{
public:
    NWaveformBuilderInterface(QObject *parent = 0) : QThread(parent) {}
    virtual ~NWaveformBuilderInterface() {}

    virtual void start(const QString &file) = 0;
    virtual void stop() = 0;
    virtual void positionAndIndex(float &pos, int &index) = 0;
    virtual const NWaveformPeaks &peaks() const = 0;

    // Ask the next start() to also detect the track's tempo and/or key (N_DETECT_TEMPO,
    // N_DETECT_KEY, or both; 0 for neither). Builders that support it emit
    // bpmDetected(QString file, qreal bpm, QString key) when the track has been decoded; bpm is
    // 0 when no tempo was found, wanted or the track was too long; key is a Camelot code, or
    // empty in the same cases.
    virtual void setBpmDetection(int what) { Q_UNUSED(what); }

    // Ask the next start() to also measure loudness, dynamic range and clipping. Builders
    // that support it emit analysisDetected(QString file, NTrackAnalysis) when the track has
    // been decoded (valid is false for tracks that are too long or silent).
    virtual void setAnalysis(bool enabled) { Q_UNUSED(enabled); }

    // Analyse another file in the background without touching the current waveform. Returns
    // false if a scan is already running or the builder can't scan. Emits
    // scanFinished(QString file, NTrackAnalysis analysis, qreal bpm, QString key, bool ok).
    virtual bool scanFile(const QString &file, int detect)
    {
        Q_UNUSED(file);
        Q_UNUSED(detect);
        return false;
    }
    virtual void cancelScan() {}

    static QString interfaceString() { return WAVEFORM_INTERFACE; }
};

Q_DECLARE_INTERFACE(NWaveformBuilderInterface, WAVEFORM_INTERFACE)

#endif
