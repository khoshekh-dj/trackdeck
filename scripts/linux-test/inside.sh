#!/bin/bash
# Runs inside the container (see run.sh).
set -uo pipefail
OUT=/out
B=$HOME/build
rm -rf "$B" && mkdir -p "$B" && tar -xzf "$OUT/src.tgz" -C "$B" && cd "$B"
step() { echo; echo "=== $*"; }
fail=0

step "configure + make"
./configure >"$OUT/configure.log" 2>&1 || { tail -20 "$OUT/configure.log"; exit 1; }
make -j"$(nproc)" >"$OUT/make.log" 2>&1 || { grep -E 'error|Error' "$OUT/make.log" | head -20; exit 1; }
echo "built: $(./trackdeck --version 2>&1 | tail -1)"

step "AppImage"
ARCH=$(uname -m)
mkdir -p "$HOME/tools" && cd "$HOME/tools"
for t in linuxdeploy linuxdeploy-plugin-qt; do
    [ -x "$t-$ARCH.AppImage" ] || { curl -fsSL -O "https://github.com/linuxdeploy/$t/releases/download/continuous/$t-$ARCH.AppImage" && chmod +x "$t-$ARCH.AppImage"; }
done
export PATH="$HOME/tools:$PATH" LINUXDEPLOY="$HOME/tools/linuxdeploy-$ARCH.AppImage" APPIMAGE_EXTRACT_AND_RUN=1
cd "$B"
scripts/package-linux.sh "$B/dist/appimage" >"$OUT/package.log" 2>&1 || { tail -20 "$OUT/package.log"; exit 1; }
APPIMAGE=$(ls "$B"/dist/appimage/*.AppImage | head -1)
cp "$APPIMAGE" "$OUT/"
ls -la "$APPIMAGE"

step "virtual display and sound card"
Xvfb :99 -screen 0 1400x900x24 >"$OUT/xvfb.log" 2>&1 &
export DISPLAY=:99
pulseaudio --start --exit-idle-time=-1 --disallow-exit --log-target=file:"$OUT/pulse.log" \
    --load="module-null-sink sink_name=virtual" 2>/dev/null
sleep 2
pactl info | grep -E 'Server Name|Default Sink' || true

step "unpack the AppImage"
rm -rf "$HOME/unpacked" && mkdir "$HOME/unpacked" && cd "$HOME/unpacked"
"$APPIMAGE" --appimage-extract >/dev/null
test -x squashfs-root/AppRun && echo "AppRun ok"
(cd squashfs-root/usr/bin && ldd trackdeck | grep 'not found' && { echo "MISSING LIBS"; fail=1; } || echo "no missing libraries")
cd "$B"

step "playback of every audio format"
RC_DIR="$HOME/.trackdeck" BIN_REL=AppRun scripts/test-formats.sh "$HOME/unpacked/squashfs-root" AppRun "$HOME/formats" \
    | tee "$OUT/formats.txt" || fail=1
cp -r "$HOME/formats/logs" "$OUT/format-logs" 2>/dev/null || true

step "GUI under a virtual display"
FILE=$HOME/formats/files/flac.flac
[ -f "$FILE" ] || ffmpeg -hide_banner -loglevel error -y -f lavfi -i "sine=frequency=440:duration=20" "$FILE"
# a more music-like test track: a few tones and noise so the three bands all show
ffmpeg -hide_banner -loglevel error -y \
    -f lavfi -i "sine=f=60:d=30" -f lavfi -i "sine=f=800:d=30" -f lavfi -i "anoisesrc=d=30:c=pink:a=0.2" \
    -filter_complex "[0][1][2]amix=inputs=3,tremolo=f=2:d=0.7" "$HOME/demo.flac"
mkdir -p "$HOME/.trackdeck"
for style in blue rgb 3band vivid accent skin; do
    printf '[General]\nSingleInstance=false\nAutoCheckUpdates=false\nWaveformStyle=%s\n' "$style" > "$HOME/.trackdeck/trackdeck.cfg"
    rm -f "$HOME"/.trackdeck/*.peaks "$HOME"/.trackdeck/*.m3u
    "$HOME/unpacked/squashfs-root/AppRun" "$HOME/demo.flac" >"$OUT/gui-$style.log" 2>&1 &
    pid=$!
    sleep 12
    import -window root "$OUT/screenshot-$style.png" 2>>"$OUT/gui-$style.log" || fail=1
    kill -0 "$pid" 2>/dev/null && echo "$style: running, screenshot taken" || { echo "$style: APP EXITED EARLY"; fail=1; }
    kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
done

echo
[ "$fail" -eq 0 ] && echo "ALL CHECKS PASSED" || echo "SOME CHECKS FAILED (see $OUT)"
exit "$fail"
