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

#ifndef N_TAGLIB_FILE_REF_H
#define N_TAGLIB_FILE_REF_H

// The tag and cover readers share one open file. It's closed after a short
// time unused, so TrackDeck doesn't hold it open: that stopped USB drives from
// ejecting, locked the file on Windows, and hid changes made by other apps.
// Every read sets the source first, which reopens it.
#define N_TAGLIB_CLOSE_MS 2000

namespace NTaglib
{
    extern TagLib::FileRef *_tagRef;
    extern QString _filePath;
    void close();
    // (re)starts the countdown to close()
    void closeSoon();
} // namespace NTaglib

#endif
