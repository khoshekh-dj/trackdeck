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

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QBuffer>
#include <functional>
#include <QTreeWidget>
#include <QProcess>

#include "playlistStorage.h"
#include "radioStations.h"
#include "testRadioServer.h"
#include <QTimer>
#include <QSettings>
#include <QStyleOptionComboBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QtTest>

#include "action.h"
#include "common.h"
#include "mainWindow.h"
#include "multiLineEdit.h"
#include "playbackEngineInterface.h"
#include "player.h"
#include "playlistWidget.h"
#include "playlistWidgetItem.h"
#include "preferencesDialog.h"
#include "tagEditorDialog.h"
#include "tagReaderInterface.h"
#ifndef _N_NO_UPDATE_CHECK_
#include "updateChecker.h"
#endif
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
    for (const char *sub : {"plugins", "skins", "i18n"}) {
        QString target = QString(N_TEST_APP_DIR "/") + sub;
#ifdef Q_OS_WIN
        // On Windows the plugin and skin loaders only look next to the program (as in the
        // packaged app), and QFile::link would make a .lnk shortcut they don't follow:
        // copy them next to testApp.exe
        QString beside = QCoreApplication::applicationDirPath() + "/" + sub;
        QDir().mkpath(beside);
        for (const QString &name : QDir(target).entryList(QDir::Files)) {
            if (!QFileInfo::exists(beside + "/" + name)) {
                QFile::copy(target + "/" + name, beside + "/" + name);
            }
        }
#else
        QFile::link(target, dir + "/" + sub);
#endif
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


// Closes any message box that opens (a test must never wait for a click) and keeps its text.
class ModalCloser : public QObject
{
public:
    QStringList seen;
    ModalCloser()
    {
        connect(&m_timer, &QTimer::timeout, this, [this]() {
            QWidget *modal = QApplication::activeModalWidget();
            if (!modal || modal->property("closedByTest").toBool()) {
                return;
            }
            modal->setProperty("closedByTest", true);
            if (QMessageBox *box = qobject_cast<QMessageBox *>(modal)) {
                seen << box->text();
                box->reject();
            } else { // any other modal window would wait just the same
                seen << QString("%1 \"%2\"").arg(modal->metaObject()->className(),
                                                 modal->windowTitle());
                modal->close();
            }
        });
        m_timer.start(20);
    }

private:
    QTimer m_timer;
};

// The Preferences fields shown on this platform that are saved under their own name: "fooBarCheckBox" is
// the setting "FooBar" (as NPreferencesDialog::loadSettings/saveSettings do it).
static QMap<QString, QWidget *> boundFields(QWidget *dialog)
{
    QMap<QString, QWidget *> fields;
    for (QWidget *widget : dialog->findChildren<QWidget *>()) {
        if (!widget->inherits("QCheckBox") && !widget->inherits("QLineEdit") &&
            !widget->inherits("NMultiLineEdit") && !widget->inherits("QDoubleSpinBox")) {
            continue;
        }
        // another platform's option: Preferences hides its "...Container" (taskbar
        // progress, minimize to tray). Fields on tabs that aren't open still count.
        bool platformHidden = false;
        for (QWidget *w = widget; w && w != dialog; w = w->parentWidget()) {
            if (w->objectName().endsWith("Container") && w->isHidden()) {
                platformHidden = true;
            }
        }
        if (platformHidden) {
            continue;
        }
        QString objectName = widget->objectName();
        if (objectName.isEmpty() || objectName == "qt_spinbox_lineedit" ||
            objectName.startsWith("tooltipOffset")) {
            continue;
        }
        QString className = QString(widget->metaObject()->className()).mid(1);
        QString setting = objectName;
        setting.remove(className);
        setting[0] = setting.at(0).toUpper();
        fields.insert(setting, widget);
    }
    return fields;
}

static QVariant fieldValue(QWidget *w)
{
    if (auto *c = qobject_cast<QCheckBox *>(w)) return c->isChecked();
    if (auto *l = qobject_cast<QLineEdit *>(w)) return l->text();
    if (auto *m = qobject_cast<NMultiLineEdit *>(w)) return m->text();
    if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) return d->value();
    return QVariant();
}


// a short stereo 16-bit WAV (silence is enough: only the tags and length matter)
static void writeWav(const QString &path, double seconds)
{
    const int rate = 44100;
    QByteArray pcm(int(seconds * rate) * 4, '\0');
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    QDataStream out(&f);
    out.setByteOrder(QDataStream::LittleEndian);
    f.write("RIFF");
    out << (quint32)(36 + pcm.size());
    f.write("WAVEfmt ");
    out << (quint32)16 << (quint16)1 << (quint16)2 << (quint32)rate << (quint32)(rate * 4)
        << (quint16)4 << (quint16)16;
    f.write("data");
    out << (quint32)pcm.size();
    f.write(pcm);
}

// --- child process: start the player with one skin -------------------------------------

static QStringList g_problems;

static void childMessageHandler(QtMsgType type, const QMessageLogContext &, const QString &msg)
{
    // offscreen on Windows, Qt can't turn the system's menu icons into pixmaps; on a real
    // display it can, so this isn't a problem with TrackDeck
    if (msg.startsWith("QPixmap::fromWinHICON")) {
        return;
    }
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
    // for screenshots that look like the Mac's: TRACKDECK_SKIN_DEMO_FONT=<points> (the
    // offscreen platform draws a point at 96 dpi, the Mac at 72, so 13 pt there is 9.75 here)
    double fontPoints = qEnvironmentVariable("TRACKDECK_SKIN_DEMO_FONT").toDouble();
    if (fontPoints > 0) {
        QFont font = QApplication::font();
        font.setPointSizeF(fontPoints);
        QApplication::setFont(font);
    }
    // a message box while starting (no plugins, no skins) would wait for a click forever
    ModalCloser closer;
    NPlayer *player = new NPlayer();
    for (const QString &text : closer.seen) {
        g_problems << "message box: " + text;
    }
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
    // for looking at a skin playing a station: TRACKDECK_SKIN_DEMO_URL=<station address>
    QString station = qEnvironmentVariable("TRACKDECK_SKIN_DEMO_URL");
    if (!station.isEmpty()) {
        player->openUrl(station);
        QTest::qWait(12000);
    }
    // for looking at a skin with music in it: TRACKDECK_SKIN_DEMO_DIR=<folder of tracks>
    // loads them and plays one (silently: the tests play into a fakesink);
    // TRACKDECK_SKIN_DEMO_ROW=<row> and TRACKDECK_SKIN_DEMO_POS=<0..1> pick the track and
    // the place in it, TRACKDECK_SKIN_DEMO_SIZE=<width>x<height> the window's size
    QString demo = qEnvironmentVariable("TRACKDECK_SKIN_DEMO_DIR");
    if (!demo.isEmpty()) {
        QStringList size = qEnvironmentVariable("TRACKDECK_SKIN_DEMO_SIZE").split('x');
        if (size.size() == 2) {
            window->resize(size.at(0).toInt(), size.at(1).toInt());
        }
        QStringList files;
        for (const QString &name : QDir(demo).entryList(QDir::Files, QDir::Name)) {
            files << QDir(demo).filePath(name);
        }
        player->playlistWidget()->setFiles(files);
        player->playlistWidget()->playRow(qEnvironmentVariableIntValue("TRACKDECK_SKIN_DEMO_ROW"));
        QTest::qWait(2500); // the waveform builds and the visualiser moves
        QString pos = qEnvironmentVariable("TRACKDECK_SKIN_DEMO_POS");
        if (!pos.isEmpty()) {
            player->playbackEngine()->setPosition(pos.toDouble());
            QTest::qWait(1500);
        }
    }
    if (!screenshot.isEmpty()) {
        window->grab().save(screenshot);
    }

    delete player;
    for (const QString &p : g_problems) {
        fprintf(stderr, "PROBLEM: %s\n", qPrintable(p));
    }
    fflush(stderr); // on Windows unflushed output was lost
    return g_problems.isEmpty() ? 0 : 1;
}

