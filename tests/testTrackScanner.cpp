#include <QtTest>

#include <cmath>
#include <gst/gst.h>

#include "trackScannerGstreamer.h"
#include "waveformBuilderInterface.h"

// a stereo 16-bit WAV of a 440 Hz tone at -6 dBFS
static bool writeTone(const QString &path, int seconds)
{
    const int rate = 44100;
    QByteArray pcm;
    pcm.resize(seconds * rate * 4);
    qint16 *s = reinterpret_cast<qint16 *>(pcm.data());
    for (int i = 0; i < seconds * rate; ++i) {
        s[2 * i] = s[2 * i + 1] = (qint16)(16384 * std::sin(2 * M_PI * 440 * i / rate));
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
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
    return true;
}

class TestTrackScanner : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_file;

    struct Result
    {
        bool finished = false;
        bool ok = false;
        double lufs = 0;
    };

    // runs a scan until it finishes, is cancelled after cancelAfterMs, or 20 s pass
    Result scan(NTrackScanner &scanner, int cancelAfterMs = 0)
    {
        Result r;
        QEventLoop loop;
        QMetaObject::Connection c = connect(
            &scanner, &NTrackScanner::finished,
            [&](const QString &, const NTrackAnalysis &a, qreal, const QString &, bool ok) {
                r.finished = true;
                r.ok = ok;
                r.lufs = a.lufs;
                loop.quit();
            });
        if (!scanner.start(m_file, N_DETECT_TEMPO | N_DETECT_KEY)) {
            disconnect(c);
            return r;
        }
        if (cancelAfterMs) {
            QTimer::singleShot(cancelAfterMs, &loop, [&]() {
                scanner.cancel();
                loop.quit();
            });
        }
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        loop.exec();
        disconnect(c);
        return r;
    }

private slots:
    void initTestCase()
    {
        gst_init(NULL, NULL);
        m_file = m_dir.path() + "/tone.wav";
        QVERIFY(writeTone(m_file, 60));
    }

    void scansAFile()
    {
        NTrackScanner scanner;
        Result r = scan(scanner);
        QVERIFY(r.finished);
        QVERIFY(r.ok);
        // a stereo sine reads about 0.7 LU below its peak level (ffmpeg's ebur128 agrees: a
        // -9.03 dBFS tone is -9.7 LUFS), so this -6.02 dBFS tone is about -6.7
        QVERIFY2(std::fabs(r.lufs - (-6.7)) < 0.3, qPrintable(QString::number(r.lufs)));
        QVERIFY(!scanner.isBusy());
    }

    void canBeCancelled()
    {
        NTrackScanner scanner;
        Result r = scan(scanner, 150);
        QVERIFY(!r.finished); // cancelled: no result is reported, nothing gets cached
        QVERIFY(!scanner.isBusy());
        // and the same scanner works afterwards
        r = scan(scanner);
        QVERIFY(r.finished);
        QVERIFY(r.ok);
    }

    void givesUpOnAFileThatDeliversNoAudio()
    {
        NTrackScanner scanner;
        scanner.setStallLimitMs(1); // as if the file had gone quiet for N_SCAN_STALL_SECONDS
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("TrackScanner :: no audio for"));
        Result r = scan(scanner);
        QVERIFY(r.finished);
        QVERIFY(!r.ok); // reported as unreadable, so the queue moves on
        QVERIFY(!scanner.isBusy());
    }

    void refusesAMissingFile()
    {
        NTrackScanner scanner;
        QVERIFY(!scanner.start(m_dir.path() + "/missing.wav", 0));
        QVERIFY(!scanner.isBusy());
    }
};

QTEST_GUILESS_MAIN(TestTrackScanner)
#include "testTrackScanner.moc"
