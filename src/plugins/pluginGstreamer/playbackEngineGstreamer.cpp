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

#include "playbackEngineGstreamer.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QTimer>
#include <QUrl>
#include <QtGlobal>
// GIO names a struct member "signals", which Qt defines as a keyword
#pragma push_macro("signals")
#undef signals
#include <gio/gio.h>
#pragma pop_macro("signals")
#include <gst/pbutils/missing-plugins.h>

#include "common.h"

#ifdef Q_OS_MAC
#include <CoreAudio/CoreAudio.h>

// kAudioObjectPropertyElementMain (macOS 12+) == kAudioObjectPropertyElementMaster == 0
static const AudioObjectPropertyAddress _defaultOutputAddress = {
    kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, 0};

// called on a CoreAudio thread
static OSStatus _on_default_output_changed(AudioObjectID, UInt32, const AudioObjectPropertyAddress *,
                                           void *userData)
{
    QMetaObject::invokeMethod(reinterpret_cast<QObject *>(userData), "_scheduleReopenAudioOutput",
                              Qt::QueuedConnection);
    return noErr;
}
#endif

#define NSEC_IN_MSEC 1000000
#define CROSSFADING_MIN_DURATION_MSEC 1000 // 1 second
#define SHORT_TICK_THRESHOLD_MSEC 30000    // 30 seconds
#define SHORT_TICK_MSEC 20
#define LONG_TICK_MSEC 100
#define STATE_CHANGE_DEBOUNCE_MSEC 50
#define GST_BUS_POP_MSEC 50
#define GST_BUS_POP_SPECTRUM_MSEC 15 // poll faster while the visualiser is on
#define SPECTRUM_BANDS 1024          // ~21.5 Hz per band at 44.1 kHz

static void _on_about_to_finish(GstElement *, gpointer userData)
{
    NPlaybackEngineGStreamer *obj = reinterpret_cast<NPlaybackEngineGStreamer *>(userData);
    if ((obj->durationMsec() < CROSSFADING_MIN_DURATION_MSEC) || obj->_nextMediaRequestBlocked()) {
        return;
    }
    obj->_emitNextMediaRequest();
}

static void _on_source_setup(GstElement *, GstElement *source, gpointer userData)
{
    reinterpret_cast<NPlaybackEngineGStreamer *>(userData)->_setupSource(source);
}

// HTTPS for online radio: GStreamer's TLS library may only know a certificate
// file from the machine the app was built on, so give it the system's own
// certificates (as Qt finds them on each platform) once, before the first stream.
// the certificate file: TLS reads it at the first secure connection, not when the
// database is made, so it stays until the engine goes
static QString _caFile;

static void _setupTlsCertificates()
{
    static bool done = false;
    if (done) {
        return;
    }
    done = true;

    GTlsBackend *backend = g_tls_backend_get_default();
    if (!backend || !g_tls_backend_supports_tls(backend)) {
        return;
    }
#ifdef Q_OS_LINUX
    // the distribution's own bundle, where Debian/Ubuntu/Arch, Fedora/RHEL, openSUSE
    // and Alpine keep it (an AppImage's TLS library only knows its build system's path)
    for (const char *bundle : {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                               "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"}) {
        if (QFile::exists(bundle)) {
            if (GTlsDatabase *database = g_tls_file_database_new(bundle, NULL)) {
                g_tls_backend_set_default_database(backend, database);
                g_object_unref(database);
                return;
            }
        }
    }
#endif
    QList<QSslCertificate> certificates = QSslConfiguration::systemCaCertificates();
    if (certificates.isEmpty()) {
        return;
    }
    QByteArray pem;
    for (const QSslCertificate &certificate : certificates) {
        pem += certificate.toPem();
    }
    // files left by a player that didn't get to quit normally
    for (const QFileInfo &old : QDir::temp().entryInfoList({"trackdeck-ca-*.pem"}, QDir::Files)) {
        if (old.lastModified().secsTo(QDateTime::currentDateTime()) > 24 * 3600) {
            QFile::remove(old.absoluteFilePath());
        }
    }
    QString path = QDir::temp().filePath(
        QString("trackdeck-ca-%1.pem").arg(QCoreApplication::applicationPid()));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return;
    }
    file.write(pem);
    file.close();
    GTlsDatabase *database = g_tls_file_database_new(QFile::encodeName(path).constData(), NULL);
    _caFile = path;
    if (database) {
        g_tls_backend_set_default_database(backend, database);
        g_object_unref(database);
    }
}

N::PlaybackState NPlaybackEngineGStreamer::fromGstState(GstState state) const
{
    switch (state) {
        case GST_STATE_PAUSED:
            return N::PlaybackPaused;
        case GST_STATE_PLAYING:
            return N::PlaybackPlaying;
        default:
            return N::PlaybackStopped;
    }
}

