#!/usr/bin/env python3
"""Print the contents of TrackDeck's analysis cache (trackdeck.analysis) as JSON."""
import json
import struct
import sys


def main(path):
    data = open(path, "rb").read()
    pos = 0

    def take(fmt):
        nonlocal pos
        size = struct.calcsize(fmt)
        value = struct.unpack_from(fmt, data, pos)
        pos += size
        return value if len(value) > 1 else value[0]

    version, count = take(">Ii")
    out = {"version": version, "entries": {}}
    for _ in range(count):
        length = take(">I")
        name = data[pos : pos + length].decode("utf-16-be")
        pos += length
        modified, valid, duration, lufs, dr, clipped, events, timeline_len = None, None, None, None, None, None, None, None
        modified = take(">q")
        valid = take(">?")
        duration, lufs, dr, clipped = take(">dddd")
        events = take(">i")
        timeline_len = take(">I")
        timeline = data[pos : pos + timeline_len]
        pos += timeline_len
        out["entries"][name.rsplit("/", 1)[-1]] = {
            "valid": valid,
            "duration": round(duration, 2),
            "lufs": round(lufs, 2),
            "dr": round(dr, 2),
            "clipped_percent": round(clipped, 4),
            "clip_events": events,
            "timeline_bins_with_clipping": sum(1 for b in timeline if b),
            "timeline_bins": len(timeline),
        }
    json.dump(out, sys.stdout, indent=1)


main(sys.argv[1])
