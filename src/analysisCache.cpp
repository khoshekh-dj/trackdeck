/********************************************************************
**  TrackDeck, https://github.com/khoshekh-dj/trackdeck
**  Copyright (C) 2026 Khoshekh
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

#include "analysisCache.h"

#include "common.h"

#include <QDataStream>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <cmath>

// bump when the analysis changes enough that old results should be redone
static const quint32 CACHE_VERSION = 1;

NAnalysisCache *NAnalysisCache::instance()
{
    static NAnalysisCache cache;
    return &cache;
}

NAnalysisCache::NAnalysisCache()
{
    m_loaded = false;
    m_path = NCore::rcDir() + "/" + NCore::applicationBinaryName() + ".analysis";
}

static qint64 modifiedTime(const QString &file)
{
    return QFileInfo(file).lastModified().toMSecsSinceEpoch();
}

void NAnalysisCache::load()
{
    m_loaded = true;
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }
    QDataStream in(&f);
    quint32 version = 0;
    in >> version;
    if (version != CACHE_VERSION) {
        return;
    }
    qint32 count = 0;
    in >> count;
    for (int i = 0; i < count && in.status() == QDataStream::Ok; ++i) {
        QString file;
        Entry e;
        qint32 events = 0;
        in >> file >> e.modified >> e.result.valid >> e.result.durationSec >> e.result.lufs >>
            e.result.dr >> e.result.clippedPercent >> events >> e.result.clipTimeline;
        e.result.clipEvents = events;
        if (in.status() == QDataStream::Ok) {
            m_entries.insert(file, e);
        }
    }
}

void NAnalysisCache::save() const
{
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) {
        return;
    }
    QDataStream out(&f);
    out << CACHE_VERSION << (qint32)m_entries.size();
    for (auto it = m_entries.constBegin(); it != m_entries.constEnd(); ++it) {
        const NTrackAnalysis &r = it.value().result;
        out << it.key() << it.value().modified << r.valid << r.durationSec << r.lufs << r.dr
            << r.clippedPercent << (qint32)r.clipEvents << r.clipTimeline;
    }
    f.commit();
}

bool NAnalysisCache::lookup(const QString &file, NTrackAnalysis *result)
{
    if (!m_loaded) {
        load();
    }
    auto it = m_entries.constFind(file);
    if (it == m_entries.constEnd() || it.value().modified != modifiedTime(file)) {
        return false;
    }
    if (result) {
        *result = it.value().result;
    }
    return true;
}

void NAnalysisCache::insert(const QString &file, const NTrackAnalysis &result)
{
    if (!m_loaded) {
        load();
    }
    m_entries.insert(file, Entry{modifiedTime(file), result});
    save();
}

// "-9.8"
QString NAnalysisCache::formatLufs(const NTrackAnalysis &a)
{
    return a.valid ? QString::number(a.lufs, 'f', 1) : QString();
}

// "DR8": whole numbers, as the DR meter reports them
QString NAnalysisCache::formatDr(const NTrackAnalysis &a)
{
    return a.valid ? QString("DR%1").arg((int)std::lround(a.dr)) : QString();
}

// "No", or the share of samples that are clipped: "0.31%"
QString NAnalysisCache::formatClipped(const NTrackAnalysis &a)
{
    if (!a.valid) {
        return QString();
    }
    if (a.clipEvents == 0) {
        return QStringLiteral("No");
    }
    if (a.clippedPercent < 0.01) {
        return QStringLiteral("<0.01%");
    }
    return QString::number(a.clippedPercent, 'f', a.clippedPercent < 1 ? 2 : 1) + "%";
}
