/********************************************************************
**  TrackDeck, https://github.com/khoshekh-dj/trackdeck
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

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include "playlistStorage.h"

class PlaylistStorageTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    QString touch(const QString &name)
    {
        QString path = m_dir.filePath(name);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        f.open(QFile::WriteOnly);
        f.write("x");
        return path;
    }

    static QList<NPlaylistDataItem> items(const QStringList &paths)
    {
        QList<NPlaylistDataItem> list;
        for (const QString &path : paths) {
            list << NPlaylistDataItem(path);
        }
        return list;
    }

    static QStringList paths(const QList<NPlaylistDataItem> &list)
    {
        QStringList out;
        for (const NPlaylistDataItem &item : list) {
            out << item.path;
        }
        return out;
    }

private slots:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void addsNewTracks()
    {
        QString a = touch("a.mp3"), b = touch("b.mp3");
        QList<NPlaylistDataItem> list = items({a});
        QCOMPARE(NPlaylistStorage::appendNew(list, items({b})), 0);
        QCOMPARE(paths(list), QStringList({a, b}));
    }

    void skipsTrackAlreadyInPlaylist()
    {
        QString a = touch("a.mp3"), b = touch("b.mp3");
        QList<NPlaylistDataItem> list = items({a, b});
        QCOMPARE(NPlaylistStorage::appendNew(list, items({a})), 1);
        QCOMPARE(paths(list), QStringList({a, b}));
    }

    void skipsRepeatsWithinTheSelection()
    {
        QString a = touch("a.mp3"), b = touch("b.mp3");
        QList<NPlaylistDataItem> list;
        QCOMPARE(NPlaylistStorage::appendNew(list, items({a, b, a})), 1);
        QCOMPARE(paths(list), QStringList({a, b}));
    }

    void mixedSelectionAddsOnlyTheNewOnes()
    {
        QString a = touch("a.mp3"), b = touch("b.mp3"), c = touch("c.mp3");
        QList<NPlaylistDataItem> list = items({a});
        QCOMPARE(NPlaylistStorage::appendNew(list, items({a, b, c})), 1);
        QCOMPARE(paths(list), QStringList({a, b, c}));
    }

    void sameFileSpelledDifferently()
    {
        QString a = touch("sub/a.mp3");
        QString dotdot = m_dir.filePath("sub/../sub/a.mp3");
        QString link = m_dir.filePath("link.mp3");
        QVERIFY(QFile::link(a, link));

        QList<NPlaylistDataItem> list = items({a});
        QCOMPARE(NPlaylistStorage::appendNew(list, items({dotdot, link})), 2);
        QCOMPARE(list.size(), 1);
    }

    void missingFilesCompareByCleanedPath()
    {
        QString gone = m_dir.filePath("not-there.mp3");
        QList<NPlaylistDataItem> list = items({gone});
        QCOMPARE(NPlaylistStorage::appendNew(list, items({m_dir.filePath("x/../not-there.mp3")})), 1);
        QCOMPARE(list.size(), 1);
    }

    void differentFilesWithTheSameNameAreKept()
    {
        QString a = touch("one/track.mp3"), b = touch("two/track.mp3");
        QList<NPlaylistDataItem> list = items({a});
        QCOMPARE(NPlaylistStorage::appendNew(list, items({b})), 0);
        QCOMPARE(list.size(), 2);
    }

    void survivesRoundTripThroughM3u()
    {
        QString a = touch("a.mp3"), b = touch("b.mp3");
        QString file = m_dir.filePath("list.m3u8");
        QList<NPlaylistDataItem> list = items({a});
        NPlaylistStorage::writeM3u(file, list, N::ExtM3u);

        QList<NPlaylistDataItem> saved = NPlaylistStorage::readM3u(file);
        QCOMPARE(NPlaylistStorage::appendNew(saved, items({a, b})), 1);
        NPlaylistStorage::writeM3u(file, saved, N::ExtM3u);
        QCOMPARE(NPlaylistStorage::readM3u(file).size(), 2);
    }
};

QTEST_GUILESS_MAIN(PlaylistStorageTest)
#include "testPlaylistStorage.moc"
