/********************************************************************
**  TrackDeck, https://github.com/khoshekh-dj/trackdeck
**  Copyright (C) 2026 Khoshekh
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

#include "trackScannerGstreamer.h"

#include "waveformBuilderInterface.h" // N_DETECT_TEMPO, N_DETECT_KEY

#include <QDebug>
#include <QFileInfo>
#include <QMutexLocker>

// GStreamer reads the return value: without one it got whatever was left in the
// register, and GST_PAD_PROBE_REMOVE (2) would have stopped the analysis mid-track
static GstPadProbeReturn _scanBuffer(GstPad *pad, GstPadProbeInfo *info, gpointer userData)
{
    int channels = 0, rate = 0;
    GstCaps *caps = gst_pad_get_current_caps(pad);
    if (!caps) {
        return GST_PAD_PROBE_OK;
    }
    GstStructure *structure = gst_caps_get_structure(caps, 0);
    gst_structure_get_int(structure, "channels", &channels);
    gst_structure_get_int(structure, "rate", &rate);
    gst_caps_unref(caps);
    if (channels <= 0 || rate <= 0) {
        return GST_PAD_PROBE_OK;
    }

    GstBuffer *buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    GstMapInfo mapInfo;
    if (!gst_buffer_map(buffer, &mapInfo, GST_MAP_READ)) {
        return GST_PAD_PROBE_OK;
    }
    int frames = (mapInfo.size / sizeof(gint16)) / channels;
    reinterpret_cast<NTrackScanner *>(userData)->handleBuffer((gint16 *)mapInfo.data, channels,
                                                              frames, rate);
    gst_buffer_unmap(buffer, &mapInfo);
    return GST_PAD_PROBE_OK;
}

NTrackScanner::NTrackScanner(QObject *parent)
    : QObject(parent), m_pipeline(NULL), m_wantBpm(false)
{
    connect(&m_timer, &QTimer::timeout, this, &NTrackScanner::poll);
}

NTrackScanner::~NTrackScanner()
{
    teardown();
}

void NTrackScanner::handleBuffer(gint16 *pcm, int channels, int frames, int rate)
{
    m_throttle.start(); // times only the analysis below, not the decoding
    {
        QMutexLocker locker(&m_mutex);
        if (m_wantBpm && m_analyzer.secondsProcessed() >= N_BPM_MAX_SECONDS) {
            // a mix: one tempo says little, so BPM stops here (the analysis carries on)
            m_wantBpm = false;
        }
        m_sinceAudio.restart();
        m_analyzer.process(pcm, channels, frames, rate);
        if (m_wantBpm) {
            m_bpmDetector.process(pcm, channels, frames, rate);
        }
    }
    m_throttle.pace(); // outside the lock: this only slows the decoder down
}

bool NTrackScanner::start(const QString &file, int detect)
{
    if (m_pipeline || !QFileInfo(file).isFile()) {
        return false;
    }
    {
        QMutexLocker locker(&m_mutex);
        m_analyzer.reset();
        m_bpmDetector.reset();
        m_wantBpm = detect != 0;
        m_bpmDetector.setWanted(detect & N_DETECT_TEMPO, detect & N_DETECT_KEY);
        m_throttle.start();
        m_sinceAudio.start();
    }
    m_file = file;

    m_pipeline = gst_parse_launch("uridecodebin name=s_uridecodebin \
                                   ! audioconvert ! audio/x-raw, format=S16LE \
                                   ! fakesink name=s_sink sync=false",
                                  NULL);
    if (!m_pipeline) {
        return false;
    }
    gchar *uri = g_filename_to_uri(QFileInfo(file).absoluteFilePath().toUtf8().constData(), NULL,
                                   NULL);
    GstElement *decode = gst_bin_get_by_name(GST_BIN(m_pipeline), "s_uridecodebin");
    g_object_set(decode, "uri", uri, NULL);
    gst_object_unref(decode);
    g_free(uri);

    GstElement *sink = gst_bin_get_by_name(GST_BIN(m_pipeline), "s_sink");
    GstPad *pad = gst_element_get_static_pad(sink, "sink");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, _scanBuffer, this,
                      NULL);
    gst_object_unref(pad);
    gst_object_unref(sink);

    gst_element_set_state(m_pipeline, GST_STATE_PLAYING);
    m_timer.start(100);
    return true;
}

void NTrackScanner::teardown()
{
    m_timer.stop();
    if (m_pipeline) {
        gst_element_set_state(m_pipeline, GST_STATE_NULL);
        gst_object_unref(m_pipeline);
        m_pipeline = NULL;
    }
}

void NTrackScanner::cancel()
{
    teardown();
}

void NTrackScanner::finish(bool ok)
{
    QString file = m_file;
    teardown(); // the streaming thread is stopped before the detectors are read
    NTrackAnalysis analysis;
    double bpm = 0;
    QString key;
    {
        QMutexLocker locker(&m_mutex);
        analysis = m_analyzer.finish();
        if (m_wantBpm && ok) {
            bpm = m_bpmDetector.finish();
            key = m_bpmDetector.lastKey();
        }
    }
    emit finished(file, analysis, bpm, key, ok);
}

void NTrackScanner::poll()
{
    if (!m_pipeline) {
        return;
    }
    GstBus *bus = gst_pipeline_get_bus(GST_PIPELINE(m_pipeline));
    GstMessage *msg = gst_bus_pop_filtered(bus, GstMessageType(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
    gst_object_unref(bus);
    if (!msg) {
        qint64 silentMs;
        {
            QMutexLocker locker(&m_mutex);
            silentMs = m_sinceAudio.elapsed();
        }
        if (silentMs > m_stallLimitMs) {
            qWarning() << "TrackScanner :: no audio for" << m_stallLimitMs / 1000
                       << "seconds, giving up on" << m_file;
            finish(false);
        }
        return;
    }
    bool ok = GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS;
    if (!ok) {
        GError *err = NULL;
        gchar *debug = NULL;
        gst_message_parse_error(msg, &err, &debug);
        qWarning() << "TrackScanner :: error ::" << (err ? QString::fromUtf8(err->message) : "");
        if (err) {
            g_error_free(err);
        }
        g_free(debug);
    }
    gst_message_unref(msg);
    finish(ok);
}
