/********************************************************************
**  TrackDeck, a Nulloy fork
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.
**
*********************************************************************/

// Move To Trash, with the real dialogs: a timer answers each one as it opens.

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include "settings.h"
#include "trash.h"

// NSettings stand-in: values in memory, nothing written to the real settings
static QVariantMap g_settings;
NSettings *NSettings::m_instance = NULL;
NSettings::NSettings(QObject *parent)
    : QSettings(QDir::temp().filePath("testTrash-unused.ini"), QSettings::IniFormat, parent)
{
}
NSettings::~NSettings() {}
NSettings *NSettings::instance()
{
    if (!m_instance) {
        m_instance = new NSettings();
    }
    return m_instance;
}
QVariant NSettings::value(const QString &key, const QVariant &defaultValue) const
{
    return g_settings.value(key, defaultValue);
}
void NSettings::setValue(const QString &key, const QVariant &value)
{
    g_settings[key] = value;
}
void NSettings::remove(const QString &key)
{
    g_settings.remove(key);
}

// Answers the message boxes as they open: each answer is the button to press and
// whether to tick the box's checkbox first. Records each box's text.
class DialogAnswerer : public QObject
{
public:
    struct Answer
    {
        QMessageBox::StandardButton button;
        bool tick;
    };
    QList<Answer> answers;
    QStringList seen;

    DialogAnswerer()
    {
        connect(&m_timer, &QTimer::timeout, this, &DialogAnswerer::poll);
        m_timer.start(10);
    }

private:
    QTimer m_timer;

    void poll()
    {
        QMessageBox *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        // a new box can reuse an old one's address, so mark each box instead
        if (!box || box->property("answered").toBool()) {
            return;
        }
        box->setProperty("answered", true);
        seen << box->text();
        Answer a = answers.isEmpty() ? Answer{QMessageBox::Cancel, false} : answers.takeFirst();
        if (a.tick && box->checkBox()) {
            box->checkBox()->setChecked(true);
        }
        box->button(a.button)->click();
    }
};

class TestTrash : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QStringList makeFiles(int n)
    {
        static int counter = 0;
        QStringList files;
        for (int i = 0; i < n; ++i) {
            QString name = QString("testTrash-%1-%2.mp3")
                               .arg(QCoreApplication::applicationPid())
                               .arg(++counter);
            QString path = m_dir.filePath(name);
            QFile f(path);
            f.open(QIODevice::WriteOnly);
            f.write("not audio");
            files << path;
        }
        return files;
    }


private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        // Linux has no system Trash here: the custom command moves files into a folder
        QDir(m_dir.path()).mkpath("trash");
        g_settings["CustomTrash"] = true;
        g_settings["CustomTrashCommand"] = QString("mv '%p' '%1/'").arg(m_dir.filePath("trash"));
    }

    void init() { g_settings["DisplayMoveToTrashConfirmDialog"] = true; }

    void cleanupTestCase()
    {
#ifdef Q_OS_MAC
        // take our test files back out of the user's Trash
        QDir trash(QDir::home().filePath(".Trash"));
        QString ours = QString("testTrash-%1-*").arg(QCoreApplication::applicationPid());
        foreach (const QString &name, trash.entryList(QStringList() << ours, QDir::Files)) {
            QFile::remove(trash.filePath(name));
        }
#endif
    }

    void cancelKeepsEverything()
    {
        QStringList files = makeFiles(3);
        DialogAnswerer answerer;
        answerer.answers << DialogAnswerer::Answer{QMessageBox::Cancel, false};
        QStringList gone = NTrash::moveToTrash(files);
        QVERIFY(gone.isEmpty()); // was: every file, so all left the playlist
        QCOMPARE(answerer.seen.size(), 1);
        foreach (const QString &file, files) {
            QVERIFY(QFile::exists(file));
        }
    }

    void oneQuestionForTheWholeSelection()
    {
        QStringList files = makeFiles(3);
        DialogAnswerer answerer;
        answerer.answers << DialogAnswerer::Answer{QMessageBox::Yes, false};
        QStringList gone = NTrash::moveToTrash(files);
        QCOMPARE(gone, files); // was: an empty list, so trashed files stayed in the playlist
        QCOMPARE(answerer.seen.size(), 1); // was: one dialog per file
        QVERIFY(answerer.seen.first().contains("3 files"));
        foreach (const QString &file, files) {
            QVERIFY(!QFile::exists(file));
        }
    }

    void longSelectionsAreShortened()
    {
        QStringList files = makeFiles(12);
        DialogAnswerer answerer;
        answerer.answers << DialogAnswerer::Answer{QMessageBox::Cancel, false};
        NTrash::moveToTrash(files);
        QCOMPARE(answerer.seen.size(), 1);
        QVERIFY(answerer.seen.first().contains("and 4 more"));
        QVERIFY(!answerer.seen.first().contains(QFileInfo(files.last()).fileName()));
    }

    void dontAskAgainTurnsTheQuestionOff()
    {
        QStringList files = makeFiles(1);
        DialogAnswerer answerer;
        answerer.answers << DialogAnswerer::Answer{QMessageBox::Yes, true};
        QStringList gone = NTrash::moveToTrash(files);
        QCOMPARE(gone, files);
        QCOMPARE(g_settings.value("DisplayMoveToTrashConfirmDialog").toBool(), false);

        // and the next time there's no question
        QStringList more = makeFiles(2);
        gone = NTrash::moveToTrash(more);
        QCOMPARE(gone, more);
        QCOMPARE(answerer.seen.size(), 1);
    }

    void cloudFilesAreWarnedAboutEvenWithTheQuestionOff()
    {
#if defined(Q_OS_MAC)
        QString cloudFile = QDir::home().filePath(
            "Library/Mobile Documents/com~apple~CloudDocs/testTrash-does-not-exist.mp3");
        QString service = "iCloud Drive";
#elif defined(Q_OS_WIN)
        qputenv("OneDrive", m_dir.filePath("OneDrive").toLocal8Bit());
        QString cloudFile = m_dir.filePath("OneDrive/testTrash-does-not-exist.mp3");
        QString service = "OneDrive";
#else
        QSKIP("no cloud folder detection on Linux");
#endif
#if defined(Q_OS_MAC) || defined(Q_OS_WIN)
        g_settings["DisplayMoveToTrashConfirmDialog"] = false;
        DialogAnswerer answerer;
        answerer.answers << DialogAnswerer::Answer{QMessageBox::Cancel, false};
        QStringList gone = NTrash::moveToTrash(QStringList() << cloudFile);
        QVERIFY(gone.isEmpty());
        QCOMPARE(answerer.seen.size(), 1);
        QVERIFY(answerer.seen.first().contains(service));
        QVERIFY(answerer.seen.first().contains("all your devices"));
#endif
    }

    void aFileThatCantBeTrashedIsNotReportedGone()
    {
        QStringList files = makeFiles(1);
        QString missing = m_dir.filePath("testTrash-missing.mp3");
        g_settings["DisplayMoveToTrashConfirmDialog"] = false;
        DialogAnswerer answerer;
        // the error box for the missing file: don't delete permanently, stop there
        answerer.answers << DialogAnswerer::Answer{QMessageBox::Cancel, false};
        QStringList gone = NTrash::moveToTrash(QStringList() << files << missing);
        QCOMPARE(gone, files);
        QCOMPARE(answerer.seen.size(), 1);
        QVERIFY(answerer.seen.first().contains("testTrash-missing.mp3"));
    }
};

QTEST_MAIN(TestTrash)
#include "testTrash.moc"
