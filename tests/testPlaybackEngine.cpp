/********************************************************************
**  TrackDeck, a Nulloy fork
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.
**
*********************************************************************/

// The GStreamer playback engine, playing into a fakesink that keeps real time (_TESTS_):
// what the player relies on when it plays, pauses, seeks and moves to the next track.

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

#include "playbackEngineGstreamer.h"
#include "testRadioServer.h"

namespace NCore
{
void cArgs(int *argc, const char ***argv)
{
    static const char *args[] = {"testPlaybackEngine", NULL};
    *argc = 1;
    *argv = args;
}
bool isStream(const QString &path)
{
    return path.startsWith("http://", Qt::CaseInsensitive) ||
           path.startsWith("https://", Qt::CaseInsensitive);
}
} // namespace NCore

// a stereo 16-bit WAV with a sine wave
static void writeTone(const QString &path, double seconds, double hz = 1000, double amplitude = 0.5)
{
    const int rate = 44100;
    const int frames = int(seconds * rate);
    QByteArray pcm(frames * 4, '\0');
    qint16 *s = reinterpret_cast<qint16 *>(pcm.data());
    for (int i = 0; i < frames; ++i) {
        qint16 v = qint16(amplitude * 32767 * std::sin(2 * M_PI * hz * i / rate));
        s[2 * i] = v;
        s[2 * i + 1] = v;
    }
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QDataStream out(&f);
    out.setByteOrder(QDataStream::LittleEndian);
    f.write("RIFF");
    out << (quint32)(36 + pcm.size());
    f.write("WAVEfmt ");
    out << (quint32)16 << (quint16)1 << (quint16)2 << (quint32)rate << (quint32)(rate * 4)
        << (quint16)4 << (quint16)16;
    f.write("data");
    out << (quint32)pcm.size();
    f.write(pcm);
}

