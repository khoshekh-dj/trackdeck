#!/bin/bash
# Runs inside the container (see run.sh).
set -uo pipefail
OUT=/out
B=$HOME/build
[ -n "${KEEP_BUILD:-}" ] || rm -rf "$B"
mkdir -p "$B" && tar -xzf "$OUT/src.tgz" -C "$B" && cd "$B"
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
rm -rf "$HOME/unpacked" && mkdir -p "$HOME/unpacked" && cd "$HOME/unpacked"
"$APPIMAGE" --appimage-extract >/dev/null
test -x squashfs-root/AppRun && echo "AppRun ok"
(cd squashfs-root/usr/bin && ldd trackdeck | grep 'not found' && { echo "MISSING LIBS"; fail=1; } || echo "no missing libraries")
cd "$B"

step "playback of every audio format"
RC_DIR="$HOME/.trackdeck" BIN_REL=AppRun scripts/test-formats.sh "$HOME/unpacked/squashfs-root" AppRun "$HOME/formats" \
    | tee "$OUT/formats.txt" || fail=1
cp -r "$HOME/formats/logs" "$OUT/format-logs" 2>/dev/null || true

if [ -f src/trackAnalyzer.h ]; then
step "loudness, dynamic range and clipping, against ffmpeg"
AN=$HOME/an; rm -rf "$AN" && mkdir -p "$AN"
cp scripts/linux-test/read-analysis.py "$AN/"
# a music-like mix: a kick-ish low tone, a mid tone and noise, pumping at 2 Hz
mix() { ffmpeg -hide_banner -loglevel error -y -f lavfi -i "sine=f=55:d=28" -f lavfi -i "sine=f=900:d=28" \
    -f lavfi -i "anoisesrc=d=28:c=pink:a=0.15" -filter_complex "[0][1][2]amix=inputs=3:normalize=0,tremolo=f=2:d=0.6,$1" \
    -ar 44100 -ac 2 -sample_fmt s16 "$2"; }
