/********************************************************************
**  Nulloy Music Player, http://nulloy.com
**  Copyright (C) 2010-2024 Sergey Vlasov <sergey@vlasov.me>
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

#include "playlistStorage.h"

#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QRegExp>
#include <QSet>
#include <QStringList>
#include <QTextStream>

#include "common.h"

/*
 *  Prefixed data order:
 *  #NULLOY:failed,playbackCount,playbackPosition,titleFormat
 *  #EXTINF:durationSeconds,playlistTitle
 */

QList<NPlaylistDataItem> NPlaylistStorage::readM3u(const QString &file)
{
    QList<NPlaylistDataItem> dataItemsList;
    QString nulloyPrefix = "#NULLOY:";
    QString extinfPrefix = "#EXTINF:";

    QString line;
    QFile playlist(file);
    if (!playlist.exists() || !playlist.open(QFile::ReadOnly)) {
        return dataItemsList;
    }

    QFileInfo playlistInfo(file);
    NPlaylistDataItem dataItem;
    QTextStream in(&playlist);
    in.setCodec("UTF-8");
    while (!in.atEnd()) {
        line = in.readLine();
        if (line.trimmed().isEmpty()) {
            continue;
        }
        if (line.startsWith("#")) {
            if (line.startsWith(nulloyPrefix)) {
                line.remove(0, nulloyPrefix.size());

                QStringList split = line.split(",");
                if (split.count() < 3) {
                    continue;
                }

                dataItem.failed = split.at(0).toInt();
                dataItem.playbackCount = split.at(1).toInt();
                dataItem.playbackPosition = split.at(2).toFloat();

                if (split.count() == 4) {
                    dataItem.titleFormat = split.at(3);
                }

            } else if (line.startsWith(extinfPrefix)) {
                line.remove(0, extinfPrefix.size());

                // "duration,title": the title may have commas of its own
                int comma = line.indexOf(',');
                if (comma < 0) {
                    continue;
                }
                // the duration can be followed by attributes (tvg-logo="..." and the like)
                dataItem.duration = line.left(comma).section(' ', 0, 0).toInt();
                dataItem.title = line.mid(comma + 1).trimmed();
            }
        } else if (NCore::isStream(line.trimmed())) { // online radio
            dataItem.path = line.trimmed();
            dataItem.duration = 0;
            if (dataItem.title.isEmpty()) {
                dataItem.title = NCore::streamPlaceholder(dataItem.path);
            }
            dataItemsList << dataItem;
            dataItem = NPlaylistDataItem();
        } else {
            QFileInfo fileInfo(line);
            if (fileInfo.isAbsolute()) {
                dataItem.path = line;
            } else {
                dataItem.path = playlistInfo.absolutePath() + "/" + line;
                fileInfo = QFileInfo(dataItem.path);
            }

            if (!fileInfo.exists()) {
                dataItem.failed = 1;
                dataItem.path = line;
            }

            if (dataItem.title.isEmpty()) {
                dataItem.title = line;
            }

            dataItemsList << dataItem;
            dataItem = NPlaylistDataItem();
        }
    }

    playlist.close();
    return dataItemsList;
}

void NPlaylistStorage::writeM3u(const QString &file, QList<NPlaylistDataItem> items,
                                N::M3uExtention ext)
{
    QFile playlist(file);
    if (!playlist.open(QFile::WriteOnly | QFile::Truncate)) {
        return;
    }

    QString playlistPath = QFileInfo(file).absolutePath();

    QTextStream out(&playlist);
    out.setCodec("UTF-8");
    if (ext >= N::ExtM3u) {
        out << "#EXTM3U\n";
    }

    for (int i = 0; i < items.count(); ++i) {
        bool stream = NCore::isStream(items.at(i).path);
        bool failed = items.at(i).failed || (!stream && !QFileInfo(items.at(i).path).exists());
        if (ext == N::NulloyM3u) {
            out << "#NULLOY:" << failed << "," << items.at(i).playbackCount << ","
                << items.at(i).playbackPosition << "," << items.at(i).titleFormat << "\n";
        }

        if (ext >= N::ExtM3u) {
            // a stream has no length: -1, as other players write it
            out << "#EXTINF:" << (stream ? -1 : items.at(i).duration) << "," << items.at(i).title
                << "\n";
        }

        if (!stream && QFileInfo(items.at(i).path).exists()) {
            if (playlistPath == QFileInfo(items.at(i).path).absolutePath()) { // same directory
                out << QFileInfo(items.at(i).path).fileName() << "\n";
            } else {
                out << QFileInfo(items.at(i).path).absoluteFilePath() << "\n";
            }
        } else { // keep as is
            out << items.at(i).path << "\n";
        }
    }

    playlist.close();
}

