#include <QtTest>

#include "trackCache.h"

// trackCache.cpp asks for the settings folder; the tests set their own path instead
namespace NCore
{
QString rcDir() { return QString(); }
QString applicationBinaryName() { return QString("test"); }
} // namespace NCore

class TestTrackCache : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_file;   // a stand-in audio file
    QString m_cache;

    NTrackCache *fresh() // forget what is in memory and read the file again
    {
        NTrackCache::instance()->setPathForTesting(m_cache);
        return NTrackCache::instance();
    }

    static NTrackAnalysis sampleAnalysis()
    {
        NTrackAnalysis a;
        a.valid = true;
        a.durationSec = 215.5;
        a.lufs = -8.4;
        a.dr = 7.6;
        a.clippedPercent = 0.31;
        a.clipEvents = 12;
        a.clipTimeline = QByteArray("\x01\x00\x07", 3);
        return a;
    }

private slots:
    void init()
    {
        m_file = m_dir.path() + "/track.mp3";
        QFile f(m_file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        m_cache = m_dir.path() + "/test.tracks";
        QFile::remove(m_cache);
        QFile::remove(m_dir.path() + "/test.analysis");
        QFile::remove(m_dir.path() + "/test.bpm");
        fresh();
    }

    void cleanup() { NTrackCache::instance()->setPathForTesting(QString()); }

    void unknownFileIsNotCached()
    {
        NTrackCache *c = fresh();
        QVERIFY(!c->lookupAnalysis(m_file));
        QVERIFY(!c->lookupTempoKey(m_file));
    }

    void partsAreIndependent()
    {
        NTrackCache *c = fresh();
        c->insertAnalysis(m_file, sampleAnalysis());
        QVERIFY(c->lookupAnalysis(m_file));
        QVERIFY(!c->lookupTempoKey(m_file)); // not measured yet
        c->insertTempoKey(m_file, 128.5, "8A");
        QVERIFY(c->lookupTempoKey(m_file));
        QVERIFY(c->lookupAnalysis(m_file)); // still there
    }

    void roundTripsThroughTheFile()
    {
        NTrackCache *c = fresh();
        c->insertAnalysis(m_file, sampleAnalysis());
        c->insertTempoKey(m_file, 174.0, "11B");
        c->flush();

        c = fresh();
        NTrackAnalysis a;
        QVERIFY(c->lookupAnalysis(m_file, &a));
        QVERIFY(a.valid);
        QCOMPARE(a.durationSec, 215.5);
        QCOMPARE(a.lufs, -8.4);
        QCOMPARE(a.dr, 7.6);
        QCOMPARE(a.clippedPercent, 0.31);
        QCOMPARE(a.clipEvents, 12);
        QCOMPARE(a.clipTimeline, QByteArray("\x01\x00\x07", 3));
        double bpm = 0;
        QString key;
        QVERIFY(c->lookupTempoKey(m_file, &bpm, &key));
        QCOMPARE(bpm, 174.0);
        QCOMPARE(key, QString("11B"));
    }

    void noResultIsRemembered() // "looked, found nothing" is not retried
    {
        NTrackCache *c = fresh();
        c->insertTempoKey(m_file, 0, QString());
        c->flush();
        c = fresh();
        double bpm = 1;
        QVERIFY(c->lookupTempoKey(m_file, &bpm));
        QCOMPARE(bpm, 0.0);
    }

    void changedFileIsMeasuredAgain()
    {
        NTrackCache *c = fresh();
        c->insertAnalysis(m_file, sampleAnalysis());
        c->insertTempoKey(m_file, 120, "5A");
        QFile f(m_file);
        QVERIFY(f.open(QIODevice::Append));
        f.write("more");
        f.close();
        QFile::setPermissions(m_file, QFile::permissions(m_file)); // touch
        QDateTime later = QFileInfo(m_file).lastModified().addSecs(60);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(later, QFileDevice::FileModificationTime));
        f.close();
        QVERIFY(!c->lookupAnalysis(m_file));
        QVERIFY(!c->lookupTempoKey(m_file));
    }

    void changesWaitForTheFlush()
    {
        NTrackCache *c = fresh();
        c->insertAnalysis(m_file, sampleAnalysis());
        QVERIFY(!QFileInfo::exists(m_cache)); // written a moment later, not at once
        c->flush();
        QVERIFY(QFileInfo::exists(m_cache));
    }

    void aNewDetectorVersionOnlyDropsItsOwnPart()
    {
        NTrackCache *c = fresh();
        c->insertAnalysis(m_file, sampleAnalysis());
        c->insertTempoKey(m_file, 120, "5A");
        c->flush();
        // Pretend the tempo/key code has changed: its version sits right after the file's
        // modification time and the parts byte, and is the last quint32 before the bpm.
        QFile f(m_cache);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QByteArray data = f.readAll();
        // version 2, followed by bpm 120.0 as a big-endian double
        QByteArray needle;
        {
            QDataStream out(&needle, QIODevice::WriteOnly);
            out << (quint32)2 << (double)120.0;
        }
        int at = data.indexOf(needle);
        QVERIFY(at > 0);
        data[at + 3] = 9; // version 9
        f.seek(0);
        f.write(data);
        f.close();

        c = fresh();
        QVERIFY(c->lookupAnalysis(m_file)); // loudness is kept
        QVERIFY(!c->lookupTempoKey(m_file)); // tempo and key are redone
    }

    void importsTheOldFiles()
    {
        QDateTime modified = QFileInfo(m_file).lastModified();
        {
            QFile f(m_dir.path() + "/test.analysis");
            QVERIFY(f.open(QIODevice::WriteOnly));
            QDataStream out(&f);
            NTrackAnalysis a = sampleAnalysis();
            out << (quint32)1 << (qint32)1 << m_file << (qint64)modified.toMSecsSinceEpoch()
                << a.valid << a.durationSec << a.lufs << a.dr << a.clippedPercent
                << (qint32)a.clipEvents << a.clipTimeline;
        }
        {
            QFile f(m_dir.path() + "/test.bpm");
            QVERIFY(f.open(QIODevice::WriteOnly));
            QDataStream out(&f);
            out << (quint32)2 << (qint32)1 << m_file << (qint64)modified.toMSecsSinceEpoch()
                << (double)126.0 << QString("4A");
        }
        NTrackCache *c = fresh();
        NTrackAnalysis a;
        QVERIFY(c->lookupAnalysis(m_file, &a));
        QCOMPARE(a.lufs, -8.4);
        double bpm = 0;
        QString key;
        QVERIFY(c->lookupTempoKey(m_file, &bpm, &key));
        QCOMPARE(bpm, 126.0);
        QCOMPARE(key, QString("4A"));
        QVERIFY(QFileInfo::exists(m_cache)); // saved in the new format straight away
    }

    void oldBpmFileWithoutAKeyIsNotImported() // version 1 had no key and the old detector
    {
        QDateTime modified = QFileInfo(m_file).lastModified();
        QFile f(m_dir.path() + "/test.bpm");
        QVERIFY(f.open(QIODevice::WriteOnly));
        QDataStream out(&f);
        out << (quint32)1 << (qint32)1 << m_file << (qint64)modified.toMSecsSinceEpoch()
            << (double)87.0;
        f.close();
        QVERIFY(!fresh()->lookupTempoKey(m_file));
    }

    void damagedFileIsIgnored()
    {
        QFile f(m_cache);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("this is not a cache");
        f.close();
        NTrackCache *c = fresh();
        QVERIFY(!c->lookupAnalysis(m_file));
        c->insertAnalysis(m_file, sampleAnalysis()); // and can still be used
        QVERIFY(c->lookupAnalysis(m_file));
    }

    void formatting()
    {
        QCOMPARE(NTrackCache::formatBpm(128.0), QString("128"));
        QCOMPARE(NTrackCache::formatBpm(95.68), QString("95.7"));
        QCOMPARE(NTrackCache::formatBpm(0), QString());
        NTrackAnalysis a = sampleAnalysis();
        QCOMPARE(NTrackCache::formatLufs(a), QString("-8.4"));
        QCOMPARE(NTrackCache::formatDr(a), QString("DR8"));
        QCOMPARE(NTrackCache::formatClipped(a), QString("0.31%"));
        a.clipEvents = 0;
        QCOMPARE(NTrackCache::formatClipped(a), QString("No"));
        a.valid = false;
        QCOMPARE(NTrackCache::formatLufs(a), QString());
    }
};

QTEST_MAIN(TestTrackCache)
#include "testTrackCache.moc"
