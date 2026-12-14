/********************************************************************
**  Nulloy Music Player, http://nulloy.com
**  Copyright (C) 2010-2025 Sergey Vlasov <sergey@vlasov.me>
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

#include "updateChecker.h"
#include "global.h"

#include "messageBox.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDate>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QVersionNumber>

// The update check asks TrackDeck's own server for the latest version, and
// GitHub if that doesn't answer. The automatic check, at most once a day, also
// sends this copy's version and system (mac, windows or linux), which the
// server adds to a public count per day; nothing else is sent or kept.
// TRACKDECK_UPDATE_URL and TRACKDECK_UPDATE_FALLBACK_URL point the tests at a
// local server.

static QString updateUrl(const char *env, const char *url)
{
    QString test = qEnvironmentVariable(env);
    return test.isEmpty() ? QString(url) : test;
}

static QString systemName()
{
#if defined Q_OS_MAC
    return "mac";
#elif defined Q_OS_WIN
    return "windows";
#else
    return "linux";
#endif
}

NUpdateChecker &NUpdateChecker::instance()
{
    static NUpdateChecker _instance;
    return _instance;
}

NUpdateChecker::NUpdateChecker()
{
    m_networkManager = new QNetworkAccessManager(this);
    connect(m_networkManager, &QNetworkAccessManager::finished, this, &NUpdateChecker::on_finished);
}

QString NUpdateChecker::version() const
{
    return m_version;
}

void NUpdateChecker::setCenterInWindow(QObject *centerInWindow)
{
    m_centerInWindow = centerInWindow;
}

void NUpdateChecker::checkOnline(bool automatic)
{
    NSettings *settings = NSettings::instance();
    QString today = QDate::currentDate().toString(Qt::ISODate);
    if (automatic && settings->value("UpdateCheckDay").toString() == today) {
        // checked today already: show what that check found
        QString known = settings->value("UpdateLatest").toString();
        if (!known.isEmpty() && known != m_version) {
            m_version = known;
            emit versionChanged(m_version);
        }
        return;
    }
    if (automatic) {
        settings->setValue("UpdateCheckDay", today);
    }

    m_version = QString();
    settings->setValue("UpdateIgnore", "");

    QUrl url(updateUrl("TRACKDECK_UPDATE_URL", N_UPDATE_CHECK_URL));
    if (automatic) {
        QUrlQuery query;
        query.addQueryItem("v", QCoreApplication::applicationVersion());
        query.addQueryItem("os", systemName());
        url.setQuery(query);
    }
    get(url, false);
}

void NUpdateChecker::get(const QUrl &url, bool fallback)
{
    QNetworkRequest request(url);
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_networkManager->get(request);
    reply->setProperty("fallback", fallback);
}

void NUpdateChecker::on_finished(QNetworkReply *reply)
{
    QString answer = reply->error() ? QString() : QString(reply->readAll().simplified());
    reply->deleteLater();
    static const QRegularExpression versionRx("^\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}$");
    bool valid = versionRx.match(answer).hasMatch();
    if (!valid && !reply->property("fallback").toBool()) {
        get(QUrl(updateUrl("TRACKDECK_UPDATE_FALLBACK_URL", N_LATEST_VERSION_URL)), true);
        return;
    }

    if (valid) {
        m_version = answer;
        NSettings::instance()->setValue("UpdateLatest", m_version);

        emit versionChanged(m_version);

        if (NSettings::instance()->value("UpdateIgnore", "").toString() == m_version) {
            return;
        }

        if (QVersionNumber::fromString(QCoreApplication::applicationVersion()) <
            QVersionNumber::fromString(m_version)) {
            NMessageBox msgBox(300, *m_centerInWindow);
            msgBox.setWindowTitle(tr("Update"));
            msgBox.setText(QCoreApplication::applicationName() + " " + m_version + " " +
                           tr("released!") + "<br><br>" + "<a href='" N_DOWNLOAD_URL "'>" N_DOWNLOAD_URL "</a>");
            msgBox.setStandardButtons(QMessageBox::Ignore);
            msgBox.setWindowModality(Qt::ApplicationModal);
            msgBox.setIcon(QMessageBox::Information);
            msgBox.exec();
        }

        NSettings::instance()->setValue("UpdateIgnore", m_version);
    }
}
