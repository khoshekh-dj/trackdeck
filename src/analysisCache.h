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

#ifndef N_ANALYSIS_CACHE_H
#define N_ANALYSIS_CACHE_H

#include <QHash>
#include <QString>

#include "trackAnalyzer.h"

// Loudness, dynamic range and clipping per file, checked against the file's modification
// time, so each track is analysed once. An entry with valid == false means "analysed, no
// result" (too long, silent), so those aren't retried either.
class NAnalysisCache
{
public:
    static NAnalysisCache *instance();

    // true if the file has been analysed; *result is filled in if given
    bool lookup(const QString &file, NTrackAnalysis *result);
    void insert(const QString &file, const NTrackAnalysis &result);

    // text for the playlist columns; empty when there is no result
    static QString formatLufs(const NTrackAnalysis &a);
    static QString formatDr(const NTrackAnalysis &a);
    static QString formatClipped(const NTrackAnalysis &a);

private:
    struct Entry
    {
        qint64 modified;
        NTrackAnalysis result;
    };

    NAnalysisCache();
    void load();
    void save() const;

    bool m_loaded;
    QString m_path;
    QHash<QString, Entry> m_entries;
};

#endif
