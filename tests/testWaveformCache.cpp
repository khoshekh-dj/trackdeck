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
};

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
        QCOMPARE(b.firstPeak(), peak);
        QVERIFY(QFileInfo(m_dir->path() + "/test-waveforms").isDir());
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
        // NWaveformPeaks can only be reached through the builder: store it, read the new file
        // back to get the serialized peaks, then remove it so only the old file is left
        maker.store(file);
        QDir wf(m_dir->path() + "/test-waveforms");
        QFile written(wf.filePath(QString::fromLatin1(hash.toHex())));
        QVERIFY(written.open(QIODevice::ReadOnly));
        QDataStream in(&written);
        quint32 magic, version;
        QString modified;
        QByteArray compressed;
        in >> magic >> version >> modified >> compressed;
        written.close();
        QVERIFY(written.remove());

        QByteArray buffer;
        {
            QDataStream out(&buffer, QIODevice::WriteOnly);
            QList<QByteArray> hashes{hash};
            QHash<QByteArray, QString> dates{{hash, modified}};
            QByteArray peaksBytes = qUncompress(compressed);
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
        QCOMPARE(b.firstPeak(), peak);
        QVERIFY(!QFileInfo::exists(m_dir->path() + "/test.peaks")); // imported, then removed
    }
};

QTEST_MAIN(TestWaveformCache)
#include "testWaveformCache.moc"
