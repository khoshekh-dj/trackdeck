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

#include "bpmDetector.h"

#include <algorithm>
#include <cmath>

// A 128-sample hop keeps aubio's beat-period quantisation small (~0.3% at
// 44.1 kHz); the default 512 is ~1.2%, which showed up as tracks reading 1.5 BPM
// high in testing.
static const int WIN_SIZE = 512;
static const int HOP_SIZE = 128;

// Ignore the first seconds while the tracker locks on.
static const double SETTLE_SECONDS = 4.0;
// A gap counts as "steady" if it is within this fraction of the median gap.
static const double STEADY_TOLERANCE = 0.04;
// Shortest steady run (in beats) that contributes to the estimate.
static const int MIN_RUN_BEATS = 8;
// Results are folded into this range by doubling or halving.
static const double MIN_BPM = 75.0;
static const double MAX_BPM = 185.0;
// A tempo is only doubled up to this value (drum & bass at 174 is the case this is for)
static const double FAST_MIN_BPM = 160.0; // only tempos this fast get doubled
static const double FAST_MAX_BPM = 180.0;

void NBpmDetector::Biquad::setHighPass(double freq, double rate)
{
    // RBJ cookbook, Q = 1/sqrt(2)
    double w = 2 * M_PI * freq / rate;
    double alpha = std::sin(w) / (2 * M_SQRT1_2);
    double c = std::cos(w);
    double a0 = 1 + alpha;
    b0 = (1 + c) / 2 / a0;
    b1 = -(1 + c) / a0;
    b2 = (1 + c) / 2 / a0;
    a1 = -2 * c / a0;
    a2 = (1 - alpha) / a0;
    z1 = z2 = 0;
}

void NBpmDetector::Biquad::setLowPass(double freq, double rate)
{
    double w = 2 * M_PI * freq / rate;
    double alpha = std::sin(w) / (2 * M_SQRT1_2);
    double c = std::cos(w);
    double a0 = 1 + alpha;
    b0 = (1 - c) / 2 / a0;
    b1 = (1 - c) / a0;
    b2 = (1 - c) / 2 / a0;
    a1 = -2 * c / a0;
    a2 = (1 - alpha) / a0;
    z1 = z2 = 0;
}

NBpmDetector::NBpmDetector()
{
    m_sampleRate = 0;
    m_frames = 0;
    m_abandoned = false;
    m_fill = 0;
}

NBpmDetector::~NBpmDetector()
{
    destroyTrackers();
}

void NBpmDetector::destroyTrackers()
{
    for (Tracker *t : {&m_full, &m_kick}) {
        if (t->tempo) {
            del_aubio_tempo(t->tempo);
        }
        if (t->in) {
            del_fvec(t->in);
        }
        if (t->out) {
            del_fvec(t->out);
        }
        t->tempo = nullptr;
        t->in = nullptr;
        t->out = nullptr;
        t->beats.clear();
    }
}

void NBpmDetector::createTrackers(int sampleRate)
{
    destroyTrackers();
    m_sampleRate = sampleRate;
    for (Tracker *t : {&m_full, &m_kick}) {
        t->tempo = new_aubio_tempo("default", WIN_SIZE, HOP_SIZE, sampleRate);
        t->in = new_fvec(HOP_SIZE);
        t->out = new_fvec(2);
        t->beats.reserve(4096);
    }
    m_highPass.setHighPass(30, sampleRate);
    m_lowPass.setLowPass(200, sampleRate);
    m_fill = 0;

    m_env[0][0].setLowPass(180, sampleRate);
    m_env[0][1].setLowPass(180, sampleRate);
    m_env[1][0].setHighPass(180, sampleRate);
    m_env[1][1].setLowPass(2500, sampleRate);
    m_env[2][0].setHighPass(2500, sampleRate);
    m_env[2][1].setHighPass(2500, sampleRate);
    m_blockLen = qMax(1, (int)(sampleRate * 0.0116));
    m_envFps = (double)sampleRate / m_blockLen;
    m_blockFill = 0;
    for (int k = 0; k < 3; ++k) {
        m_bandEnergy[k] = 0;
        m_bandLog[k].clear();
        m_bandLog[k].reserve(8192);
    }
}

void NBpmDetector::reset()
{
    destroyTrackers();
    for (int k = 0; k < 3; ++k) {
        m_bandLog[k].clear();
    }
    m_ac.clear();
    m_sampleRate = 0;
    m_frames = 0;
    m_abandoned = false;
    m_fill = 0;
    m_key.reset();
    m_lastKey.clear();
}