void NPlaybackEngineGStreamer::init()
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
        emit message(N::Critical, tr("Playback error"),
                     err ? QString::fromUtf8(err->message) : tr("Unknown error"));
        if (err) {
            g_error_free(err);
        }
    }
    m_playbin = gst_element_factory_make("playbin", NULL);
    g_signal_connect(m_playbin, "about-to-finish", G_CALLBACK(_on_about_to_finish), this);
    g_signal_connect(m_playbin, "source-setup", G_CALLBACK(_on_source_setup), this);
    // online radio: a few seconds of buffer (the default is 2 MB, minutes at radio bitrates)
    g_object_set(m_playbin, "buffer-duration", (gint64)(2 * GST_SECOND), "buffer-size",
                 256 * 1024, NULL);
    gst_element_add_property_notify_watch(m_playbin, "volume", TRUE);

    m_spectrumEnabled = false;
    m_spectrumRate = 0;
    m_spectrum = gst_element_factory_make("spectrum", NULL);
    if (m_spectrum) {
        g_object_set(m_spectrum, "bands", SPECTRUM_BANDS, "threshold", -80, "interval",
                     (guint64)(GST_SECOND / 30), "post-messages", FALSE, "message-magnitude",
                     TRUE, "message-phase", FALSE, NULL);
    }
    m_levelsEnabled = false;
    m_level = gst_element_factory_make("level", NULL);
    if (m_level) {
        g_object_set(m_level, "interval", (guint64)(GST_SECOND / 30), "post-messages", FALSE,
                     NULL);
    }
    // both analysers sit in the audio path: level -> spectrum
    if (m_spectrum && m_level) {
        GstElement *bin = gst_bin_new("analysers");
        gst_bin_add_many(GST_BIN(bin), m_level, m_spectrum, NULL);
        gst_element_link(m_level, m_spectrum);
        GstPad *sink = gst_element_get_static_pad(m_level, "sink");
        GstPad *src = gst_element_get_static_pad(m_spectrum, "src");
        gst_element_add_pad(bin, gst_ghost_pad_new("sink", sink));
        gst_element_add_pad(bin, gst_ghost_pad_new("src", src));
        gst_object_unref(sink);
        gst_object_unref(src);
        g_object_set(m_playbin, "audio-filter", bin, NULL);
    } else if (m_spectrum) {
        g_object_set(m_playbin, "audio-filter", m_spectrum, NULL);
    } else if (m_level) {
        g_object_set(m_playbin, "audio-filter", m_level, NULL);
    }

    // FIXME: https://gitlab.freedesktop.org/gstreamer/gst-plugins-bad/-/issues/1798
    //m_pitchElement = gst_element_factory_make("pitch", NULL);
    m_pitchElement = NULL;
    if (!m_pitchElement) {
        //emit message(N::Critical, "Playback Engine", "Failed to create pitch element");
    } else {
        GstElement *sink = gst_element_factory_make("autoaudiosink", NULL);
        GstElement *bin = gst_bin_new(NULL);
        gst_bin_add_many(GST_BIN(bin), m_pitchElement, sink, NULL);
        gst_element_link_many(m_pitchElement, sink, NULL);

        GstPad *pad = gst_element_get_static_pad(m_pitchElement, "sink");
        gst_element_add_pad(bin, gst_ghost_pad_new("sink", pad));
        gst_object_unref(pad);

        g_object_set(m_playbin, "audio-sink", bin, NULL);
    }

#ifndef _TESTS_
    // TRACKDECK_AUDIO_SINK=<GStreamer element> plays into that instead of the default output,
    // e.g. fakesink for the app tests on machines without a sound card
    QByteArray sinkName = qgetenv("TRACKDECK_AUDIO_SINK");
    if (!sinkName.isEmpty()) {
        if (GstElement *sink = gst_element_factory_make(sinkName.constData(), NULL)) {
            if (g_object_class_find_property(G_OBJECT_GET_CLASS(sink), "sync")) {
                g_object_set(sink, "sync", TRUE, NULL); // keep real time, as a sound card does
            }
            g_object_set(m_playbin, "audio-sink", sink, NULL);
        }
    }
#else
    GstElement *sink = gst_element_factory_make("fakesink", NULL);
    g_object_set(sink, "sync", TRUE, NULL);
    g_object_set(m_playbin, "audio-sink", sink, NULL);

    sink = gst_element_factory_make("fakesink", NULL);
    g_object_set(sink, "sync", TRUE, NULL);
    g_object_set(m_playbin, "video-sink", sink, NULL);
