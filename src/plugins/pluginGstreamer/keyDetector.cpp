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
#include "keyDetector.h"

#include "dsp/keydetection/GetKeyMode.h"

#include <cstring>

// Camelot code by pitch class (0 = C), for minor and major keys
static const char *const CAMELOT_MINOR[12] = {"5A", "12A", "7A", "2A", "9A", "4A",
                                              "11A", "6A", "1A", "8A", "3A", "10A"};
static const char *const CAMELOT_MAJOR[12] = {"8B", "3B", "10B", "5B", "12B", "7B",
                                              "2B", "9B", "4B", "11B", "6B", "1B"};

// less than this and the answer would be a guess
static const int MIN_SECONDS = 20;
// chroma frames overlap by this factor. QM-DSP's "normal" is 8, but 1 to 8 give the same keys on
// our test tracks and 8 costs four times as much
static const int OVERLAP = 2;

NKeyDetector::NKeyDetector() : m_detector(NULL)
{
    reset();
}

NKeyDetector::~NKeyDetector()
{
    delete m_detector;
}

void NKeyDetector::reset()
{
    delete m_detector;
    m_detector = NULL;
    m_sampleRate = 0;
    m_block = m_hop = 0;
    m_framesIn = 0;
    m_framesUsed = 0;
    m_buffer.clear();
    m_bufferStart = 0;
    std::memset(m_strength, 0, sizeof(m_strength));
}

void NKeyDetector::process(const short *pcm, int nChannels, int nFrames, int sampleRate)
{
    if (nChannels <= 0 || sampleRate <= 0) {
        return;
    }
    if (m_sampleRate != sampleRate) {
        if (m_sampleRate != 0) { // rate changed mid-track: can't trust the result
            return;
        }
        GetKeyMode::Config config(sampleRate, 440.0f);
        config.frameOverlapFactor = OVERLAP;
        m_detector = new GetKeyMode(config);
        m_sampleRate = sampleRate;
        m_block = m_detector->getBlockSize();
        m_hop = m_detector->getHopSize();
    }

    for (int i = 0; i < nFrames; ++i) {
        int sum = 0;
        for (int c = 0; c < nChannels; ++c) {
            sum += pcm[i * nChannels + c];
        }
        m_buffer.append((double)sum / nChannels / 32768.0);
    }
    m_framesIn += nFrames;

    while (m_buffer.size() - m_bufferStart >= m_block) {
        m_detector->process(m_buffer.data() + m_bufferStart);
        const double *strengths = m_detector->getKeyStrengths();
        for (int k = 0; k < 24; ++k) {
            m_strength[k] += strengths[k];
        }
        ++m_framesUsed;
        m_bufferStart += m_hop;
    }
    if (m_bufferStart > m_block * 4) { // drop what has been used
        m_buffer.remove(0, m_bufferStart);
        m_bufferStart = 0;
    }
}

QString NKeyDetector::finish()
{
    QString key;
    if (m_detector && m_sampleRate > 0 && m_framesIn >= (qint64)MIN_SECONDS * m_sampleRate &&
        m_framesUsed > 0) {
        int best = 0;
        for (int k = 1; k < 24; ++k) {
            if (m_strength[k] > m_strength[best]) {
                best = k;
            }
        }
        if (m_strength[best] > 0) {
            key = QString::fromLatin1(best < 12 ? CAMELOT_MAJOR[best] : CAMELOT_MINOR[best - 12]);
        }
    }
    reset();
    return key;
}
