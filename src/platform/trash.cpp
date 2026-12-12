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

#include "trash.h"

#include "settings.h"

#include <QCheckBox>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QMessageBox>
#include <QProcess>

int _trash(const QString &file, QString *error);
// the name of the cloud service that syncs the file ("iCloud Drive",
// "OneDrive"), or empty if it isn't in a synced folder
QString _cloudService(const QString &file);

static const int N_TRASH_LIST_MAX = 8;

static bool confirm(const QStringList &files)
{
    QMap<QString, int> cloudCounts;
    foreach (const QString &file, files) {
        QString service = _cloudService(file);
        if (!service.isEmpty()) {
            ++cloudCounts[service];
        }
    }

    // the cloud warning shows even when the dialog is turned off: trashing
    // there deletes the file on every device
    bool ask = NSettings::instance()->value("DisplayMoveToTrashConfirmDialog").toBool();
    if (!ask && cloudCounts.isEmpty()) {
        return true;
    }

    QString text;
    if (files.size() == 1) {
        text = QObject::tr("Move <b>%1</b> to the Trash?")
                   .arg(QFileInfo(files.first()).fileName().toHtmlEscaped());
    } else {
        text = QObject::tr("Move these %n files to the Trash?", "", files.size());
        text += "<br>";
        for (int i = 0; i < files.size() && i < N_TRASH_LIST_MAX; ++i) {
            text += "<br>" + QFileInfo(files.at(i)).fileName().toHtmlEscaped();
        }
        if (files.size() > N_TRASH_LIST_MAX) {
            text += "<br>" + QObject::tr("and %n more", "", files.size() - N_TRASH_LIST_MAX);
        }
    }
    for (auto it = cloudCounts.constBegin(); it != cloudCounts.constEnd(); ++it) {
        QString where = files.size() == 1
                            ? QObject::tr("This file is in %1.").arg(it.key())
                            : QObject::tr("%1 has %n of these files.", "", it.value()).arg(it.key());
        text += "<br><br><b>" + where + "</b> " +
                QObject::tr("Moving it to the Trash removes it from all your devices.");
    }

    QMessageBox msgBox(QMessageBox::Question, QObject::tr("Move To Trash"), text,
                       QMessageBox::Yes | QMessageBox::Cancel, NULL);
    msgBox.setDefaultButton(QMessageBox::Cancel);
    QCheckBox *checkBox = NULL;
    if (ask) {
        checkBox = new QCheckBox(QObject::tr("Don't ask again (change this in Preferences)"));
        msgBox.setCheckBox(checkBox); // the box owns it
    }
    if (msgBox.exec() != QMessageBox::Yes) {
        return false;
    }
    if (checkBox && checkBox->isChecked()) {
        NSettings::instance()->setValue("DisplayMoveToTrashConfirmDialog", false);
    }
    return true;
}

QStringList NTrash::moveToTrash(const QStringList &files)
{
    QStringList gone;
    if (files.isEmpty() || !confirm(files)) {
        return gone;
    }

    foreach (const QString &file, files) {
        QString error;
        if (_trash(file, &error) == 0) {
            gone << file;
            continue;
        }

        QMessageBox box(QMessageBox::Warning, QObject::tr("Trash Error"), "",
                        QMessageBox::Yes | QMessageBox::Cancel, NULL);
        box.setDefaultButton(QMessageBox::Cancel);
        box.setText(QObject::tr("Couldn't move <b>%1</b> to the Trash.")
                        .arg(QFileInfo(file).fileName().toHtmlEscaped()) +
                    (error.isEmpty() ? "" : " <br>" + error));
        box.setInformativeText(QObject::tr("Do you want to delete it permanently?"));
        if (box.exec() != QMessageBox::Yes) {
            break;
        }
        if (!QFile::remove(file)) {
            QMessageBox::critical(NULL, QObject::tr("File Delete Error"),
                                  QObject::tr("Failed to delete <b>%1</b>.")
                                      .arg(file.toHtmlEscaped()));
            break;
        }
        gone << file;
    }

    return gone;
}
