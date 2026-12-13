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

#include <QString>
#import "Cocoa/Cocoa.h"
#import "Foundation/Foundation.h"

NSString *QStringToNSString(const QString &string)
{
   return [NSString stringWithCharacters: reinterpret_cast<const UniChar*>(string.unicode()) length: string.length()];
}

int _trash(const QString &file, QString *error)
{
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:QStringToNSString(file)];
        NSError *err = nil;
        if ([[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:&err]) {
            return 0;
        }
        if (error && err) {
            *error = QString::fromNSString([err localizedDescription]);
        }
        return -1;
    }
}

QString _cloudService(const QString &file)
{
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:QStringToNSString(file)];
        NSNumber *ubiquitous = nil;
        [url getResourceValue:&ubiquitous forKey:NSURLIsUbiquitousItemKey error:nil];
        // iCloud Drive, including Desktop & Documents when they're synced
        if ([ubiquitous boolValue] || file.contains("/Library/Mobile Documents/")) {
            return "iCloud Drive";
        }
        return QString();
    }
}
