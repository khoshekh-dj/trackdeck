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

#include "abstractWaveformBuilder.h"

#include <QCryptographicHash>
#include <QObject>
#include <QtCore>

#include "common.h"

// Each track's waveform is a file of its own in <name>-waveforms/, named after a hash of the
// track's path: magic, version, the track's modification time, then the compressed peaks. Bump
// CACHE_VERSION whenever the NWaveformPeaks serialization changes; other versions are ignored,
// and rebuilt as their tracks are played. 3: eight times the points (for the zoom), a byte each.
#define CACHE_MAGIC 0x4E50454B // "NPEK"
#define CACHE_VERSION 3
#define LEGACY_VERSION 2 // the old single file's, in the stream operators' format

NAbstractWaveformBuilder::NAbstractWaveformBuilder()
{
    m_cacheReady = false;
    m_oldIndex = 0;
    m_oldPos = 0;
    m_peaksCache.setMaxCost(30); // tracks kept in memory, about 0.5 MB each
}

NAbstractWaveformBuilder::~NAbstractWaveformBuilder() {}

void NAbstractWaveformBuilder::prepareCache()
{
    if (m_cacheReady) {
        return;
    }
    m_cacheReady = true;
    QString base = NCore::rcDir() + "/" + NCore::applicationBinaryName();
    m_cacheDir = base + "-waveforms";
    m_legacyFile = base + ".peaks";
    QDir().mkpath(m_cacheDir);
    if (QFileInfo::exists(m_legacyFile)) {
        importLegacyCache();
    }
}

// Older versions kept every waveform in one file that was read whole and rewritten after each
// track, and held only the last 100. Move those into the new layout once.
void NAbstractWaveformBuilder::importLegacyCache()
{
    QFile cache(m_legacyFile);
    if (!cache.open(QIODevice::ReadOnly)) {
        return;
    }
    QDataStream inFile(&cache);
    quint32 magic = 0;
    quint32 version = 0;
    QByteArray compressed;
    inFile >> magic >> version;
    bool ok = magic == CACHE_MAGIC && version == LEGACY_VERSION;
    if (ok) {
        inFile >> compressed;
    }
    cache.close();
    if (ok) {
        QByteArray buffer = qUncompress(compressed);
        QDataStream inBuffer(&buffer, QIODevice::ReadOnly);
        QList<QByteArray> hashes;
        QList<NWaveformPeaks> peaks;
        QHash<QByteArray, QString> dates;
        inBuffer >> hashes >> peaks >> dates;
        if (inBuffer.status() != QDataStream::Ok || hashes.count() != peaks.count()) {
            return; // keep the old file; nothing is lost, the waveforms are rebuilt as played
        }
        for (int i = 0; i < hashes.count(); ++i) {
            if (dates.contains(hashes.at(i)) &&
                !writeCacheFile(hashes.at(i), dates.value(hashes.at(i)), peaks.at(i))) {
                return;
            }
        }
    }
    QFile::remove(m_legacyFile); // imported, or in a format no version reads any more
}

// Hashed relative to the settings folder, so a portable install keeps its waveforms when its
// drive letter or mount point changes (as the single-file cache did).
QByteArray NAbstractWaveformBuilder::pathHash(const QString &file) const
{
    QDir dir(NCore::rcDir());
    QString path = dir.relativeFilePath(QFileInfo(file).absoluteFilePath());
    return QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1);
}

QString NAbstractWaveformBuilder::cacheFileFor(const QByteArray &hash) const
{
    return m_cacheDir + "/" + QString::fromLatin1(hash.toHex());
}

QString NAbstractWaveformBuilder::modifiedStamp(const QString &file)
{
    return QFileInfo(file).lastModified().toString(Qt::ISODate);
}

bool NAbstractWaveformBuilder::writeCacheFile(const QByteArray &hash, const QString &modified,
                                              const NWaveformPeaks &peaks) const
{
    QByteArray buffer;
    {
        QDataStream out(&buffer, QIODevice::WriteOnly);
        peaks.writeCompact(out);
    }
    QSaveFile f(cacheFileFor(hash)); // written whole or not at all
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
    QDataStream out(&f);
    out << (quint32)CACHE_MAGIC << (quint32)CACHE_VERSION << modified << qCompress(buffer);
    return f.commit();
}

bool NAbstractWaveformBuilder::peaksFindFromCache(const QString &file)
{
    prepareCache();
    QByteArray hash = pathHash(file);
    QString modified = modifiedStamp(file);

    if (CachedPeaks *cached = m_peaksCache.object(hash)) {
        if (cached->modified == modified) {
            m_peaks = cached->peaks;
            return true;
        }
        m_peaksCache.remove(hash);
    }

    QFile f(cacheFileFor(hash));
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    QDataStream in(&f);
    quint32 magic = 0, version = 0;
    QString stored;
    QByteArray compressed;
    in >> magic >> version;
    if (magic != CACHE_MAGIC || version != CACHE_VERSION) {
        return false;
    }
    in >> stored >> compressed;
    if (in.status() != QDataStream::Ok || stored != modified) {
        return false; // the track has changed since (or the file is damaged): rebuild
    }
    QByteArray buffer = qUncompress(compressed);
    QDataStream inBuffer(&buffer, QIODevice::ReadOnly);
    CachedPeaks *cached = new CachedPeaks;
    if (!cached->peaks.readCompact(inBuffer)) {
        delete cached;
        return false;
    }
    cached->modified = modified;
    m_peaks = cached->peaks;
    m_peaksCache.insert(hash, cached);
    return true;
}

void NAbstractWaveformBuilder::peaksAppendToCache(const QString &file)
{
    if (!m_peaks.isCompleted()) {
        return;
    }
    prepareCache();
    QByteArray hash = pathHash(file);
    QString modified = modifiedStamp(file);
    writeCacheFile(hash, modified, m_peaks);
    m_peaksCache.insert(hash, new CachedPeaks{modified, m_peaks});
}

void NAbstractWaveformBuilder::reset()
{
    m_peaks.reset();
    m_oldIndex = 0;
    m_oldPos = 0.0;
}

void NAbstractWaveformBuilder::positionAndIndex(float &pos, int &index)
{
    if (m_peaks.isCompleted()) {
        pos = 1.0;
        index = m_peaks.size();
        return;
    }

    float newPos = position();
    if (newPos != m_oldPos) {
        m_oldIndex = m_peaks.size();
        m_oldPos = newPos;
    }

    pos = m_oldPos;
    index = m_oldIndex;
}
