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

#include <QtTest>
#include <cmath>
#include <functional>

#include "trackAnalyzer.h"

namespace
{
const double PI = 3.14159265358979323846;

// sample(frame, channel) -> -1.0 .. 1.0 (values beyond are clipped to 16 bits, as the
// decoder's conversion would)
NTrackAnalysis analyse(int channels, int rate, double seconds,
                       std::function<double(qint64, int)> sample)
{
    NTrackAnalyzer analyzer;
    qint64 total = (qint64)(seconds * rate);
    const int chunk = 4096;
    QVector<qint16> buffer(chunk * channels);
    for (qint64 start = 0; start < total; start += chunk) {
        int frames = (int)qMin<qint64>(chunk, total - start);
        for (int f = 0; f < frames; ++f) {
            for (int c = 0; c < channels; ++c) {
                double v = sample(start + f, c) * 32768.0;
                buffer[f * channels + c] = (qint16)qBound(-32768.0, std::round(v), 32767.0);
            }
        }
        analyzer.process(buffer.constData(), channels, frames, rate);
    }
    return analyzer.finish();
}

double dbfs(double db)
{
    return std::pow(10.0, db / 20.0);
}
} // namespace

class TestTrackAnalyzer : public QObject
{
    Q_OBJECT

private slots:
    // EBU Tech 3341: a stereo 997 Hz sine at -23 dBFS reads -23.0 LUFS
    void loudnessOfReferenceTone()
    {
        double a = dbfs(-23);
        NTrackAnalysis r = analyse(2, 48000, 20, [&](qint64 n, int) {
            return a * std::sin(2 * PI * 997.0 * n / 48000.0);
        });
        QVERIFY(r.valid);
        QVERIFY2(std::fabs(r.lufs - -23.0) < 0.15, qPrintable(QString::number(r.lufs)));
    }

    void loudnessAtOtherSampleRates()
    {
        double a = dbfs(-23);
        for (int rate : {44100, 96000}) {
            NTrackAnalysis r = analyse(2, rate, 20, [&](qint64 n, int) {
                return a * std::sin(2 * PI * 997.0 * n / rate);
            });
            QVERIFY(r.valid);
            QVERIFY2(std::fabs(r.lufs - -23.0) < 0.15,
                     qPrintable(QString("%1 Hz: %2").arg(rate).arg(r.lufs)));
        }
    }

    // each 6 dB doubles the amplitude, and the reading moves by the same amount
    void loudnessFollowsLevel()
    {
        auto lufs = [](double db) {
            double a = dbfs(db);
            return analyse(2, 44100, 12, [&](qint64 n, int) {
                       return a * std::sin(2 * PI * 440.0 * n / 44100.0);
                   }).lufs;
        };
        QVERIFY(std::fabs((lufs(-14) - lufs(-20)) - 6.0) < 0.1);
    }

    void monoReadsThreeDbBelowStereo()
    {
        double a = dbfs(-20);
        auto tone = [&](qint64 n, int) { return a * std::sin(2 * PI * 997.0 * n / 48000.0); };
        double stereo = analyse(2, 48000, 12, tone).lufs;
        double mono = analyse(1, 48000, 12, tone).lufs;
        QVERIFY(std::fabs((stereo - mono) - 3.01) < 0.05);
    }

    // a quiet passage in a loud track is dropped by the relative gate
    void gatingIgnoresQuietPassages()
    {
        double loud = dbfs(-14), quiet = dbfs(-50);
        auto signal = [&](double seconds, bool withQuiet) {
            return analyse(2, 48000, seconds, [&](qint64 n, int) {
                double t = (double)n / 48000;
                double a = (withQuiet && t > 10) ? quiet : loud;
                return a * std::sin(2 * PI * 440.0 * t);
            });
        };
        double steady = signal(10, false).lufs;
        double withQuiet = signal(20, true).lufs;
        QVERIFY2(std::fabs(steady - withQuiet) < 0.2,
                 qPrintable(QString("%1 vs %2").arg(steady).arg(withQuiet)));
    }

    void silenceIsNotAnalysed()
    {
        NTrackAnalysis r = analyse(2, 44100, 10, [](qint64, int) { return 0.0; });
        QVERIFY(!r.valid);
        QCOMPARE(r.clipEvents, 0);
    }

