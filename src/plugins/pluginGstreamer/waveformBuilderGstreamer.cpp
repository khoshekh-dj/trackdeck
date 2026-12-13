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

#include "waveformBuilderGstreamer.h"

#include "common.h"

#if defined Q_OS_WIN || defined Q_OS_MAC
#include <QTimer>
#endif

#include <QDebug>
#include <QFile>

static QMutex _mutex;

// GStreamer reads the return value: without one it got whatever was left in the
// register, and GST_PAD_PROBE_REMOVE (2) would have stopped the analysis mid-track
static GstPadProbeReturn _handleBuffer(GstPad *pad, GstPadProbeInfo *info, gpointer userData)
{
    NWaveformBuilderGstreamer *obj = reinterpret_cast<NWaveformBuilderGstreamer *>(userData);
    {
        QMutexLocker locker(&_mutex);

        int nChannels = 0;
        int rate = 0;
        GstCaps *caps = gst_pad_get_current_caps(pad);
        if (!caps) {
            return GST_PAD_PROBE_OK;
        }
        GstStructure *structure = gst_caps_get_structure(caps, 0);
        gst_structure_get_int(structure, "channels", &nChannels);
        gst_structure_get_int(structure, "rate", &rate);
        gst_caps_unref(caps);
        if (nChannels <= 0) {
            return GST_PAD_PROBE_OK;
        }

        GstBuffer *buffer = GST_PAD_PROBE_INFO_BUFFER(info);
        GstMapInfo mapInfo;
        if (!gst_buffer_map(buffer, &mapInfo, GST_MAP_READ)) {
            return GST_PAD_PROBE_OK;
        }
        gint16 *pcmBuffer = (gint16 *)mapInfo.data;
        int nSamples = (mapInfo.size / sizeof(gint16)) / nChannels;

        obj->setSampleRate(rate);
        obj->handleBuffer(pcmBuffer, nChannels, nSamples, rate);
        gst_buffer_unmap(buffer, &mapInfo);
    }
    // the UI thread takes _mutex when a track starts or finishes: never sleep holding it
    obj->paceAnalysis();
    return GST_PAD_PROBE_OK;
}

void NWaveformBuilderGstreamer::handleBuffer(gint16 *pcmBuffer, int nChannels, int nSamples, int rate)
{
    for (int i = 0; i < nSamples; ++i) {
        qint32 pcmValue = 0;
        for (int j = 0; j < nChannels; ++j) {
            const qint16 *ptr = pcmBuffer + i * nChannels + j;
            pcmValue += *ptr;
        }
        qreal realValue = -((qreal)pcmValue / nChannels) / (1 << 15);
        m_peaks.append(realValue);
    }

    if (m_bpmActive || m_analysisActive) {
        m_throttle.start();
        if (m_bpmActive) {
            m_bpmDetector.process(pcmBuffer, nChannels, nSamples, rate);
        }
        if (m_analysisActive) {
            m_analyzer.process(pcmBuffer, nChannels, nSamples, rate);
        }
        m_throttle.stop(); // the sleep comes in paceAnalysis(), outside the lock
    }
}

bool NWaveformBuilderGstreamer::scanFile(const QString &file, int detect)
{
    init();
    if (!m_scanner) {
        m_scanner = new NTrackScanner(this);
        connect(m_scanner, &NTrackScanner::finished, this, &NWaveformBuilderGstreamer::scanFinished);
    }
    return m_scanner->start(file, detect);
}

void NWaveformBuilderGstreamer::cancelScan()
{
    if (m_scanner) {
        m_scanner->cancel();
    }
}

void NWaveformBuilderGstreamer::init()
{
    if (m_init) {
        return;
    }

    int argc;
    const char **argv;
    GError *err = NULL;
    NCore::cArgs(&argc, &argv);
    gst_init(&argc, (char ***)&argv);
    if (!gst_init_check(&argc, (char ***)&argv, &err)) {
        qCritical() << "WaveformBuilder :: error ::" << QString::fromUtf8(err->message);
        if (err) {
            g_error_free(err);
        }
    }

    m_playbin = NULL;

    m_timer = new QTimer(this);
    connect(m_timer, SIGNAL(timeout()), this, SLOT(update()));

    reset();

    m_init = true;
}

NWaveformBuilderGstreamer::~NWaveformBuilderGstreamer()
{
    if (!m_init) {
        return;
    }

    stop();
}

void NWaveformBuilderGstreamer::stop()
{
    m_timer->stop();

    if (m_playbin) {
        if (m_peaks.isCompleted()) {
            peaksAppendToCache(m_currentFile);
        }

        gst_element_set_state(m_playbin, GST_STATE_NULL);
        gst_object_unref(m_playbin);
        m_playbin = NULL;
    }

    if (isRunning()) {
        quit();
        wait();
    }
}

