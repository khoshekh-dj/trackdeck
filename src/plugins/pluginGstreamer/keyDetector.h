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
#ifndef N_KEY_DETECTOR_H
#define N_KEY_DETECTOR_H

#include <QString>
#include <QVector>

class GetKeyMode;

// Estimates a track's musical key from decoded audio, using the chroma and key-profile
// code from QM-DSP (Queen Mary, University of London, GPL-2+; see 3rdParty/qm-dsp).
// Frames are classified as they arrive, the strengths summed over the track, and the
// strongest of the 24 major/minor keys is the answer.
class NKeyDetector
{
public:
    NKeyDetector();
    ~NKeyDetector();

    void reset();

    // Interleaved signed 16-bit samples.
    void process(const short *pcm, int nChannels, int nFrames, int sampleRate);

    // The key as a Camelot code ("8A", "5B"), or an empty string if there was too little
    // audio or no key could be found. Call once, at the end of the track.
    QString finish();

private:
    GetKeyMode *m_detector;
    int m_sampleRate;
    int m_block;
    int m_hop;
    qint64 m_framesIn;
    qint64 m_framesUsed;
    QVector<double> m_buffer; // mono samples not yet consumed
    int m_bufferStart;
    double m_strength[24];
};

#endif
