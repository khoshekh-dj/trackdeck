#include <QtTest>

#include <cmath>

#include "bpmDetector.h"
#include "trackAnalyzer.h"

// Decodes real tracks with ffmpeg, runs the BPM detector and the analyser on them, and prints a
// table against the BPM tags and against ffmpeg's own loudness measurement.
//
//   tests/local/tracks.tsv:  path <TAB> BPM tag (blank if unknown) <TAB> style
//   env TRACKS_ONLY=text     only the tracks whose path contains the text
//
// BPM is reported, and not failed on: a tag can be wrong, and half or double time is how many
// drum & bass tracks are tagged. Loudness has to agree with ffmpeg, which is a fact.

struct Track
{
    QString path, style;
    double tagBpm = 0;
};

static QVector<Track> loadTracks(QString *dir)
{
    QVector<Track> tracks;
    *dir = LOCAL_DIR;
    QFile f(*dir + "/tracks.tsv");
    if (!f.open(QIODevice::ReadOnly)) {
        return tracks;
    }
    const QString only = qEnvironmentVariable("TRACKS_ONLY");
    for (const QString &line : QString::fromUtf8(f.readAll()).split('\n')) {
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        QStringList c = line.split('\t');
        if (c.size() < 3 || (!only.isEmpty() && !c[0].contains(only))) {
            continue;
        }
        Track t;
        t.path = QDir::isAbsolutePath(c[0]) ? c[0] : *dir + "/" + c[0];
        t.tagBpm = c[1].toDouble();
        t.style = c[2];
        tracks << t;
    }
    return tracks;
}

// the key tag as a Camelot code ("8A"), or empty
static QString keyTag(const QString &ffprobe, const QString &file)
{
    if (ffprobe.isEmpty()) {
        return QString();
    }
    QProcess p;
    p.start(ffprobe, {"-v", "error", "-show_entries", "format_tags=initialkey,TKEY,KEY,key", "-of",
                      "default=nw=1:nk=1", file});
    p.waitForFinished(30000);
    QString tag = QString::fromUtf8(p.readAllStandardOutput()).split('\n').value(0).trimmed();
    static const QHash<QString, QString> major = {
        {"C", "8B"},  {"C#", "3B"}, {"Db", "3B"}, {"D", "10B"}, {"D#", "5B"}, {"Eb", "5B"},
        {"E", "12B"}, {"F", "7B"},  {"F#", "2B"}, {"Gb", "2B"}, {"G", "9B"},  {"G#", "4B"},
        {"Ab", "4B"}, {"A", "11B"}, {"A#", "6B"}, {"Bb", "6B"}, {"B", "1B"}};
    static const QHash<QString, QString> minor = {
        {"C", "5A"},  {"C#", "12A"}, {"Db", "12A"}, {"D", "7A"},  {"D#", "2A"}, {"Eb", "2A"},
        {"E", "9A"},  {"F", "4A"},   {"F#", "11A"}, {"Gb", "11A"}, {"G", "6A"}, {"G#", "1A"},
        {"Ab", "1A"}, {"A", "8A"},   {"A#", "3A"},  {"Bb", "3A"}, {"B", "10A"}};
    if (QRegularExpression("^[0-9]{1,2}[AB]$").match(tag).hasMatch()) {
        return tag;
    }
    return tag.endsWith('m') ? minor.value(tag.chopped(1)) : major.value(tag);
}

// how a detected key relates to the tagged one, by position on the Camelot wheel
static QString keyRelation(const QString &tag, const QString &found)
{
    if (tag == found) {
        return "exact";
    }
    int nt = tag.chopped(1).toInt(), nf = found.chopped(1).toInt();
    int d = qAbs(nt - nf);
    d = qMin(d, 12 - d);
    if (tag.right(1) == found.right(1) && d == 1) {
        return "fifth";
    }
    return nt == nf ? "relative" : "WRONG";
}

static double ffmpegLufs(const QString &ffmpeg, const QString &file)
{
    QProcess p;
    p.start(ffmpeg, {"-nostats", "-i", file, "-vn", "-af", "ebur128", "-f", "null", "-"});
    p.waitForFinished(600000);
    QString err = QString::fromUtf8(p.readAllStandardError());
    int at = err.lastIndexOf("Integrated loudness");
    if (at < 0) {
        return NAN;
    }
    QRegularExpression re("I:\\s+(-?[0-9.]+) LUFS");
    QRegularExpressionMatch m = re.match(err, at);
    return m.hasMatch() ? m.captured(1).toDouble() : NAN;
}

