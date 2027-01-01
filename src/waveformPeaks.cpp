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

#include "waveformPeaks.h"

#include <QDebug>
#include <QtMath>

// a track ends up with between half this and this many points (8192 to 16384): enough for
// about one point per screen pixel with the waveform zoomed in 4x on a Retina screen
#define MAX_RES 16384
#define DEFAULT_SAMPLE_RATE 44100
#define LOW_MID_CROSSOVER 250.0   // Hz
#define MID_HIGH_CROSSOVER 3000.0 // Hz

NBiquad::NBiquad()
{
    // pass-through until set up
    m_b0 = 1;
    m_b1 = m_b2 = m_a1 = m_a2 = 0;
    clear();
}

void NBiquad::clear()
{
    m_x1 = m_x2 = m_y1 = m_y2 = 0;
}

void NBiquad::setup(Type type, double sampleRate, double frequency, double q)
{
    double w0 = 2 * M_PI * frequency / sampleRate;
    double cosW0 = qCos(w0);
    double alpha = qSin(w0) / (2 * q);
    double a0 = 1 + alpha;

    if (type == LowPass) {
        m_b0 = (1 - cosW0) / 2;
        m_b1 = 1 - cosW0;
        m_b2 = (1 - cosW0) / 2;
    } else {
        m_b0 = (1 + cosW0) / 2;
        m_b1 = -(1 + cosW0);
        m_b2 = (1 + cosW0) / 2;
    }
    m_a1 = -2 * cosW0;
    m_a2 = 1 - alpha;

    m_b0 /= a0;
    m_b1 /= a0;
    m_b2 /= a0;
    m_a1 /= a0;
    m_a2 /= a0;

    clear();
}

NWaveformPeaks::NWaveformPeaks()
{
    reset();
}

void NWaveformPeaks::reset()
{
    m_index = 0;
    m_factor = 32; // samples per point, doubled each time the points run out
    m_factor_k = 2;
    m_counter = 0;
    m_completed = false;

    m_vector = QVector<QPair<qreal, qreal>>(MAX_RES, qMakePair(0.0, 0.0));
    m_bands = QVector<NWaveformBands>(MAX_RES);

    m_sampleRate = 0;
    setSampleRate(DEFAULT_SAMPLE_RATE);
}

void NWaveformPeaks::setSampleRate(int rate)
{
    if (rate <= 0 || rate == m_sampleRate) {
        return;
    }
    m_sampleRate = rate;

    // keep crossovers below Nyquist for very low sample rates
    double nyquist = rate / 2.0;
    double lowMid = qMin(LOW_MID_CROSSOVER, nyquist * 0.45);
    double midHigh = qMin(MID_HIGH_CROSSOVER, nyquist * 0.9);

    m_lowFilter.setup(NBiquad::LowPass, rate, lowMid);
    m_midHighPass.setup(NBiquad::HighPass, rate, lowMid);
    m_midLowPass.setup(NBiquad::LowPass, rate, midHigh);
    m_highFilter.setup(NBiquad::HighPass, rate, midHigh);
}

int NWaveformPeaks::size() const
{
    if (m_completed) {
        return m_vector.size();
    } else {
        return m_index;
    }
}

void NWaveformPeaks::complete()
{
    m_completed = true;
    m_vector.resize(m_index + 1);
    m_bands.resize(m_index + 1);
}

qreal NWaveformPeaks::positive(int index) const
{
    return m_vector[index].first;
}

qreal NWaveformPeaks::negative(int index) const
{
    return m_vector[index].second;
}

