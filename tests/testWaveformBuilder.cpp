/********************************************************************
**  TrackDeck, a Nulloy fork
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.
**
*********************************************************************/

// The waveform builder with real GStreamer: it builds a waveform, and gives up on a
// file it can't decode instead of polling it forever.

#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>
#include <cmath>

#include "waveformBuilderGstreamer.h"

// the waveform cache goes in a temporary folder
static QString g_rcDir;
namespace NCore
{
QString rcDir() { return g_rcDir; }
QString applicationBinaryName() { return QString("test"); }
void cArgs(int *argc, const char ***argv)
{
    static const char *args[] = {"testWaveformBuilder", NULL};
    *argc = 1;
    *argv = args;
}
} // namespace NCore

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

class TestWaveformBuilder : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    NWaveformBuilderGstreamer *m_builder = NULL;

    // the builder's poll timer: running means it's still working on a file
    QTimer *pollTimer() const { return m_builder->findChild<QTimer *>(); }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        g_rcDir = m_dir.path();
        m_builder = new NWaveformBuilderGstreamer();
        m_builder->init();
        QVERIFY(pollTimer());
    }

    void cleanupTestCase() { delete m_builder; }

    void buildsAWaveform()
    {
        QString file = m_dir.filePath("tone.wav");
        QVERIFY(writeTone(file, 5));
        m_builder->start(file);
        QVERIFY(pollTimer()->isActive());
        QTRY_VERIFY_WITH_TIMEOUT(!pollTimer()->isActive(), 20000);
        QVERIFY(m_builder->peaks().isCompleted());
        float pos = -1;
        int index = -1;
        m_builder->positionAndIndex(pos, index);
        QCOMPARE(pos, 1.0f);
    }

    void givesUpOnAFileItCantDecode()
    {
        QString file = m_dir.filePath("broken.mp3");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QByteArray junk(64 * 1024, '\0');
        for (int i = 0; i < junk.size(); ++i) {
            junk[i] = char((i * 7919) % 251);
        }
        f.write(junk);
        f.close();

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("WaveformBuilder :: error ::.*"));
        m_builder->start(file);
        QVERIFY(pollTimer()->isActive());
        // was: the timer polled the failed pipeline every 100 ms for good, and the
        // pipeline kept the file open
        QTRY_VERIFY_WITH_TIMEOUT(!pollTimer()->isActive(), 10000);
        QVERIFY(!m_builder->peaks().isCompleted());
        float pos = -1;
        int index = -1;
        m_builder->positionAndIndex(pos, index); // was: dividing by an unset length
        QVERIFY(pos >= 0 && pos <= 1);
    }

    void ignoresAMissingFile()
    {
        m_builder->start(m_dir.filePath("missing.wav"));
        QVERIFY(!pollTimer()->isActive());
    }
};

QTEST_MAIN(TestWaveformBuilder)
#include "testWaveformBuilder.moc"