int NPlaylistStorage::appendNew(QList<NPlaylistDataItem> &items, const QList<NPlaylistDataItem> &add)
{
    // the same file can be spelled differently (symlinks, "..", relative M3U entries)
    auto key = [](const QString &path) {
        if (NCore::isStream(path)) {
            return path; // an address, not a file
        }
        QString canonical = QFileInfo(path).canonicalFilePath(); // empty if the file is missing
        return canonical.isEmpty() ? QDir::cleanPath(path) : canonical;
    };

    QSet<QString> have;
    for (const NPlaylistDataItem &item : items) {
        have.insert(key(item.path));
    }

    int skipped = 0;
    for (const NPlaylistDataItem &item : add) {
        if (have.contains(key(item.path))) {
            ++skipped;
        } else {
            have.insert(key(item.path));
            items << item;
        }
    }
    return skipped;
}

QList<NPlaylistDataItem> NPlaylistStorage::parseStationList(const QByteArray &data)
{
    QList<NPlaylistDataItem> items;
    QString text = QString::fromUtf8(data);
    if (text.contains("[playlist]", Qt::CaseInsensitive)) {
        // .pls: File1=..., Title1=...
        QMap<int, QString> files, titles;
        for (const QString &raw : text.split(QRegExp("[\r\n]+"), Qt::SkipEmptyParts)) {
            QString line = raw.trimmed();
            QRegExp entry("^(File|Title)(\\d+)=(.*)$", Qt::CaseInsensitive);
            if (!entry.exactMatch(line)) {
                continue;
            }
            int n = entry.cap(2).toInt();
            if (entry.cap(1).compare("file", Qt::CaseInsensitive) == 0) {
                files[n] = entry.cap(3).trimmed();
            } else {
                titles[n] = entry.cap(3).trimmed();
            }
        }
        for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
            if (!NCore::isStream(it.value())) {
                continue;
            }
            NPlaylistDataItem item(it.value());
            item.duration = 0;
            item.title = titles.value(it.key());
            if (item.title.isEmpty()) {
                item.title = NCore::streamPlaceholder(item.path);
            }
            items << item;
        }
        return items;
    }

    // .m3u: one address per line, maybe with #EXTINF titles
    QString title;
    for (const QString &raw : text.split(QRegExp("[\r\n]+"), Qt::SkipEmptyParts)) {
        QString line = raw.trimmed();
        if (line.startsWith("#EXTINF:", Qt::CaseInsensitive)) {
            int comma = line.indexOf(',');
            title = comma < 0 ? QString() : line.mid(comma + 1).trimmed();
            continue;
        }
        if (line.startsWith("#")) {
            continue;
        }
        if (NCore::isStream(line)) {
            NPlaylistDataItem item(line);
            item.duration = 0;
            item.title = title.isEmpty() ? NCore::streamPlaceholder(line) : title;
            items << item;
        }
        title.clear();
    }
    return items;
}

QList<NPlaylistDataItem> NPlaylistStorage::readPls(const QString &file)
{
    QFile pls(file);
    if (!pls.open(QFile::ReadOnly)) {
        return QList<NPlaylistDataItem>();
    }
    return parseStationList(pls.readAll());
}