void NBpmDetector::process(const short *pcm, int nChannels, int nFrames, int sampleRate)
{
    if (m_abandoned || nChannels <= 0 || sampleRate <= 0) {
        return;
    }
    if (m_sampleRate != sampleRate) {
        if (m_sampleRate != 0) { // rate changed mid-track; can't trust the result
            m_abandoned = true;
            destroyTrackers();
            return;
        }
        createTrackers(sampleRate);
    }
    if (!m_full.tempo || !m_kick.tempo) {
        m_abandoned = true;
        return;
    }

    if (m_wantKey) {
        m_key.process(pcm, nChannels, nFrames, sampleRate);
    }
    if (!m_wantTempo) {
        m_frames += nFrames;
        if (m_frames > (qint64)maxSeconds() * sampleRate) { // most likely a DJ mix
            m_abandoned = true;
        }
        return;
    }
    for (int i = 0; i < nFrames; ++i) {
        int sum = 0;
        for (int c = 0; c < nChannels; ++c) {
            sum += pcm[i * nChannels + c];
        }
        float mono = (float)sum / nChannels / 32768.0f;
        m_full.in->data[m_fill] = mono;
        m_kick.in->data[m_fill] = m_lowPass.process(m_highPass.process(mono));
        feedEnvelope(mono);
        if (++m_fill == HOP_SIZE) {
            runHop();
            m_fill = 0;
        }
    }

    m_frames += nFrames;
    if (m_frames > (qint64)maxSeconds() * sampleRate) { // most likely a DJ mix
        m_abandoned = true;
        destroyTrackers();
    }
}

void NBpmDetector::runHop()
{
    for (Tracker *t : {&m_full, &m_kick}) {
        aubio_tempo_do(t->tempo, t->in, t->out);
        if (t->out->data[0] != 0) {
            t->beats.append(aubio_tempo_get_last_s(t->tempo));
        }
    }
}

void NBpmDetector::feedEnvelope(float mono)
{
    for (int k = 0; k < 3; ++k) {
        double v = m_env[k][1].process((float)m_env[k][0].process(mono));
        m_bandEnergy[k] += v * v;
    }
    if (++m_blockFill == m_blockLen) {
        for (int k = 0; k < 3; ++k) {
            m_bandLog[k].append((float)std::log(1e-6 + m_bandEnergy[k] / m_blockLen));
            m_bandEnergy[k] = 0;
        }
        m_blockFill = 0;
    }
}

double NBpmDetector::envelopeScore(double bpm) const
{
    if (m_ac.isEmpty() || m_ac[0] <= 0 || bpm <= 0) {
        return 0;
    }
    auto at = [&](double lag) {
        int i = (int)lag;
        double f = lag - i;
        if (i + 1 >= m_ac.size()) {
            return 0.0;
        }
        return (m_ac[i] * (1 - f) + m_ac[i + 1] * f) / m_ac[0];
    };
    double lag = m_envFps * 60.0 / bpm;
    return at(lag) + 0.5 * at(2 * lag) + 0.33 * at(3 * lag) + 0.25 * at(4 * lag);
}

double NBpmDetector::envelopeTempo(double *strength)
{
    *strength = 0;
    int frames = m_bandLog[0].size();
    if (frames < (int)(m_envFps * 20)) {
        return 0; // under 20 seconds: not enough to say
    }
    // onset strength: positive rise of each band's log energy, each band scaled by its own
    // average so that none dominates, then the local average (about 1 s) taken away
    QVector<double> env(frames, 0.0);
    const double weight[3] = {1.0, 0.6, 0.6};
    for (int k = 0; k < 3; ++k) {
        QVector<double> flux(frames, 0.0);
        double mean = 0;
        for (int f = 1; f < frames; ++f) {
            flux[f] = std::max(0.0f, m_bandLog[k][f] - m_bandLog[k][f - 1]);
            mean += flux[f];
        }
        mean /= frames;
        if (mean <= 0) {
            continue;
        }
        for (int f = 0; f < frames; ++f) {
            env[f] += flux[f] / mean * weight[k];
        }
    }
    int half = (int)(m_envFps * 0.5);
    QVector<double> prefix(frames + 1, 0.0);
    for (int f = 0; f < frames; ++f) {
        prefix[f + 1] = prefix[f] + env[f];
    }
    QVector<double> d(frames);
    for (int f = 0; f < frames; ++f) {
        int a = std::max(0, f - half), b = std::min(frames, f + half);
        d[f] = std::max(0.0, env[f] - (prefix[b] - prefix[a]) / (b - a));
    }
    int maxLag = (int)(m_envFps * 60.0 / 50.0) + 8;
    m_ac.fill(0, maxLag + 1);
    for (int l = 0; l <= maxLag; ++l) {
        double s = 0;
        for (int f = 0; f + l < frames; ++f) {
            s += d[f] * d[f + l];
        }
        m_ac[l] = s / (frames - l);
    }
    if (m_ac[0] <= 1e-12) {
        return 0;
    }
    double best = 0, bestBpm = 0;
    double prev2 = 0, prev1 = 0;
    QVector<double> scores;
    const double step = 0.25;
    for (double bpm = 60; bpm <= 200; bpm += step) {
        scores.append(envelopeScore(bpm));
    }
    for (int i = 2; i + 2 < scores.size(); ++i) { // strongest local maximum
        if (scores[i] > scores[i - 1] && scores[i] >= scores[i + 1] && scores[i] > scores[i - 2] &&
            scores[i] >= scores[i + 2] && scores[i] > best) {
            best = scores[i];
            bestBpm = 60 + i * step;
        }
    }
    Q_UNUSED(prev1);
    Q_UNUSED(prev2);
    *strength = best;
    return bestBpm;
}

