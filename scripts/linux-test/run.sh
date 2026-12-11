#!/bin/bash
# Build TrackDeck in a Linux container and test it: build, AppImage, playback of every
# audio format against a virtual sound card, and a GUI screenshot.
# Usage: scripts/linux-test/run.sh [out dir]      (needs podman; on macOS: podman machine start)
# Results (logs, screenshots, the AppImage) end up in <out dir> (default: ./dist/linux-test).
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p "${1:-dist/linux-test}"
OUT=$(cd "${1:-dist/linux-test}" && pwd)

echo "== container image"
podman build -q -t trackdeck-linux-test -f scripts/linux-test/Containerfile scripts/linux-test

echo "== source snapshot (tracked + untracked files of the working tree)"
git ls-files -z --cached --others --exclude-standard \
    | while IFS= read -r -d '' f; do [ -e "$f" ] && printf '%s\0' "$f"; done \
    | tar --null -T - -czf "$OUT/src.tgz"

echo "== build and test in the container"
podman run --rm --userns=keep-id \
    -v "$OUT":/out:Z \
    -v "$PWD/scripts/linux-test/inside.sh":/inside.sh:ro,Z \
    trackdeck-linux-test bash /inside.sh