#endif

    m_speed = 1.0;
    m_speedPostponed = false;
    m_pitch = 1.0;
    m_volume = -1.0;
    m_position = 0.0;
    m_gstState = GST_STATE_NULL;
    m_positionPostponed = false;
    m_currentMedia = "";
    m_currentContext = 0;
    m_bkpMedia = "";
    m_bkpContext = 0;
    m_durationNsec = GST_CLOCK_TIME_NONE;
    m_crossfading = false;
    m_nextMediaRequestBlock = false;

    m_checkStatusTimer = new QTimer(this);
    connect(m_checkStatusTimer, SIGNAL(timeout()), this, SLOT(checkStatus()));

    m_outputChangedTimer = new QTimer(this);
    m_outputChangedTimer->setSingleShot(true);
    m_outputChangedTimer->setInterval(500); // coalesce bursts; let Bluetooth devices settle
    connect(m_outputChangedTimer, SIGNAL(timeout()), this, SLOT(reopenAudioOutput()));
#ifdef Q_OS_MAC
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &_defaultOutputAddress,
                                   _on_default_output_changed, this);
#endif

    m_emitStateTimer = new QTimer(this);
    m_emitStateTimer->setSingleShot(true);
    m_emitStateTimer->setInterval(STATE_CHANGE_DEBOUNCE_MSEC);
    connect(m_emitStateTimer, &QTimer::timeout,
            [this]() { emit stateChanged(fromGstState(m_gstState)); });

    m_gstBusPopTimer = new QTimer(this);
    m_gstBusPopTimer->setInterval(GST_BUS_POP_MSEC);
    connect(m_gstBusPopTimer, &QTimer::timeout, [this]() {
        GstBus *bus = gst_pipeline_get_bus(GST_PIPELINE(m_playbin));
        GstMessage *msg;
        while ((msg = gst_bus_pop(bus)) != NULL) {
            processGstMessage(msg);
            gst_message_unref(msg);
        }
        gst_object_unref(bus);
        releaseSpectrum();
        releaseLevels();
    });

    m_init = true;
}

NPlaybackEngineGStreamer::~NPlaybackEngineGStreamer()
{
    if (!m_init) {
        return;
    }

#ifdef Q_OS_MAC
    AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &_defaultOutputAddress,
                                      _on_default_output_changed, this);
#endif
    stop();
    gst_object_unref(m_playbin);
    if (!_caFile.isEmpty()) {
        QFile::remove(_caFile);
    }
}

void NPlaybackEngineGStreamer::_scheduleReopenAudioOutput()
{
    m_outputChangedTimer->start();
}