double NBpmDetector::bpmFromBeats(const QVector<double> &beats)
{
    QVector<double> gaps;
    for (int i = 1; i < beats.size(); ++i) {
        if (beats[i - 1] > SETTLE_SECONDS) {
            gaps.append(beats[i] - beats[i - 1]);
        }
    }
    if (gaps.size() < MIN_RUN_BEATS) {
        return 0;
    }
    std::sort(gaps.begin(), gaps.end());
    double median = gaps[gaps.size() / 2];
    if (median <= 0) {
        return 0;
    }

    // Split the beats into steady runs and measure each run end to end; the
    // tracker's breakdowns and phase jumps fall between runs.
    double span = 0;
    long count = 0;
    int start = -1;
    for (int i = 1; i <= beats.size(); ++i) {
        bool steady = i < beats.size() && beats[i - 1] > SETTLE_SECONDS &&
                      std::fabs((beats[i] - beats[i - 1]) - median) < STEADY_TOLERANCE * median;
        if (steady && start < 0) {
            start = i - 1;
        }
        if (!steady && start >= 0) {
            int len = (i - 1) - start;
            if (len >= MIN_RUN_BEATS) {
                span += beats[i - 1] - beats[start];
                count += len;
            }
            start = -1;
        }
    }

    double period = count > 0 ? span / count : median;
    return 60.0 / period;
}

double NBpmDetector::finish()
{
    // a track too long to be a single piece (a mix) has no single key either
    QString key = (m_abandoned || !m_wantKey) ? QString() : m_key.finish();
    double bpm = m_wantTempo ? finishTempo() : 0;
    if (!m_wantTempo) {
        reset();
    }
    m_lastKey = key;
    return bpm;
}

double NBpmDetector::finishTempo()
{
    if (m_abandoned || !m_full.tempo) {
        reset();
        return 0;
    }

    double full = bpmFromBeats(m_full.beats);
    double kick = bpmFromBeats(m_kick.beats);
    double pulseStrength = 0;
    double pulse = envelopeTempo(&pulseStrength); // keeps m_ac for envelopeScore() below

    double bpm = full > 0 ? full : kick;
    // aubio sometimes locks onto half the tempo of fast tracks on the full
    // mix; the kick band usually doesn't
    if (full > 0 && kick > 0 && std::fabs(kick - 2 * full) < 0.03 * 2 * full) {
        bpm = 2 * full;
    }
    if (bpm <= 0) {
        reset();
        return 0;
    }
    while (bpm < MIN_BPM) {
        bpm *= 2;
    }
    while (bpm > MAX_BPM) {
        bpm /= 2;
    }

    if (pulse > 0) {
        // aubio sometimes locks onto two thirds of the real tempo (three of its beats to every
        // two real ones). The onset envelope sees the real pulse: when its strongest tempo is
        // 1.5 times aubio's, it is right.
        if (std::fabs(pulse / bpm - 1.5) < 0.03) {
            bpm = pulse;
        }
        // Fast tracks (drum & bass) are counted at half speed by aubio; take the full tempo when
        // it is in range and the envelope supports it better.
        double doubled = 2 * bpm;
        if (doubled >= FAST_MIN_BPM && doubled <= FAST_MAX_BPM && envelopeScore(doubled) > 1.1 * envelopeScore(bpm)) {
            bpm = doubled;
        }
    }
    reset();
    return bpm;
}