class TestRealTracks : public QObject
{
    Q_OBJECT

private slots:
    void report()
    {
        QString dir;
        QVector<Track> tracks = loadTracks(&dir);
        if (tracks.isEmpty()) {
            QSKIP("no tests/local/tracks.tsv: nothing to test (it is gitignored)");
        }
        const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) {
            QSKIP("ffmpeg not found");
        }

        int scored = 0, exact = 0, halfDouble = 0, wrong = 0, loudnessBad = 0, noTempo = 0;
        const QString ffprobe = QStandardPaths::findExecutable("ffprobe");
        QHash<QString, int> keyResults;
        qInfo("%-34s %5s %7s %8s %6s %6s %6s %5s %5s %8s", "track", "tag", "found", "result", "LUFS",
              "ffmpeg", "DR", "ktag", "key", "key?");
        for (const Track &t : tracks) {
            if (!QFileInfo::exists(t.path)) {
                qWarning("missing: %s", qPrintable(t.path));
                continue;
            }
            NBpmDetector bpm;
            NTrackAnalyzer analyzer;
            QProcess p;
            p.start(ffmpeg, {"-v", "error", "-i", t.path, "-vn", "-f", "s16le", "-ac", "2", "-ar",
                             "44100", "-"});
            QByteArray pending;
            while (p.state() != QProcess::NotRunning || p.bytesAvailable() > 0) {
                p.waitForReadyRead(200);
                pending += p.readAll();
                int frames = pending.size() / 4;
                if (frames > 0) {
                    const short *pcm = reinterpret_cast<const short *>(pending.constData());
                    bpm.process(pcm, 2, frames, 44100);
                    analyzer.process(pcm, 2, frames, 44100);
                    pending.remove(0, frames * 4);
                }
            }
            double found = bpm.finish();
            QString key = bpm.lastKey();
            QString tagKey = keyTag(ffprobe, t.path);
            QString keyResult = "-";
            if (!tagKey.isEmpty()) {
                keyResult = key.isEmpty() ? "none" : keyRelation(tagKey, key);
                ++keyResults[keyResult];
            }
            NTrackAnalysis a = analyzer.finish();
            double reference = ffmpegLufs(ffmpeg, t.path);

            QString result = "-";
            if (t.tagBpm > 0) {
                ++scored;
                if (found <= 0) {
                    result = "none";
                    ++noTempo;
                } else if (std::fabs(found - t.tagBpm) <= 0.015 * t.tagBpm) {
                    result = "ok";
                    ++exact;
                } else if (std::fabs(found - 2 * t.tagBpm) <= 0.015 * 2 * t.tagBpm ||
                           std::fabs(2 * found - t.tagBpm) <= 0.015 * t.tagBpm) {
                    result = "half/dbl";
                    ++halfDouble;
                } else {
                    result = "MISS";
                    ++wrong;
                }
            }
            QString name = QFileInfo(t.path).completeBaseName().left(34);
            qInfo("%-34s %5s %7s %8s %6.1f %6.1f %6.1f %5s %5s %8s", qPrintable(name),
                  t.tagBpm > 0 ? qPrintable(QString::number(t.tagBpm, 'f', 0)) : "-",
                  found > 0 ? qPrintable(QString::number(found, 'f', 1)) : "-", qPrintable(result),
                  a.lufs, reference, a.dr, qPrintable(tagKey.isEmpty() ? "-" : tagKey),
                  qPrintable(key.isEmpty() ? "-" : key), qPrintable(keyResult));
            if (std::isfinite(reference) && std::fabs(a.lufs - reference) > 0.5) {
                ++loudnessBad;
                qWarning("  loudness differs from ffmpeg by %.2f LU: %s", a.lufs - reference,
                         qPrintable(name));
            }
        }
        qInfo("BPM against tags: %d tracks scored: %d within 1.5%%, %d half/double, %d wrong, %d no "
              "tempo found",
              scored, exact, halfDouble, wrong, noTempo);
        qInfo("Key against tags: %d exact, %d one step on the wheel, %d relative major/minor, %d "
              "wrong, %d none",
              keyResults["exact"], keyResults["fifth"], keyResults["relative"], keyResults["WRONG"],
              keyResults["none"]);
        QCOMPARE(loudnessBad, 0); // loudness must agree with ffmpeg within 0.5 LU
    }
};

QTEST_MAIN(TestRealTracks)
#include "testRealTracks.moc"
