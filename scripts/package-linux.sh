#!/bin/bash
# Build a TrackDeck AppImage from a Linux build.
# Run from the project root after `./configure && make`.
# Usage: package-linux.sh <output dir>   ->  <output dir>/TrackDeck-x86_64.AppImage
# Needs: linuxdeploy and linuxdeploy-plugin-qt (see LINUXDEPLOY below), patchelf, qmake.
#
# Layout inside the AppImage (the app finds plugins, skins and translations next to
# its binary, and a "gstreamer" folder there makes it use the bundled GStreamer):
#   usr/bin/trackdeck  usr/bin/gst-plugin-scanner
#   usr/bin/plugins/   usr/bin/skins/   usr/bin/i18n/   usr/bin/gstreamer/
#   usr/bin/gio/       (GLib's TLS module, for online radio over HTTPS)
#   usr/lib/           (everything those link against, from linuxdeploy)
set -euo pipefail
OUT=$(realpath -m "${1:?output dir}")
PROJECT=$(pwd)
LINUXDEPLOY=${LINUXDEPLOY:-linuxdeploy}
ARCH=${ARCH:-x86_64}
APPDIR="$OUT/AppDir"
LIBDIR_SYS=$(dirname "$(gcc -print-file-name=libc.so.6)") # e.g. /usr/lib/x86_64-linux-gnu

rm -rf "$OUT"
mkdir -p "$APPDIR/usr/bin"/{plugins,skins,i18n,gstreamer}

# --- the app, its plugins, skins and translations ---------------------------
cp trackdeck "$APPDIR/usr/bin/"
cp plugins/*.so "$APPDIR/usr/bin/plugins/"
cp skins/*.nzs "$APPDIR/usr/bin/skins/"
cp i18n/*.qm "$APPDIR/usr/bin/i18n/" 2>/dev/null || true

# --- GStreamer: the same audio-only plugin set as the other platforms -------
GSTLIB=$(pkg-config --variable=pluginsdir gstreamer-1.0)
GSTSCANNER=$(pkg-config --variable=pluginscannerdir gstreamer-1.0 2>/dev/null)/gst-plugin-scanner
if [ ! -x "$GSTSCANNER" ]; then # Debian/Ubuntu keep it under the multiarch lib dir
    GSTSCANNER=$(find /usr/lib /usr/libexec -name gst-plugin-scanner -type f 2>/dev/null | head -1)
fi
echo "GStreamer plugins: $GSTLIB  scanner: $GSTSCANNER"
PLUGINS="coreelements typefindfunctions playback autodetect app audioconvert
 audioresample volume audioparsers id3demux apetag icydemux isomp4 mpg123
 flac ogg vorbis opus opusparse wavparse aiff faad musepack libav
 asf wavpack spectrum level alsa pulseaudio pipewire soup hls"
gst_files=()
for p in $PLUGINS; do
    if [ -f "$GSTLIB/libgst$p.so" ]; then
        gst_files+=("$GSTLIB/libgst$p.so")
    else
        echo "note: GStreamer plugin '$p' not installed, skipping"
    fi
done

# --- online radio: libsoup (newer soup plugins load it by name when they start, so
# linuxdeploy can't see it) and GLib's TLS module for HTTPS (glib-networking) -------
extra_libs=()
for soname in libsoup-3.0.so.0 libsoup-2.4.so.1; do
    if [ -f "$LIBDIR_SYS/$soname" ]; then
        extra_libs+=("$LIBDIR_SYS/$soname")
    fi
done
GIOTLS="$LIBDIR_SYS/gio/modules/libgiognutls.so"
if [ -f "$GIOTLS" ]; then
    mkdir -p "$APPDIR/usr/bin/gio"
    cp "$GIOTLS" "$APPDIR/usr/bin/gio/"
else
    echo "note: glib-networking not installed: no online radio over HTTPS"
fi

# --- icon and desktop file --------------------------------------------------
cp src/icons/icon.svg "$OUT/trackdeck.svg"

# --- let linuxdeploy gather the Qt and shared-library dependencies ----------
# Plugins are passed as --library so their dependencies are collected too; they are
# moved back next to the binary afterwards.
args=(--appdir "$APPDIR" --executable "$APPDIR/usr/bin/trackdeck"
      --executable "$GSTSCANNER"
      --desktop-file "$PROJECT/trackdeck.desktop" --icon-file "$OUT/trackdeck.svg"
      --plugin qt)
for f in "$APPDIR"/usr/bin/plugins/*.so "${gst_files[@]}" "${extra_libs[@]}" \
         "$APPDIR"/usr/bin/gio/*.so; do
    if [ -f "$f" ]; then # (an unmatched pattern stays as it is)
        args+=(--library "$f")
    fi
done
export QMAKE=${QMAKE:-$(command -v qmake-qt5 || command -v qmake)}
# the app's own plugins link against the app-private libs; make sure they resolve
export LD_LIBRARY_PATH="$APPDIR/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
"$LINUXDEPLOY" "${args[@]}"

# --- put the plugins and GStreamer elements back where the app looks for them
move_back() { # <dest dir> <files...>
    local dest=$1; shift
    for f in "$@"; do
        local name; name=$(basename "$f")
        if [ -f "$APPDIR/usr/lib/$name" ]; then
            mv -f "$APPDIR/usr/lib/$name" "$dest/$name"
        fi
        patchelf --set-rpath '$ORIGIN/../../lib' "$dest/$name"
    done
}
move_back "$APPDIR/usr/bin/plugins" "$APPDIR"/usr/bin/plugins/*.so
move_back "$APPDIR/usr/bin/gstreamer" "${gst_files[@]}"
if [ -f "$APPDIR/usr/bin/gio/libgiognutls.so" ]; then
    move_back "$APPDIR/usr/bin/gio" "$APPDIR/usr/bin/gio/libgiognutls.so"
fi
# deployed copies of the plugins linuxdeploy made in usr/lib are now moved; drop strays
rm -f "$APPDIR"/usr/lib/libplugin_*.so
mv -f "$APPDIR/usr/bin/$(basename "$GSTSCANNER")" "$APPDIR/usr/bin/gst-plugin-scanner" 2>/dev/null || true

# --- licences ---------------------------------------------------------------
mkdir -p "$APPDIR/usr/share/licenses/TrackDeck"
cp LICENSE.GPL3 "$APPDIR/usr/share/licenses/TrackDeck/"
# QM-DSP (key detection) and its kissfft are compiled into the GStreamer plugin
mkdir -p "$APPDIR/usr/share/licenses/qm-dsp"
cp 3rdParty/qm-dsp/COPYING "$APPDIR/usr/share/licenses/qm-dsp/"
cp 3rdParty/qm-dsp/README-TrackDeck.txt "$APPDIR/usr/share/licenses/qm-dsp/INFO.txt"
cp 3rdParty/qm-dsp/ext/kissfft/COPYING "$APPDIR/usr/share/licenses/qm-dsp/COPYING-kissfft"
printf '%s\n' "TrackDeck, based on Nulloy by Sergey Vlasov (https://github.com/nulloy/nulloy)" \
    "License: GPL-3.0. Source: https://github.com/khoshekh-dj/trackdeck" "Skins: CC-BY-SA 3.0." \
    > "$APPDIR/usr/share/licenses/TrackDeck/INFO.txt"

# --- the AppImage -----------------------------------------------------------
cd "$OUT"
export LINUXDEPLOY_OUTPUT_VERSION=${LINUXDEPLOY_OUTPUT_VERSION:-}
"$LINUXDEPLOY" --appdir "$APPDIR" --output appimage
ls -la "$OUT"
