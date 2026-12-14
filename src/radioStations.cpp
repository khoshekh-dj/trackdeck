/********************************************************************
**  TrackDeck, a Nulloy fork
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.
**
*********************************************************************/

#include "radioStations.h"

#include <QStringList>

#include "common.h"
#include "settings.h"

static QString _clean(const QString &text)
{
    QString s = text;
    s.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ');
    return s.trimmed();
}

static void _save(const QList<NRadioStations::Station> &stations)
{
    QStringList entries;
    for (const NRadioStations::Station &s : stations) {
        entries << s.url + "\t" + _clean(s.name) + "\t" + (s.named ? "1" : "0");
    }
    NSettings::instance()->setValue("RadioStations", entries);
}

QList<NRadioStations::Station> NRadioStations::list()
{
    QList<Station> stations;
    for (const QString &entry : NSettings::instance()->value("RadioStations").toStringList()) {
        QStringList parts = entry.split('\t');
        Station s;
        s.url = parts.value(0).trimmed();
        if (!NCore::isStream(s.url)) {
            continue;
        }
        s.name = parts.value(1).trimmed();
        if (s.name.isEmpty()) {
            s.name = NCore::streamPlaceholder(s.url);
        }
        s.named = parts.value(2) == "1";
        stations << s;
    }
    return stations;
}

NRadioStations::Station NRadioStations::find(const QString &url)
{
    for (const Station &s : list()) {
        if (s.url == url) {
            return s;
        }
    }
    return Station();
}

void NRadioStations::remember(const QString &url, const QString &name, bool named)
{
    if (!NCore::isStream(url)) {
        return;
    }
    QList<Station> stations = list();
    Station station;
    station.url = url;
    for (int i = 0; i < stations.size(); ++i) {
        if (stations.at(i).url == url) {
            station = stations.takeAt(i);
            break;
        }
    }
    QString clean = _clean(name);
    if (named && !clean.isEmpty()) {
        station.name = clean;
        station.named = true;
    } else if (!station.named && !clean.isEmpty() &&
               (station.name.isEmpty() || station.name == NCore::streamPlaceholder(url))) {
        station.name = clean;
    }
    if (station.name.isEmpty()) {
        station.name = NCore::streamPlaceholder(url);
    }
    stations.prepend(station);
    while (stations.size() > Max) {
        stations.removeLast();
    }
    _save(stations);
}

void NRadioStations::stationNamed(const QString &url, const QString &name)
{
    QString clean = _clean(name);
    if (clean.isEmpty()) {
        return;
    }
    QList<Station> stations = list();
    for (Station &s : stations) {
        if (s.url == url && !s.named && s.name != clean) {
            s.name = clean;
            _save(stations);
            return;
        }
    }
}

void NRadioStations::rename(const QString &url, const QString &name)
{
    QList<Station> stations = list();
    for (Station &s : stations) {
        if (s.url == url) {
            QString clean = _clean(name);
            s.named = !clean.isEmpty();
            s.name = clean.isEmpty() ? NCore::streamPlaceholder(url) : clean;
            _save(stations);
            return;
        }
    }
}

void NRadioStations::remove(const QString &url)
{
    QList<Station> stations = list();
    for (int i = 0; i < stations.size(); ++i) {
        if (stations.at(i).url == url) {
            stations.removeAt(i);
            _save(stations);
            return;
        }
    }
}
