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

#ifndef N_SCRIPT_ENGINE_H
#define N_SCRIPT_ENGINE_H

#include <QScriptEngine>

class NPlayer;

class NScriptEngine : public QScriptEngine
{
public:
    NScriptEngine(NPlayer *player);
    virtual ~NScriptEngine(){};

    // evaluate() that logs an uncaught exception ("Skin script error ::" with the
    // file, line and message) instead of ignoring it
    QScriptValue evaluateLogged(const QString &program, const QString &fileName);
    // logs the current uncaught exception, if any; returns whether there was one
    bool logException(const QString &context);
};

#endif