// --- child process: start the player in one language ------------------------------------

// Text that doesn't fit its widget: translations are often longer than the English.
static QStringList clippedTexts(QWidget *root, const QString &where)
{
    QStringList clipped;
    for (QWidget *w : root->findChildren<QWidget *>()) {
        if (!w->isVisibleTo(root) || w->width() <= 0) {
            continue;
        }
        QString text;
        if (auto *combo = qobject_cast<QComboBox *>(w)) {
            // the chosen item's text against the box's text area
            if (combo->currentText().isEmpty()) {
                continue;
            }
            QStyleOptionComboBox option;
            option.initFrom(combo);
            option.editable = combo->isEditable();
            QRect field = combo->style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                         QStyle::SC_ComboBoxEditField, combo);
            int need = combo->fontMetrics().horizontalAdvance(combo->currentText());
            if (need > field.width() + 1) {
                clipped << QString("%1: \"%2\" needs %3 px wide, has %4")
                               .arg(where, combo->currentText()).arg(need).arg(field.width());
            }
            continue;
        }
        if (auto *label = qobject_cast<QLabel *>(w)) {
            if (label->wordWrap() || label->textFormat() == Qt::RichText || !label->pixmap(Qt::ReturnByValue).isNull()) {
                continue;
            }
            text = label->text();
        } else if (auto *button = qobject_cast<QAbstractButton *>(w)) {
            text = button->text();
        } else {
            continue;
        }
        if (text.trimmed().isEmpty()) {
            continue;
        }
        QSize need = w->minimumSizeHint();
        if (need.width() > w->width() + 1) {
            clipped << QString("%1: \"%2\" needs %3 px wide, has %4")
                           .arg(where, text).arg(need.width()).arg(w->width());
        } else if (need.height() > w->height() + 1) {
            clipped << QString("%1: \"%2\" needs %3 px high, has %4")
                           .arg(where, text).arg(need.height()).arg(w->height());
        }
    }
    return clipped;
}

static int runLanguageChild(const QString &language, const QString &outDir)
{
    qInstallMessageHandler(childMessageHandler);
    NSkinFileSystem::init();
    ModalCloser closer;
    NPlayer *player = new NPlayer();
    for (const QString &text : closer.seen) {
        g_problems << "message box: " + text;
    }
    QDir().mkpath(outDir);

    // the translation is in use: some of these strings, which every translation has, come
    // out different (one may be the same word, "General" in Spanish)
    const QList<QPair<const char *, const char *>> samples = {
        {"PreferencesDialog", "General"}, {"PreferencesDialog", "Keyboard"},
        {"PreferencesDialog", "Track Information"}, {"NPlayer", "Add Files"},
        {"NPreferencesDialog", "Cancel"}, {"NPlaylistWidget", "Drop media here"}};
    QString translated;
    for (const auto &s : samples) {
        QString t = QCoreApplication::translate(s.first, s.second);
        if (t != s.second) {
            translated = t;
        }
    }
    if (NSettings::instance()->value("Language").toString() != language) {
        g_problems << QString("expected %1, got %2")
                          .arg(language, NSettings::instance()->value("Language").toString());
    } else if (language != "en" && translated.isEmpty()) {
        g_problems << "the translation wasn't loaded";
    } else if (language == "en" && !translated.isEmpty()) {
        g_problems << "a translation was loaded: \"" + translated + "\"";
    }

    NMainWindow *window = player->mainWindow();
    window->resize(900, 600);
    window->show();
    QTest::qWait(300);
    window->grab().save(outDir + "/window.png");

    // every menu of the player (the context menu and its submenus, the File menu, ...)
    int m = 0;
    for (QMenu *menu : player->findChildren<QMenu *>()) {
        if (menu->actions().isEmpty()) {
            continue;
        }
        menu->ensurePolished();
        menu->adjustSize();
        menu->grab().save(QString("%1/menu-%2.png").arg(outDir).arg(++m));
    }

    // Preferences, every page
    QStringList clipped;
    {
        NPreferencesDialog dialog(player);
        dialog.show();
        QTest::qWait(100);
        QTabWidget *tabs = dialog.findChild<QTabWidget *>();
        for (int i = 0; tabs && i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QTest::qWait(50);
            dialog.grab().save(QString("%1/preferences-%2.png").arg(outDir).arg(i + 1));
            clipped << clippedTexts(tabs->widget(i), "Preferences > " + tabs->tabText(i));
        }
        dialog.hide();
    }
    for (const QString &c : clipped) {
        fprintf(stderr, "CLIPPED: %s\n", qPrintable(c));
    }

    delete player;
    for (const QString &p : g_problems) {
        fprintf(stderr, "PROBLEM: %s\n", qPrintable(p));
    }
    fflush(stderr);
    return g_problems.isEmpty() ? 0 : 1;
}

// --- the tests ---------------------------------------------------------------------------

