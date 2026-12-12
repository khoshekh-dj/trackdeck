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

#ifndef N_ABSTRACT_WAVEFORM_BUILDER_H
#define N_ABSTRACT_WAVEFORM_BUILDER_H

#include <QCache>
#include <QString>

#include "waveformPeaks.h"

class NAbstractWaveformBuilder
{
private:
    int m_oldIndex;
    float m_oldPos;
    bool m_cacheReady;
    QString m_cacheDir;    // one small file per track
    QString m_legacyFile;  // the single file older versions kept every waveform in

    void prepareCache();
    void importLegacyCache();
    QByteArray pathHash(const QString &file) const;
    QString cacheFileFor(const QByteArray &hash) const;
    static QString modifiedStamp(const QString &file);
    bool writeCacheFile(const QByteArray &hash, const QString &modified,
                        const NWaveformPeaks &peaks) const;

protected:
    NWaveformPeaks m_peaks;
    struct CachedPeaks
    {
        QString modified; // the track's modification time when the waveform was made
        NWaveformPeaks peaks;
    };
    // the most recently used waveforms, in memory (about 80 KB each); the rest are on disk
    QCache<QByteArray, CachedPeaks> m_peaksCache;

    virtual void reset();
    virtual qreal position() const = 0;
    bool peaksFindFromCache(const QString &file);
    void peaksAppendToCache(const QString &file);

public:
    NAbstractWaveformBuilder();
    ~NAbstractWaveformBuilder();

    const NWaveformPeaks &peaks() const { return m_peaks; }
    void positionAndIndex(float &pos, int &index);
};

#endif
