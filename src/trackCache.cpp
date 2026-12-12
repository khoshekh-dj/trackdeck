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

#include "trackCache.h"

#include "common.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <cmath>

static const quint32 MAGIC = 0x5444544B; // "TDTK"
static const quint32 FILE_VERSION = 1;
// bump when the code that makes a part changes enough that old results should be redone
static const quint32 ANALYSIS_VERSION = 1;
static const quint32 TEMPO_KEY_VERSION = 2; // 2: onset-envelope tempo check, and the key

NTrackCache *NTrackCache::instance()
{
    static NTrackCache cache;
    return &cache;
}

NTrackCache::NTrackCache() : m_loaded(false), m_dirty(false)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(2000);
    connect(&m_saveTimer, &QTimer::timeout, this, &NTrackCache::flush);
    if (QCoreApplication::instance()) {
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this,
                &NTrackCache::flush);
    }
}

NTrackCache::~NTrackCache()
{
    flush();
}

void NTrackCache::setPathForTesting(const QString &path)
{
    flush();
    m_path = path;
    m_records.clear();
    m_loaded = false;
    m_dirty = false;
}

static qint64 modifiedTime(const QString &file)
{
    return QFileInfo(file).lastModified().toMSecsSinceEpoch();
}

static void writeAnalysis(QDataStream &out, const NTrackAnalysis &r)
{
    out << r.valid << r.durationSec << r.lufs << r.dr << r.clippedPercent << (qint32)r.clipEvents
        << r.clipTimeline;
}

static void readAnalysis(QDataStream &in, NTrackAnalysis &r)
{
    qint32 events = 0;
    in >> r.valid >> r.durationSec >> r.lufs >> r.dr >> r.clippedPercent >> events >>
        r.clipTimeline;
    r.clipEvents = events;
}

void NTrackCache::load()
{
    m_loaded = true;
    if (m_path.isEmpty()) { // not looked up until needed, so tests can set their own
        m_path = NCore::rcDir() + "/" + NCore::applicationBinaryName() + ".tracks";
    }
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly)) {
        importOldFiles();
        return;
    }
    QDataStream in(&f);
    quint32 magic = 0, version = 0;
    in >> magic >> version;
    if (magic != MAGIC || version != FILE_VERSION) {
        return;
    }
    qint32 count = 0;
    in >> count;
    for (int i = 0; i < count && in.status() == QDataStream::Ok; ++i) {
        QString file;
        Record r;
        quint8 parts = 0;
        in >> file >> r.modified >> parts;
        if (parts & 1) {
            quint32 v = 0;
            NTrackAnalysis a;
            in >> v;
            readAnalysis(in, a);
            if (v == ANALYSIS_VERSION) {
                r.hasAnalysis = true;
                r.analysis = a;
            }
        }
        if (parts & 2) {
            quint32 v = 0;
            double bpm = 0;
            QString key;
            in >> v >> bpm >> key;
            if (v == TEMPO_KEY_VERSION) {
                r.hasTempoKey = true;
                r.bpm = bpm;
                r.key = key;
            }
        }
        if (in.status() == QDataStream::Ok && (r.hasAnalysis || r.hasTempoKey)) {
            m_records.insert(file, r);
        }
    }
}

// The two caches this one replaces: <name>.analysis (version 1) and <name>.bpm (version 2 has
// the key). Their results are kept, so nothing is measured twice.
void NTrackCache::importOldFiles()
{
    QString base = m_path;
    base.chop(QString(".tracks").size());
    {
        QFile f(base + ".analysis");
        if (f.open(QIODevice::ReadOnly)) {
            QDataStream in(&f);
            quint32 version = 0;
            qint32 count = 0;
            in >> version >> count;
            for (int i = 0; version == 1 && i < count && in.status() == QDataStream::Ok; ++i) {
                QString file;
                qint64 modified = 0;
                NTrackAnalysis a;
                in >> file >> modified;
                readAnalysis(in, a);
                if (in.status() == QDataStream::Ok) {
                    Record &r = m_records[file];
                    r.modified = modified;
                    r.hasAnalysis = true;
                    r.analysis = a;
                }
            }
        }
    }
    {
        QFile f(base + ".bpm");
        if (f.open(QIODevice::ReadOnly)) {
            QDataStream in(&f);
            quint32 version = 0;
            qint32 count = 0;
            in >> version >> count;
            for (int i = 0; version == 2 && i < count && in.status() == QDataStream::Ok; ++i) {
                QString file, key;
                qint64 modified = 0;
                double bpm = 0;
                in >> file >> modified >> bpm >> key;
                if (in.status() != QDataStream::Ok) {
                    break;
                }
                Record &r = m_records[file];
                if (r.modified != 0 && r.modified != modified) {
                    r = Record(); // the two files saw different versions of the file
                }
                r.modified = modified;
                r.hasTempoKey = true;
                r.bpm = bpm;
                r.key = key;
            }
        }
    }
    if (!m_records.isEmpty()) {
        m_dirty = true;
        flush();
    }
}

