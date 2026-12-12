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

#include "trackAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <functional>

static const double PI = 3.14159265358979323846;

NTrackAnalyzer::NTrackAnalyzer()
{
    reset();
}

void NTrackAnalyzer::reset()
{
    m_ready = false;
    m_channels = 0;
    m_rate = 0;
    m_ch.clear();
    m_frames = 0;
    m_subBlockFrames = 0;
    m_subBlockFill = 0;
    m_subBlockEnergy = 0;
    for (double &e : m_lastSub) {
        e = 0;
    }
    m_subCount = 0;
    m_blockEnergy.clear();
    m_drBlockFrames = 0;
    m_drBlockFill = 0;
    m_drRms.clear();
    m_drPeaks.clear();
    m_clippedSamples = 0;
    m_clipEvents = 0;
    m_binFrames = 0;
    m_clipBins.clear();
}

void NTrackAnalyzer::setup(int channels, int rate)
{
    m_channels = channels;
    m_rate = rate;
    m_ch.resize(channels);

    // K-weighting (ITU-R BS.1770-4): a high shelf (+4 dB above ~1.7 kHz) and a 38 Hz
    // high-pass. The coefficients are derived for the actual sample rate.
    Biquad shelf, highpass;
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        double K = std::tan(PI * f0 / rate);
        double Vh = std::pow(10.0, G / 20.0);
        double Vb = std::pow(Vh, 0.4996667741545416);
        double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        double K = std::tan(PI * f0 / rate);
        double a0 = 1.0 + K / Q + K * K;
        highpass.b0 = 1.0;
        highpass.b1 = -2.0;
        highpass.b2 = 1.0;
        highpass.a1 = 2.0 * (K * K - 1.0) / a0;
        highpass.a2 = (1.0 - K / Q + K * K) / a0;
    }
    for (int c = 0; c < channels; ++c) {
        m_ch[c].shelf = shelf;
        m_ch[c].highpass = highpass;
        m_ch[c].weight = 1.0;
    }
    if (channels == 6) { // L R C LFE Ls Rs: no LFE, surrounds count 1.41
        m_ch[3].weight = 0.0;
        m_ch[4].weight = 1.41;
        m_ch[5].weight = 1.41;
    }

    m_subBlockFrames = qMax(1, rate / 10);
    m_drBlockFrames = (qint64)rate * 3;
    m_binFrames = qMax(1, (int)(rate * N_CLIP_BIN_SECONDS));
    m_drRms.resize(channels);
    m_drPeaks.resize(channels);
    m_ready = true;
}

void NTrackAnalyzer::endLoudnessSubBlock()
{
    double energy = m_subBlockEnergy / m_subBlockFrames;
    m_subBlockEnergy = 0;
    m_subBlockFill = 0;
    for (int i = 0; i < 3; ++i) {
        m_lastSub[i] = m_lastSub[i + 1];
    }
    m_lastSub[3] = energy;
    if (++m_subCount >= 4) { // a 400 ms block, every 100 ms
        m_blockEnergy.append((m_lastSub[0] + m_lastSub[1] + m_lastSub[2] + m_lastSub[3]) / 4.0);
    }
}

void NTrackAnalyzer::endDrBlock()
{
    if (m_drBlockFill <= 0) {
        return;
    }
    for (int c = 0; c < m_channels; ++c) {
        Channel &ch = m_ch[c];
        // the DR meter's RMS includes +3 dB, so that a full-scale sine reads as DR 0
        m_drRms[c].append(std::sqrt(2.0 * ch.blockSumSq / m_drBlockFill));
        m_drPeaks[c].append(ch.blockPeak);
        ch.blockSumSq = 0;
        ch.blockPeak = 0;
    }
    m_drBlockFill = 0;
}

