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

#include "common.h"

#include <QUrl>
#include "global.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QtCore>

#ifdef Q_OS_WIN
#include <QSettings>
#endif

#ifdef Q_OS_MAC
// Up to 1.3.3, TrackDeck kept its settings inside the app bundle, which an update
// replaces. Copy them from there (or from the copy in Applications, when this one
// runs from the disk image first) the first time the new location is used.
static void _copyOldMacSettings(const QString &rcDir)
{
    const QString name = NCore::applicationBinaryName();
    if (QFileInfo::exists(rcDir + "/" + name + ".cfg")) {
        return;
    }
    const QStringList candidates = {
        QCoreApplication::applicationDirPath(),
        "/Applications/" N_APP_NAME ".app/Contents/MacOS",
        QDir::homePath() + "/Applications/" N_APP_NAME ".app/Contents/MacOS",
    };
    for (const QString &dir : candidates) {
        if (!QFileInfo::exists(dir + "/" + name + ".cfg")) {
            continue;
        }
        for (const QString &ext : {"cfg", "m3u", "tracks", "analysis", "bpm", "peaks"}) {
            QString from = dir + "/" + name + "." + ext;
            if (QFileInfo::exists(from)) {
                QFile::copy(from, rcDir + "/" + name + "." + ext);
            }
        }
        return;
    }
}
#endif

namespace NCore
{
    static QList<QByteArray> _argList;
    static QVector<const char *> _argVector;
    static bool _cArgs_init = false;

    static bool _rcDir_init = false;
    static QString _rcDir = "./";
} // namespace NCore

void NCore::cArgs(int *argc, const char ***argv)
{
    if (!_cArgs_init) {
        foreach (const QString &s, QCoreApplication::arguments()) {
            _argList << s.toLatin1();
            _argVector << _argList.last().constData();
        }
        _cArgs_init = true;
    }

    *argv = &_argVector[0];
    *argc = QCoreApplication::arguments().size();
}

QString NCore::applicationBinaryName()
{
    QString name = QFileInfo(QCoreApplication::arguments().first()).completeBaseName();
    if (name == "AppRun") { // an AppImage starts the app through its AppRun launcher
        return "trackdeck";
    }
    return name;
}

QString NCore::applicationBasenameName()
{
    return QFileInfo(QCoreApplication::arguments().first()).fileName();
}

QString NCore::defaultPlaylistPath()
{
    return NCore::rcDir() + "/" + NCore::applicationBinaryName() + ".m3u";
}

QString NCore::settingsPath()
{
    return NCore::rcDir() + "/" + NCore::applicationBinaryName() + ".cfg";
}

QString NCore::rcDir()
{
    if (!_rcDir_init) {
        // tests (and anyone who wants a separate profile) can point the settings,
        // playlist and caches somewhere else; plugins and skins there are found too
        QString overrideDir = QString::fromLocal8Bit(qgetenv("TRACKDECK_SETTINGS_DIR"));
        if (!overrideDir.isEmpty()) {
            QDir().mkpath(overrideDir);
            _rcDir = QDir(overrideDir).absolutePath();
            _rcDir_init = true;
            return _rcDir;
        }
#if defined Q_OS_MAC
        // ~/Library/Application Support/TrackDeck, so updates keep the settings and
        // playlist. A file named "portable" next to the binary keeps them there instead.
        QString appDir = QCoreApplication::applicationDirPath();
        if (QFileInfo::exists(appDir + "/portable")) {
            _rcDir = appDir;
        } else {
            _rcDir = QDir::homePath() + "/Library/Application Support/" N_APP_NAME;
            QDir().mkpath(_rcDir);
            _copyOldMacSettings(_rcDir);
        }
#elif !defined Q_OS_WIN
        QDir parentDir(QCoreApplication::applicationDirPath());
        if (parentDir.dirName() == "bin") {
            _rcDir = QDir::homePath() + "/.trackdeck";
        } else {
            _rcDir = QCoreApplication::applicationDirPath();
        }
#else
        QDir parentDir(QCoreApplication::applicationDirPath());
        parentDir.cdUp();

        QSettings
            registryMachine("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                            QSettings::NativeFormat);
        QDir programFilesDir(
            registryMachine.value("ProgramFilesDir", "C:/Program Files").toString());
        QDir programFilesDirX86(
            registryMachine.value("ProgramFilesDir (x86)", "C:/Program Files (x86)").toString());

        // Per-user installs (the installer's default) go to %LocalAppData%\Programs
        QString localAppData = QProcessEnvironment::systemEnvironment().value("LocalAppData");
        bool userPrograms = !localAppData.isEmpty()
                            && parentDir == QDir(localAppData + "/Programs");

        // A file named "appdata" next to the .exe (package managers such as Scoop
        // add it) also puts the settings in %AppData%, so updates keep them.
        bool appDataMarker = QFileInfo::exists(QCoreApplication::applicationDirPath() + "/appdata");

        if (parentDir == programFilesDir || parentDir == programFilesDirX86 || userPrograms ||
            appDataMarker) {
            QString appData = QProcessEnvironment::systemEnvironment().value("AppData");
            if (appData != "")
                _rcDir = appData + "/" + N_APP_NAME;
            else
                _rcDir = QCoreApplication::applicationDirPath();
        } else {
            _rcDir = QCoreApplication::applicationDirPath();
        }
#endif
        QDir dir(_rcDir);
        if (!dir.exists()) {
            dir.mkdir(_rcDir);
        }

        _rcDir_init = true;
    }
    return _rcDir;
}

bool NCore::isStream(const QString &path)
{
    return path.startsWith("http://", Qt::CaseInsensitive) ||
           path.startsWith("https://", Qt::CaseInsensitive);
}

QString NCore::streamPlaceholder(const QString &url)
{
    QUrl u(url);
    QString path = u.path();
    if (path == "/") {
        path.clear();
    }
    return u.host().isEmpty() ? url : u.host() + path;
}