class TestApp : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    NPlayer *m_player = NULL;
    int m_fileCounter = 0;

    // test tracks, named so they can be found (and taken out of the Trash) afterwards
    QString makeTrack(const QMap<QString, QStringList> &tags = {}, double seconds = 0.2)
    {
        QString path = m_dir.filePath(QString("testApp-%1-%2.wav")
                                          .arg(QCoreApplication::applicationPid())
                                          .arg(++m_fileCounter));
        writeWav(path, seconds);
        if (!tags.isEmpty()) {
            NTagReaderInterface *reader = m_player->tagReader();
            reader->setSource(path);
            reader->updateTags(tags);
            reader->setSource("");
        }
        return path;
    }

    NPlaylistWidget *playlist() { return m_player->playlistWidget(); }

    int column(const QString &label)
    {
        QHeaderView *header = playlist()->findChild<QHeaderView *>();
        for (int i = 0; i < header->model()->columnCount(); ++i) {
            QString text = header->model()->headerData(i, Qt::Horizontal).toString();
            if (text == label || text.startsWith(label + " ") || text.endsWith(" " + label)) {
                return i;
            }
        }
        return -1;
    }

    void clickHeader(int col) { emit playlist()->findChild<QHeaderView *>()->sectionClicked(col); }

    QStringList columnTexts(int col)
    {
        QStringList texts;
        for (int row = 0; row < playlist()->count(); ++row) {
            texts << playlist()->itemAtRow(row)->data(N::ColumnsRole).toStringList().value(col);
        }
        return texts;
    }

    // waits until every row has its column values and the sort (if any) is done
    QStringList settledColumn(int col, const QStringList &until = {})
    {
        QElapsedTimer t;
        t.start();
        QStringList texts;
        do {
            QTest::qWait(20);
            texts = columnTexts(col);
        } while (t.elapsed() < 20000 && ((!until.isEmpty() && texts != until) ||
                                         texts.contains(QString())));
        return texts;
    }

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

    // --- languages ------------------------------------------------------------------------

    void everyLanguageLoads_data()
    {
        QTest::addColumn<QString>("language");
        QDir i18n(QString(N_TEST_APP_DIR "/i18n"));
        QStringList files = i18n.entryList({"*.qm"}, QDir::Files, QDir::Name);
        QVERIFY2(!files.isEmpty(), "no built translations: build the app first");
        for (const QString &file : files) {
            QString language = QFileInfo(file).completeBaseName().section('_', 0, 0);
            QTest::newRow(qPrintable(language)) << language;
        }
    }

    // each translation, chosen in Preferences: it loads, and Preferences' text fits
    void everyLanguageLoads()
    {
        QFETCH(QString, language);
        QString settingsDir = m_dir.filePath("language-" + language);
        prepareSettingsDir(settingsDir);
        {
            QString binary = QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
            QSettings cfg(settingsDir + "/" + binary + ".cfg", QSettings::IniFormat);
            cfg.setValue("Language", language);
            cfg.setValue("LanguageChosen", true);
        }
        QString shots = m_dir.filePath("language-" + language + "-shots");
        QString output;
        int code = runChild({"--child-language", language, shots}, settingsDir, &output);
        QStringList clipped;
        for (const QString &line : output.split('\n')) {
            if (line.startsWith("CLIPPED: ")) {
                clipped << line.mid(9);
            }
        }
        if (code != 0) {
            qWarning().noquote() << output;
        }
        QCOMPARE(code, 0);
        QVERIFY2(clipped.isEmpty(), qPrintable("text cut off:\n" + clipped.join("\n")));
        QString keep = qEnvironmentVariable("TRACKDECK_TEST_SCREENSHOTS");
        if (!keep.isEmpty()) {
            QString dir = keep + "/languages/" + language;
            QDir().mkpath(dir);
            for (const QString &png : QDir(shots).entryList({"*.png"}, QDir::Files)) {
                QFile::remove(dir + "/" + png);
                QFile::copy(shots + "/" + png, dir + "/" + png);
            }
        }
    }

    // a language saved by an older version, which followed the system without asking, no
    // longer applies: partial translations are only used when chosen in Preferences
    void anUnchosenPartialTranslationIsNotUsed()
    {
        QString settingsDir = m_dir.filePath("language-unchosen");
        prepareSettingsDir(settingsDir);
        {
            QString binary = QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
            QSettings cfg(settingsDir + "/" + binary + ".cfg", QSettings::IniFormat);
            cfg.setValue("Language", "de");
        }
        QString output;
        int code = runChild({"--child-language", "en", m_dir.filePath("language-unchosen-shots")},
                            settingsDir, &output);
        if (code != 0) {
            qWarning().noquote() << output;
        }
        QCOMPARE(code, 0);
    }

    // --- Preferences and menus, with one player in this process --------------------------

    void startPlayer()
    {
        NSkinFileSystem::init();
        ModalCloser closer; // a message box while starting would wait for a click forever
        m_player = new NPlayer();
        QVERIFY2(closer.seen.isEmpty(), qPrintable("message box: " + closer.seen.join(" | ")));
        QVERIFY(m_player->mainWindow());
    }

    // started in dark mode, the drop-downs got white text; when the system turns light the
    // text must follow, not stay white on the light buttons
    void dropDownTextStaysReadableAfterALightDarkSwitch()
    {
        QPalette system = QApplication::palette(); // the offscreen system's: light
        QPalette leftOver = system;
        leftOver.setColor(QPalette::ButtonText, Qt::white);
        leftOver.setColor(QPalette::Disabled, QPalette::ButtonText, Qt::white);
        QApplication::setPalette(leftOver);

        m_player->refreshPalette();
        QPalette now = QApplication::palette();
        QCOMPARE(now.color(QPalette::ButtonText), system.color(QPalette::ButtonText));
        QVERIFY(qAbs(now.color(QPalette::Button).lightness() -
                     now.color(QPalette::ButtonText).lightness()) >= 100);
    }

    void everyPreferencesFieldHasASetting()
    {
        NPreferencesDialog dialog(m_player);
        QMap<QString, QWidget *> fields = boundFields(&dialog);
        QVERIFY(fields.size() > 20);
        QStringList unknown;
        for (const QString &setting : fields.keys()) {
            if (!NSettings::instance()->contains(setting)) {
                unknown << setting + " (" + fields.value(setting)->objectName() + ")";
            }
        }
        // a field without a setting reads as empty and saves a value nothing reads
        QVERIFY2(unknown.isEmpty(), qPrintable("no such setting: " + unknown.join(", ")));
    }

    void preferencesSaveAndLoadBack()
    {
        // fields whose change opens a dialog or reloads the app; left alone
        const QStringList skip = {"TrayIcon", "SingleInstance"};
        QMap<QString, QVariant> before;
        for (const QString &key : NSettings::instance()->allKeys()) {
            before.insert(key, NSettings::instance()->value(key));
        }

        ModalCloser closer;
        QMap<QString, QVariant> expected;
        {
            NPreferencesDialog dialog(m_player);
            dialog.show(); // loads the settings
            QTest::qWait(50);
            QMap<QString, QWidget *> fields = boundFields(&dialog);
            for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
                if (skip.contains(it.key())) {
                    continue;
                }
                QWidget *w = it.value();
                if (auto *c = qobject_cast<QCheckBox *>(w)) {
                    c->setChecked(!c->isChecked());
                } else if (auto *l = qobject_cast<QLineEdit *>(w)) {
                    l->setText(l->text() + " changed");
                } else if (auto *m = qobject_cast<NMultiLineEdit *>(w)) {
                    m->setText(m->text() + " changed");
                } else if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
                    d->setValue(d->value() == d->maximum() ? d->minimum() : d->maximum());
                }
                expected.insert(it.key(), fieldValue(w));
            }
            QVERIFY(expected.size() > 20);
            qInfo("changed %d fields", int(expected.size()));
            dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply)->click();
            dialog.hide();
        }

        QStringList notSaved;
        for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
            QVariant saved = NSettings::instance()->value(it.key());
            if (saved.toString() != it.value().toString()) {
                notSaved << QString("%1 = %2, saved %3")
                                .arg(it.key(), it.value().toString(), saved.toString());
            }
        }
        QVERIFY2(notSaved.isEmpty(), qPrintable("not saved: " + notSaved.join("; ")));

        // a dialog opened afterwards shows the saved values
        QStringList notLoaded;
        {
            NPreferencesDialog dialog(m_player);
            dialog.show();
            QTest::qWait(50);
            QMap<QString, QWidget *> fields = boundFields(&dialog);
            for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
                if (fieldValue(fields.value(it.key())).toString() != it.value().toString()) {
                    notLoaded << it.key();
                }
            }
            dialog.hide();
        }
        QVERIFY2(notLoaded.isEmpty(), qPrintable("not shown again: " + notLoaded.join(", ")));
        QVERIFY2(closer.seen.isEmpty(), qPrintable("message boxes: " + closer.seen.join(" | ")));

        for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
            NSettings::instance()->setValue(it.key(), it.value());
        }
    }

    void menuActionsHaveUniqueNamesAndShortcuts()
    {
        QList<NAction *> actions = m_player->findChildren<NAction *>();
        QVERIFY(actions.size() > 20);
        QMap<QString, QString> shortcutOwner;
        QStringList problems;
        QSet<QString> names;
        for (NAction *a : actions) {
            if (a->isCustomizable()) {
                if (a->objectName().isEmpty()) {
                    problems << "customizable action without a name: " + a->text();
                } else if (names.contains(a->objectName())) {
                    problems << "two actions named " + a->objectName();
                }
                names.insert(a->objectName());
            }
            for (const QString &shortcut : a->shortcuts()) {
                if (shortcut.isEmpty()) {
                    continue;
                }
                if (shortcutOwner.contains(shortcut) && shortcutOwner.value(shortcut) != a->objectName()) {
                    problems << QString("%1 is the shortcut of both %2 and %3")
                                    .arg(shortcut, shortcutOwner.value(shortcut), a->objectName());
                }
                shortcutOwner.insert(shortcut, a->objectName());
            }
        }
        // every saved shortcut belongs to an action that still exists
        for (const QString &key : NSettings::instance()->allKeys()) {
            if (key.startsWith("Shortcuts/") && !names.contains(key.mid(10))) {
                problems << "shortcut setting for a missing action: " + key;
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join("\n")));
    }

    void stopAnalysingIsOnlyShownWhileAnalysing()
    {
        NAction *stop = m_player->findChild<NAction *>("StopAnalysisAction");
        QVERIFY(stop);
        QVERIFY(!m_player->isScanning());
        QVERIFY(!stop->isVisible());
    }


    // --- the tag editor window ----------------------------------------------------------