    // two hours: the analyzer has no length limit of its own, the player decides what to analyse
    void longTracksAreAnalysed()
    {
        NTrackAnalysis r = analyse(1, 8000, 2 * 3600, [](qint64 n, int) {
            return 0.3 * std::sin(2 * PI * 997.0 * n / 8000.0);
        });
        QVERIFY(r.valid);
        QVERIFY(r.durationSec >= 2 * 3600);
        QVERIFY(qAbs(r.lufs - (-13.5)) < 0.5); // 0.3 amplitude sine, mono
        QCOMPARE(r.clipTimeline.size(), (int)(r.durationSec / N_CLIP_BIN_SECONDS) + 1);
    }

    // a full-scale sine has no dynamics: DR 0
    void dynamicRangeOfASine()
    {
        NTrackAnalysis r = analyse(2, 44100, 30, [](qint64 n, int) {
            return 0.9 * std::sin(2 * PI * 440.0 * n / 44100.0);
        });
        QVERIFY(r.valid);
        QVERIFY2(std::fabs(r.dr) < 0.3, qPrintable(QString::number(r.dr)));
    }

    // a 0.25 sine with an impulse of 0.9 every second: RMS 0.25 (+3 dB form), peak 0.9
    void dynamicRangeOfPeakyMaterial()
    {
        NTrackAnalysis r = analyse(2, 44100, 30, [](qint64 n, int) {
            double v = 0.25 * std::sin(2 * PI * 440.0 * n / 44100.0);
            if (n % 44100 == 100) {
                v = 0.9;
            }
            return v;
        });
        QVERIFY(r.valid);
        double expected = 20 * std::log10(0.9 / 0.25);
        QVERIFY2(std::fabs(r.dr - expected) < 0.6,
                 qPrintable(QString("%1 vs %2").arg(r.dr).arg(expected)));
    }

    void cleanAudioHasNoClipping()
    {
        NTrackAnalysis r = analyse(2, 44100, 10, [](qint64 n, int) {
            return 0.8 * std::sin(2 * PI * 440.0 * n / 44100.0);
        });
        QCOMPARE(r.clipEvents, 0);
        QCOMPARE(r.clippedPercent, 0.0);
        for (char b : r.clipTimeline) {
            QCOMPARE((int)b, 0);
        }
    }

    // a sine at 1.5x full scale is cut off at the top and bottom for about 53% of the time
    void hardClippingIsCountedAndLocated()
    {
        NTrackAnalysis r = analyse(2, 44100, 10, [](qint64 n, int) {
            double v = 1.5 * std::sin(2 * PI * 440.0 * n / 44100.0);
            return n < 5 * 44100 ? 0.5 * v / 1.5 : v; // clean first half, clipped second half
        });
        QVERIFY(r.valid);
        QVERIFY(r.clipEvents > 1000);
        // all of it is in the second half: ~53% of 50% of the samples
        QVERIFY2(r.clippedPercent > 22 && r.clippedPercent < 30,
                 qPrintable(QString::number(r.clippedPercent)));
        QVERIFY(r.clipTimeline.size() >= 20);
        for (int bin = 0; bin < 9; ++bin) {
            QCOMPARE((int)r.clipTimeline[bin], 0);
        }
        QVERIFY((int)(quint8)r.clipTimeline[12] > 0);
        QVERIFY((int)(quint8)r.clipTimeline[19] > 0);
    }

    // one sample touching full scale is a peak, not clipping
    void singleFullScaleSamplesAreNotClipping()
    {
        NTrackAnalysis r = analyse(2, 44100, 10, [](qint64 n, int) {
            if (n % 10000 == 0) {
                return 32767.0 / 32768.0;
            }
            return 0.5 * std::sin(2 * PI * 440.0 * n / 44100.0);
        });
        QCOMPARE(r.clipEvents, 0);
        QCOMPARE(r.clippedPercent, 0.0);
    }

    void clippingIsCountedPerChannel()
    {
        // only the left channel is clipped
        NTrackAnalysis r = analyse(2, 44100, 10, [](qint64 n, int c) {
            double v = std::sin(2 * PI * 440.0 * n / 44100.0);
            return c == 0 ? 2.0 * v : 0.3 * v;
        });
        QVERIFY(r.clipEvents > 0);
        QVERIFY(r.clippedPercent > 5 && r.clippedPercent < 40);
    }

    void aShortTrackIsStillMeasured()
    {
        NTrackAnalysis r = analyse(2, 44100, 2, [](qint64 n, int) {
            return 0.3 * std::sin(2 * PI * 440.0 * n / 44100.0);
        });
        QVERIFY(r.valid);
        QVERIFY(r.lufs < 0 && r.lufs > -40);
    }
};

QTEST_GUILESS_MAIN(TestTrackAnalyzer)
#include "testTrackAnalyzer.moc"
