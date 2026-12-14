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

#ifndef N_PLAYER_H
#define N_PLAYER_H

#include <QHash>
#include <QImage>
#include <QSystemTrayIcon>
#include <QWidget>

#include "global.h"
#include "playlistDataItem.h"

struct NTrackAnalysis;
class NLogDialog;
class NMainWindow;
class NPlaybackEngineInterface;
class NPlaylistWidget;
class NSpectrumWidget;
class NLevelMeter;
class NPlatterWidget;
class NWaveformSlider;
class NCoverWidget;
class NCoverReaderInterface;
class NVolumeSlider;
class NPreferencesDialog;
class NAboutDialog;
class NScriptEngine;
class NSettings;
class NTrackInfoReader;
class NTrackInfoWidget;
class QMenu;
class NActionManager;
class QString;
class QLabel;
class QTimer;
class NTagReaderInterface;

class NPlayer : public QWidget
{
    Q_OBJECT

private:
    void rememberPlaylist(const QString &file); // current playlist file + recents
    NSettings *m_settings;
    NActionManager *m_actionManager;
    NScriptEngine *m_scriptEngine;
    NMainWindow *m_mainWindow;
    NCoverWidget *m_coverWidget;
    NCoverReaderInterface *m_coverReader;
    NWaveformSlider *m_waveformSlider;
    NSpectrumWidget *m_spectrumWidget;
    QList<NLevelMeter *> m_levelMeters;
    NPlatterWidget *m_platterWidget;
    QString m_keyNotation; // as last applied, to notice changes
    NPreferencesDialog *m_preferencesDialog;
    NAboutDialog *m_aboutDialog;
    NVolumeSlider *m_volumeSlider;
    NTrackInfoReader *m_trackInfoReader;
    NPlaybackEngineInterface *m_playbackEngine;
    NPlaylistWidget *m_playlistWidget;
    NTrackInfoWidget *m_trackInfoWidget;
    NLogDialog *m_logDialog;
    QSystemTrayIcon *m_systemTray;
    QLabel *m_noticeLabel = nullptr; // message over the window, see showNotice()
    QTimer *m_noticeTimer = nullptr;
    QTimer *m_trayClickTimer;
    QTimer *m_settingsSaveTimer;
    QTimer *m_writeDefaultPlaylistTimer;
    bool m_trayIconDoubleClickCheck;

    bool eventFilter(QObject *obj, QEvent *event);

public:
    // the app's colours for the system's light or dark mode (called again when it switches)
    void refreshPalette();

private:
    void writePlaylist(const QString &file, N::M3uExtention ext);

    void connectSignals();
    void loadCoverArt(const QString &file);
    int missingTempoKey(const QString &file);
    void prepareBpmDetection(const QString &file);
    void prepareAnalysis(const QString &file);
    void updateClipMarks(const QString &file);
    void startNextScan();
    void finishScans();

    // tracks queued by "Analyse" in the playlist menu, scanned one at a time
    QStringList m_scanQueue;
    QString m_scanFile;
    bool m_scanBpm = false;
    int m_scanTotal = 0;
    int m_scanDone = 0;
    int m_scanFailed = 0; // couldn't be decoded, or stalled
    void applyVisualiserSettings();

    void loadDefaultPlaylist();
    void loadSettings();
    void applySettings();
    void saveSettings();
    void savePlaybackState();

public:
    NPlayer();
    ~NPlayer();
    NMainWindow *mainWindow();
    NPlaybackEngineInterface *playbackEngine();
    NPlaylistWidget *playlistWidget();
    NTagReaderInterface *tagReader();
    NCoverWidget *coverWidget();
    NSettings *settings();

private slots:
    void on_playbackEngine_mediaChanged(const QString &path, int);
    void on_playbackEngine_mediaFailed(const QString &, int);
    void on_playbackEngine_stateChanged(N::PlaybackState state);
    void on_playlist_addMoreRequested();