private:
    QMap<QString, QStringList> tagsOf(const QString &file)
    {
        NTagReaderInterface *reader = m_player->tagReader();
        reader->setSource(file);
        QMap<QString, QStringList> tags = reader->getTags();
        reader->setSource("");
        return tags;
    }

    // types into a field as a person does (the editor reacts to edits, not to setText)
    static void retype(QLineEdit *field, const QString &text)
    {
        QVERIFY(field);
        field->setFocus();
        field->selectAll();
        QTest::keyClick(field, Qt::Key_Backspace);
        QTest::keyClicks(field, text);
    }

    static QAbstractButton *button(NTagEditorDialog &dialog, QDialogButtonBox::StandardButton which)
    {
        return dialog.findChild<QDialogButtonBox *>("buttonBox")->button(which);
    }

private slots:
    void tagEditorSavesAnEditedTitle()
    {
        NSettings::instance()->setValue("DisplayTagEditorConfirmDialog", false);
        QString file = makeTrack({{"TITLE", {"Old Title"}}, {"ARTIST", {"Someone"}}});
        NTagEditorDialog dialog({file}, m_player->mainWindow());
        QVERIFY(dialog.isValid());
        dialog.show();
        QLineEdit *title = dialog.findChild<QLineEdit *>("titleTagLineEdit");
        QVERIFY(title);
        QCOMPARE(title->text(), QString("Old Title"));
        QVERIFY(!button(dialog, QDialogButtonBox::Save)->isEnabled()); // nothing to save yet

        retype(title, "New Title");
        QVERIFY(button(dialog, QDialogButtonBox::Save)->isEnabled());
        button(dialog, QDialogButtonBox::Save)->click();
        QCOMPARE(dialog.savedFiles(), QStringList() << file);
        QMap<QString, QStringList> tags = tagsOf(file);
        QCOMPARE(tags.value("TITLE"), QStringList() << "New Title");
        QCOMPARE(tags.value("ARTIST"), QStringList() << "Someone"); // the rest is kept
    }

    void tagEditorRevertAndCloseLeaveTheFileAlone()
    {
        NSettings::instance()->setValue("DisplayTagEditorConfirmDialog", false);
        QString file = makeTrack({{"TITLE", {"Keep Me"}}});
        {
            NTagEditorDialog dialog({file}, m_player->mainWindow());
            dialog.show();
            QLineEdit *title = dialog.findChild<QLineEdit *>("titleTagLineEdit");
            retype(title, "Changed");
            button(dialog, QDialogButtonBox::Reset)->click(); // Revert
            QCOMPARE(title->text(), QString("Keep Me"));
            QVERIFY(!button(dialog, QDialogButtonBox::Save)->isEnabled());
            retype(title, "Changed again");
            dialog.reject(); // closed without saving
            QVERIFY(dialog.savedFiles().isEmpty());
        }
        QCOMPARE(tagsOf(file).value("TITLE"), QStringList() << "Keep Me");
    }

    void tagEditorCancelInTheQuestionDoesNotSave()
    {
        NSettings::instance()->setValue("DisplayTagEditorConfirmDialog", true);
        QString file = makeTrack({{"TITLE", {"Keep Me Too"}}});
        {
            NTagEditorDialog dialog({file}, m_player->mainWindow());
            dialog.show();
            retype(dialog.findChild<QLineEdit *>("titleTagLineEdit"), "Changed");
            ModalCloser closer; // answers Cancel to "Do you want to save your changes?"
            button(dialog, QDialogButtonBox::Save)->click();
            QCOMPARE(closer.seen.size(), 1);
            QVERIFY(dialog.savedFiles().isEmpty());
        }
        QCOMPARE(tagsOf(file).value("TITLE"), QStringList() << "Keep Me Too");
        NSettings::instance()->setValue("DisplayTagEditorConfirmDialog", false);
    }

    // several tracks: shared values are shown, different ones are marked, and saving
    // changes only the field that was edited, on every track
    void tagEditorOnSeveralTracksChangesOnlyTheEditedField()
    {
        NSettings::instance()->setValue("DisplayTagEditorConfirmDialog", false);
        QStringList files = {
            makeTrack({{"TITLE", {"One"}}, {"ARTIST", {"Same"}}, {"GENRE", {"Techno"}}}),
            makeTrack({{"TITLE", {"Two"}}, {"ARTIST", {"Same"}}, {"GENRE", {"House"}}})};
        NTagEditorDialog dialog(files, m_player->mainWindow());
        QVERIFY(dialog.isValid());
        dialog.show();
        QLineEdit *artist = dialog.findChild<QLineEdit *>("artistTagLineEdit");
        QLineEdit *title = dialog.findChild<QLineEdit *>("titleTagLineEdit");
        QLineEdit *genre = dialog.findChild<QLineEdit *>("genreTagLineEdit");
        QLineEdit *album = dialog.findChild<QLineEdit *>("albumTagLineEdit");
        QVERIFY(artist && title && genre && album);
        QCOMPARE(artist->text(), QString("Same"));
        QCOMPARE(genre->text(), QString()); // differs: left empty, marked
        QCOMPARE(genre->placeholderText(), QString("(various)"));
        QVERIFY(!title->isEnabled()); // a title is per track

        retype(album, "Compilation");
        button(dialog, QDialogButtonBox::Save)->click();
        QCOMPARE(dialog.savedFiles().size(), 2);
        QCOMPARE(tagsOf(files.at(0)).value("ALBUM"), QStringList() << "Compilation");
        QCOMPARE(tagsOf(files.at(1)).value("ALBUM"), QStringList() << "Compilation");
        // the fields not edited keep each track's own value
        QCOMPARE(tagsOf(files.at(0)).value("GENRE"), QStringList() << "Techno");
        QCOMPARE(tagsOf(files.at(1)).value("GENRE"), QStringList() << "House");
        QCOMPARE(tagsOf(files.at(0)).value("TITLE"), QStringList() << "One");
        QCOMPARE(tagsOf(files.at(1)).value("TITLE"), QStringList() << "Two");
        QCOMPARE(tagsOf(files.at(1)).value("ARTIST"), QStringList() << "Same");
    }

    // through the player, as the menu opens it: the playlist shows the saved title
    void tagEditorSavesShowInThePlaylist()
    {
        NSettings::instance()->setValue("DisplayTagEditorConfirmDialog", false);
        QString file = makeTrack({{"TITLE", {"Before"}}});
        playlist()->setFiles({file});
        int title = column("Title");
        QCOMPARE(settledColumn(title), QStringList() << "Before");

        bool edited = false;
        QTimer::singleShot(200, this, [&]() {
            auto *dialog = qobject_cast<NTagEditorDialog *>(QApplication::activeModalWidget());
            if (!dialog) {
                return;
            }
            retype(dialog->findChild<QLineEdit *>("titleTagLineEdit"), "After");
            button(*dialog, QDialogButtonBox::Save)->click();
            edited = true;
            dialog->accept();
        });
        QElapsedTimer t;
        t.start();
        m_player->showTagEditor({file}); // modal: returns when the timer closed it
        QVERIFY2(edited, "the tag editor didn't open");
        QVERIFY(t.elapsed() < 10000);
        QCOMPARE(settledColumn(title, {"After"}), QStringList() << "After");
        playlist()->setFiles({});
    }

    // --- playing through a playlist ----------------------------------------------------