void NTrackAnalyzer::process(const qint16 *samples, int channels, int frames, int rate)
{
    if (channels <= 0 || rate <= 0 || frames <= 0) {
        return;
    }
    if (!m_ready) {
        setup(channels, rate);
    } else if (channels != m_channels || rate != m_rate) {
        return; // the format changed mid-stream: keep what we have
    }

    for (int f = 0; f < frames; ++f) {
        double subEnergy = 0;
        for (int c = 0; c < channels; ++c) {
            Channel &ch = m_ch[c];
            qint16 s = samples[f * channels + c];
            double x = s / 32768.0;

            // clipping: runs of three or more full-scale samples on one rail
            int clipped = 0;
            if (s == 32767 || s == -32768) {
                int sign = s > 0 ? 1 : -1;
                if (ch.railSign == sign) {
                    ++ch.railRun;
                } else {
                    ch.railSign = sign;
                    ch.railRun = 1;
                }
                if (ch.railRun == 3) {
                    clipped = 3;
                    ++m_clipEvents;
                } else if (ch.railRun > 3) {
                    clipped = 1;
                }
            } else {
                ch.railSign = 0;
                ch.railRun = 0;
            }
            if (clipped) {
                m_clippedSamples += clipped;
                int bin = (int)(m_frames / m_binFrames);
                if (bin >= m_clipBins.size()) {
                    m_clipBins.resize(bin + 1);
                }
                m_clipBins[bin] = (quint8)qMin(255, (int)m_clipBins[bin] + clipped);
            }

            // loudness
            double y = ch.highpass.run(ch.shelf.run(x));
            subEnergy += ch.weight * y * y;

            // dynamic range
            ch.blockSumSq += x * x;
            ch.blockPeak = std::max(ch.blockPeak, std::fabs(x));
        }
        m_subBlockEnergy += subEnergy;
        ++m_frames;
        if (++m_subBlockFill >= m_subBlockFrames) {
            endLoudnessSubBlock();
        }
        if (++m_drBlockFill >= m_drBlockFrames) {
            endDrBlock();
        }
    }
}

static double toLoudness(double energy)
{
    return -0.691 + 10.0 * std::log10(energy);
}

NTrackAnalysis NTrackAnalyzer::finish()
{
    NTrackAnalysis result;
    if (!m_ready || m_frames == 0) {
        return result;
    }
    result.durationSec = (double)m_frames / m_rate;
    result.clippedPercent = 100.0 * m_clippedSamples / ((double)m_frames * m_channels);
    result.clipEvents = m_clipEvents;
    int bins = (int)(m_frames / m_binFrames) + 1;
    m_clipBins.resize(bins);
    result.clipTimeline = QByteArray((const char *)m_clipBins.constData(), bins);
    if (result.durationSec >= N_ANALYSIS_MAX_SECONDS) {
        return result; // too long to say anything useful (a mix); valid stays false
    }

    // integrated loudness, with the two gates
    QVector<double> gated;
    double sum = 0;
    for (double e : m_blockEnergy) {
        if (e > 0 && toLoudness(e) > -70.0) {
            gated.append(e);
            sum += e;
        }
    }
    if (gated.isEmpty()) {
        return result; // silence
    }
    double relativeGate = toLoudness(sum / gated.size()) - 10.0;
    double keptSum = 0;
    int kept = 0;
    for (double e : gated) {
        if (toLoudness(e) > relativeGate) {
            keptSum += e;
            ++kept;
        }
    }
    if (kept == 0) {
        return result;
    }
    result.lufs = toLoudness(keptSum / kept);

    // dynamic range: a track shorter than one block is measured as one short block;
    // otherwise a partial last block is left out
    if (m_drRms.first().isEmpty()) {
        endDrBlock();
    }
    double drSum = 0;
    int drChannels = 0;
    for (int c = 0; c < m_channels; ++c) {
        QVector<double> rms = m_drRms[c];
        QVector<double> peaks = m_drPeaks[c];
        if (rms.isEmpty()) {
            continue;
        }
        std::sort(rms.begin(), rms.end(), std::greater<double>());
        std::sort(peaks.begin(), peaks.end(), std::greater<double>());
        int top = qMax(1, (int)(rms.size() * 0.2 + 0.5));
        double sq = 0;
        for (int i = 0; i < top; ++i) {
            sq += rms[i] * rms[i];
        }
        double rmsTop = std::sqrt(sq / top);
        double peak = peaks.size() >= 2 ? peaks[1] : peaks[0];
        if (rmsTop <= 0 || peak <= 0) {
            continue; // an empty channel
        }
        drSum += 20.0 * std::log10(peak / rmsTop);
        ++drChannels;
    }
    if (drChannels == 0) {
        return result;
    }
    result.dr = drSum / drChannels;
    result.valid = true;
    return result;
}