void NWaveformBuilderGstreamer::start(const QString &file)
{
    stop();

    // a cached waveform is enough unless the BPM or the analysis is wanted too, which
    // need the audio decoded again
    int detect = m_bpmRequested;
    bool wantBpm = detect != 0;
    bool wantAnalysis = m_analysisRequested;
    m_bpmRequested = 0;
    m_analysisRequested = false;
    if (!wantBpm && !wantAnalysis && peaksFindFromCache(file)) {
        return;
    }
    if (!QFileInfo(file).exists()) {
        return;
    }
    m_currentFile = file;
    {
        QMutexLocker locker(&_mutex);
        m_bpmDetector.reset();
        m_bpmDetector.setWanted(detect & N_DETECT_TEMPO, detect & N_DETECT_KEY);
        m_bpmActive = wantBpm;
        m_analyzer.reset();
        m_analysisActive = wantAnalysis;
    }

    m_playbin = gst_parse_launch("uridecodebin name=w_uridecodebin \
                                  ! audioconvert ! audio/x-raw, format=S16LE \
                                  ! fakesink name=w_sink",
                                 NULL);

    gchar *uri = g_filename_to_uri(QFileInfo(file).absoluteFilePath().toUtf8().constData(), NULL,
                                   NULL);
    GstElement *uridecodebin = gst_bin_get_by_name(GST_BIN(m_playbin), "w_uridecodebin");
    g_object_set(uridecodebin, "uri", uri, NULL);
    gst_object_unref(uridecodebin);
    g_free(uri); // was leaked for every track

    GstElement *sink = gst_bin_get_by_name(GST_BIN(m_playbin), "w_sink");
    GstPad *pad = gst_element_get_static_pad(sink, "sink");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, _handleBuffer, this,
                      NULL);
    gst_object_unref(sink);
    gst_object_unref(pad);

    reset();
    QThread::start();

    if (!m_timer->isActive()) {
        m_timer->start(100);
    }

    gst_element_set_state(m_playbin, GST_STATE_PLAYING);
}

qreal NWaveformBuilderGstreamer::position() const
{
    if (!m_playbin) {
        return 0;
    }

    if (!isRunning()) {
        return 0;
    }

    // either query can fail (still starting, or a broken file): then the
    // values are unset, and the length can be 0
    gint64 len = 0, pos = 0;
    if (!gst_element_query_duration(m_playbin, GST_FORMAT_TIME, &len) ||
        !gst_element_query_position(m_playbin, GST_FORMAT_TIME, &pos) || len <= 0 || pos < 0) {
        return 0;
    }

    return qMin((qreal)1, (qreal)pos / len);
}

void NWaveformBuilderGstreamer::update()
{
    if (!m_playbin) {
        m_timer->stop();
        return;
    }
    GstBus *bus = gst_pipeline_get_bus(GST_PIPELINE(m_playbin));
    GstMessage *msg = gst_bus_pop_filtered(bus, GstMessageType(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    if (msg) {
        switch (GST_MESSAGE_TYPE(msg)) {
            case GST_MESSAGE_EOS: {
                m_peaks.complete();
                double bpm = 0;
                QString key;
                bool reportBpm = false;
                bool reportAnalysis = false;
                NTrackAnalysis analysis;
                {
                    QMutexLocker locker(&_mutex);
                    if (m_bpmActive) {
                        bpm = m_bpmDetector.finish();
                        key = m_bpmDetector.lastKey();
                        m_bpmActive = false;
                        reportBpm = true;
                    }
                    if (m_analysisActive) {
                        analysis = m_analyzer.finish();
                        m_analysisActive = false;
                        reportAnalysis = true;
                    }
                }
#if defined(QT_DEBUG) && !defined(QT_NO_DEBUG)
                qDebug() << "WaveformBuilder ::"
                         << "completed" << m_peaks.size();
#endif
                QString file = m_currentFile;
                stop();
                if (reportBpm) {
                    emit bpmDetected(file, bpm, key);
                }
                if (reportAnalysis) {
                    emit analysisDetected(file, analysis);
                }
                break;
            }
            case GST_MESSAGE_ERROR: {
                gchar *debug = NULL;
                GError *err = NULL;

                gst_message_parse_error(msg, &err, &debug);
                g_free(debug);

                qWarning() << "WaveformBuilder :: error ::"
                           << (err ? QString::fromUtf8(err->message) : QString()) << m_currentFile;
                if (err) {
                    g_error_free(err);
                }
                // give up on this file: the timer kept polling the broken pipeline
                // every 100 ms, and the pipeline kept the file open
                {
                    QMutexLocker locker(&_mutex);
                    m_bpmActive = false;
                    m_analysisActive = false;
                }
                gst_message_unref(msg);
                gst_object_unref(bus);
                stop();
                return;
            }
            default:
                break;
        }
        gst_message_unref(msg);
    }
    gst_object_unref(bus);
}