private:
    int playingRow()
    {
        NPlaylistWidgetItem *item = playlist()->playingItem();
        return item ? playlist()->row(item) : -1;
    }

    // a playlist of tracks of these lengths, with the player settings the tests expect
    QStringList playlistOf(const QList<double> &seconds)
    {
        NSettings::instance()->setValue("QuitWhenFinished", false);
        NSettings::instance()->setValue("LoopPlaylist", false);
        playlist()->setRepeatMode(false);
        QStringList files;
        for (double s : seconds) {
            files << makeTrack({}, s);
        }
        playlist()->setFiles(files);
        return files;
    }

    QStringList m_started; // files the engine started, in order

public slots: // not a test: QtTest only runs private slots
    void recordStarted(const QString &file, int)
    {
        if (!file.isEmpty()) {
            m_started << file;
        }
    }

private:
    void stopPlaying()
    {
        m_player->playbackEngine()->stop();
        playlist()->setRepeatMode(false);
        playlist()->setFiles({});
        QTest::qWait(100);
    }

private slots:
    void nextAndPreviousMoveThroughThePlaylist()
    {
        playlistOf({5, 5, 5});
        playlist()->playRow(0);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 5000);
        QCOMPARE(playingRow(), 0);
        playlist()->playNextItem();
        QTRY_COMPARE(playingRow(), 1);
        playlist()->playNextItem();
        QTRY_COMPARE(playingRow(), 2);
        playlist()->playPrevItem();
        QTRY_COMPARE(playingRow(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 5000);
        stopPlaying();
    }

    void eachTrackIsFollowedByTheNextUntilTheEnd_data()
    {
        QTest::addColumn<double>("seconds");
        QTest::newRow("handed over before the end") << 1.5;
        QTest::newRow("short, played after the end") << 0.4; // under a second: no hand-over
    }

    void eachTrackIsFollowedByTheNextUntilTheEnd()
    {
        QFETCH(double, seconds);
        playlistOf({seconds, seconds, seconds});
        bool finished = false;
        QMetaObject::Connection c = connect(playlist(), &NPlaylistWidget::playlistFinished,
                                            this, [&]() { finished = true; });
        playlist()->playRow(0);
        QTRY_COMPARE_WITH_TIMEOUT(playingRow(), 1, 8000);
        QTRY_COMPARE_WITH_TIMEOUT(playingRow(), 2, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(finished, 8000);
        disconnect(c);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackStopped, 2000);
        stopPlaying();
    }

    void repeatPlaysTheSameTrackAgain_data() { eachTrackIsFollowedByTheNextUntilTheEnd_data(); }

    void repeatPlaysTheSameTrackAgain()
    {
        QFETCH(double, seconds);
        QStringList files = playlistOf({seconds, 5});
        m_started.clear();
        // the interface has no Q_OBJECT of its own: connect by signature
        QVERIFY(connect(m_player->playbackEngine(), SIGNAL(mediaChanged(QString, int)), this,
                        SLOT(recordStarted(QString, int))));
        playlist()->setRepeatMode(true);
        playlist()->playRow(0);
        QTRY_VERIFY_WITH_TIMEOUT(m_started.count(files.at(0)) >= 3 || m_started.contains(files.at(1)),
                                 int(seconds * 4000) + 4000);
        disconnect(m_player->playbackEngine(), SIGNAL(mediaChanged(QString, int)), this,
                   SLOT(recordStarted(QString, int)));
        QVERIFY2(!m_started.contains(files.at(1)), "repeat went on to the next track");
        QCOMPARE(playingRow(), 0);
        stopPlaying();
    }

    // the missing track is the one marked as failed (it was the track before it)
    void aMissingTrackIsMarkedAsFailed()
    {
        QStringList files = playlistOf({5, 5, 5});
        QVERIFY(QFile::remove(files.at(1)));
        playlist()->playRow(0);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 5000);
        playlist()->playNextItem();
        QTRY_VERIFY_WITH_TIMEOUT(playlist()->itemAtRow(1)->data(N::FailedRole).toBool(), 5000);
        QVERIFY(!playlist()->itemAtRow(0)->data(N::FailedRole).toBool());
        QCOMPARE(playingRow(), 1);
        stopPlaying();
    }

    // the next track's file deleted while the one before plays: the app hung at the
    // hand-over. Now that track is marked failed and playback goes on to the one after.
    void aDeletedNextTrackIsSkipped_data() { eachTrackIsFollowedByTheNextUntilTheEnd_data(); }

    void aDeletedNextTrackIsSkipped()
    {
        QFETCH(double, seconds);
        QStringList files = playlistOf({seconds, 5, 5});
        playlist()->playRow(0);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 5000);
        QVERIFY(QFile::remove(files.at(1)));
        QTRY_COMPARE_WITH_TIMEOUT(playingRow(), 2, int(seconds * 1000) + 5000);
        QVERIFY(playlist()->itemAtRow(1)->data(N::FailedRole).toBool());
        QVERIFY(!playlist()->itemAtRow(2)->data(N::FailedRole).toBool());
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 3000);
        QCOMPARE(m_player->playbackEngine()->currentMedia(), files.at(2));
        stopPlaying();
    }

    // Cmd + scroll zooms the waveform (up to 4x); a click then seeks where the mouse is in
    // the zoomed view, the view keeps the playhead in sight, and a new track keeps the zoom
    void theWaveformZoomsAndAClickSeeksInTheZoomedView()
    {
        QStringList files = playlistOf({30, 30});
        NWaveformSlider *wave = m_player->mainWindow()->findChild<NWaveformSlider *>("waveformSlider");
        QVERIFY(wave);
        m_player->mainWindow()->show();
        playlist()->playRow(0);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 5000);
        m_player->playbackEngine()->pause();
        QTRY_COMPARE(m_player->playbackEngine()->state(), N::PlaybackPaused);

        auto scroll = [wave](QPoint angle, Qt::KeyboardModifiers modifiers) {
            QPointF at(wave->width() / 2.0, wave->height() / 2.0);
            QWheelEvent event(at, wave->mapToGlobal(at.toPoint()), QPoint(), angle, Qt::NoButton,
                              modifiers, Qt::NoScrollPhase, false);
            QApplication::sendEvent(wave, &event);
        };

        // a plain scroll isn't a zoom (it's the volume's)
        scroll(QPoint(0, 480), Qt::NoModifier);
        QCOMPARE(wave->zoom(), 1.0);

        // zoom in, no further than 4x
        for (int i = 0; i < 5; ++i) {
            scroll(QPoint(0, 480), Qt::ControlModifier); // Cmd on a Mac
        }
        QCOMPARE(wave->zoom(), 4.0);
        qreal start = wave->positionAt(0);
        QVERIFY2(qAbs(wave->positionAt(1) - start - 0.25) < 1e-6, "4x shows a quarter of the track");

        // a click a quarter of the way across seeks to that point of the zoomed view
        qreal target = wave->positionAt(0.25);
        QTest::mouseClick(wave, Qt::LeftButton, Qt::NoModifier, QPoint(wave->width() / 4, 5));
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(m_player->playbackEngine()->position() - target) < 0.02, 3000);
        QCOMPARE(wave->positionAt(0), start); // and the view stayed put

        // a sideways scroll moves the view along the track
        scroll(QPoint(-240, 0), Qt::NoModifier);
        QVERIFY(wave->positionAt(0) > start);

        // a seek out of view brings the view to the playhead
        m_player->playbackEngine()->setPosition(0.9);
        wave->setValue(0.9); // as the engine's position report does
        QTest::qWait(5100);  // the sideways scroll's pause in following
        wave->setValue(0.9);
        QVERIFY(wave->positionAt(0) <= 0.9 && wave->positionAt(1) >= 0.9);

        // the next track keeps the zoom and starts at its beginning
        playlist()->playRow(1);
        QTRY_COMPARE_WITH_TIMEOUT(playingRow(), 1, 5000);
        QCOMPARE(wave->zoom(), 4.0);
        QTRY_VERIFY_WITH_TIMEOUT(wave->positionAt(0) < 0.05, 3000);

        // and zooming all the way out shows the whole track again
        for (int i = 0; i < 5; ++i) {
            scroll(QPoint(0, -480), Qt::ControlModifier);
        }
        QCOMPARE(wave->zoom(), 1.0);
        QCOMPARE(wave->positionAt(0), 0.0);
        QCOMPARE(wave->positionAt(1), 1.0);
        stopPlaying();
    }

    // --- online radio, from a test station on 127.0.0.1 -----------------------------------

    void aRadioStationPlaysAndShowsWhatItPlays()
    {
        stopPlaying();
        TestRadioServer radio;
        m_player->openUrl(radio.url());
        QCOMPARE(playlist()->count(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 8000);
        QCOMPARE(playingRow(), 0);

        // the row takes the station's name; the player shows what it plays
        QTRY_COMPARE_WITH_TIMEOUT(playlist()->itemAtRow(0)->text(), QString("Test Radio"), 8000);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->trackInfo("%a - %t"), QString("Test Artist - First Song"),
                                  8000);
        QCOMPARE(m_player->trackInfo("%A"), QString("Test Radio"));
        QCOMPARE(m_player->trackInfo("{%d|live}"), QString("live")); // no length

        radio.title = "Other Artist - Second Song";
        QTRY_COMPARE_WITH_TIMEOUT(m_player->trackInfo("%t"), QString("Second Song"), 8000);
        // what "Copy Artist - Title" and "Search Online" use
        QCOMPARE(m_player->trackName(radio.url()), QString("Other Artist - Second Song"));

        // opening it again plays the row it already has
        m_player->openUrl(radio.url());
        QCOMPARE(playlist()->count(), 1);
        QVERIFY(!playlist()->itemAtRow(0)->data(N::FailedRole).toBool());
        stopPlaying();
    }

    static QByteArray png(const QColor &color)
    {
        QImage image(60, 60, QImage::Format_RGB32);
        image.fill(color);
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return data;
    }

    QColor coverColor() const
    {
        QImage cover = m_player->currentCover();
        return cover.isNull() ? QColor() : cover.pixelColor(cover.width() / 2, cover.height() / 2);
    }

    // a Radio.co station: the artwork of the song playing is on the station's status page
    void aRadioCoStationShowsTheSongsArtwork()
    {
        stopPlaying();
        TestRadioServer radio;
        auto status = [&radio](const QString &title, const QString &art) {
            radio.files["/stations/s1a2b3c/status"] = qMakePair(
                QByteArray("application/json"),
                QString("{\"status\":\"online\",\"current_track\":{\"title\":\"%1\","
                        "\"artwork_url\":\"%2.small\",\"artwork_url_large\":\"%2\"}}")
                    .arg(title, art)
                    .toUtf8());
        };
        radio.files["/art/red.png"] = qMakePair(QByteArray("image/png"), png(Qt::red));
        radio.files["/art/blue.png"] = qMakePair(QByteArray("image/png"), png(Qt::blue));
        status(radio.title, radio.url("/art/red.png"));
        qputenv("TRACKDECK_RADIOCO_TEST_HOST", QString("127.0.0.1:%1").arg(QUrl(radio.url()).port()).toUtf8());

        m_player->openUrl(radio.url("/s1a2b3c/listen"));
        QTRY_COMPARE_WITH_TIMEOUT(coverColor(), QColor(Qt::red), 15000);

        // the next song; the status page catches up a moment later
        radio.title = "Second Artist - Blue Song";
        QTest::qWait(1500);
        status(radio.title, radio.url("/art/blue.png"));
        QTRY_COMPARE_WITH_TIMEOUT(coverColor(), QColor(Qt::blue), 20000);

        stopPlaying();
        qunsetenv("TRACKDECK_RADIOCO_TEST_HOST");
    }