void NTrackCache::flush()
{
    m_saveTimer.stop();
    if (!m_dirty) {
        return;
    }
    if (m_path.isEmpty()) {
        return;
    }
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) {
        return;
    }
    QDataStream out(&f);
    out << MAGIC << FILE_VERSION << (qint32)m_records.size();
    for (auto it = m_records.constBegin(); it != m_records.constEnd(); ++it) {
        const Record &r = it.value();
        quint8 parts = (r.hasAnalysis ? 1 : 0) | (r.hasTempoKey ? 2 : 0);
        out << it.key() << r.modified << parts;
        if (r.hasAnalysis) {
            out << ANALYSIS_VERSION;
            writeAnalysis(out, r.analysis);
        }
        if (r.hasTempoKey) {
            out << TEMPO_KEY_VERSION << r.bpm << r.key;
        }
    }
    if (f.commit()) {
        m_dirty = false;
    }
}

void NTrackCache::changed()
{
    m_dirty = true;
    m_saveTimer.start();
}

// The record for a file if it is still valid for the file's modification time. A record for
// an older version of the file is dropped (and, with create, replaced by an empty one).
NTrackCache::Record *NTrackCache::current(const QString &file, bool create)
{
    if (!m_loaded) {
        load();
    }
    qint64 modified = modifiedTime(file);
    auto it = m_records.find(file);
    if (it != m_records.end() && it->modified == modified) {
        return &it.value();
    }
    if (it != m_records.end()) {
        m_records.erase(it);
        changed();
    }
    if (!create) {
        return NULL;
    }
    Record &r = m_records[file];
    r.modified = modified;
    return &r;
}

bool NTrackCache::lookupAnalysis(const QString &file, NTrackAnalysis *result)
{
    Record *r = current(file, false);
    if (!r || !r->hasAnalysis) {
        return false;
    }
    if (result) {
        *result = r->analysis;
    }
    return true;
}

void NTrackCache::insertAnalysis(const QString &file, const NTrackAnalysis &result)
{
    Record *r = current(file, true);
    r->hasAnalysis = true;
    r->analysis = result;
    changed();
}

bool NTrackCache::lookupTempoKey(const QString &file, double *bpm, QString *key)
{
    Record *r = current(file, false);
    if (!r || !r->hasTempoKey) {
        return false;
    }
    if (bpm) {
        *bpm = r->bpm;
    }
    if (key) {
        *key = r->key;
    }
    return true;
}

void NTrackCache::insertTempoKey(const QString &file, double bpm, const QString &key)
{
    Record *r = current(file, true);
    r->hasTempoKey = true;
    r->bpm = bpm;
    r->key = key;
    changed();
}

// "122", "122.5": whole numbers without decimals
QString NTrackCache::formatBpm(double bpm)
{
    if (bpm <= 0) {
        return QString();
    }
    double rounded = std::round(bpm * 10) / 10;
    if (std::fabs(rounded - std::round(rounded)) < 0.05) {
        return QString::number((int)std::round(rounded));
    }
    return QString::number(rounded, 'f', 1);
}

// "-9.8"
QString NTrackCache::formatLufs(const NTrackAnalysis &a)
{
    return a.valid ? QString::number(a.lufs, 'f', 1) : QString();
}

// "DR8": whole numbers, as the DR meter reports them
QString NTrackCache::formatDr(const NTrackAnalysis &a)
{
    return a.valid ? QString("DR%1").arg((int)std::lround(a.dr)) : QString();
}

// "No", or the share of samples that are clipped: "0.31%"
QString NTrackCache::formatClipped(const NTrackAnalysis &a)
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
