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

#include "xcb.h"
#include <QByteArray>
#include <QDebug>
#include <xcb/xcb.h>

// Each step can fail: no X server (a Wayland session without XWayland), a window
// manager that doesn't publish its name (or none at all, as under Xvfb). Any failure
// gives an empty name; this used to crash TrackDeck on start-up.

static xcb_atom_t get_atom(xcb_connection_t *connection, const char *name)
{
    xcb_intern_atom_cookie_t cookie = xcb_intern_atom(connection, 0, (uint16_t)strlen(name), name);
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(connection, cookie, NULL);
    if (!reply) {
        return XCB_ATOM_NONE;
    }
    xcb_atom_t atom = reply->atom;
    free(reply);
    return atom;
}

// the property's bytes (not NUL-terminated), or empty
static QByteArray get_property(xcb_connection_t *connection, xcb_window_t window_id,
                               xcb_atom_t atom, xcb_atom_t type)
{
    if (atom == XCB_ATOM_NONE) {
        return QByteArray();
    }
    xcb_get_property_cookie_t cookie = xcb_get_property(connection, 0, window_id, atom, type, 0,
                                                        128);
    xcb_get_property_reply_t *reply = xcb_get_property_reply(connection, cookie, NULL);
    if (!reply) {
        return QByteArray();
    }
    QByteArray data((const char *)xcb_get_property_value(reply),
                    xcb_get_property_value_length(reply));
    free(reply);
    return data;
}

QString NXcb::wmName()
{
    xcb_connection_t *connection = xcb_connect(NULL, NULL);
    if (!connection || xcb_connection_has_error(connection)) {
        if (connection) {
            xcb_disconnect(connection);
        }
        return QString();
    }

    QString name;
    xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
    if (screen) {
        QByteArray check = get_property(connection, screen->root,
                                        get_atom(connection, "_NET_SUPPORTING_WM_CHECK"),
                                        XCB_GET_PROPERTY_TYPE_ANY);
        if (check.size() >= (int)sizeof(xcb_window_t)) {
            xcb_window_t wm = *reinterpret_cast<const xcb_window_t *>(check.constData());
            name = QString::fromUtf8(get_property(connection, wm,
                                                  get_atom(connection, "_NET_WM_NAME"),
                                                  get_atom(connection, "UTF8_STRING")));
        }
    }
    xcb_disconnect(connection);
    return name;
}
