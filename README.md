<img src="src/icons/icon.svg" width="96" alt="TrackDeck icon">

# TrackDeck

**TrackDeck** is a free music player for previewing and sorting your tracks. It has an RGB waveform, a live spectrum visualiser, BPM and key detection, loudness, dynamic range and clipping analysis, tag-based playlist columns and a modern dark skin. It's based on [Nulloy](https://github.com/nulloy/nulloy) by Sergey Vlasov and is released under the same [GPL-3.0](LICENSE.GPL3) licence.

**Download:** builds for **macOS on Apple Silicon (macOS 15 Sequoia+)**, **macOS on Intel (macOS 12 Monterey+)**, **Windows 10/11 (x64)** and **Linux (x86-64)** are in the [releases](https://github.com/khoshekh-dj/trackdeck/releases). For other older Macs, see [Older Macs](#older-macs) below.
- macOS: open the `.dmg` and drag TrackDeck to Applications. The app isn't notarized, so the first time, right-click it and choose **Open**. Settings and the playlist are kept in `~/Library/Application Support/TrackDeck`, so updates leave them alone. (Up to 1.3.3 they were inside the app; to bring them over, open the new version from the `.dmg` once before replacing the old one in Applications.)
- macOS with [Homebrew](https://brew.sh): `brew install --cask khoshekh-dj/trackdeck/trackdeck`, then `brew upgrade --cask trackdeck` for updates. Homebrew asks you to trust the tap the first time. It picks the right build for your Mac (macOS 12 or newer) and opens without the right-click step.
- Windows: an installer (`…-Setup.exe`) or a portable `.zip`. The installer installs just for you, with no admin password, and adds TrackDeck to the Start menu; settings go in `%AppData%\TrackDeck`. The `.zip` runs from anywhere, e.g. a USB stick: unzip it and run `TrackDeck\TrackDeck.exe`; it keeps its settings in the same folder. If SmartScreen warns about either, choose **More info → Run anyway**.
- Windows with a package manager: `winget install Khoshekh.TrackDeck` (the installer), or with [Scoop](https://scoop.sh): `scoop bucket add trackdeck https://github.com/khoshekh-dj/scoop-trackdeck`, then `scoop install trackdeck/trackdeck` (the portable version; settings go in `%AppData%\TrackDeck` from 1.3.4).
- Linux (from 1.3.6): an AppImage for x86-64 that runs on Ubuntu 22.04, Debian 12, Fedora 36 or newer (glibc 2.35+). Make it executable and run it, nothing to install: `chmod +x TrackDeck-*-Linux-x86_64.AppImage`, then `./TrackDeck-*-Linux-x86_64.AppImage`. AppImages need FUSE 2 (Ubuntu 24.04: `sudo apt install libfuse2t64`, 22.04: `libfuse2`), or run it with `--appimage-extract-and-run`. Settings are kept in `~/.trackdeck`.

**Feedback:** report a bug or suggest an idea with the [feedback form](https://khoshekh-dj.github.io/trackdeck/feedback.html) (no account needed; also in TrackDeck's menu as **Send Feedback...**), or [open an issue](https://github.com/khoshekh-dj/trackdeck/issues).

## Features

### Modern skin
A dark design with large cover art, the title, artist and album, a BPM · kbps · kHz line, a rounded waveform, centred controls and a clean playlist. This is the default skin.
- **Accent colour:** choose from presets (electric blue, neon green, pink, orange, purple, red, teal) or pick your own in Preferences → Track Information.
- **Album art as the background:** the current track's cover, blurred and darkened, fills the window behind the player.
- **Khoshekh skin:** the same layout in a deep teal and cream palette.
- **Booth skin:** graphite panels and a black player screen with segment-display BPM and time-remaining readouts, the key, and round backlit buttons. Its accent follows your accent colour.
- **Mixer skin:** a black chassis with a channel strip with left and right LED level meters and a fader for the volume. The visualiser shows as LED segments and the buttons are rubber pads.
- **Turntable skin:** a brushed silver deck with the cover art as the record label on a platter with strobe dots, a ±8 % pitch fader that changes the playback speed, and a big start/stop button. BPM and time remaining follow the pitch, and each new track starts back at 0 %.
- **Graphite skin:** brushed graphite hardware with an amber display: a TRACKDECK nameplate, segment-display BPM and time-remaining readouts, bevelled keys that light up along the bottom when on, a ridged volume knob, and amber text in a black playlist. Its accent follows your accent colour.
- **Retro skin:** bevelled grey panels and a green-on-black display, a tribute to the desktop players of the late '90s.

To switch skins, use Preferences → General → Skin, then restart TrackDeck.

![TrackDeck in the Modern skin: album art as the background, the curve visualiser, the RGB waveform and the playlist columns](docs/screenshots/main-window.jpg)

![TrackDeck in the teal Khoshekh skin with the mirrored visualiser](docs/assets/khoshekh.jpg)

### RGB waveform
The waveform is coloured by frequency, with bass in red, mids in green and highs in blue. Preferences → Track Information → *Waveform style* offers RGB (balanced), Vivid RGB, 3-Band (low, mid and high bands overlaid in blue, amber and white), Blue (one blue that whitens with more treble), your accent colour, or the skin's single colour. The visualiser follows the same choice.

To zoom in up to 4x, use Cmd + scroll (Ctrl + scroll on Windows and Linux) or pinch on a Mac trackpad. The view follows the playhead, and a sideways scroll moves along the track.

![RGB waveform](docs/screenshots/rgb-waveform.jpg)

### Live spectrum visualiser
A real-time frequency display, like a graphic EQ, to the right of the track info. The bars are timed to what you hear, not to what has just been decoded. Preferences → Visualiser lets you choose:
- the style: bars, LED segments, mirrored or a smooth curve
- how many bars, how sensitive they are, how much the treble is boosted, and how fast they fall
- 30 or 60 frames per second, with or without peak caps
- colours that follow the waveform, use your accent colour, or a custom bass-to-treble gradient

It uses about 7% of one CPU core at 30 frames per second on an Apple Silicon Mac. To turn it off, untick *Show the live spectrum visualiser*.

![Visualiser: bars with peak caps](docs/assets/vis-bars.jpg)
![Visualiser: LED segments](docs/assets/vis-segments.jpg)
![Visualiser: mirrored bars](docs/assets/vis-mirrored.jpg)
![Visualiser: smooth curve](docs/assets/vis-curve.jpg)

### BPM and key detection
For tracks without a BPM or key tag, TrackDeck works out what's missing the first time you play them: the tempo with [aubio](https://aubio.org), checked against a second estimate so drum & bass comes out at full speed (174, not 87), and the key with [QM-DSP](https://github.com/c4dm/qm-dsp). Results appear in the BPM and Key columns and on the track info line with a `*` (for example `126.1*`, `8A*`), so you can tell them from tags, and they're remembered, so each track is analysed only once. Tags always win. On our test tracks the detected key matched the key tag exactly about 7 times in 10, and was one step round the Camelot wheel in most of the rest. Tracks of 15 minutes or longer are skipped, because they're most likely DJ mixes. To turn it off, untick Preferences → Track Information → *Detect BPM and key for tracks without tags*.

### Loudness, dynamic range and clipping
While a track loads, TrackDeck measures its integrated loudness (LUFS, as streaming services use), its dynamic range (DR) and how much of it is clipped. The LUFS, DR and Clipped columns show the results, and clipped passages are marked in red on the waveform, brighter where there's more clipping. To analyse tracks before playing them, select them and right-click → **Analyse Tracks**; it runs in the background, and **Stop Analysing** in the same menu stops it. Preferences → Track Information sets the longest track to analyse automatically (15 minutes to no limit) or turns it off; Analyse Tracks ignores that limit.

### Playlist columns
The playlist can show columns from your tags and TrackDeck's analysis: Artist, Title, Album, Genre, Key, Label, BPM, Year, Track, Bitrate, Duration, LUFS, DR, Clipped and Format (MP3, FLAC, AIFF…). In Preferences → Track Information, tick the columns you want and drag them into order. Columns are resizable. Click a column header to sort by it, click again to reverse, and a third time to go back to the original order; numbers in names sort as numbers ("Track 2" before "Track 10"). To turn columns off, untick *Show playlist as columns*.

Keys can be shown as they're tagged, in Camelot notation (8A, 8B) or as musical names (Am, C): Preferences → Track Information → *Key notation*. TrackDeck reads Camelot, Open Key (1m) and names such as F# minor, and converts between them. The playlist, the skins and the window title follow the setting.

![Playlist columns with Genre, BPM, Key and Label, sorted by key](docs/assets/keysort.jpg)

<img src="docs/screenshots/preferences.jpg" width="420" alt="Preferences, Track Information tab: columns to show, BPM detection, waveform colours and accent colour">

### Playlists
Save the current list as a playlist (**Save Playlist As…**, Shift+Cmd+S), open one (**Open Playlist…**, Cmd+L, or **Open Recent Playlist**), and right-click tracks to **Add to Playlist ▸** an existing playlist or a new one, without leaving the list you're on. Playlists are `.m3u8` files in `~/Music/TrackDeck Playlists` (configurable in Preferences → General), so rekordbox, Serato, Engine DJ and most players can import them. When opening a playlist, TrackDeck asks whether to replace the current list or add to it; Preferences sets a default. **Save Playlist** (Cmd+S) updates the playlist you opened.

### Online radio
**Open URL…** (Cmd+U) plays an internet radio station from its web address, or from its `.pls`/`.m3u` station file. Station files also open like tracks, and station links can be dragged in from a web browser. TrackDeck shows the station's name, the artist and title it's playing, its genre and bitrate, and the artwork of the song when the station offers it (stations that send a picture with each title, and Radio.co stations). HTTP, HTTPS and HLS streams work.

Stations you've listened to are kept under **Radio Stations ▸** in the menu, most recent first, so one click plays one again. Give a station your own name in Open URL, or keep the name the station gives itself; **Edit Stations…** renames and removes them. Stations can be saved in playlists like tracks.

### Tag editor
Select one or more tracks, right-click and choose **Tag Editor** (F4). For one track you can edit every tag, including the raw ones. For several tracks, type into a field such as Genre, Label or Album artist and it changes on all of them. Fields marked *(various)* differ between the tracks and stay as they are unless you type a new value. Titles and track numbers are edited one track at a time.

The fields are Title, Artist, Album, Album artist, Remixer, Date, Genre, BPM, Key, Label, Comment, Composer, Copyright, URL and Encoded by. Each format gets its own tag standard: ID3v2 for MP3, AIFF and WAV; Vorbis comments for FLAC, Ogg and Opus; and iTunes atoms for M4A. MP3 tags are written as **ID3v2.3**, the version DJ software, CDJs and Windows read most reliably; Preferences → Track Information can switch to ID3v2.4. Saving only changes the tags you edited. Cover art and the data DJ software keeps in the file are left as they are, including Serato cue points and Traktor analysis. Tracks that are still in iCloud Drive or OneDrive and not downloaded are left out, so the app doesn't freeze while they download.

![The tag editor with 4 tracks selected: shared fields filled in, differing ones marked (various)](docs/screenshots/tag-editor.jpg)

### Also
- **Copy and search:** right-click → **Copy Artist - Title** puts the selected tracks on the clipboard, one per line; **Search Online** searches the web for the first one.
- **Move To Trash** asks once for the whole selection and warns when files are in iCloud Drive or OneDrive, where the Trash removes them from every device.
- **Formats:** MP3, AAC/M4A, Apple Lossless (ALAC), FLAC, WAV, AIFF, Ogg Vorbis, Opus, WMA, AC3 and more. WavPack works on Windows.
- **Mac media keys and Now Playing:** F7, F8 and F9, headphone buttons and Control Center can play, pause and skip tracks.
- **Window stays reachable:** if TrackDeck was last closed on a display that's no longer connected, it opens on your main screen.
- **Dark pop-up menus** in the Modern skin.
- **Languages:** TrackDeck is in English. German, French and Spanish translations can be chosen in Preferences → Language; they're machine translations that a native speaker hasn't checked yet, and corrections are welcome. Korean, Lithuanian, Dutch, Polish, Russian, Ukrainian and Chinese are partial translations from Nulloy, with the rest of the text in English.
- **Crash fix:** blank global shortcuts were registered as the "A" key system-wide, which made typing "a" pop up the player and could crash it.

### Privacy and the update check
TrackDeck collects nothing about you or your music. With **Preferences → General → Automatically check for updates** on (the default), it asks once a day whether there's a new version, and sends only its own version number and system (Mac, Windows or Linux). The server adds one to a count for that day, version and system, and keeps nothing else: no IP address, ID or cookie, and no request logs. The counts are public at [stats.trackdeck.workers.dev/v1/stats](https://stats.trackdeck.workers.dev/v1/stats); the server's code is in [`stats/`](stats). Turn the setting off and nothing is sent; **Check now** asks for the latest version without sending either.

## Credits and licence

- TrackDeck is a fork of [Nulloy](https://github.com/nulloy/nulloy), Copyright (C) 2010-2024 Sergey Vlasov. TrackDeck modifications are copyright (C) 2026 Khoshekh.
- TrackDeck is free software under the [GNU GPL v3](LICENSE.GPL3).
- Skins are CC-BY-SA 3.0. The Modern, Khoshekh, Booth, Mixer, Retro, Turntable and Graphite skins build on the skin scripts of Nulloy's Metro, Silver and Slim skins by Sergey Vlasov.
- The Graphite skin's look is inspired by the [MacAmp Graphite skin](https://github.com/alexrel/macamp-skins) by AlexReL (MIT); it is drawn anew, nothing is copied from it.
- The Booth, Mixer and Graphite skins include the [DSEG7](https://github.com/keshikan/DSEG) font by keshikan, under the SIL Open Font License 1.1 (`src/skins/booth/DSEG-LICENSE.txt`, `src/skins/mixer/DSEG-LICENSE.txt`, `src/skins/graphite/DSEG-LICENSE.txt`).
- BPM detection uses [aubio](https://aubio.org) (GPL-3.0).
- Key detection uses [QM-DSP](https://github.com/c4dm/qm-dsp) by the Centre for Digital Music, Queen Mary University of London (GPL-2.0-or-later), with kissfft (BSD-3-Clause), in `3rdParty/qm-dsp`.
- Made with AI assistance (Claude), directed, reviewed and tested by Khoshekh.
- "Nulloy" is the name of the original project. TrackDeck is not affiliated with or endorsed by it.
- The macOS, Windows and Linux builds bundle Qt, GStreamer, TagLib, aubio, QM-DSP and their dependencies. Their licences are in `TrackDeck.app/Contents/Resources/Licenses` on macOS and in the `licenses` folder on Windows; the AppImage has TrackDeck's and QM-DSP's in `usr/share/licenses`.

## Build Instructions

<details>
<summary>Windows</summary>

TrackDeck builds on Windows with [MSYS2](https://www.msys2.org/), the same way the release builds are made.

### Prerequisites

Install MSYS2, open the **MSYS2 UCRT64** shell and install the toolchain and libraries:

```sh
pacman -S --needed make zip git \
  mingw-w64-ucrt-x86_64-{toolchain,qt5-base,qt5-script,qt5-svg,qt5-tools,qt5-winextras} \
  mingw-w64-ucrt-x86_64-{gstreamer,gst-plugins-base,gst-plugins-good,gst-plugins-bad,gst-plugins-ugly,gst-libav} \
  mingw-w64-ucrt-x86_64-{taglib,aubio,imagemagick,librsvg,pkgconf,ntldd,ffmpeg}
```

### Build & Run TrackDeck

In the same shell:

```sh
cd trackdeck
QMAKE=$(command -v qmake-qt5 || command -v qmake) \
LRELEASE=$(command -v lrelease-qt5 || command -v lrelease) \
./configure
make -j"$(nproc)"
```

### Windows packaging

To build a portable `TrackDeck` folder and `.zip` that run without MSYS2:

```sh
scripts/package-windows.sh "$PWD/dist/TrackDeck-windows"
# -> dist/TrackDeck-windows.zip
```

The script copies Qt, an audio-only set of GStreamer plugins and every DLL they need, and collects their licences.

To build the installer from that folder, install [Inno Setup 6](https://jrsoftware.org/isinfo.php) and run, from a Windows command prompt:

```bat
"C:\Program Files (x86)\Inno Setup 6\ISCC.exe" /DAppVersion=1.3.2 scripts\windows-installer.iss
:: -> dist\TrackDeck-1.3.2-Windows-x64-Setup.exe
```

Release builds make both on GitHub Actions; see `.github/workflows/windows.yml`.
</details>

<details>
<summary>macOS</summary>

### Prerequisites
* Xcode Command Line Tools
* MacPorts http://www.macports.org/ or HomeBrew https://brew.sh/

### Environment

Install Xcode Command Line Tools:

```sh
xcode-select --install
```

### Dependences

First install either MacPorts or HomeBrew.

### MacPorts

After installing MacPorts:

```sh
sudo port install pkgconfig qt5 qt5-qtscript qt5-qttools gstreamer1 gstreamer1-gst-plugins-base taglib aubio ImageMagick librsvg
export PATH=/opt/local/libexec/qt5/bin:$PATH
# install extra GStreamer plugins for more audio formats
sudo port install gstreamer1-gst-plugins-good gstreamer1-gst-plugins-bad gstreamer1-gst-plugins-ugly

cd trackdeck
./configure
make
open TrackDeck.app
```

### HomeBrew

After installing HomeBrew:

```sh
brew install pkgconfig qt5 gstreamer gst-plugins-base taglib aubio imagemagick librsvg
export PATH=/usr/local/opt/qt/bin:$PATH
# install extra GStreamer plugins for more audio formats
brew install gst-plugins-good gst-plugins-bad gst-plugins-ugly

cd trackdeck
./configure
make
open TrackDeck.app
```

On Apple Silicon, Homebrew installs Qt 5 as `qt@5` under `/opt/homebrew`. Use these steps instead:

```sh
brew install qt@5 gstreamer taglib aubio imagemagick librsvg
export PATH="$(brew --prefix qt@5)/bin:$PATH"
./configure
make
```

### macOS packaging

To build a standalone `TrackDeck.app` and `TrackDeck.dmg` that run without Homebrew, start from a Homebrew build as above:

```sh
scripts/package-mac.sh "$PWD/TrackDeck.app" "$PWD/dist/TrackDeck"
# -> dist/TrackDeck.dmg
```

The script:
- bundles Qt, aubio and an audio-only set of GStreamer plugins
- strips local settings and playlists
- checks that nothing still depends on Homebrew
- ad-hoc signs the app

The result is not notarized, so on first launch right-click the app and choose **Open**. It runs on the same CPU architecture as the Homebrew it was built from.

### Older Macs

The Apple Silicon build needs macOS 15 Sequoia or newer, because Homebrew's libraries only support recent macOS. The Intel build (`macOS12-Intel`) runs on macOS 12 Monterey or newer: it's built with MacPorts on a Monterey Mac (`.github/workflows/macos-12.yml`, a self-hosted runner). Its first launch takes a minute or two while it scans its audio plugins. (Up to 1.3.4 there was also a macOS 15 Intel build; GitHub's Intel build machines no longer finish, and the macOS 12 build covers the same Macs.)

To build for another older Mac, such as an Apple Silicon Mac on macOS 12 or 13, use MacPorts, which compiles everything for the Mac it runs on:

```sh
xcode-select --install          # Xcode Command Line Tools
# install MacPorts for your macOS version from https://www.macports.org/install.php
scripts/build-mac-macports.sh   # first run compiles Qt and GStreamer: a few hours
# -> dist/TrackDeck-<version>-macOS<N>-<chip>.dmg, runs on that macOS and newer
```

### Xcode

Generate Xcode project file:

```sh
cd trackdeck
./configure --xcode
open nulloy.xcodeproj
```
Build `widget_collection`, `plugin_taglib` and `plugin_gstreamer` targets. It may take several attempts to build, but it should succeed eventually.
Build and run the `TrackDeck` target.
</details>

<details>
<summary>Linux</summary>

### Dependences

#### DEB-based distro

```sh
apt install g++ qttools5-dev qtscript5-dev qtbase5-private-dev libqt5x11extras5-dev libgstreamer-plugins-base1.0-dev libgstreamer1.0-dev zip libx11-dev libx11-xcb-dev libtag1-dev libaubio-dev imagemagick librsvg2-bin libqt5svg5-dev
# install extra GStreamer plugins for more audio formats
apt install gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly
```

#### RPM-based distro

```sh
yum install gcc-c++ qt5-qtbase-devel qt5-qttools-devel qt5-qttools-static qt5-qtscript-devel qt5-qtbase-private-devel qt5-linguist gstreamer1-plugins-base-devel gstreamer1-devel zip libX11-devel libxcb-devel taglib-devel aubio-devel ImageMagick librsvg2 qt5-qtsvg-devel
# install extra GStreamer plugins for more audio formats
yum install gstreamer1-plugins-good gstreamer1-plugins-bad gstreamer1-plugins-ugly
```

### Build & Run TrackDeck

```sh
cd trackdeck
./configure
make
./trackdeck
```
</details>

## License
[GPL3](/LICENSE.GPL3)