void NPlaybackEngineGStreamer::reopenAudioOutput()
{
    if (!hasMedia() || m_crossfading) {
        return;
    }
    GstState current = GST_STATE_NULL;
    gst_element_get_state(m_playbin, &current, NULL, 0);
    if (current != GST_STATE_PLAYING && current != GST_STATE_PAUSED) {
        return; // stopped: the next play() opens the current default device anyway
    }

    gint64 posNsec = 0;
    bool havePos = gst_element_query_position(m_playbin, GST_FORMAT_TIME, &posNsec);

    // READY releases the audio device; PAUSED reopens it on the current default.
    // Seek while paused so the track doesn't briefly restart from the beginning.
    gst_element_set_state(m_playbin, GST_STATE_READY);
    gst_element_set_state(m_playbin, GST_STATE_PAUSED);
    gst_element_get_state(m_playbin, NULL, NULL, 2 * GST_SECOND); // wait for preroll
    if (havePos && posNsec > 0) {
        gst_element_seek(m_playbin, m_speed, GST_FORMAT_TIME,
                         GstSeekFlags(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                         GST_SEEK_TYPE_SET, posNsec, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
        gst_element_get_state(m_playbin, NULL, NULL, 2 * GST_SECOND);
    }
    if (current == GST_STATE_PLAYING) {
        gst_element_set_state(m_playbin, GST_STATE_PLAYING);
    }
}

bool NPlaybackEngineGStreamer::gstSetFile(const QString &file, int context, bool prepareNext)
{
    if (file.isEmpty()) {
        stop();
        m_currentMedia = "";
        m_currentContext = 0;
        emit mediaChanged(m_currentMedia, m_currentContext);
        return false;
    }

    if (NCore::isStream(file)) { // online radio: GStreamer fetches it
        _setupTlsCertificates();
        // (not at the stream's start: a station can tell its name before that)
        m_streamTags.clear();
        m_currentMedia = file;
        m_currentContext = context;
        if (!prepareNext) {
            gst_element_set_state(m_playbin, GST_STATE_NULL);
        }
        g_object_set(m_playbin, "uri", file.toUtf8().constData(), NULL);
        return true;
    }

    // a hand-over to a file that can't be opened (deleted since it went into the playlist):
    // GStreamer's thread is waiting for this answer, and stopping the pipeline now would
    // wait for that thread, so the app hung. Keep this track; it ends as if nothing
    // followed, and the playlist then tries the next one itself.
    if (prepareNext && !QFile(file).exists()) {
        m_crossfading = false;
        return false;
    }

    // a failure is reported for this file, not the one before it (the playlist marks
    // the reported track as failed)
    if (!QFile(file).exists()) {
        m_currentMedia = file;
        m_currentContext = context;
        emit message(N::Warning, file, tr("No such file or directory"));
        fail();
        return false;
    }

    GError *err = NULL;
    gchar *uri = g_filename_to_uri(QFileInfo(file).absoluteFilePath().toUtf8().constData(), NULL,
                                   &err);
    if (uri) {
        m_currentMedia = file;
        m_currentContext = context;
        if (!prepareNext) {
            gst_element_set_state(m_playbin, GST_STATE_NULL);
        }
        g_object_set(m_playbin, "uri", uri, NULL);
        g_free(uri);
    } else {
        if (prepareNext) { // as for a missing file above
            if (err) {
                g_error_free(err);
            }
            m_crossfading = false;
            return false;
        }
        m_currentMedia = file;
        m_currentContext = context;
        emit message(N::Critical, file, err ? QString::fromUtf8(err->message) : tr("Invalid path"));
        if (err) {
            g_error_free(err);
        }
        fail();
        return false;
    }
    return true;
}

void NPlaybackEngineGStreamer::setMedia(const QString &file, int context)
{
    clearAnalyserQueues();
    m_crossfading = false;
    m_position = 0.0;
    m_nextMediaRequestBlock = true;

    if (!gstSetFile(file, context, false)) {
        return;
    }
}

void NPlaybackEngineGStreamer::nextMediaRespond(const QString &file, int context)
{
    if (!m_awaitingNextMedia) {
        return;
    }
    m_crossfading = true;
    m_bkpMedia = m_currentMedia;
    m_bkpContext = m_currentContext;

    gstSetFile(file, context, true);
}

qreal NPlaybackEngineGStreamer::speed() const
{
    return m_speed;
}

void NPlaybackEngineGStreamer::setSpeed(qreal speed)
{
    m_speed = speed;
    m_speedPostponed = true;
}

qreal NPlaybackEngineGStreamer::pitch() const
{
    return m_pitch;
}

void NPlaybackEngineGStreamer::setPitch(qreal pitch)
{
    if (!m_pitchElement) {
        return;
    }
    m_pitch = pitch;
    g_object_set(m_pitchElement, "pitch", m_pitch, NULL);
}

void NPlaybackEngineGStreamer::setVolume(qreal volume)
{
    m_volume = qBound(0.0, volume, 1.0);
    g_object_set(m_playbin, "volume", m_volume, NULL);
}

qreal NPlaybackEngineGStreamer::volume() const
{
    return m_volume;
}

void NPlaybackEngineGStreamer::setPosition(qreal pos)
{
    clearAnalyserQueues();
    if (!hasMedia() || pos < 0.0 || pos > 1.0 || isStreamPlaying()) {
        return;
    }

    if (m_crossfading) {
        // abort cross-fading:
        if (!gstSetFile(m_bkpMedia, m_bkpContext, false)) {
            fail();
            return;
        }
        gst_element_set_state(m_playbin, GST_STATE_PLAYING);
    }
    m_position = pos;
    m_positionPostponed = true;
}

void NPlaybackEngineGStreamer::jump(qint64 msec)
{
    clearAnalyserQueues();
    if (!hasMedia() || isStreamPlaying() || m_durationNsec <= 0) {
        return;
    }

    if (m_crossfading) {
        // abort cross-fading, and keep playing (as setPosition does)
        if (!gstSetFile(m_bkpMedia, m_bkpContext, false)) {
            fail();
            return;
        }
        gst_element_set_state(m_playbin, GST_STATE_PLAYING);
    }
    m_position += ((qreal)msec * NSEC_IN_MSEC) / m_durationNsec;
    m_positionPostponed = true;
}

qreal NPlaybackEngineGStreamer::position() const
{
    return m_position;
}

qint64 NPlaybackEngineGStreamer::durationMsec() const
{
    return m_durationNsec / NSEC_IN_MSEC;
}

void NPlaybackEngineGStreamer::play()
{
    if (!hasMedia()) {
        return;
    }

    m_gstBusPopTimer->start();
    m_checkStatusTimer->start(LONG_TICK_MSEC);
    m_targetPlaying = true;
    m_buffering = false;
    gst_element_set_state(m_playbin, GST_STATE_PLAYING);
}

void NPlaybackEngineGStreamer::pause()
{
    clearAnalyserQueues();
    if (!hasMedia()) {
        return;
    }

    m_targetPlaying = false;
    m_buffering = false;
    gst_element_set_state(m_playbin, GST_STATE_PAUSED);

    m_checkStatusTimer->stop();
    m_gstBusPopTimer->stop();

    m_gstState = GST_STATE_PAUSED;
    emit stateChanged(fromGstState(m_gstState));

    checkStatus();
}

void NPlaybackEngineGStreamer::stop()
{
    clearAnalyserQueues();
    m_crossfading = false;
    m_nextMediaRequestBlock = true;
    m_targetPlaying = false;
    m_buffering = false;
    gst_element_set_state(m_playbin, GST_STATE_NULL);
    m_durationNsec = 0;
    m_position = 0.0;

    m_gstState = GST_STATE_NULL;
    emit stateChanged(N::PlaybackStopped);
    emit positionChanged(m_position);

    m_checkStatusTimer->stop();
    m_gstBusPopTimer->stop();
}

bool NPlaybackEngineGStreamer::hasMedia() const
{
    return !m_currentMedia.isEmpty();
}

QString NPlaybackEngineGStreamer::currentMedia() const
{
    return m_currentMedia;
}

N::PlaybackState NPlaybackEngineGStreamer::state() const
{
    return fromGstState(m_gstState);
}

void NPlaybackEngineGStreamer::processGstMessage(GstMessage *msg)
{
    //qDebug() << "message type:" << GST_MESSAGE_TYPE_NAME(msg);
    switch (GST_MESSAGE_TYPE(msg)) {
        case GST_MESSAGE_EOS: {
            stop();
            emit mediaFinished(m_currentMedia, m_currentContext);
            break;
        }
        case GST_MESSAGE_ERROR: {
            gchar *debug;
            GError *err = NULL;
            gst_message_parse_error(msg, &err, &debug);
            g_free(debug);

            emit message(N::Critical, QFileInfo(m_currentMedia).absoluteFilePath(),
                         err ? QString::fromUtf8(err->message) : tr("Unknown error"));
            fail();
            if (err) {
                g_error_free(err);
            }
            break;
        }
        case GST_MESSAGE_ELEMENT: {
            if (m_spectrum && GST_MESSAGE_SRC(msg) == GST_OBJECT(m_spectrum)) {
                queueSpectrum(msg);
                break;
            }
            if (m_level && GST_MESSAGE_SRC(msg) == GST_OBJECT(m_level)) {
                queueLevels(msg);
                break;
            }
            if (gst_is_missing_plugin_message(msg)) {
                QString str = tr("Missing GStreamer plugin:<br/>");
                gchar *detail = gst_missing_plugin_message_get_installer_detail(msg);
                if (detail) {
                    QStringList fields = QString::fromUtf8(detail).split('|').mid(3);
                    str += QString::fromUtf8(detail).split('|').mid(3).join("<br/>");
                    g_free(detail);
                } else {
                    str += tr("Unknown plugin");
                }
                emit message(N::Critical, QFileInfo(m_currentMedia).absoluteFilePath(), str);
                fail();
            }
            break;
        }
        case GST_MESSAGE_DURATION_CHANGED: {
            m_durationNsec = GST_CLOCK_TIME_NONE;
            break;
        }
        case GST_MESSAGE_TAG: {
            processStreamTags(msg);
            break;
        }
        case GST_MESSAGE_BUFFERING: {
            processBuffering(msg);
            break;
        }
        case GST_MESSAGE_STREAM_START: {
            m_crossfading = false;
            m_nextMediaRequestBlock = false;
            if (m_speed != 1.0) {
                m_speedPostponed = true;
            }
            m_durationNsec = GST_CLOCK_TIME_NONE;
            emit mediaChanged(m_currentMedia, m_currentContext);
            break;
        }
        case GST_MESSAGE_PROPERTY_NOTIFY: {
            const gchar *name;
            const GValue *value;
            gst_message_parse_property_notify(msg, NULL, &name, &value);
            if (QString(name) == "volume") {
                gdouble gstVolume = g_value_get_double(value);
                if (gstVolume != m_volume) {
                    m_volume = gstVolume;
                    emit volumeChanged(m_volume);
                }
            }
            break;
        }
        case GST_MESSAGE_STATE_CHANGED: {
            if (GST_MESSAGE_SRC(msg) == GST_OBJECT(m_playbin)) {
                GstState newState, oldState, pendingState;
                gst_message_parse_state_changed(msg, &oldState, &newState, &pendingState);
                //qDebug() << "state changed old:" << gst_element_state_get_name(oldState)
                //         << " new:" << gst_element_state_get_name(newState)
                //         << " pending:" << gst_element_state_get_name(pendingState);
                // a stream paused only to refill its buffer still counts as playing
                if (m_buffering && newState == GST_STATE_PAUSED) {
                    break;
                }
                if (newState != m_gstState) {
                    m_gstState = newState;
                    m_emitStateTimer->start();
                }
            }
            break;
        }
        default:
            break;
    }
}

void NPlaybackEngineGStreamer::checkStatus()
{
    if (isStreamPlaying()) {
        // live: no length to show a position in, only the time listened
        m_positionPostponed = false;
        m_speedPostponed = false;
        gint64 gstPos = 0;
        if (gst_element_query_position(m_playbin, GST_FORMAT_TIME, &gstPos)) {
            emit tick(gstPos / NSEC_IN_MSEC);
        }
        return;
    }

    if (!GST_CLOCK_TIME_IS_VALID(m_durationNsec)) {
        gst_element_query_duration(m_playbin, GST_FORMAT_TIME, &m_durationNsec);
    }

    if (GST_CLOCK_TIME_IS_VALID(m_durationNsec)) {
        gint64 gstPos = 0;
        if (gst_element_query_position(m_playbin, GST_FORMAT_TIME, &gstPos)) {
            if (!m_positionPostponed) {
                m_position = (qreal)gstPos / m_durationNsec;
                emit positionChanged(m_position);
            }
            emit tick(gstPos / NSEC_IN_MSEC); // the position in the track, at any speed
        }

        if (m_positionPostponed || m_speedPostponed) {
            if (m_positionPostponed) {
                gstPos = m_position * m_durationNsec;
            }
            gst_element_seek(m_playbin, m_speed, GST_FORMAT_TIME,
                             GstSeekFlags(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT |
                                          GST_SEEK_FLAG_SNAP_NEAREST),
                             GST_SEEK_TYPE_SET, gstPos, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
            m_positionPostponed = false;
            m_speedPostponed = false;
        }

        if (m_durationNsec / NSEC_IN_MSEC <= SHORT_TICK_THRESHOLD_MSEC) {
            m_checkStatusTimer->setInterval(SHORT_TICK_MSEC);
        }
    }
}

void NPlaybackEngineGStreamer::fail()
{
    stop();

    emit mediaFailed(m_currentMedia, m_currentContext);

    m_currentMedia = "";
    m_currentContext = 0;
}

// Called on GStreamer's thread shortly before the end; the playlist answers with
// nextMediaRespond() before the signal returns (a blocking queued connection). Only an
// answer queues a next track: with none (the end of the playlist) seeking must stay on
// this one, not go "back" to a track queued earlier, or to none.
void NPlaybackEngineGStreamer::_emitNextMediaRequest()
{
    m_awaitingNextMedia = true;
    emit nextMediaRequested();
    m_awaitingNextMedia = false;
}

bool NPlaybackEngineGStreamer::isStreamPlaying() const
{
    return NCore::isStream(m_currentMedia);
}

// called on GStreamer's thread when playbin creates the element that reads the media
void NPlaybackEngineGStreamer::_setupSource(GstElement *source)
{
    GObjectClass *klass = G_OBJECT_GET_CLASS(source);
    if (g_object_class_find_property(klass, "user-agent")) {
        QByteArray agent = QString("TrackDeck/%1").arg(QCoreApplication::applicationVersion()).toUtf8();
        g_object_set(source, "user-agent", agent.constData(), NULL);
    }
    if (g_object_class_find_property(klass, "iradio-mode")) {
        g_object_set(source, "iradio-mode", TRUE, NULL); // ask for the station's titles
    }
}

void NPlaybackEngineGStreamer::processStreamTags(GstMessage *msg)
{
    if (!isStreamPlaying()) {
        return;
    }
    GstTagList *tags = NULL;
    gst_message_parse_tag(msg, &tags);
    if (!tags) {
        return;
    }
    QVariantMap merged = m_streamTags;
    auto text = [&](const char *tag, const char *key) {
        gchar *value = NULL;
        if (gst_tag_list_get_string(tags, tag, &value) && value) {
            QString str = QString::fromUtf8(value).trimmed();
            if (!str.isEmpty()) {
                merged[key] = str;
            }
            g_free(value);
        }
    };
    text(GST_TAG_TITLE, "title");
    text(GST_TAG_ARTIST, "artist");
    text(GST_TAG_ORGANIZATION, "station"); // icy-name
    text(GST_TAG_GENRE, "genre");
    // artwork: some stations send a picture's address with each title (ICY StreamUrl,
    // which arrives as the homepage); a new title without one has no artwork
    gchar *homepage = NULL;
    QString artwork;
    if (gst_tag_list_get_string(tags, GST_TAG_HOMEPAGE, &homepage) && homepage) {
        QString url = QString::fromUtf8(homepage).trimmed();
        QString path = QUrl(url).path().toLower();
        if (NCore::isStream(url) &&
            (path.endsWith(".jpg") || path.endsWith(".jpeg") || path.endsWith(".png") ||
             path.endsWith(".webp"))) {
            artwork = url;
        }
        g_free(homepage);
    }
    if (!artwork.isEmpty()) {
        merged["artwork"] = artwork;
    } else if (gst_tag_list_get_tag_size(tags, GST_TAG_TITLE) > 0) {
        merged.remove("artwork");
    }
    if (!merged.contains("bitrate")) { // a VBR decoder reports it all the time: once is enough
        guint bitrate = 0;
        if (gst_tag_list_get_uint(tags, GST_TAG_NOMINAL_BITRATE, &bitrate) ||
            gst_tag_list_get_uint(tags, GST_TAG_BITRATE, &bitrate)) {
            if (bitrate > 0) {
                merged["bitrate"] = (int)qRound(bitrate / 1000.0);
            }
        }
    }
    gst_tag_list_unref(tags);

    if (merged != m_streamTags) {
        m_streamTags = merged;
        emit streamTagsChanged(m_currentMedia, m_streamTags);
    }
}

// The usual buffering dance: hold the stream while its buffer refills, carry on at 100 %.
void NPlaybackEngineGStreamer::processBuffering(GstMessage *msg)
{
    if (!isStreamPlaying()) {
        return;
    }
    gint percent = 100;
    gst_message_parse_buffering(msg, &percent);
    if (percent < 100) {
        if (m_targetPlaying && !m_buffering) {
            m_buffering = true;
            gst_element_set_state(m_playbin, GST_STATE_PAUSED);
        }
    } else if (m_buffering) {
        m_buffering = false;
        if (m_targetPlaying) {
            gst_element_set_state(m_playbin, GST_STATE_PLAYING);
        }
    }
    emit bufferingChanged(percent);
}

bool NPlaybackEngineGStreamer::_nextMediaRequestBlocked()
{
    return m_nextMediaRequestBlock;
}

// Turns an analyser's messages on or off; false if the element is missing.
static bool _setPostMessages(GstElement *element, bool enabled)
{
    if (!element) {
        return false;
    }
    g_object_set(element, "post-messages", enabled ? TRUE : FALSE, NULL);
    return enabled;
}

void NPlaybackEngineGStreamer::setSpectrumEnabled(bool enabled)
{
    m_spectrumEnabled = _setPostMessages(m_spectrum, enabled);
    updateBusPollInterval();
    if (!m_spectrumEnabled) {
        m_spectrumQueue.clear();
        m_spectrumRate = 0;
    }
}

void NPlaybackEngineGStreamer::setLevelsEnabled(bool enabled)
{
    m_levelsEnabled = _setPostMessages(m_level, enabled);
    updateBusPollInterval();
    if (!m_levelsEnabled) {
        m_levelQueue.clear();
    }
}

void NPlaybackEngineGStreamer::updateBusPollInterval()
{
    m_gstBusPopTimer->setInterval((m_spectrumEnabled || m_levelsEnabled)
                                      ? GST_BUS_POP_SPECTRUM_MSEC
                                      : GST_BUS_POP_MSEC);
}

void NPlaybackEngineGStreamer::setSpectrumFrameRate(int framesPerSecond)
{
    guint64 interval = GST_SECOND / qBound(15, framesPerSecond, 60);
    if (m_spectrum) {
        g_object_set(m_spectrum, "interval", interval, NULL);
    }
    if (m_level) {
        g_object_set(m_level, "interval", interval, NULL);
    }
}

// Analyser frames (spectrum, levels) are queued when the element measures
// them and released when their audio is heard.

// when a frame's audio is heard: the middle of the measured stretch
static GstClockTime _frameDue(const GstStructure *s)
{
    GstClockTime runningTime = 0, duration = 0;
    gst_structure_get_clock_time(s, "running-time", &runningTime);
    gst_structure_get_clock_time(s, "duration", &duration);
    return runningTime + duration / 2;
}

template <typename Frame>
static void _enqueue(QList<Frame> &queue, const Frame &frame)
{
    queue.append(frame);
    if (queue.size() > 120) { // ~2 s; something is off, don't grow forever
        queue.removeFirst();
    }
}

// How many frames at the front of the queue are due. After a seek the
// running time restarts, so frames from far ahead are dropped.
template <typename Frame>
static int _dueFrames(QList<Frame> &queue, GstClockTime now)
{
    int due = 0;
    while (due < queue.size() && queue.at(due).due <= now) {
        ++due;
    }
    if (due == 0 && !queue.isEmpty() && queue.first().due > now + 2 * GST_SECOND) {
        queue.clear();
    }
    return due;
}

bool NPlaybackEngineGStreamer::runningTime(GstClockTime *now) const
{
    GstClock *clock = gst_element_get_clock(m_playbin);
    if (!clock) {
        return false;
    }
    *now = gst_clock_get_time(clock) - gst_element_get_base_time(m_playbin);
    gst_object_unref(clock);
    return true;
}

// the level element posts its values as a GValueArray (or, in newer
// versions, a GstValueArray) of doubles, one per channel
static QVector<float> _levelValues(const GstStructure *s, const char *field)
{
    QVector<float> values;
    const GValue *v = gst_structure_get_value(s, field);
    if (!v) {
        return values;
    }
    if (GST_VALUE_HOLDS_ARRAY(v)) {
        guint n = gst_value_array_get_size(v);
        for (guint i = 0; i < n; ++i) {
            values.append((float)g_value_get_double(gst_value_array_get_value(v, i)));
        }
        return values;
    }
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    if (G_VALUE_HOLDS(v, g_value_array_get_type())) {
        GValueArray *array = (GValueArray *)g_value_get_boxed(v);
        for (guint i = 0; array && i < array->n_values; ++i) {
            values.append((float)g_value_get_double(g_value_array_get_nth(array, i)));
        }
    }
    G_GNUC_END_IGNORE_DEPRECATIONS
    return values;
}

void NPlaybackEngineGStreamer::queueLevels(GstMessage *msg)
{
    if (!m_levelsEnabled) {
        return;
    }
    const GstStructure *s = gst_message_get_structure(msg);
    if (!s || !gst_structure_has_name(s, "level")) {
        return;
    }
    LevelFrame frame;
    frame.due = _frameDue(s);
    frame.rms = _levelValues(s, "rms");
    frame.peak = _levelValues(s, "peak");
    if (frame.rms.isEmpty() || frame.rms.size() != frame.peak.size()) {
        return;
    }
    _enqueue(m_levelQueue, frame);
}

void NPlaybackEngineGStreamer::releaseLevels()
{
    GstClockTime now;
    if (!m_levelsEnabled || m_levelQueue.isEmpty() || !runningTime(&now)) {
        return;
    }
    int due = _dueFrames(m_levelQueue, now);
    if (due == 0) {
        return;
    }
    // the newest due frame, but with the loudest peak of the skipped ones
    // so short transients still reach the meter
    QVector<float> peak = m_levelQueue.at(0).peak;
    for (int i = 1; i < due; ++i) {
        const QVector<float> &p = m_levelQueue.at(i).peak;
        if (p.size() != peak.size()) {
            peak = p;
            continue;
        }
        for (int c = 0; c < p.size(); ++c) {
            peak[c] = qMax(peak.at(c), p.at(c));
        }
    }
    QVector<float> rms = m_levelQueue.at(due - 1).rms;
    m_levelQueue.erase(m_levelQueue.begin(), m_levelQueue.begin() + due);
    emit levelsChanged(rms, peak);
}

void NPlaybackEngineGStreamer::queueSpectrum(GstMessage *msg)
{
    if (!m_spectrumEnabled) {
        return;
    }
    const GstStructure *s = gst_message_get_structure(msg);
    if (!s || !gst_structure_has_name(s, "spectrum")) {
        return;
    }
    const GValue *list = gst_structure_get_value(s, "magnitude");
    if (!list || !GST_VALUE_HOLDS_LIST(list)) {
        return;
    }

    SpectrumFrame frame;
    frame.due = _frameDue(s);
    guint n = gst_value_list_get_size(list);
    frame.magnitudes.resize(n);
    for (guint i = 0; i < n; ++i) {
        frame.magnitudes[i] = g_value_get_float(gst_value_list_get_value(list, i));
    }

    if (!m_spectrumRate) {
        GstPad *pad = gst_element_get_static_pad(m_spectrum, "sink");
        if (GstCaps *caps = gst_pad_get_current_caps(pad)) {
            gst_structure_get_int(gst_caps_get_structure(caps, 0), "rate", &m_spectrumRate);
            gst_caps_unref(caps);
        }
        gst_object_unref(pad);
    }
    _enqueue(m_spectrumQueue, frame);
}

void NPlaybackEngineGStreamer::releaseSpectrum()
{
    GstClockTime now;
    if (!m_spectrumEnabled || m_spectrumQueue.isEmpty() || !runningTime(&now)) {
        return;
    }
    // emit the newest frame that is due; older due frames are skipped
    int due = _dueFrames(m_spectrumQueue, now);
    if (due == 0) {
        return;
    }
    QVector<float> magnitudes = m_spectrumQueue.at(due - 1).magnitudes;
    m_spectrumQueue.erase(m_spectrumQueue.begin(), m_spectrumQueue.begin() + due);
    emit spectrumChanged(magnitudes, m_spectrumRate > 0 ? m_spectrumRate : 44100);
}

void NPlaybackEngineGStreamer::clearAnalyserQueues()
{
    m_spectrumQueue.clear();
    m_levelQueue.clear();
    m_spectrumRate = 0; // the next track may have a different rate
}
