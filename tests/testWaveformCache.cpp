#include <QtTest>

#include "abstractWaveformBuilder.h"

// where the cache goes: a temporary folder per test run
static QString g_rcDir;
namespace NCore
{
QString rcDir() { return g_rcDir; }
QString applicationBinaryName() { return QString("test"); }
} // namespace NCore

// The builder part that decodes audio isn't needed: tests fill m_peaks themselves.
class Builder : public NAbstractWaveformBuilder
{
public:
    qreal position() const override { return 0; }
    void makePeaks(double seed)
    {
        reset();
        for (int i = 0; i < 44100 * 5; ++i) {
            m_peaks.append(std::sin(i * seed) * 0.5);
        }
        m_peaks.complete();
    }
    bool find(const QString &file) { return peaksFindFromCache(file); }
    void store(const QString &file) { peaksAppendToCache(file); }
    double firstPeak() const { return m_peaks.positive(10); }
    int size() const { return m_peaks.size(); }
    double low(int i) const { return m_peaks.low(i); }
    // in the stream operators' format, as the old single-file cache held them
    QByteArray streamed() const
    {
        QByteArray bytes;
        QDataStream out(&bytes, QIODevice::WriteOnly);
        out << m_peaks;
        return bytes;
    }
};

// the cache keeps a byte per value: within one step of 255
#define STEP (1.0 / 255)

class TestWaveformCache : public QObject
{
    Q_OBJECT

    QTemporaryDir *m_dir = nullptr;

    QString track(int n)
    {
        QString path = m_dir->path() + QString("/music/track%1.mp3").arg(n);
        QDir().mkpath(QFileInfo(path).path());
        if (!QFileInfo::exists(path)) {
            QFile f(path);
            f.open(QIODevice::WriteOnly);
            f.write("x");
        }
        return path;
    }

private slots:
    void init()
    {
        m_dir = new QTemporaryDir;
        g_rcDir = m_dir->path();
    }
    void cleanup() { delete m_dir; }

    void unknownTrackIsNotCached()
    {
        Builder b;
        QVERIFY(!b.find(track(1)));
    }

    void survivesARestart() // written to disk, read back by a new builder
    {
        double peak;
        {
            Builder b;
            b.makePeaks(0.01);
            peak = b.firstPeak();
            b.store(track(1));
        }
        Builder b;
        QVERIFY(b.find(track(1)));
        QVERIFY(qAbs(b.firstPeak() - peak) <= STEP / 2);
        QVERIFY(QFileInfo(m_dir->path() + "/test-waveforms").isDir());
    }

    // eight times the points of 2048 for the zoom, in about the old file size
    void keepsEnoughPointsForTheZoomInAByteEach()
    {
        double low;
        int size;
        {
            Builder b;
            b.makePeaks(0.01); // 5 seconds
            size = b.size();
            low = b.low(size / 2);
            b.store(track(1));
        }
        QCOMPARE(size, 44100 * 5 / 33 + 1); // a point per 33 samples: none merged yet
        Builder b;
        QVERIFY(b.find(track(1)));
        QCOMPARE(b.size(), size);
        QVERIFY(qAbs(b.low(size / 2) - low) <= STEP); // bands relative to their loudest
        QDir dir(m_dir->path() + "/test-waveforms");
        QFileInfo file(dir.filePath(dir.entryList(QDir::Files).first()));
        QVERIFY2(file.size() < size * 5 + 200, qPrintable(QString::number(file.size())));
    }

    void changedTrackIsRebuilt()
    {
        Builder b;
        b.makePeaks(0.01);
        b.store(track(1));
        QFile f(track(1));
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(QDateTime::currentDateTime().addSecs(120),
                              QFileDevice::FileModificationTime));
        f.close();
        QVERIFY(!b.find(track(1))); // from memory
        Builder fresh;
        QVERIFY(!fresh.find(track(1))); // from disk
    }

    void keepsMoreThanAHundredTracks() // the old single-file cache held only 100
    {
        {
            Builder b;
            for (int n = 0; n < 150; ++n) {
                b.makePeaks(0.001 * (n + 1));
                b.store(track(n));
            }
        }
        Builder b;
        for (int n = 0; n < 150; ++n) {
            QVERIFY2(b.find(track(n)), qPrintable(QString::number(n)));
        }
    }

    void damagedFileIsRebuilt()
    {
        {
            Builder b;
            b.makePeaks(0.01);
            b.store(track(1));
        }
        QDir dir(m_dir->path() + "/test-waveforms");
        QStringList files = dir.entryList(QDir::Files);
        QCOMPARE(files.size(), 1);
        QFile f(dir.filePath(files.first()));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a waveform");
        f.close();
        Builder b;
        QVERIFY(!b.find(track(1)));
    }

    void importsTheOldSingleFile()
    {
        // what older versions wrote: magic, version, then all waveforms compressed together
        QString file = track(7);
        Builder maker;
        maker.makePeaks(0.02);
        double peak = maker.firstPeak();
        QDir rc(m_dir->path());
        QByteArray hash = QCryptographicHash::hash(rc.relativeFilePath(file).toUtf8(),
                                                   QCryptographicHash::Sha1);
        quint32 magic = 0x4E50454B, version = 2; // the single file's last version
        QString modified = QFileInfo(file).lastModified().toString(Qt::ISODate);

        QByteArray buffer;
        {
            QDataStream out(&buffer, QIODevice::WriteOnly);
            QList<QByteArray> hashes{hash};
            QHash<QByteArray, QString> dates{{hash, modified}};
            QByteArray peaksBytes = maker.streamed();
            // a QList<NWaveformPeaks> is a count followed by the items
            out << hashes;
            out << (quint32)1;
            out.writeRawData(peaksBytes.constData(), peaksBytes.size());
            out << dates;
        }
        QFile legacy(m_dir->path() + "/test.peaks");
        QVERIFY(legacy.open(QIODevice::WriteOnly));
        QDataStream out(&legacy);
        out << magic << version << qCompress(buffer);
        legacy.close();

        Builder b;
        QVERIFY(b.find(file));
        QVERIFY(qAbs(b.firstPeak() - peak) <= STEP / 2);
        QVERIFY(!QFileInfo::exists(m_dir->path() + "/test.peaks")); // imported, then removed
    }
};

QTEST_MAIN(TestWaveformCache)
#include "testWaveformCache.moc"
