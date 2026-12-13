/********************************************************************
**  TrackDeck, a Nulloy fork
**
**  This program can be distributed under the terms of the GNU
**  General Public License version 3.0 as published by the Free
**  Software Foundation and appearing in the file LICENSE.GPL3
**  included in the packaging of this file.
**
*********************************************************************/

// App-level tests with the real player. Settings, playlist and caches go to a temporary
// folder (TRACKDECK_SETTINGS_DIR), never to the user's own.
//
// A skin can only be loaded once per process, so each skin is checked in a child
// process: "testApp --child-skin <name> <screenshot.png>".

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "common.h"
#include "mainWindow.h"
#include "player.h"
#include "playlistWidget.h"
#include "settings.h"
#include "skinFileSystem.h"
#include "skinLoader.h"
#include "waveformSlider.h"

// as in main.cpp: the skins' custom widgets (NLabel, NCoverWidget, ...)
Q_IMPORT_PLUGIN(NWidgetCollection)

// Prepares a settings folder: links to the built app's plugins and skins, and settings
// that keep a test run offline and quiet.
static void prepareSettingsDir(const QString &dir, const QString &skin = QString())
{
    QDir().mkpath(dir);
    for (const char *sub : {"plugins", "skins"}) {
        QString target = QString(N_TEST_APP_DIR "/") + sub;
        QFile::link(target, dir + "/" + sub);
    }
    QString binary = QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
    QSettings cfg(dir + "/" + binary + ".cfg", QSettings::IniFormat);
    cfg.setValue("SettingsVersion", "0.8");
    cfg.setValue("AutoCheckUpdates", false);
    cfg.setValue("RestorePlaylist", false);
    cfg.setValue("TrayIcon", false);
    if (!skin.isEmpty()) {
        cfg.setValue("Skin", skin);
    }
}

// --- child process: start the player with one skin -------------------------------------

static QStringList g_problems;

static void childMessageHandler(QtMsgType type, const QMessageLogContext &, const QString &msg)
{
    fprintf(stderr, "%s\n", qPrintable(msg));
    if (msg.startsWith("Skin script error") || (type >= QtCriticalMsg) ||
        msg.contains("QUiLoader") || msg.contains("ReferenceError") ||
        msg.contains("TypeError")) {
        g_problems << msg;
    }
}

static int runSkinChild(const QString &skin, const QString &screenshot)
{
    qInstallMessageHandler(childMessageHandler);
    NSkinFileSystem::init(); // as in main.cpp
    NPlayer *player = new NPlayer();
    NMainWindow *window = player->mainWindow();

    QString loaded = NSettings::instance()->value("Skin").toString();
    if (loaded != skin) {
        g_problems << QString("asked for skin %1, got %2").arg(skin, loaded);
    }
    if (!window->findChild<NPlaylistWidget *>("playlistWidget")) {
        g_problems << "no playlist widget";
    }
    if (!window->findChild<NWaveformSlider *>("waveformSlider")) {
        g_problems << "no waveform";
    }

    window->resize(900, 600);
    window->show();
    QTest::qWait(500); // let the skin's script and timers run
    if (!screenshot.isEmpty()) {
        window->grab().save(screenshot);
    }

    delete player;
    for (const QString &p : g_problems) {
        fprintf(stdout, "PROBLEM: %s\n", qPrintable(p));
    }
    return g_problems.isEmpty() ? 0 : 1;
}

// --- the tests ---------------------------------------------------------------------------

class TestApp : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    // runs a child process with its own settings folder; returns its exit code
    int runChild(const QStringList &args, const QString &settingsDir, QString *output)
    {
        QProcess child;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("TRACKDECK_SETTINGS_DIR", settingsDir);
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), args);
        if (!child.waitForFinished(60000)) {
            child.kill();
            child.waitForFinished();
            *output = QString::fromLocal8Bit(child.readAll()) + "\n(timed out)";
            return -1;
        }
        *output = QString::fromLocal8Bit(child.readAll());
        return child.exitStatus() == QProcess::NormalExit ? child.exitCode() : -2;
    }

private slots:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void everySkinLoads_data()
    {
        QTest::addColumn<QString>("skin");
        // every skin in the source tree, by the name in its id.txt ("Nulloy/Skin/Booth/1.0");
        // the Skin setting holds "Booth/1.0", the built-in Native skin "Native (Built-in)/0.9"
        QDir skins(QString(N_TEST_SRC_DIR "/skins"));
        for (const QString &dir : skins.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            QFile id(skins.filePath(dir + "/id.txt"));
            if (!id.open(QIODevice::ReadOnly)) {
                continue;
            }
            QString nameVersion = QString::fromUtf8(id.readLine()).trimmed().section('/', 2);
            QString name = nameVersion.section('/', 0, 0);
            // skins not shipped as .nzs files are built into the app
            if (!QFileInfo::exists(QString(N_TEST_APP_DIR "/skins/") + dir + ".nzs")) {
                nameVersion = name + " (Built-in)/" + nameVersion.section('/', 1);
            }
            QTest::newRow(qPrintable(name)) << nameVersion;
        }
        QVERIFY2(QFileInfo::exists(N_TEST_APP_DIR "/skins"), "no built skins: build the app first");
    }

    void everySkinLoads()
    {
        QFETCH(QString, skin); // "Booth/1.0"
        QString name = skin.section('/', 0, 0).section(' ', 0, 0);
        QString settingsDir = m_dir.filePath("skin-" + name);
        prepareSettingsDir(settingsDir, skin);
        QString screenshot = m_dir.filePath("skin-" + name + ".png");
        QString output;
        int code = runChild({"--child-skin", skin, screenshot}, settingsDir, &output);
        if (code != 0) {
            qWarning().noquote() << output;
        }
        QCOMPARE(code, 0);
        QVERIFY2(QImage(screenshot).width() > 0, "no screenshot");
        // keep the screenshots where a person (or CI) can look at them
        QString keep = qEnvironmentVariable("TRACKDECK_TEST_SCREENSHOTS");
        if (!keep.isEmpty()) {
            QDir().mkpath(keep);
            QFile::remove(keep + "/" + name + ".png");
            QFile::copy(screenshot, keep + "/" + name + ".png");
        }
    }
};

int main(int argc, char *argv[])
{
    QStringList args;
    for (int i = 0; i < argc; ++i) {
        args << QString::fromLocal8Bit(argv[i]);
    }
    int child = args.indexOf("--child-skin");
    if (child > 0) {
        QApplication app(argc, argv);
        return runSkinChild(args.value(child + 1), args.value(child + 2));
    }

    // the test process itself never uses the real settings either
    QTemporaryDir own;
    qputenv("TRACKDECK_SETTINGS_DIR", own.path().toLocal8Bit());
    QApplication app(argc, argv);
    prepareSettingsDir(own.path());
    TestApp test;
    return QTest::qExec(&test, argc, argv);
}

#include "testApp.moc"
