#!/usr/bin/env python3
"""Print TrackDeck's track cache (<name>.tracks, src/trackCache.cpp) as JSON.

"entries" has the tracks with a loudness/DR/clipping analysis, by file name;
"tempo_key" has the detected BPM and key of every track that has one.

File layout (QDataStream, big-endian): magic "TDTK", file version 1, a record
count, then per record: path (QString), modified time (qint64), a parts byte
(1: analysis, 2: tempo and key), and each part with its own version.
"""
import json
import struct
import sys

MAGIC = 0x5444544B
FILE_VERSION = 1


def main(path):
    data = open(path, "rb").read()
    pos = 0

    def take(fmt):
        nonlocal pos
        values = struct.unpack_from(fmt, data, pos)
        pos += struct.calcsize(fmt)
        return values if len(values) > 1 else values[0]

    def take_bytes():
        nonlocal pos
        length = take(">I")
        if length == 0xFFFFFFFF:  # a null QString/QByteArray
            return b""
        value = data[pos : pos + length]
        pos += length
        return value

    magic, version = take(">II")
    if magic != MAGIC or version != FILE_VERSION:
        sys.exit("not a version %d TrackDeck track cache: %s" % (FILE_VERSION, path))
    count = take(">i")
    out = {"version": version, "entries": {}, "tempo_key": {}}
    for _ in range(count):
        name = take_bytes().decode("utf-16-be").rsplit("/", 1)[-1]
        take(">q")  # modified
        parts = take(">B")
        if parts & 1:
            part_version = take(">I")
            valid = take(">?")
            duration, lufs, dr, clipped = take(">dddd")
            events = take(">i")
            timeline = take_bytes()
            out["entries"][name] = {
                "part_version": part_version,
                "valid": valid,
                "duration": round(duration, 2),
                "lufs": round(lufs, 2),
                "dr": round(dr, 2),
                "clipped_percent": round(clipped, 4),
                "clip_events": events,
                "timeline_bins_with_clipping": sum(1 for b in timeline if b),
                "timeline_bins": len(timeline),
            }
        if parts & 2:
            part_version = take(">I")
            bpm = take(">d")
            key = take_bytes().decode("utf-16-be")
            out["tempo_key"][name] = {"part_version": part_version, "bpm": round(bpm, 2), "key": key}
    json.dump(out, sys.stdout, indent=1)


main(sys.argv[1])
