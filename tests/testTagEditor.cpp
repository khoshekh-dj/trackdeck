#include <QtTest>

#include <QCryptographicHash>
#include <QProcess>
#include <QStandardPaths>

#include "plugins/pluginTaglib/tagReaderTaglib.h"
#include <fileref.h>
#include <tag.h>
#include "plugins/pluginTaglib/tagLibFileRef.h"

typedef QMap<QString, QStringList> Tags;

static const char *FILES[] = {"sample.mp3", "sample.flac", "sample.ogg", "sample.opus",
                              "sample.m4a", "sample.wav",  "sample.aiff"};

// md5 of one kind of stream ("a" audio, "v" pictures), decoded by ffmpeg; empty without ffmpeg
static QString streamHash(const QString &file, const QString &kind)
{
    static const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
    if (ffmpeg.isEmpty()) {
        return QString();
    }
    QProcess p;
    p.start(ffmpeg, {"-v", "error", "-i", file, "-map", "0:" + kind + "?", "-f", "md5", "-"});
    p.waitForFinished(30000);
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

class TestTagEditor : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    NTagReaderTaglib m_reader;

    QString work(const QString &name) { return m_dir.path() + "/" + name; }

    // the reader caches the open file: open another one first to force a fresh read
    Tags readFresh(const QString &file)
    {
        m_reader.setSource(work("sample.mp3"));
        m_reader.setSource(file == work("sample.mp3") ? work("sample.wav") : work("sample.mp3"));
        m_reader.setSource(file);
        return m_reader.getTags();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_reader.init();
        for (const char *name : FILES) {
            QVERIFY(QFile::copy(QString(TEST_DATA_DIR "/") + name, work(name)));
            QFile::setPermissions(work(name), QFile::ReadOwner | QFile::WriteOwner);
        }
    }

    void fixturesAreReadable_data()
    {
        QTest::addColumn<QString>("name");
        for (const char *name : FILES) {
            QTest::newRow(name) << QString(name);
        }
    }

    void fixturesAreReadable()
    {
        QFETCH(QString, name);
        Tags tags = readFresh(work(name));
        QVERIFY2(!tags.contains("Error"), "tags not readable");
        QCOMPARE(tags.value("TITLE"), QStringList("Original Title"));
        QCOMPARE(tags.value("ARTIST"), QStringList("Original Artist"));
    }

    // Change some fields, add one, remove one; everything else must come back as it was.
    void editKeepsEverythingElse_data() { fixturesAreReadable_data(); }

    void editKeepsEverythingElse()
    {
        QFETCH(QString, name);
        QString file = work(name);
        Tags before = readFresh(file);
        QString audioBefore = streamHash(file, "a");
        QString picturesBefore = streamHash(file, "v");
        if (!QStandardPaths::findExecutable("ffmpeg").isEmpty()) {
            QCOMPARE(audioBefore.size(), 36); // "MD5=" and 32 hex digits: the hash really ran
        }

        Tags changes;
        changes["TITLE"] = QStringList(QString::fromUtf8("Ünïcode ✓ 日本語 — Changed"));
        changes["BPM"] = QStringList("130");
        changes["COMMENT"] = QStringList(); // removed
        QVERIFY2(m_reader.updateTags(changes).isEmpty(), "updateTags reported a failure");

        Tags after = readFresh(file);
        QCOMPARE(after.value("TITLE"), changes["TITLE"]);
        QCOMPARE(after.value("BPM"), QStringList("130"));
        QVERIFY(!after.contains("COMMENT"));
        for (const QString &key : before.keys()) {
            if (key == "TITLE" || key == "BPM" || key == "COMMENT") {
                continue;
            }
            QCOMPARE(after.value(key), before.value(key)); // untouched fields are identical
        }
        // the sound and any cover art are bit for bit what they were
        QCOMPARE(streamHash(file, "a"), audioBefore);
        QCOMPARE(streamHash(file, "v"), picturesBefore);
    }

    // saving the same values again, repeatedly, must not grow or change the file
    void savingTwiceIsStable_data() { fixturesAreReadable_data(); }

    void savingTwiceIsStable()
    {
        QFETCH(QString, name);
        QString file = work(name);
        readFresh(file);
        Tags change;
        change["ARTIST"] = QStringList("Stable Artist");
        QVERIFY(m_reader.updateTags(change).isEmpty());
        qint64 once = QFileInfo(file).size();
        QString hash = streamHash(file, "a");
        for (int i = 0; i < 3; ++i) {
            readFresh(file);
            QVERIFY(m_reader.updateTags(change).isEmpty());
        }
        QCOMPARE(QFileInfo(file).size(), once);
        QCOMPARE(streamHash(file, "a"), hash);
    }

    // MP3: ID3v2.3 by default, and no ID3v1 tag added where there was none
    void mp3WritesId3v23WithoutId3v1()
    {
        QString file = work("sample.mp3");
        readFresh(file);
        m_reader.setId3v2Version(3);
        Tags change;
        change["ALBUM"] = QStringList("Version Check");
        QVERIFY(m_reader.updateTags(change).isEmpty());
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QByteArray head = f.read(10);
        QVERIFY(head.startsWith("ID3"));
        QCOMPARE((int)head[3], 3);
        f.seek(f.size() - 128);
        QVERIFY(f.read(3) != "TAG");
    }

    void id3v24CanBeChosen()
    {
        QString file = work("sample.mp3");
        readFresh(file);
        m_reader.setId3v2Version(4);
        Tags change;
        change["ALBUM"] = QStringList("Version Four");
        QVERIFY(m_reader.updateTags(change).isEmpty());
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE((int)f.read(10)[3], 4);
        m_reader.setId3v2Version(3);
    }

    void aMissingFileFailsWithoutDamage()
    {
        m_reader.setSource(work("does-not-exist.mp3"));
        Tags change;
        change["TITLE"] = QStringList("x");
        QVERIFY(!m_reader.updateTags(change).isEmpty());
        QVERIFY(!QFileInfo::exists(work("does-not-exist.mp3")));
    }

    void aReadOnlyFileIsReportedNotCorrupted()
    {
        QString file = work("sample.wav");
        QByteArray before;
        {
            QFile f(file);
            QVERIFY(f.open(QIODevice::ReadOnly));
            before = f.readAll();
        }
        QFile::setPermissions(file, QFile::ReadOwner);
        readFresh(file);
        Tags change;
        change["TITLE"] = QStringList("Should not be written");
        Tags failed = m_reader.updateTags(change);
        QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner);
        if (QFileInfo(file).ownerId() == 0) {
            QSKIP("running as root: read-only is not enforced");
        }
        QVERIFY(failed.contains("Error"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), before);
    }

    // The shared file is closed after a moment unused: holding it open stopped USB
    // drives ejecting, locked it on Windows and hid changes made by other apps.
    void theFileIsClosedWhenNotInUse()
    {
        QString file = work("sample.flac");
        Tags before = readFresh(file);
        QVERIFY(!before.contains("Error"));
        QVERIFY(NTaglib::_tagRef);
        QTRY_VERIFY_WITH_TIMEOUT(!NTaglib::_tagRef, N_TAGLIB_CLOSE_MS + 2000);

        // and reading again just reopens it
        m_reader.setSource(file);
        QVERIFY(NTaglib::_tagRef);
        QCOMPARE(m_reader.getTags(), before);
    }

    void readsKeepTheFileOpen()
    {
        QString file = work("sample.flac");
        readFresh(file);
        for (int i = 0; i < 3; ++i) { // used again before the countdown ends
            QTest::qWait(N_TAGLIB_CLOSE_MS * 2 / 3);
            m_reader.setSource(file);
            QVERIFY(NTaglib::_tagRef);
        }
    }

    void changesByAnotherAppAreSeen()
    {
        QString file = work("sample.ogg");
        readFresh(file);
        QCOMPARE(m_reader.getTags().value("ALBUM"), QStringList("Original Album"));
        // TrackDeck lets go of the file first: on Windows an open file is locked, so the
        // other app couldn't even open it before (that was the bug)
        QTRY_VERIFY_WITH_TIMEOUT(!NTaglib::_tagRef, N_TAGLIB_CLOSE_MS + 2000);
        {
            // another app retags the file
            TagLib::FileRef other(file.toUtf8().constData());
            QVERIFY(!other.isNull());
            other.tag()->setAlbum("Changed Elsewhere");
            QVERIFY(other.save());
        }
        m_reader.setSource(file);
        QCOMPARE(m_reader.getTags().value("ALBUM"), QStringList("Changed Elsewhere"));
    }
};

QTEST_MAIN(TestTagEditor)
#include "testTagEditor.moc"
