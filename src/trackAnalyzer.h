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

#ifndef N_TRACK_ANALYZER_H
#define N_TRACK_ANALYZER_H

#include <QByteArray>
#include <QVector>
#include <QtGlobal>

// Tracks of this many minutes or more are not analysed automatically, unless the user raises
// the limit in Preferences; a manual scan ignores it. The setting is TrackAnalysisMaxMinutes
// (0 = no limit).
#define N_ANALYSIS_DEFAULT_MAX_MINUTES 15
// resolution of the clipping timeline
#define N_CLIP_BIN_SECONDS 0.5

// What the analysis found out about one track.
struct NTrackAnalysis
{
    bool valid = false;        // false: silent, or the decode failed
    double durationSec = 0;
    double lufs = 0;           // integrated loudness (EBU R128 / ITU BS.1770), LUFS
    double dr = 0;             // dynamic range, dB (the "DR" figure, approximate)
    double clippedPercent = 0; // share of samples that are part of a clipped run
    int clipEvents = 0;        // number of clipped runs
    // per N_CLIP_BIN_SECONDS of audio: clipped samples (saturating at 255)
    QByteArray clipTimeline;
};

// Feed it the decoded audio of one track, then call finish().
//
//  - Loudness: integrated loudness per ITU-R BS.1770-4 (K-weighting, 400 ms blocks with 75%
//    overlap, absolute gate -70 LUFS, relative gate -10 LU).
//  - Dynamic range: the DR method (3 s blocks; the loudest 20% by RMS against the second
//    highest peak). Close to, but not guaranteed identical with, the official DR meter.
//  - Clipping: a clipped run is three or more consecutive full-scale samples in one
//    channel. A single sample touching full scale is not counted.
class NTrackAnalyzer
{
public:
    NTrackAnalyzer();
    void reset();
    // interleaved 16-bit samples
    void process(const qint16 *samples, int channels, int frames, int rate);
    NTrackAnalysis finish();
    double secondsProcessed() const { return m_rate > 0 ? (double)m_frames / m_rate : 0; }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;
        inline double run(double x)
        {
            double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    struct Channel
    {
        Biquad shelf, highpass; // the two K-weighting stages
        double weight = 1;      // channel weight for the loudness sum
        int railRun = 0;        // consecutive full-scale samples, and which rail
        int railSign = 0;
        // DR: current 3 s block
        double blockSumSq = 0;
        double blockPeak = 0;
    };

    void setup(int channels, int rate);
    void endLoudnessSubBlock();
    void endDrBlock();

    bool m_ready;
    int m_channels;
    int m_rate;
    QVector<Channel> m_ch;
    qint64 m_frames;

    // loudness: energy of each 100 ms sub-block (sum over channels), then 400 ms blocks
    qint64 m_subBlockFrames;
    qint64 m_subBlockFill;
    double m_subBlockEnergy;
    double m_lastSub[4];
    int m_subCount;
    QVector<double> m_blockEnergy;

    // dynamic range: per channel, per 3 s block
    qint64 m_drBlockFrames;
    qint64 m_drBlockFill;
    QVector<QVector<double>> m_drRms;
    QVector<QVector<double>> m_drPeaks;

    // clipping
    qint64 m_clippedSamples;
    int m_clipEvents;
    qint64 m_binFrames;
    QVector<quint8> m_clipBins;
};

#endif
