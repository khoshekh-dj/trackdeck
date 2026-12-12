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

#ifndef N_TRACK_CACHE_H
#define N_TRACK_CACHE_H

#include <QHash>
#include <QString>
#include <QTimer>

#include "trackAnalyzer.h"

// What TrackDeck has worked out about each file, in one place: loudness, dynamic range and
// clipping (the analysis), and the detected BPM and key. Records are keyed by file path and
// valid for the file's modification time. Each part carries the version of the code that made
// it, so changing one detector redoes only that part.
//
// An analysis with valid == false, or a BPM of 0, means "looked, found nothing" (silent, too
// long, no beat), so those aren't retried either.
//
// Changes are written to disk a moment after the last one (and at exit), not one by one.
class NTrackCache : public QObject
{
    Q_OBJECT

public:
    static NTrackCache *instance();

    // loudness, dynamic range, clipping
    bool lookupAnalysis(const QString &file, NTrackAnalysis *result = NULL);
    void insertAnalysis(const QString &file, const NTrackAnalysis &result);

    // detected tempo and key; key is a Camelot code ("8A"), empty if none was found
    bool lookupTempoKey(const QString &file, double *bpm = NULL, QString *key = NULL);
    void insertTempoKey(const QString &file, double bpm, const QString &key);

    // writes any pending changes now
    void flush();

    // text for the playlist columns; empty when there is no result
    static QString formatBpm(double bpm); // "122", "122.5"
    static QString formatLufs(const NTrackAnalysis &a);
    static QString formatDr(const NTrackAnalysis &a);
    static QString formatClipped(const NTrackAnalysis &a);

    // For tests: where the cache lives, and a fresh start. The old .analysis and .bpm files
    // next to it are imported if there is no cache yet.
    void setPathForTesting(const QString &path);

private:
    struct Record
    {
        qint64 modified = 0;
        bool hasAnalysis = false;
        NTrackAnalysis analysis;
        bool hasTempoKey = false;
        double bpm = 0;
        QString key;
    };

    NTrackCache();
    ~NTrackCache();
    void load();
    void importOldFiles();
    Record *current(const QString &file, bool create);
    void changed();

    bool m_loaded;
    bool m_dirty;
    QString m_path;
    QHash<QString, Record> m_records;
    QTimer m_saveTimer;
};

#endif
