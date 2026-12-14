/********************************************************************
**  TrackDeck, a Nulloy fork
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.
**
*********************************************************************/

#ifndef N_RADIO_STATIONS_H
#define N_RADIO_STATIONS_H

#include <QList>
#include <QString>

// The online radio stations listened to, most recent first, kept in the settings
// ("RadioStations": one "address<TAB>name<TAB>named" entry each), for the Radio Stations menu.
namespace NRadioStations
{
    struct Station
    {
        QString url;
        QString name;
        bool named = false; // named by the user: the station's own name doesn't replace it
    };

    const int Max = 30;

    QList<Station> list();
    Station find(const QString &url); // an empty url if it isn't kept
    // a station was listened to: it goes to the top. A name given by the user is kept as it
    // is; otherwise the name is used only while the station has no name of its own yet.
    void remember(const QString &url, const QString &name, bool named);
    // the name the station gives itself, for a station the user hasn't named
    void stationNamed(const QString &url, const QString &name);
    void rename(const QString &url, const QString &name);
    void remove(const QString &url);
} // namespace NRadioStations

#endif
