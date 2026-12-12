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
#ifndef N_BPM_DETECTOR_H
#define N_BPM_DETECTOR_H

#include <QVector>

#include "keyDetector.h"

#include <aubio/aubio.h>

// Feeds decoded audio to two aubio tempo trackers, one on the full mix and one
// on the kick-drum band (30-200 Hz), and works out a BPM once the track ends.
//
// aubio quantises its beat period to whole hops, so the BPM is not read from
// aubio directly: beat times are collected and the period is measured over
// the steady stretches of the track (span / beats), which averages the
// quantisation away. The full mix gives the precise value; the kick band is
// used to catch aubio locking onto half the tempo.
class NBpmDetector
{
public:
    NBpmDetector();
    ~NBpmDetector();

    // Discards any state and starts a new track.
    void reset();

    // Which of the tempo and the key to work out (both by default). Each is skipped, and
    // costs nothing, when it isn't wanted. Call after reset(), before the first process().
    void setWanted(bool tempo, bool key)
    {
        m_wantTempo = tempo;
        m_wantKey = key;
    }

    // Interleaved signed 16-bit samples.
    void process(const short *pcm, int nChannels, int nFrames, int sampleRate);

    // Call once at the end of the track. Returns 0 if no tempo was found
    // or the track was longer than maxSeconds().
    double finish();

    // The key found by the most recent finish() as a Camelot code, or empty. The key is
    // measured on the same audio at the same time as the tempo.
    QString lastKey() const { return m_lastKey; }

    bool isAbandoned() const { return m_abandoned; }
    static int maxSeconds() { return 15 * 60; }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;
        void setHighPass(double freq, double rate);
        void setLowPass(double freq, double rate);
        inline float process(float x)
        {
            double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float)y;
        }
    };

    struct Tracker
    {
        aubio_tempo_t *tempo = nullptr;
        fvec_t *in = nullptr;
        fvec_t *out = nullptr;
        QVector<double> beats;
    };

    void createTrackers(int sampleRate);
    void destroyTrackers();
    void runHop();
    double finishTempo();
    static double bpmFromBeats(const QVector<double> &beats);

    int m_sampleRate;
    qint64 m_frames;
    bool m_abandoned;
    int m_fill;
    Tracker m_full;
    Tracker m_kick;
    Biquad m_highPass;
    Biquad m_lowPass;
    NKeyDetector m_key;
    bool m_wantTempo = true;
    bool m_wantKey = true;
    QString m_lastKey;

    // A second, independent estimate from the onset envelope (energy rises in three bands),
    // used to correct aubio when it locks onto the wrong rhythmic layer. See finish().
    void feedEnvelope(float mono);
    // Best tempo in 60-200 BPM from the envelope's autocorrelation; 0 if there is no pulse.
    // score(bpm) is the strength of a given tempo, 0..~1.5.
    double envelopeTempo(double *strength);
    double envelopeScore(double bpm) const;
    Biquad m_env[3][2];       // low, mid and high band filters (two stages each)
    int m_blockLen = 0;       // samples per envelope frame (about 11.6 ms)
    int m_blockFill = 0;
    double m_bandEnergy[3] = {0, 0, 0};
    QVector<float> m_bandLog[3]; // log energy per frame and band
    QVector<double> m_ac;     // autocorrelation of the onset envelope, set by envelopeTempo()
    double m_envFps = 0;
};

#endif