class TestPlaybackEngine : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    NPlaybackEngineGStreamer *m_engine = NULL;
    QString m_tone8, m_tone3, m_tone2, m_tone1;

    // what the engine said, in order
    QStringList m_events;
    N::PlaybackState m_state = N::PlaybackStopped;
    QList<qint64> m_ticks;

    void reset()
    {
        m_engine->stop();
        QTest::qWait(100);
        m_events.clear();
        m_ticks.clear();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_tone3 = m_dir.filePath("tone3.wav");
        m_tone2 = m_dir.filePath("tone2.wav");
        m_tone1 = m_dir.filePath("tone1.wav");
        writeTone(m_tone3, 3.0);
        writeTone(m_tone2, 2.0, 440);
        writeTone(m_tone1, 1.5, 220);
        m_tone8 = m_dir.filePath("tone8.wav");
        writeTone(m_tone8, 8.0, 330);

        m_engine = new NPlaybackEngineGStreamer();
        m_engine->init();
        connect(m_engine, &NPlaybackEngineGStreamer::mediaChanged, this,
                [this](const QString &file, int context) {
                    m_events << QString("changed %1 %2").arg(QFileInfo(file).fileName()).arg(context);
                });
        connect(m_engine, &NPlaybackEngineGStreamer::mediaFinished, this,
                [this](const QString &file, int context) {
                    m_events << QString("finished %1 %2").arg(QFileInfo(file).fileName()).arg(context);
                });
        connect(m_engine, &NPlaybackEngineGStreamer::mediaFailed, this,
                [this](const QString &file, int context) {
                    m_events << QString("failed %1 %2").arg(QFileInfo(file).fileName()).arg(context);
                });
        connect(m_engine, &NPlaybackEngineGStreamer::stateChanged, this,
                [this](N::PlaybackState state) { m_state = state; });
        connect(m_engine, &NPlaybackEngineGStreamer::tick, this,
                [this](qint64 msec) { m_ticks << msec; });
    }

    void playsAFileToTheEnd()
    {
        reset();
        m_engine->setMedia(m_tone2, 7);
        QCOMPARE(m_engine->currentMedia(), m_tone2);
        m_engine->play();
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 5000);
        QTRY_VERIFY(m_events.contains("changed tone2.wav 7"));
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(m_engine->durationMsec() - 2000) < 50, 3000);

        // the position moves on with the clock
        QTRY_VERIFY_WITH_TIMEOUT(m_ticks.size() > 3, 3000);
        QVERIFY(m_ticks.last() > m_ticks.first());

        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("finished tone2.wav 7"), 6000);
        QCOMPARE(m_state, N::PlaybackStopped);
        // nothing asked for a next track (no one answers here), so playback just ends
        QVERIFY(!m_events.join(",").contains("failed"));
    }

    void pauseKeepsThePositionAndPlayResumes()
    {
        reset();
        m_engine->setMedia(m_tone3, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_ticks.size() > 0 && m_ticks.last() > 600, 5000);
        m_engine->pause();
        QTRY_COMPARE(m_state, N::PlaybackPaused);
        qreal paused = m_engine->position();
        QVERIFY(paused > 0.15 && paused < 0.6);
        QTest::qWait(500);
        QCOMPARE(m_engine->position(), paused); // paused means paused

        m_engine->play();
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(m_engine->position() > paused + 0.05, 3000);
        QVERIFY(!m_events.join(",").contains("finished")); // it resumed, didn't start over
    }

    void seekingMovesThePosition()
    {
        reset();
        m_engine->setMedia(m_tone3, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_engine->durationMsec() > 0 && m_ticks.size() > 0, 5000);
        m_engine->setPosition(0.75);
        m_ticks.clear();
        QTRY_VERIFY_WITH_TIMEOUT(!m_ticks.isEmpty() && m_ticks.last() >= 2200, 3000);
        QVERIFY2(m_ticks.last() < 2900, qPrintable(QString::number(m_ticks.last())));

        // jump back a second
        // jump back a second. GStreamer has already asked for a next track here (it reads a
        // short file ahead) and nothing answered, as at the end of a playlist: the jump must
        // stay on this track (it stopped playback, reporting a failure)
        qint64 before = m_ticks.last();
        m_engine->jump(-1000);
        m_ticks.clear();
        QTRY_VERIFY_WITH_TIMEOUT(!m_ticks.isEmpty() && m_ticks.last() < before - 600, 3000);
        QCOMPARE(m_engine->currentMedia(), m_tone3);
        QVERIFY2(!m_events.join(",").contains("failed"), qPrintable(m_events.join(",")));
    }

    // the last track of a playlist, after a hand-over from the track before: seeking must
    // stay on it (it went back to the track before)
    void seekingOnTheLastTrackStaysOnIt()
    {
        reset();
        int asked = 0;
        QMetaObject::Connection c = connect(
            m_engine, &NPlaybackEngineGStreamer::nextMediaRequested, this,
            [this, &asked]() {
                if (++asked == 1) { // only the first time: tone1 is the last track
                    m_engine->nextMediaRespond(m_tone1, 2);
                }
            },
            Qt::BlockingQueuedConnection);
        m_engine->setMedia(m_tone2, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("changed tone1.wav 2"), 8000);
        QTRY_VERIFY_WITH_TIMEOUT(asked == 2, 3000); // asked again on tone1; nothing answered
        QVERIFY(m_engine->currentMedia() == m_tone1 && m_state == N::PlaybackPlaying);
        m_engine->setPosition(0.2);
        QTest::qWait(300);
        disconnect(c);
        QCOMPARE(m_engine->currentMedia(), m_tone1);
        QVERIFY2(!m_events.contains("changed tone2.wav 1") || m_events.indexOf("changed tone2.wav 1") <
                                                                 m_events.indexOf("changed tone1.wav 2"),
                 qPrintable("went back to the track before: " + m_events.join(",")));
        QVERIFY(!m_events.join(",").contains("failed"));
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 1000);
    }

    // a jump while the next track is already queued stays on this track and keeps playing
    void jumpingWhileTheNextTrackIsQueuedKeepsPlaying()
    {
        reset();
        int asked = 0;
        QMetaObject::Connection c = connect(
            m_engine, &NPlaybackEngineGStreamer::nextMediaRequested, this,
            [this, &asked]() {
                ++asked;
                m_engine->nextMediaRespond(m_tone1, 2);
            },
            Qt::BlockingQueuedConnection);
        // GStreamer asks for the next track about a second before the end, however long the
        // track. Jumping well back from there on a long track leaves seconds to spare, so a
        // slow machine can't reach the end (and the queued track) before the checks are done.
        m_engine->setMedia(m_tone8, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(asked == 1 && m_ticks.size() > 0, 15000);
        const qint64 before = m_ticks.last();
        m_engine->jump(-4000);
        disconnect(c);
        m_ticks.clear();
        // it went back on this track (so it didn't stop), and it keeps playing
        QTRY_VERIFY_WITH_TIMEOUT(!m_ticks.isEmpty() && m_ticks.first() < before, 5000);
        const int seen = m_ticks.size();
        QTRY_VERIFY_WITH_TIMEOUT(m_ticks.size() > seen + 3, 5000);
        QVERIFY(m_ticks.last() > m_ticks.first());
        QCOMPARE(m_engine->currentMedia(), m_tone8);
        QCOMPARE(m_state, N::PlaybackPlaying);
    }

    void stopThenPlayStartsAgainFromTheBeginning()
    {
        reset();
        m_engine->setMedia(m_tone3, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_ticks.size() > 0 && m_ticks.last() > 800, 5000);
        m_engine->stop();
        QCOMPARE(m_state, N::PlaybackStopped);
        QCOMPARE(m_engine->position(), 0.0);

        m_ticks.clear();
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_ticks.size() > 2, 3000);
        QVERIFY2(m_ticks.first() < 500, qPrintable(QString::number(m_ticks.first())));
        // the duration is known again, so the position is a fraction of the track
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(m_engine->durationMsec() - 3000) < 50, 3000);
        QVERIFY(m_engine->position() >= 0.0 && m_engine->position() <= 1.0);
    }

    // the player hands over the next track just before the end, so there's no gap
    void theNextTrackFollowsWithoutStopping()
    {
        reset();
        int asked = 0;
        QMetaObject::Connection c = connect(
            m_engine, &NPlaybackEngineGStreamer::nextMediaRequested, this,
            [this, &asked]() {
                ++asked;
                m_engine->nextMediaRespond(m_tone1, 2);
            },
            Qt::BlockingQueuedConnection); // as the playlist does: it's asked from GStreamer's thread
        m_engine->setMedia(m_tone2, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("changed tone1.wav 2"), 8000);
        disconnect(c);
        QCOMPARE(asked, 1);
        QCOMPARE(m_engine->currentMedia(), m_tone1);
        QVERIFY2(!m_events.contains("finished tone2.wav 1"),
                 "the first track ended as if nothing followed");
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 1000);
        // and the second track plays to its own end
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("finished tone1.wav 2"), 6000);
    }

    // the next track's file was deleted after it went into the playlist: the hand-over is
    // answered on GStreamer's thread, so failing there stopped the pipeline while that
    // thread waited for the answer, and the app hung. This track plays to its end instead.
    void aMissingNextTrackLetsThisOneFinish()
    {
        reset();
        QString missing = m_dir.filePath("deleted.wav");
        int asked = 0;
        QMetaObject::Connection c = connect(
            m_engine, &NPlaybackEngineGStreamer::nextMediaRequested, this,
            [this, &asked, missing]() {
                ++asked;
                m_engine->nextMediaRespond(missing, 2);
            },
            Qt::BlockingQueuedConnection);
        m_engine->setMedia(m_tone2, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(asked >= 1, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("finished tone2.wav 1"), 6000);
        disconnect(c);
        QCOMPARE(m_engine->currentMedia(), m_tone2);
        QVERIFY2(!m_events.join(",").contains("failed"), qPrintable(m_events.join(",")));
        QCOMPARE(m_state, N::PlaybackStopped);
    }

    void aMissingFileFailsAndStops()
    {
        reset();
        QString missing = m_dir.filePath("not-there.wav");
        m_engine->setMedia(missing, 3);
        QCOMPARE(m_events, QStringList() << "failed not-there.wav 3");
        QVERIFY(!m_engine->hasMedia());
        m_engine->play(); // nothing to play: does nothing
        QTest::qWait(200);
        QCOMPARE(m_state, N::PlaybackStopped);
    }

    void aBrokenFileFailsAndStops()
    {
        reset();
        QString broken = m_dir.filePath("broken.mp3");
        QFile f(broken);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(20000, '\x5a'));
        f.close();
        m_engine->setMedia(broken, 4);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("failed broken.mp3 4"), 5000);
        QCOMPARE(m_state, N::PlaybackStopped);
        QVERIFY(!m_engine->hasMedia());

        // and the engine still plays the next file
        m_events.clear();
        m_engine->setMedia(m_tone1, 5);
        m_engine->play();
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 5000);
    }

    void volumeStaysBetweenZeroAndOne()
    {
        m_engine->setVolume(0.4);
        QCOMPARE(m_engine->volume(), 0.4);
        m_engine->setVolume(1.7);
        QCOMPARE(m_engine->volume(), 1.0);
        m_engine->setVolume(-1);
        QCOMPARE(m_engine->volume(), 0.0);
        m_engine->setVolume(0.8);
    }

    void fasterSpeedPlaysTheTrackFaster()
    {
        reset();
        m_engine->setSpeed(2.0);
        m_engine->setMedia(m_tone3, 1);
        QElapsedTimer t;
        t.start();
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("finished tone3.wav 1"), 6000);
        qint64 took = t.elapsed();
        m_engine->setSpeed(1.0);
        QVERIFY2(took < 2600, qPrintable(QString("3 s at double speed took %1 ms").arg(took)));
    }

    // the visualiser's spectrum and the level meters, while a 1 kHz tone plays
    void spectrumAndLevelsFollowTheAudio()
    {
        reset();
        QList<QVector<float>> spectra;
        int rate = 0;
        QList<QVector<float>> rms, peak;
        connect(m_engine, &NPlaybackEngineGStreamer::spectrumChanged, this,
                [&](const QVector<float> &m, int r) {
                    spectra << m;
                    rate = r;
                });
        connect(m_engine, &NPlaybackEngineGStreamer::levelsChanged, this,
                [&](const QVector<float> &r, const QVector<float> &p) {
                    rms << r;
                    peak << p;
                });
        m_engine->setSpectrumEnabled(true);
        m_engine->setLevelsEnabled(true);
        m_engine->setVolume(1.0);
        m_engine->setMedia(m_tone3, 1);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(spectra.size() > 10 && rms.size() > 10, 5000);
        m_engine->setSpectrumEnabled(false);
        m_engine->setLevelsEnabled(false);
        disconnect(m_engine, &NPlaybackEngineGStreamer::spectrumChanged, this, nullptr);
        disconnect(m_engine, &NPlaybackEngineGStreamer::levelsChanged, this, nullptr);

        QCOMPARE(rate, 44100);
        // the loudest band is the one with 1 kHz in it
        const QVector<float> &m = spectra.last();
        int loudest = int(std::max_element(m.begin(), m.end()) - m.begin());
        double bandHz = rate / 2.0 / m.size();
        QVERIFY2(qAbs(loudest * bandHz - 1000) < 2 * bandHz,
                 qPrintable(QString("loudest band at %1 Hz").arg(loudest * bandHz)));
        // a sine at half scale: about -9 dBFS RMS and -6 dBFS peak, on both channels
        QCOMPARE(rms.last().size(), 2);
        for (int c = 0; c < 2; ++c) {
            QVERIFY2(qAbs(rms.last().at(c) + 9.0) < 1.0, qPrintable(QString::number(rms.last().at(c))));
            QVERIFY2(qAbs(peak.last().at(c) + 6.0) < 1.0, qPrintable(QString::number(peak.last().at(c))));
        }
    }

    // online radio: a stream plays with no end, shows the station and its titles,
    // and can't be seeked
    void aStreamPlaysAndShowsTheStationsTitles()
    {
        // the titles come through GStreamer's soup source; with AddressSanitizer on macOS it
        // can't find libsoup (the sanitizer's dlopen hides the plugin's library path)
        GstElement *soup = gst_element_factory_make("souphttpsrc", NULL);
        if (!soup) {
            QSKIP("souphttpsrc doesn't load here");
        }
        gst_object_unref(soup);
        reset();
        TestRadioServer radio;
        QList<QVariantMap> tags;
        QList<int> buffering;
        // the listeners go with this, also when a check fails and the test returns early
        QObject listeners;
        connect(m_engine, &NPlaybackEngineGStreamer::streamTagsChanged, &listeners,
                [&tags](const QString &, const QVariantMap &t) { tags << t; });
        connect(m_engine, &NPlaybackEngineGStreamer::bufferingChanged, &listeners,
                [&buffering](int p) { buffering << p; });

        m_engine->setMedia(radio.url(), 11);
        m_engine->play();
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 15000);
        QTRY_VERIFY(m_events.contains("changed live 11"));
        QTRY_VERIFY_WITH_TIMEOUT(!tags.isEmpty() && tags.last().value("title").toString() ==
                                                        "Test Artist - First Song",
                                 15000);
        QCOMPARE(tags.last().value("station").toString(), QString("Test Radio"));

        // the time listened moves on; there's no length, so no position
        // (after the first seconds, while the buffer fills)
        QTRY_VERIFY_WITH_TIMEOUT(!m_ticks.isEmpty() && m_ticks.last() > m_ticks.first() + 500, 20000);
        QCOMPARE(m_engine->durationMsec(), 0);
        m_engine->setPosition(0.5);
        m_engine->jump(10000);
        QTest::qWait(300);
        QCOMPARE(m_state, N::PlaybackPlaying);
        QCOMPARE(m_engine->position(), 0.0);

        QVERIFY(!tags.last().contains("artwork"));

        // the station moves on to the next song, with its artwork's address (StreamUrl)
        radio.streamUrl = radio.url("/art/2.jpg");
        radio.title = "Other Artist - Second Song";
        QTRY_VERIFY_WITH_TIMEOUT(tags.last().value("title").toString() == "Other Artist - Second Song",
                                 15000);
        QCOMPARE(tags.last().value("artwork").toString(), radio.url("/art/2.jpg"));

        // a web page there isn't artwork; and the next title without a picture has none
        radio.streamUrl = "http://example.com/station";
        radio.title = "Third Artist - Third Song";
        QTRY_VERIFY_WITH_TIMEOUT(tags.last().value("title").toString() == "Third Artist - Third Song",
                                 15000);
        QVERIFY(!tags.last().contains("artwork"));
        QVERIFY(!m_events.join(",").contains("failed"));

        // pause and play carry on with the stream
        m_engine->pause();
        QTRY_COMPARE(m_state, N::PlaybackPaused);
        m_engine->play();
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 5000);

        // it told how full its buffer was until it could play
        QVERIFY(!buffering.isEmpty());
        QVERIFY(buffering.contains(100));

        m_engine->stop();
        QCOMPARE(m_state, N::PlaybackStopped);
    }

    void aStationThatGoesOffAirEnds()
    {
        reset();
        TestRadioServer radio;
        m_engine->setMedia(radio.url(), 12);
        m_engine->play();
        QTRY_COMPARE_WITH_TIMEOUT(m_state, N::PlaybackPlaying, 15000);
        radio.stopAll();
        // the end of the stream ends it like the end of a track, or as a failure
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("finished live 12") ||
                                     m_events.contains("failed live 12"),
                                 15000);
        QTRY_COMPARE(m_state, N::PlaybackStopped);
    }

    void aStationThatCantBeReachedFails()
    {
        reset();
        QString url;
        {
            TestRadioServer radio; // a port that was free a moment ago
            url = radio.url();
        }
        m_engine->setMedia(url, 13);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(m_events.contains("failed live 13"), 15000);
        QCOMPARE(m_state, N::PlaybackStopped);
        QVERIFY(!m_engine->hasMedia());
    }

    // a real station, only when asked: TRACKDECK_TEST_STATION=<url> (not on CI)
    void aRealStationPlays()
    {
        QString url = qEnvironmentVariable("TRACKDECK_TEST_STATION");
        if (url.isEmpty()) {
            QSKIP("set TRACKDECK_TEST_STATION to a station's address to try one");
        }
        reset();
        QVariantMap last;
        QObject listeners;
        connect(m_engine, &NPlaybackEngineGStreamer::streamTagsChanged, &listeners,
                [&last](const QString &, const QVariantMap &t) { last = t; });
        m_engine->setMedia(url, 21);
        m_engine->play();
        QTRY_VERIFY_WITH_TIMEOUT(!m_ticks.isEmpty() && m_ticks.last() > 2000, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!last.value("title").toString().isEmpty(), 20000);
        qDebug() << "station tags:" << last;
        QVERIFY(!m_events.join(",").contains("failed"));
        m_engine->stop();
    }

    void cleanupTestCase()
    {
        delete m_engine;
    }
};

QTEST_MAIN(TestPlaybackEngine)
#include "testPlaybackEngine.moc"