void NWaveformPeaks::append(qreal value)
{
    if (m_completed) {
        qWarning() << "WaveformPeaks::append() : cannot append to completed.";
        return;
    }

    if (m_index == m_vector.size() - 1) {
        m_factor *= m_factor_k;
#if defined(QT_DEBUG) && !defined(QT_NO_DEBUG)
        qDebug() << "WaveformPeaks   ::"
                 << "resized  " << m_factor;
#endif

        qreal max;
        qreal min;
        int i;
        for (i = 0; i < m_vector.size() / m_factor_k; ++i) {
            max = 0;
            min = 0;
            NWaveformBands bands;
            for (int j = 0; j < m_factor_k; ++j) {
                int k = i * m_factor_k + j;
                max = qMax(m_vector[k].first, max);
                min = qMin(m_vector[k].second, min);
                bands.low = qMax(m_bands[k].low, bands.low);
                bands.mid = qMax(m_bands[k].mid, bands.mid);
                bands.high = qMax(m_bands[k].high, bands.high);
            }
            m_vector[i].first = max;
            m_vector[i].second = min;
            m_bands[i] = bands;
        }

        m_counter = 0;
        m_index = i;

        for (i = m_index; i < m_vector.size(); ++i) {
            m_vector[i].first = 0;
            m_vector[i].second = 0;
            m_bands[i] = NWaveformBands();
        }
    }

    if (m_counter < m_factor) {
        ++m_counter;
    } else {
        m_counter = 0;
        ++m_index;
    }

    m_vector[m_index].first = qMax(m_vector[m_index].first, value);
    m_vector[m_index].second = qMin(m_vector[m_index].second, value);

    float low = qAbs(m_lowFilter.process(value));
    float mid = qAbs(m_midLowPass.process(m_midHighPass.process(value)));
    float high = qAbs(m_highFilter.process(value));
    NWaveformBands &bands = m_bands[m_index];
    bands.low = qMax(bands.low, low);
    bands.mid = qMax(bands.mid, mid);
    bands.high = qMax(bands.high, high);
}

// pos and neg as 0..255 of full scale; each band as 0..255 of its own loudest point, which
// is kept as a float (the waveform only ever shows a band relative to its loudest)
void NWaveformPeaks::writeCompact(QDataStream &out) const
{
    int n = m_completed ? m_vector.size() : 0;
    float maxLow = 0, maxMid = 0, maxHigh = 0;
    for (int i = 0; i < n; ++i) {
        maxLow = qMax(maxLow, m_bands[i].low);
        maxMid = qMax(maxMid, m_bands[i].mid);
        maxHigh = qMax(maxHigh, m_bands[i].high);
    }
    auto byte = [](qreal v) { return (char)(quint8)qBound(0, qRound(v * 255), 255); };
    auto rel = [byte](float v, float max) { return byte(max > 0 ? v / max : 0); };
    QByteArray bytes(n * 5, '\0');
    for (int i = 0; i < n; ++i) {
        char *b = bytes.data() + i * 5;
        b[0] = byte(m_vector[i].first);
        b[1] = byte(-m_vector[i].second);
        b[2] = rel(m_bands[i].low, maxLow);
        b[3] = rel(m_bands[i].mid, maxMid);
        b[4] = rel(m_bands[i].high, maxHigh);
    }
    out << (quint32)n << maxLow << maxMid << maxHigh << bytes;
}

bool NWaveformPeaks::readCompact(QDataStream &in)
{
    quint32 n = 0;
    float maxLow = 0, maxMid = 0, maxHigh = 0;
    QByteArray bytes;
    in >> n >> maxLow >> maxMid >> maxHigh >> bytes;
    if (in.status() != QDataStream::Ok || n == 0 || bytes.size() != (int)n * 5) {
        return false;
    }
    m_vector = QVector<QPair<qreal, qreal>>(n);
    m_bands = QVector<NWaveformBands>(n);
    for (int i = 0; i < (int)n; ++i) {
        const quint8 *b = reinterpret_cast<const quint8 *>(bytes.constData()) + i * 5;
        m_vector[i] = qMakePair(b[0] / 255.0, -b[1] / 255.0);
        m_bands[i].low = b[2] / 255.0f * maxLow;
        m_bands[i].mid = b[3] / 255.0f * maxMid;
        m_bands[i].high = b[4] / 255.0f * maxHigh;
    }
    m_index = n - 1;
    m_completed = true;
    return true;
}