#ifndef _N_NO_UPDATE_CHECK_
    // The automatic update check sends this copy's version and system, and
    // nothing else, at most once a day; a check by hand sends neither; GitHub
    // answers when TrackDeck's server doesn't. Both are a local server here.
    void theUpdateCheckSendsOnlyVersionAndSystemOnceADay()
    {
        TestRadioServer server;
        const QString appVersion = QCoreApplication::applicationVersion(); // main() sets it, not the tests
        QCoreApplication::setApplicationVersion("1.3.7");
        const QString current = "1.3.7";
        const auto versionFile = qMakePair(QByteArray("text/plain"), (current + "\n").toUtf8());
        server.files["/v1/latest"] = versionFile;
        server.files["/VERSION"] = versionFile;
        server.files["/down"] = qMakePair(QByteArray("text/html"), QByteArray("<html>Error 1101</html>"));
        qputenv("TRACKDECK_UPDATE_URL", server.url("/v1/latest").toUtf8());
        qputenv("TRACKDECK_UPDATE_FALLBACK_URL", server.url("/VERSION").toUtf8());
        NSettings::instance()->setValue("UpdateCheckDay", "");
        NSettings::instance()->setValue("UpdateLatest", "");
        NUpdateChecker &checker = NUpdateChecker::instance();

        checker.checkOnline(true);
        QTRY_COMPARE_WITH_TIMEOUT(checker.version(), current, 10000);
        QCOMPARE(server.paths.size(), 1);
        QUrl sent("http://localhost" + server.paths.at(0));
        QCOMPARE(sent.path(), QString("/v1/latest"));
        QUrlQuery query(sent);
        QCOMPARE(query.queryItems().size(), 2);
        QCOMPARE(query.queryItemValue("v"), current);
        QVERIFY(QStringList({"mac", "windows", "linux"}).contains(query.queryItemValue("os")));

        // again the same day: nothing is sent, and what was found still shows
        checker.checkOnline(true);
        QTest::qWait(500);
        QCOMPARE(server.paths.size(), 1);
        QCOMPARE(checker.version(), current);

        // by hand: no version or system
        checker.checkOnline();
        QTRY_COMPARE_WITH_TIMEOUT(server.paths.size(), 2, 10000);
        QCOMPARE(server.paths.at(1), QString("/v1/latest"));
        QTRY_COMPARE_WITH_TIMEOUT(checker.version(), current, 10000);

        // TrackDeck's server answers with an error page: GitHub is asked
        qputenv("TRACKDECK_UPDATE_URL", server.url("/down").toUtf8());
        checker.checkOnline();
        QTRY_COMPARE_WITH_TIMEOUT(server.paths.size(), 4, 10000);
        QCOMPARE(server.paths.at(2), QString("/down"));
        QCOMPARE(server.paths.at(3), QString("/VERSION"));
        QTRY_COMPARE_WITH_TIMEOUT(checker.version(), current, 10000);

        qunsetenv("TRACKDECK_UPDATE_URL");
        qunsetenv("TRACKDECK_UPDATE_FALLBACK_URL");
        NSettings::instance()->setValue("UpdateCheckDay", "");
        QCoreApplication::setApplicationVersion(appVersion);
    }