mix "volume=-6dB" "$AN/clean.flac"
mix "volume=14dB" "$AN/loud.flac"       # pushed past full scale: clips
mix "volume=-20dB" "$AN/quiet.flac"
analyse_in_app() { # file...: open each in the app, one run per file, so each gets analysed on load
    for f in "$@"; do
        rm -f "$HOME"/.trackdeck/*.m3u
        printf '[General]\nSettingsVersion=0.8\nSingleInstance=false\nAutoCheckUpdates=false\nBpmDetection=false\n' > "$HOME/.trackdeck/trackdeck.cfg"
        "$HOME/unpacked/squashfs-root/AppRun" "$f" >"$OUT/analyse-$(basename "$f").log" 2>&1 &
        local pid=$!
        for i in $(seq 1 40); do
            sleep 0.5
            python3 "$AN/read-analysis.py" "$HOME/.trackdeck/trackdeck.tracks" 2>/dev/null | grep -q "\"$(basename "$f")\"" && break
        done
        kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
    done
}
mkdir -p "$HOME/.trackdeck"; rm -f "$HOME/.trackdeck/trackdeck.tracks"
analyse_in_app "$AN/clean.flac" "$AN/loud.flac" "$AN/quiet.flac"
python3 "$AN/read-analysis.py" "$HOME/.trackdeck/trackdeck.tracks" | tee "$OUT/analysis-cache.json" | python3 -c "
import json,sys
for n,e in json.load(sys.stdin)['entries'].items(): print('  %-12s LUFS %7.2f  DR %5.2f  clipped %7.4f%% (%d events)'%(n,e['lufs'],e['dr'],e['clipped_percent'],e['clip_events']))"
for f in clean loud quiet; do
    ref_lufs=$(ffmpeg -hide_banner -nostats -i "$AN/$f.flac" -af ebur128 -f null - 2>&1 | grep -A1 'Integrated loudness' | grep 'I:' | tail -1 | awk '{print $2}')
    ref_dr=$(ffmpeg -hide_banner -nostats -i "$AN/$f.flac" -af drmeter -f null - 2>&1 | grep -i 'DR' | tail -3 | tr '\n' ' ')
    echo "  ffmpeg $f: integrated $ref_lufs LUFS | $ref_dr"
    echo "$f $ref_lufs" >> "$AN/ref-lufs.txt"
done
python3 - "$AN" "$OUT" <<'PY' || fail=1
import json, sys
an, out = sys.argv[1:3]
cache = json.load(open(out + "/analysis-cache.json"))["entries"]
ref = dict(l.split() for l in open(an + "/ref-lufs.txt") if len(l.split()) == 2)
ok = True
for name in ("clean", "loud", "quiet"):
    e = cache.get(name + ".flac")
    if not e or not e["valid"]:
        print("  FAIL: %s not analysed" % name); ok = False; continue
    diff = abs(e["lufs"] - float(ref[name]))
    status = "ok" if diff <= 0.5 else "FAIL"
    if diff > 0.5: ok = False
    print("  %-6s LUFS ours %.2f vs ffmpeg %s (diff %.2f) %s" % (name, e["lufs"], ref[name], diff, status))
if cache["clean.flac"]["clip_events"] != 0: print("  FAIL: clean file reported clipping"); ok = False
if cache["loud.flac"]["clip_events"] == 0: print("  FAIL: clipped file reported no clipping"); ok = False
print("  clean: %d clip events, loud: %d clip events (%.2f%% of samples)" % (cache["clean.flac"]["clip_events"], cache["loud.flac"]["clip_events"], cache["loud.flac"]["clipped_percent"]))
sys.exit(0 if ok else 1)
PY
fi

step "GUI under a virtual display"
FILE=$HOME/formats/files/flac.flac
[ -f "$FILE" ] || ffmpeg -hide_banner -loglevel error -y -f lavfi -i "sine=frequency=440:duration=20" "$FILE"
# a more music-like test track: a few tones and noise so the three bands all show
ffmpeg -hide_banner -loglevel error -y \
    -f lavfi -i "sine=f=60:d=30" -f lavfi -i "sine=f=800:d=30" -f lavfi -i "anoisesrc=d=30:c=pink:a=0.2" \
    -filter_complex "[0][1][2]amix=inputs=3,tremolo=f=2:d=0.7" "$HOME/demo.flac"
mkdir -p "$HOME/.trackdeck"
for style in blue rgb 3band vivid accent skin; do
    printf '[General]\nSettingsVersion=0.8\nSingleInstance=false\nAutoCheckUpdates=false\nWaveformStyle=%s\n' "$style" > "$HOME/.trackdeck/trackdeck.cfg"
    rm -f "$HOME"/.trackdeck/*.peaks "$HOME"/.trackdeck/*.m3u
    "$HOME/unpacked/squashfs-root/AppRun" "$HOME/demo.flac" >"$OUT/gui-$style.log" 2>&1 &
    pid=$!
    sleep 12
    import -window root "$OUT/screenshot-$style.png" 2>>"$OUT/gui-$style.log" || fail=1
    kill -0 "$pid" 2>/dev/null && echo "$style: running, screenshot taken" || { echo "$style: APP EXITED EARLY"; fail=1; }
    kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
done

if [ -f src/trackAnalyzer.h ]; then
step "analysis columns and the right-click scan"
mix "volume=-3dB" "$AN/fresh.flac"      # never opened, so not analysed yet
printf '[General]\nSettingsVersion=0.8\nSingleInstance=false\nAutoCheckUpdates=false\nBpmDetection=false\nSize=760, 520\nPlaylistColumnsFormat=Title|{%%t|%%F}, LUFS|%%U|r, DR|%%R|r, Clipped|%%X|r, Duration|%%d|r\n' > "$HOME/.trackdeck/trackdeck.cfg"
rm -f "$HOME"/.trackdeck/*.m3u
"$HOME/unpacked/squashfs-root/AppRun" "$AN/loud.flac" "$AN/clean.flac" "$AN/quiet.flac" "$AN/fresh.flac" >"$OUT/gui-analysis.log" 2>&1 &
pid=$!
sleep 8
import -window root "$OUT/screenshot-columns.png"
# right-click the fourth row and choose "Analyse Tracks" (fixed positions: the window opens
# in the same place on the virtual display)
xdotool mousemove 520 600 click 3; sleep 1
import -window root "$OUT/screenshot-menu.png"
# (the last item: Copy Artist - Title and Search Online sit above it from 1.3.5)
xdotool mousemove 597 805 click 1
for i in $(seq 1 30); do
    sleep 0.5
    python3 "$AN/read-analysis.py" "$HOME/.trackdeck/trackdeck.tracks" 2>/dev/null | grep -q '"fresh.flac"' && break
done
sleep 1
import -window root "$OUT/screenshot-scanned.png"
kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
if python3 "$AN/read-analysis.py" "$HOME/.trackdeck/trackdeck.tracks" | python3 -c "
import json,sys
e=json.load(sys.stdin)['entries'].get('fresh.flac')
sys.exit(0 if e and e['valid'] and abs(e['lufs']+25.2)<0.5 else 1)"; then
    echo "right-click scan: fresh.flac analysed"
else
    echo "FAIL: right-click scan did not analyse fresh.flac"; fail=1
fi
fi

echo
[ "$fail" -eq 0 ] && echo "ALL CHECKS PASSED" || echo "SOME CHECKS FAILED (see $OUT)"
exit "$fail"
