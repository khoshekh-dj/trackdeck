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

#ifndef N_TRASH_H
#define N_TRASH_H

#include <QString>

#include <QStringList>

namespace NTrash
{
    // Asks first (unless turned off in Preferences, or if any file is in a
    // synced cloud folder), then moves the files to the Trash. Returns the
    // files that are gone: trashed, or deleted after the user agreed.
    QStringList moveToTrash(const QStringList &files);
}

#endif