    void on_mainWindow_closed();
    void on_mainWindow_scrolled(int delta);
    void on_trayIcon_activated(QSystemTrayIcon::ActivationReason reason);
    void on_trayClickTimer_timeout();
    void trayIconCountClicks(int clicks);
    void handleBpmDetected(const QString &file, qreal bpm, const QString &key);
    void handleAnalysisDetected(const QString &file, const NTrackAnalysis &analysis);
    void handleScanFinished(const QString &file, const NTrackAnalysis &analysis, qreal bpm,
                            const QString &key, bool ok);
    // online radio: the station's name and "now playing" title, and its buffer
    void on_playbackEngine_streamTagsChanged(const QString &url, const QVariantMap &tags);
    void on_playbackEngine_bufferingChanged(int percent);

public slots:
    void quit();
    void playPause();
    void toggleWindowVisibility();
    void showAboutDialog();
    void showPreferencesDialog();
    void showTagEditor(const QStringList &files);
    // measure loudness, dynamic range and clipping of these tracks in the background
    void scanTracks(const QStringList &files);
    bool isScanning() const { return !m_scanFile.isEmpty() || !m_scanQueue.isEmpty(); }
    void cancelScans();
    // "Artist - Title" of a file (the file name when it has no tags)
    QString trackName(const QString &file);
    void copyTrackNames(const QStringList &files);
    void searchOnline(const QStringList &files);
    void showOpenFileDialog();
    void showOpenDirDialog();
    // online radio: asks for a station's web address (or its .pls/.m3u station file's)
    void showOpenUrlDialog();
    // adds the station (or the stations in a station file at that address) and plays it;
    // a name given is the one it's kept with in the Radio Stations menu
    void openUrl(const QString &url, const QString &name = QString());
    // rename or remove the stations kept for the Radio Stations menu
    void showEditStationsDialog();
    void showSavePlaylistDialog(); // "Save Playlist As..."

    // playlists kept as .m3u8 files in a playlists folder >>
    QString playlistsFolder() const;
    QStringList savedPlaylists() const;   // files in the playlists folder
    QStringList recentPlaylists() const;  // most recent first, existing files only
    void showOpenPlaylistDialog();
    void openPlaylist(const QString &file); // replace or add, per Preferences
    void savePlaylist();                    // to the current playlist file, else Save As
    void addSelectionToPlaylist(const QString &file);
    void addSelectionToNewPlaylist();
    // <<
    void showToolTip(const QString &text);
    // a message over the main window that stays for a few seconds, whatever the mouse does
    void showNotice(const QString &text, int msec = 4000);
    void showContextMenu(const QPoint &pos);
    void showPlaylistContextMenu(const QPoint &pos);
    void readMessage(const QString &str);
    bool revealInFileManager(const QString &file, QString *error) const;

    // For skin scripts: format track info (e.g. "%t", "%a", "{%M BPM}") for the
    // current media. Returns an empty string when nothing is loaded.
    QString trackInfo(const QString &format);
    // For skin scripts: path of a blurred, darkened copy of the current cover
    // (empty when there's no cover or the feature is off)
    QString ambientImage() const { return m_ambientImagePath; }
    // the cover shown now (a track's, or a station's artwork); empty when there's none
    QImage currentCover() const { return m_currentCover; }

signals:
    void ambientImageChanged(const QString &path);
    // the playing track's details changed without a track change (e.g. its
    // BPM was just detected); skins refresh their track labels
    void trackInfoChanged();

private:
    NTrackInfoReader *m_skinTrackInfoReader;
    QImage m_currentCover;
    QString m_ambientImagePath;
    QString m_speedMedia; // the track the playback speed was last set for
    int m_ambientImageCounter = 0;
    void updateAmbientImage();

    // online radio >>
    class QNetworkAccessManager *m_network = nullptr;
    class QNetworkAccessManager *network();
    bool m_buffering = false;
    QString m_artworkFor; // the station and song the cover is for
    QHash<QString, QImage> m_artworkCache;
    void updateStreamArtwork(const QString &url, const QVariantMap &tags);
    void fetchRadioCoArtwork(const QString &status, const QString &title, const QString &key,
                             int attempt);
    void fetchArtwork(const QString &url, const QString &key);
    void showCover(const QImage &image);
    void fetchStationList(const QString &url, const QString &name);
    void addStations(QList<NPlaylistDataItem> stations, const QString &name = QString());
    // <<
};

#endif