#endif

    // a station that sends its artwork's address with the title (ICY StreamUrl)
    void aStationsOwnArtworkIsShown()
    {
        stopPlaying();
        TestRadioServer radio;
        radio.files["/art/green.png"] = qMakePair(QByteArray("image/png"), png(Qt::green));
        m_player->openUrl(radio.url());
        QTRY_COMPARE_WITH_TIMEOUT(m_player->trackInfo("%t"), QString("First Song"), 15000);
        QVERIFY(m_player->currentCover().isNull()); // none sent: no cover

        radio.streamUrl = radio.url("/art/green.png");
        radio.title = "Green Artist - Green Song";
        QTRY_COMPARE_WITH_TIMEOUT(coverColor(), QColor(Qt::green), 15000);

        // and back to a track: the station's artwork goes
        stopPlaying();
        playlistOf({5});
        playlist()->playRow(0);
        QTRY_VERIFY_WITH_TIMEOUT(m_player->currentCover().isNull(), 5000);
        stopPlaying();
    }

    // runs `act` on the next modal dialog, once it's open (exec() blocks the test meanwhile)
    void whenModal(std::function<void(QWidget *)> act)
    {
        QTimer *timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [timer, act]() {
            if (QWidget *modal = QApplication::activeModalWidget()) {
                timer->stop();
                timer->deleteLater();
                act(modal);
            }
        });
        timer->start(20);
    }

    QMenu *stationsMenu()
    {
        for (QMenu *menu : m_player->mainWindow()->findChildren<QMenu *>("RadioStationsMenu")) {
            return menu;
        }
        return nullptr;
    }

    QStringList stationsMenuTexts()
    {
        QStringList texts;
        QMenu *menu = stationsMenu();
        emit menu->aboutToShow(); // filled when it opens
        for (QAction *action : menu->actions()) {
            texts << action->text();
        }
        return texts;
    }

    // the stations listened to are kept, with a name, for the Radio Stations menu
    void stationsAreKeptForTheRadioStationsMenu()
    {
        stopPlaying();
        NSettings::instance()->setValue("RadioStations", QStringList());
        QVERIFY(stationsMenu());
        QCOMPARE(stationsMenuTexts().first(), QString("No stations yet"));

        // named in the Open URL dialog: the station's own name doesn't replace it
        TestRadioServer named;
        whenModal([&named](QWidget *dialog) {
            dialog->findChild<QLineEdit *>("urlLineEdit")->setText(named.url("/a"));
            dialog->findChild<QLineEdit *>("stationNameLineEdit")->setText("My Station");
            qobject_cast<QDialog *>(dialog)->accept();
        });
        m_player->showOpenUrlDialog();
        QCOMPARE(NRadioStations::list().size(), 1);
        QCOMPARE(NRadioStations::list().first().name, QString("My Station"));
        QTRY_COMPARE_WITH_TIMEOUT(m_player->trackInfo("%A"), QString("Test Radio"), 15000);
        QCOMPARE(NRadioStations::find(named.url("/a")).name, QString("My Station"));
        QCOMPARE(playlist()->itemAtRow(0)->text(), QString("My Station"));
        stopPlaying();

        // not named: it takes the station's own name once the station says it
        TestRadioServer other;
        other.stationName = "Other Radio";
        m_player->openUrl(other.url("/b"));
        QTRY_COMPARE_WITH_TIMEOUT(NRadioStations::list().first().name, QString("Other Radio"), 15000);
        QCOMPARE(NRadioStations::list().size(), 2);
        stopPlaying();

        // the menu: most recent first, then Open URL and Edit Stations
        QStringList texts = stationsMenuTexts();
        QCOMPARE(texts.mid(0, 2), QStringList() << "Other Radio" << "My Station");
        QVERIFY(texts.contains("Edit Stations..."));
        // a click plays it again, with its name
        for (QAction *action : stationsMenu()->actions()) {
            if (action->text() == "My Station") {
                action->trigger();
            }
        }
        QTRY_COMPARE(playingRow(), 0);
        QCOMPARE(playlist()->itemAtRow(0)->data(N::PathRole).toString(), named.url("/a"));
        QCOMPARE(playlist()->itemAtRow(0)->text(), QString("My Station"));
        QCOMPARE(NRadioStations::list().first().url, named.url("/a")); // back on top
        stopPlaying();

        // Edit Stations: rename one, remove the other
        whenModal([&named, &other](QWidget *dialog) {
            QTreeWidget *tree = dialog->findChild<QTreeWidget *>("stationsTree");
            QCOMPARE(tree->topLevelItemCount(), 2);
            for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                QTreeWidgetItem *item = tree->topLevelItem(i);
                if (item->text(1) == other.url("/b")) {
                    item->setText(0, "Renamed Radio");
                } else {
                    tree->setCurrentItem(item);
                    item->setSelected(true);
                }
            }
            dialog->findChild<QPushButton *>("removeStationButton")->click();
            qobject_cast<QDialog *>(dialog)->reject();
        });
        m_player->showEditStationsDialog();
        QCOMPARE(NRadioStations::list().size(), 1);
        QCOMPARE(NRadioStations::list().first().name, QString("Renamed Radio"));
        QVERIFY(NRadioStations::list().first().named);
        QVERIFY(NRadioStations::find(named.url("/a")).url.isEmpty());

        // at most 30 kept
        for (int i = 0; i < 35; ++i) {
            NRadioStations::remember(QString("http://radio%1.example/live").arg(i), QString(), false);
        }
        QCOMPARE(NRadioStations::list().size(), NRadioStations::Max);
        QCOMPARE(NRadioStations::list().first().url, QString("http://radio34.example/live"));
        NSettings::instance()->setValue("RadioStations", QStringList());
    }

    void aStationFileOpensItsStation()
    {
        stopPlaying();
        TestRadioServer radio;
        radio.stationName = "Station From File";

        // a .pls file opened like a track (from Finder, Explorer or the command line)
        QString pls = m_dir.filePath("station.pls");
        QFile f(pls);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(radio.pls());
        f.close();
        m_player->readMessage(pls);
        QTRY_COMPARE(playlist()->count(), 1);
        QCOMPARE(playlist()->itemAtRow(0)->data(N::PathRole).toString(), radio.url());
        QCOMPARE(playlist()->itemAtRow(0)->text(), QString("Station From File"));
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 8000);
        stopPlaying();

        // and the same file at a web address, as Open URL gets it
        m_player->openUrl(radio.url("/listen.pls"));
        QTRY_COMPARE_WITH_TIMEOUT(playlist()->count(), 1, 8000);
        QCOMPARE(playlist()->itemAtRow(0)->data(N::PathRole).toString(), radio.url());
        QTRY_COMPARE_WITH_TIMEOUT(m_player->playbackEngine()->state(), N::PlaybackPlaying, 8000);
        stopPlaying();
    }

    void aSavedPlaylistKeepsItsStations()
    {
        NPlaylistDataItem station("https://radio.example.com/live");
        station.title = "Example, the Station"; // a comma in the name
        station.duration = 0;
        NPlaylistDataItem track(makeTrack({}, 1));
        QString m3u = m_dir.filePath("with-station.m3u8");
        NPlaylistStorage::writeM3u(m3u, {station, track}, N::ExtM3u);

        QFile f(m3u);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString text = QString::fromUtf8(f.readAll());
        QVERIFY2(text.contains("#EXTINF:-1,Example, the Station\nhttps://radio.example.com/live\n"),
                 qPrintable(text));

        QList<NPlaylistDataItem> read = NPlaylistStorage::readM3u(m3u);
        QCOMPARE(read.size(), 2);
        QCOMPARE(read.at(0).path, QString("https://radio.example.com/live"));
        QCOMPARE(read.at(0).title, QString("Example, the Station"));
        QVERIFY(!read.at(0).failed);

        // the same station added twice is one row
        QList<NPlaylistDataItem> items = read;
        QCOMPARE(NPlaylistStorage::appendNew(items, {station}), 1);

        // and a station list from a web site, in both formats
        QList<NPlaylistDataItem> pls = NPlaylistStorage::parseStationList(
            "[playlist]\r\nNumberOfEntries=2\r\nFile1=http://a.example/1\r\nTitle1=One\r\n"
            "File2=http://b.example/2\r\nFile3=relative/file.mp3\r\nVersion=2\r\n");
        QCOMPARE(pls.size(), 2);
        QCOMPARE(pls.at(0).title, QString("One"));
        QCOMPARE(pls.at(1).title, QString("b.example/2"));
        QList<NPlaylistDataItem> list = NPlaylistStorage::parseStationList(
            "#EXTM3U\n#EXTINF:-1 tvg-logo=\"x.png\",Two\nhttps://c.example/stream\n");
        QCOMPARE(list.size(), 1);
        QCOMPARE(list.at(0).title, QString("Two"));
    }

    // --- the playlist window -------------------------------------------------------------

    void sortingCyclesAscendingDescendingOriginal()
    {
        QStringList titles = {"Track 2", "track 10", "Track 1", "B", "a", "C"};
        QStringList files;
        for (const QString &t : titles) {
            files << makeTrack({{"TITLE", {t}}, {"ARTIST", {"Artist"}}});
        }
        playlist()->setFiles(files);
        int title = column("Title");
        QVERIFY(title >= 0);
        QCOMPARE(settledColumn(title), titles);

        QStringList ascending = {"a", "B", "C", "Track 1", "Track 2", "track 10"};
        clickHeader(title);
        QCOMPARE(settledColumn(title, ascending), ascending); // numbers in names sort as numbers

        QStringList descending = ascending;
        std::reverse(descending.begin(), descending.end());
        clickHeader(title);
        QCOMPARE(settledColumn(title, descending), descending);

        clickHeader(title); // the third click puts the original order back
        QCOMPARE(settledColumn(title, titles), titles);
    }

    void numbersSortAsNumbersAndEmptyValuesGoLast()
    {
        QStringList files = {makeTrack({{"TITLE", {"slow"}}, {"BPM", {"90"}}}),
                             makeTrack({{"TITLE", {"none"}}}),
                             makeTrack({{"TITLE", {"fast"}}, {"BPM", {"174"}}}),
                             makeTrack({{"TITLE", {"mid"}}, {"BPM", {"128"}}})};
        playlist()->setFiles(files);
        int bpm = column("BPM"), title = column("Title");
        QVERIFY(bpm >= 0);
        settledColumn(title);
        clickHeader(bpm);
        QStringList up = {"slow", "mid", "fast", "none"};
        QCOMPARE(settledColumn(title, up), up);
        clickHeader(bpm);
        QStringList down = {"fast", "mid", "slow", "none"}; // empty last both ways
        QCOMPARE(settledColumn(title, down), down);
        clickHeader(bpm);
    }

    void sortingALongPlaylistDoesNotFreezeTheWindow()
    {
        QStringList files;
        for (int i = 0; i < 1000; ++i) {
            files << makeTrack({}, 0.02);
        }
        playlist()->setFiles(files); // only the rows on screen get read now
        QTest::qWait(100);
        int title = column("Title");

        QElapsedTimer call;
        call.start();
        clickHeader(title);
        qint64 blocked = call.elapsed();
        QElapsedTimer all;
        all.start();
        settledColumn(title);
        QTRY_VERIFY_WITH_TIMEOUT(playlist()->viewport()->cursor().shape() != Qt::BusyCursor, 30000);
        qInfo("click returned after %lld ms; reading and sorting 1000 rows took %lld ms more",
              blocked, all.elapsed());
        // the click hands the reading to slices of at most 25 ms between repaints
        QVERIFY2(blocked < 100, qPrintable(QString("the window was blocked for %1 ms").arg(blocked)));
        clickHeader(title);
        clickHeader(title);
        playlist()->setFiles({});
        for (const QString &f : files) {
            QFile::remove(f);
        }
    }

    void shuffleKeepsEveryTrack()
    {
        QStringList files;
        for (int i = 0; i < 30; ++i) {
            files << makeTrack();
        }
        playlist()->setFiles(files);
        playlist()->shufflePlaylist();
        QStringList after;
        for (int row = 0; row < playlist()->count(); ++row) {
            after << playlist()->itemAtRow(row)->data(N::PathRole).toString();
        }
        QCOMPARE(after.size(), files.size());
        QVERIFY(after != files); // 1 in 30! to fail by chance
        std::sort(after.begin(), after.end());
        QStringList sorted = files;
        std::sort(sorted.begin(), sorted.end());
        QCOMPARE(after, sorted);
    }

    void aMissingTrackIsReadOnceItTurnsUp()
    {
        QString path = m_dir.filePath("testApp-later.wav");
        playlist()->setFiles({path});
        int title = column("Title");
        QTRY_COMPARE(columnTexts(title).value(0), QString("testApp-later.wav")); // the file name
        // the drive comes back
        QString made = makeTrack({{"TITLE", {"Back Again"}}});
        QVERIFY(QFile::rename(made, path));
        QTRY_COMPARE_WITH_TIMEOUT(columnTexts(title).value(0), QString("Back Again"), 8000);
    }

    void moveToTrashCancelKeepsTheTracks()
    {
        QStringList files = {makeTrack(), makeTrack(), makeTrack()};
        playlist()->setFiles(files);
        playlist()->itemAtRow(0)->setSelected(true);
        playlist()->itemAtRow(2)->setSelected(true);
        NAction *trash = m_player->findChild<NAction *>("MoveToTrashAction");
        QVERIFY(trash);

        NSettings::instance()->setValue("DisplayMoveToTrashConfirmDialog", true);
        {
            ModalCloser closer; // answers Cancel
            qInfo("Move To Trash with the question: answering Cancel");
            trash->trigger();
            qInfo("question answered: %s", qPrintable(closer.seen.join(" | ")));
            QCOMPARE(closer.seen.size(), 1);
        }
        QCOMPARE(playlist()->count(), 3); // was: Cancel removed the selected tracks
        for (const QString &f : files) {
            QVERIFY(QFile::exists(f));
        }

        // Linux has no system Trash here: a custom command moves the files into a folder
        QDir(m_dir.path()).mkpath("trash");
        NSettings::instance()->setValue("CustomTrash", true);
        NSettings::instance()->setValue("CustomTrashCommand",
                                        QString("mv '%p' '%1/'").arg(m_dir.filePath("trash")));
        NSettings::instance()->setValue("DisplayMoveToTrashConfirmDialog", false);
        qInfo("Move To Trash without the question");
        {
            ModalCloser closer; // nothing should ask; if something does, say what
            trash->trigger();
            QVERIFY2(closer.seen.isEmpty(), qPrintable("unexpected: " + closer.seen.join(" | ")));
        }
        qInfo("trashed");
        QCOMPARE(playlist()->count(), 1); // was: trashed tracks stayed in the playlist
        QCOMPARE(playlist()->itemAtRow(0)->data(N::PathRole).toString(), files.at(1));
        QVERIFY(!QFile::exists(files.at(0)));
        QVERIFY(!QFile::exists(files.at(2)));
        playlist()->setFiles({});
    }

    void cleanupTestCase()
    {
        delete m_player;
#ifdef Q_OS_MAC
        // take our test files back out of the user's Trash
        QDir trash(QDir::home().filePath(".Trash"));
        QString ours = QString("testApp-%1-*").arg(QCoreApplication::applicationPid());
        for (const QString &name : trash.entryList(QStringList() << ours, QDir::Files)) {
            QFile::remove(trash.filePath(name));
        }
#endif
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
    child = args.indexOf("--child-language");
    if (child > 0) {
        QApplication app(argc, argv);
        return runLanguageChild(args.value(child + 1), args.value(child + 2));
    }

    // the test process itself never uses the real settings either
    QTemporaryDir own;
    qputenv("TRACKDECK_SETTINGS_DIR", own.path().toLocal8Bit());
    // play into nothing, at real speed: CI machines have no sound card
    qputenv("TRACKDECK_AUDIO_SINK", "fakesink");
    QApplication app(argc, argv);
    // sorting follows the language; test with one (a bare container has none)
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    prepareSettingsDir(own.path());
    TestApp test;
    return QTest::qExec(&test, argc, argv);
}

#include "testApp.moc"
