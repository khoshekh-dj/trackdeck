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
#include <QDebug>
#include <xcb/xcb.h>
#include <cstdlib>
#include <cstring>

// Returns XCB_ATOM_NONE if the X server doesn't answer.
static xcb_atom_t get_atom(xcb_connection_t *connection, const char *name)
{
    xcb_intern_atom_cookie_t cookie = xcb_intern_atom(connection, 0, (uint16_t)strlen(name), name);
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(connection, cookie, NULL);
    if (!reply) {
        qCritical() << "xcb_intern_atom failed";
        return XCB_ATOM_NONE;
    }
    xcb_atom_t atom = reply->atom;
    free(reply);
    return atom;
}

// The caller frees the reply. Returns NULL if the property is missing or empty.
static xcb_get_property_reply_t *get_property(xcb_connection_t *const connection,
                                              xcb_window_t window_id, xcb_atom_t atom,
                                              xcb_atom_t type)
{
    if (atom == XCB_ATOM_NONE) {
        return NULL;
    }
    xcb_get_property_cookie_t cookie = xcb_get_property(connection, 0, window_id, atom, type, 0,
                                                        128);
    xcb_get_property_reply_t *reply = xcb_get_property_reply(connection, cookie, NULL);
    if (reply && xcb_get_property_value_length(reply) <= 0) {
        free(reply);
        reply = NULL;
    }
    return reply;
}

// Empty if there is no window manager, or one that doesn't say who it is (no
// _NET_SUPPORTING_WM_CHECK): a bare X server, some Wayland compositors' XWayland.
QString NXcb::wmName()
{
    xcb_connection_t *connection = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(connection)) {
        xcb_disconnect(connection);
        return QString();
    }

    QString name;
    xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
    xcb_get_property_reply_t *check = get_property(connection, screen->root,
                                                   get_atom(connection, "_NET_SUPPORTING_WM_CHECK"),
                                                   XCB_GET_PROPERTY_TYPE_ANY);
    if (check && xcb_get_property_value_length(check) >= (int)sizeof(xcb_window_t)) {
        xcb_window_t wmWindow = *(xcb_window_t *)xcb_get_property_value(check);
        xcb_get_property_reply_t *nameReply = get_property(connection, wmWindow,
                                                           get_atom(connection, "_NET_WM_NAME"),
                                                           get_atom(connection, "UTF8_STRING"));
        if (nameReply) {
            name = QString::fromUtf8((const char *)xcb_get_property_value(nameReply),
                                     xcb_get_property_value_length(nameReply));
            free(nameReply);
        }
    }
    free(check);
    xcb_disconnect(connection);
    return name;
}
