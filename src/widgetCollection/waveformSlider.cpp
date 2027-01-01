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

#include "waveformSlider.h"

#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainterPath>
#include <QStyleOptionFocusRect>
#include <QStylePainter>
#include <QtMath>

#include "playlistDataItem.h"
#include "pluginLoader.h"
#include "settings.h"
#include "utils.h"
#include "waveformBuilderInterface.h"

#define IDLE_INTERVAL 60
#define FAST_INTERVAL 10
#define MAX_ZOOM 4.0          // the stored wave has about a point per pixel at 4x on a Retina screen
#define FOLLOW_PAUSE_MSEC 5000 // after a pan, before the view follows the playhead again
#define PAGE_MARGIN 0.05       // the view turns a page when the playhead is this near its edge

NWaveformSlider::NWaveformSlider(QWidget *parent) : QAbstractSlider(parent)
{
    m_radius = 0;
    m_fileDrop = false;
    m_background = QBrush(Qt::darkBlue);
    m_waveBackground = QBrush(Qt::darkGreen);
    m_waveBorderColor = QColor(Qt::green);
    m_progressPlayingBackground = QBrush(Qt::darkCyan);
    m_progressPausedBackground = QBrush(Qt::darkYellow);
    m_remainingPlayingBackground = QBrush(Qt::NoBrush);
    m_remainingPausedBackground = QBrush(Qt::NoBrush);
    m_groovePlayingColor = QColor(Qt::transparent);
    m_groovePausedColor = QColor(Qt::transparent);
    m_playingComposition = QPainter::CompositionMode_Screen;
    m_pausedComposition = QPainter::CompositionMode_Screen;
    m_fileDropBorderColor = QColor(Qt::transparent);
    m_fileDropBackground = QBrush(Qt::NoBrush);
    m_colorScheme = NSettings::instance()->value("WaveformStyle").toString();
    m_rgbMode = m_colorScheme != "skin";
    m_accentColor = QColor(NSettings::instance()->value("AccentColor").toString());
    m_clipDuration = 0;
    m_zoom = m_oldZoom = 1.0;
    m_viewStart = 0.0;
    m_followAfter = 0;

    setMinimum(0);
    setMaximum(10000);

    m_waveBuilder = dynamic_cast<NWaveformBuilderInterface *>(
        NPluginLoader::getPlugin(N::WaveformBuilder));
    Q_ASSERT(m_waveBuilder);

    m_timer = new QTimer(this);
    connect(m_timer, SIGNAL(timeout()), this, SLOT(checkForUpdate()));
    m_timer->setInterval(IDLE_INTERVAL);
    m_timer->start();

    setAcceptDrops(true);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    setMinimumHeight(50);
    setMinimumWidth(150);

    m_oldSize = QSize(0, 0);
    init();

    // a trackpad pinch goes to the widget under the fingers, which is usually the track
    // information drawn over the wave, and isn't passed on: watch for it here
    qApp->installEventFilter(this);
}

void NWaveformSlider::setPausedState(bool state)
{
    m_pausedState = state;
    update();
}

void NWaveformSlider::init()
{
    m_oldBuilderIndex = -1;
    m_oldBuilderPos = -1;
    m_pausedState = false;
    m_needsUpdate = false;
    m_hasMedia = false;
}

QSize NWaveformSlider::sizeHint() const
{
    return QSize(200, 80);
}

NWaveformSlider::~NWaveformSlider() {}

void NWaveformSlider::resizeEvent(QResizeEvent *event)
{
    QAbstractSlider::resizeEvent(event);
    checkForUpdate();
}

void NWaveformSlider::checkForUpdate()
{
    if (!m_waveBuilder) {
        return;
    }

    float builderPos;
    int builderIndex;
    m_waveBuilder->positionAndIndex(builderPos, builderIndex);

    if (m_oldSize != size() || m_oldBuilderIndex != builderIndex || m_oldZoom != m_zoom) {
        m_needsUpdate = true;
    }

    if ((builderPos != 0.0 && builderPos != 1.0) && m_timer->interval() != FAST_INTERVAL) {
        m_timer->setInterval(FAST_INTERVAL);
    } else if ((builderPos == 0.0 || builderPos == 1.0) && m_timer->interval() != IDLE_INTERVAL) {
        m_timer->setInterval(IDLE_INTERVAL);
    }

    if (m_needsUpdate) {
        QPainter painter;
        qreal dpr = devicePixelRatioF();
        // zoomed, the images are the whole track at the zoomed width; paintEvent shows a window
        QImage image(waveWidth() * dpr, height() * dpr, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        QImage waveImage;
        waveImage = m_backgroundImage = m_progressPlayingImage = m_progressPausedImage =
            m_remainingPlayingImage = m_remainingPausedImage = image;
        QRectF imageRect(0, 0, waveWidth(), height());

        m_oldBuilderPos = builderPos;
        m_oldBuilderIndex = builderIndex;
        m_oldSize = size();
        m_oldZoom = m_zoom;

        // waveform >>
        waveImage.fill(0);
        if (m_rgbMode && m_colorScheme == "3band") {
            drawThreeBandWave(waveImage);
        } else if (m_rgbMode) {
            drawRgbWave(waveImage);
        } else {
            painter.begin(&waveImage);
            painter.setBrush(m_waveBackground);
            QPen wavePen;
            wavePen.setWidth(0);
            wavePen.setColor(m_waveBorderColor);
            painter.setPen(wavePen);

            QPainterPath pathPos;
            QPainterPath pathNeg;
            // a point per pixel, the loudest of the peaks under it (there can be far more peaks)
            const NWaveformPeaks &peaks = m_waveBuilder->peaks();
            int nPeaks = qMin(m_oldBuilderIndex, peaks.size());
            int nColumns = qCeil(m_oldBuilderPos * waveWidth());
            for (int c = 0; c < nColumns && nPeaks > 0; ++c) {
                int i0 = qFloor((qreal)c / nColumns * nPeaks);
                int i1 = qMin(nPeaks, qMax(i0 + 1, qFloor((qreal)(c + 1) / nColumns * nPeaks)));
                if (i0 >= nPeaks) {
                    break;
                }
                qreal pos = 0, neg = 0;
                for (int i = i0; i < i1; ++i) {
                    pos = qMax(pos, peaks.positive(i));
                    neg = qMin(neg, peaks.negative(i));
                }
                pathPos.lineTo(c + 0.5, (1 + pos) * (height() / 2.0));
                pathNeg.lineTo(c + 0.5, (1 + neg) * (height() / 2.0));
            }
            QPainterPath fullPath(pathNeg);
            fullPath.connectPath(pathPos.toReversed());
            fullPath.closeSubpath();
            painter.setRenderHint(QPainter::Antialiasing);
            painter.drawPath(fullPath);
            painter.end();
        }
        drawClipMarks(waveImage);
        // << waveform

        // main background >>
        painter.begin(&m_backgroundImage);
        m_backgroundImage.fill(0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_background);
        painter.setRenderHint(QPainter::Antialiasing);
        if (m_zoom > 1.0) { // the corners are the window's, so paintEvent rounds them
            painter.drawRect(imageRect);
        } else {
            painter.drawRoundedRect(imageRect, m_radius, m_radius);
        }
        painter.end();
        // << main background

        QList<QImage *> images;
        images << &m_progressPlayingImage << &m_progressPausedImage << &m_remainingPlayingImage
               << &m_remainingPausedImage;
        QList<QPainter::CompositionMode> modes;
        modes << m_playingComposition << m_pausedComposition << m_playingComposition
              << m_pausedComposition;
        QList<QBrush> brushes;
        brushes << m_progressPlayingBackground << m_progressPausedBackground
                << m_remainingPlayingBackground << m_remainingPausedBackground;
        // RGB mode keeps the wave colors intact and marks progress by brightness instead
        QList<qreal> rgbOpacities;
        rgbOpacities << 1.0 << 0.85 << 0.45 << 0.35;
        for (int i = 0; i < images.size(); ++i) {
            if (m_rgbMode) {
                painter.begin(images[i]);
                images[i]->fill(0);
                painter.setOpacity(rgbOpacities[i]);
                painter.drawImage(0, 0, waveImage);
                painter.setOpacity(1.0);
                painter.setCompositionMode(QPainter::CompositionMode_DestinationAtop);
                painter.drawImage(0, 0, m_backgroundImage);
                painter.end();
                continue;
            }
            painter.begin(images[i]);
            images[i]->fill(0);
            painter.setPen(Qt::NoPen);
            painter.setBrush(brushes[i]);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.drawRect(imageRect);
            painter.setCompositionMode(modes[i]);
            painter.drawImage(0, 0, waveImage);
            painter.setCompositionMode(QPainter::CompositionMode_DestinationAtop);
            painter.drawImage(0, 0, m_backgroundImage);
            painter.end();
        }

        update();
        m_needsUpdate = false;
    }
}

void NWaveformSlider::drawRgbWave(QImage &image)
{
    const NWaveformPeaks &peaks = m_waveBuilder->peaks();
    int nPeaks = qMin(m_oldBuilderIndex, peaks.size());
    if (nPeaks <= 0) {
        return;
    }

    // normalize each band to its own maximum so that all three contribute
    qreal maxLow = 0, maxMid = 0, maxHigh = 0;
    for (int i = 0; i < nPeaks; ++i) {
        maxLow = qMax(maxLow, peaks.low(i));
        maxMid = qMax(maxMid, peaks.mid(i));
        maxHigh = qMax(maxHigh, peaks.high(i));
    }
    if (maxLow <= 0)
        maxLow = 1;
    if (maxMid <= 0)
        maxMid = 1;
    if (maxHigh <= 0)
        maxHigh = 1;

    qreal dpr = image.devicePixelRatio();
    int nColumns = qCeil(m_oldBuilderPos * waveWidth() * dpr); // device pixels already built
    qreal halfHeight = height() / 2.0;

    QPainter painter(&image);
    QPen pen;
    pen.setWidthF(1.0 / dpr);
    pen.setCapStyle(Qt::FlatCap);

    for (int c = 0; c < nColumns; ++c) {
        int i0 = qFloor((qreal)c / nColumns * nPeaks);
        int i1 = qMax(i0 + 1, qFloor((qreal)(c + 1) / nColumns * nPeaks));
        i1 = qMin(i1, nPeaks);
        if (i0 >= nPeaks) {
            break;
        }

        qreal pos = 0, neg = 0, low = 0, mid = 0, high = 0;
        for (int i = i0; i < i1; ++i) {
            pos = qMax(pos, peaks.positive(i));
            neg = qMin(neg, peaks.negative(i));
            low = qMax(low, peaks.low(i));
            mid = qMax(mid, peaks.mid(i));
            high = qMax(high, peaks.high(i));
        }

        low /= maxLow;
        mid /= maxMid;
        high /= maxHigh;
        QColor color = bandColor(low, mid, high);

        pen.setColor(color);
        painter.setPen(pen);
        qreal x = (c + 0.5) / dpr;
        painter.drawLine(QPointF(x, (1 + neg) * halfHeight), QPointF(x, (1 + pos) * halfHeight));
    }
}

// Red lines through the waveform wherever the track clips (Audacity's "show clipping").
void NWaveformSlider::drawClipMarks(QImage &image)
{
    if (m_clipTimeline.isEmpty() || m_clipDuration <= 0) {
        return;
    }
    const NWaveformPeaks &peaks = m_waveBuilder->peaks();
    int nPeaks = qMin(m_oldBuilderIndex, peaks.size());
    if (nPeaks <= 0) {
        return;
    }

    qreal dpr = image.devicePixelRatio();
    qreal totalColumns = waveWidth() * dpr;
    int nColumns = qCeil(m_oldBuilderPos * totalColumns); // device pixels already built
    qreal halfHeight = height() / 2.0;
    int nBins = m_clipTimeline.size();

    QPainter painter(&image);
    QPen pen;
    pen.setWidthF(1.0 / dpr);
    pen.setCapStyle(Qt::FlatCap);

    for (int c = 0; c < nColumns; ++c) {
        // the stretch of the track this column stands for
        int b0 = qBound(0, (int)(c / totalColumns * m_clipDuration / N_CLIP_BIN_SECONDS),
                        nBins - 1);
        int b1 = qBound(b0, (int)((c + 1) / totalColumns * m_clipDuration / N_CLIP_BIN_SECONDS),
                        nBins - 1);
        int clipped = 0; // the most clipped samples in any bin under this column
        for (int b = b0; b <= b1; ++b) {
            clipped = qMax(clipped, (int)(quint8)m_clipTimeline.at(b));
        }
        if (clipped == 0) {
            continue;
        }
        // a little clipping is a faint mark, a lot is solid red
        pen.setColor(QColor(255, 45, 45, 90 + qMin(165, clipped * 6)));
        painter.setPen(pen);

        int i0 = qFloor((qreal)c / nColumns * nPeaks);
        int i1 = qMin(nPeaks, qMax(i0 + 1, qFloor((qreal)(c + 1) / nColumns * nPeaks)));
        if (i0 >= nPeaks) {
            break;
        }
        qreal pos = 0, neg = 0;
        for (int i = i0; i < i1; ++i) {
            pos = qMax(pos, peaks.positive(i));
            neg = qMin(neg, peaks.negative(i));
        }
        qreal x = (c + 0.5) / dpr;
        painter.drawLine(QPointF(x, (1 + neg) * halfHeight), QPointF(x, (1 + pos) * halfHeight));
    }
}

void NWaveformSlider::setClipTimeline(const QByteArray &timeline, double durationSec)
{
    if (timeline == m_clipTimeline && durationSec == m_clipDuration) {
        return;
    }
    m_clipTimeline = timeline;
    m_clipDuration = durationSec;
    m_needsUpdate = true;
    checkForUpdate();
}

// 3-Band: the low, mid and high bands as three overlaid waveforms, drawn back to front
// in rekordbox's colours (low blue, mid amber, high white)
void NWaveformSlider::drawThreeBandWave(QImage &image)
{
    const NWaveformPeaks &peaks = m_waveBuilder->peaks();
    int nPeaks = qMin(m_oldBuilderIndex, peaks.size());
    if (nPeaks <= 0) {
        return;
    }

    qreal maxLevel[3] = {0, 0, 0};
    for (int i = 0; i < nPeaks; ++i) {
        maxLevel[0] = qMax(maxLevel[0], peaks.low(i));
        maxLevel[1] = qMax(maxLevel[1], peaks.mid(i));
        maxLevel[2] = qMax(maxLevel[2], peaks.high(i));
    }
    for (qreal &level : maxLevel) {
        if (level <= 0) {
            level = 1;
        }
    }

    const QColor colors[3] = {QColor(0x2F, 0x6B, 0xFF), QColor(0xF2, 0xA3, 0x3A),
                              QColor(0xFF, 0xFF, 0xFF)};
    qreal dpr = image.devicePixelRatio();
    int nColumns = qCeil(m_oldBuilderPos * waveWidth() * dpr); // device pixels already built
    qreal halfHeight = height() / 2.0;

    QPainter painter(&image);
    QPen pen;
    pen.setWidthF(1.0 / dpr);
    pen.setCapStyle(Qt::FlatCap);

    for (int c = 0; c < nColumns; ++c) {
        int i0 = qFloor((qreal)c / nColumns * nPeaks);
        int i1 = qMax(i0 + 1, qFloor((qreal)(c + 1) / nColumns * nPeaks));
        i1 = qMin(i1, nPeaks);
        if (i0 >= nPeaks) {
            break;
        }

        qreal level[3] = {0, 0, 0};
        for (int i = i0; i < i1; ++i) {
            level[0] = qMax(level[0], peaks.low(i));
            level[1] = qMax(level[1], peaks.mid(i));
            level[2] = qMax(level[2], peaks.high(i));
        }

        qreal x = (c + 0.5) / dpr;
        for (int band = 0; band < 3; ++band) {
            qreal extent = qBound(0.0, level[band] / maxLevel[band], 1.0) * halfHeight;
            pen.setColor(colors[band]);
            painter.setPen(pen);
            painter.drawLine(QPointF(x, halfHeight - extent), QPointF(x, halfHeight + extent));
        }
    }
}

// low/mid/high are band levels normalised to 0..1
QColor NWaveformSlider::bandColor(qreal low, qreal mid, qreal high) const
{
    qreal strongest = qMax(low, qMax(mid, high));
    if (strongest <= 0) {
        return QColor(Qt::darkGray);
    }
    qreal r = low / strongest, g = mid / strongest, b = high / strongest;

    if (m_colorScheme == "vivid") {
        // stretch so the weakest band drops to 0: fully saturated hues
        qreal weakest = qMin(r, qMin(g, b));
        if (1.0 - weakest > 0.05) {
            r = (r - weakest) / (1.0 - weakest);
            g = (g - weakest) / (1.0 - weakest);
            b = (b - weakest) / (1.0 - weakest);
        }
        return QColor::fromRgbF(r, g, b);
    }

    if (m_colorScheme == "blue" || (m_colorScheme == "accent" && m_accentColor.isValid())) {
        // one colour, brighter (towards white) where there's more top end
        QColor base = m_colorScheme == "blue" ? QColor(0x2F, 0x6B, 0xFF) : m_accentColor;
        qreal t = 0.7 * high / (low + mid + high);
        return QColor::fromRgbF(base.redF() + (1 - base.redF()) * t,
                                base.greenF() + (1 - base.greenF()) * t,
                                base.blueF() + (1 - base.blueF()) * t);
    }

    return QColor::fromRgbF(r, g, b); // "rgb": balanced, as before
}

void NWaveformSlider::setColorScheme(const QString &scheme, const QColor &accent)
{
    if (scheme == m_colorScheme && accent == m_accentColor) {
        return;
    }
    m_colorScheme = scheme;
    m_accentColor = accent;
    m_needsUpdate = true;
    checkForUpdate();
}

void NWaveformSlider::setRgbMode(bool enabled)
{
    if (m_rgbMode == enabled) {
        return;
    }
    m_rgbMode = enabled;
    m_needsUpdate = true;
    checkForUpdate();
}

void NWaveformSlider::paintEvent(QPaintEvent *)
{
    QPainter painter(this);

    if (m_hasMedia) {
        // the playhead in the widget, and where the shown window starts in the images
        qreal offset = m_viewStart * m_zoom * width();
        qreal x = (qreal)value() / maximum() * m_zoom * width() - offset;
        qreal split = qBound(0.0, x, (qreal)width());
        qreal dpr = devicePixelRatioF();
        QTransform transform;
        transform.scale(dpr, dpr);

        painter.save();
        if (m_zoom > 1.0 && m_radius > 0) {
            QPainterPath corners;
            corners.addRoundedRect(QRectF(rect()), m_radius, m_radius);
            painter.setClipPath(corners);
        }

        QRectF left = QRectF(0, 0, split, height());
        painter.drawImage(left, m_pausedState ? m_progressPausedImage : m_progressPlayingImage,
                          transform.mapRect(left.translated(offset, 0)));

        QRectF right = QRectF(split, 0, width() - split, height());
        painter.drawImage(right, m_pausedState ? m_remainingPausedImage : m_remainingPlayingImage,
                          transform.mapRect(right.translated(offset, 0)));

        QColor grooveColor = m_pausedState ? m_groovePausedColor : m_groovePlayingColor;
        if (grooveColor != Qt::transparent && x >= 0 && x <= width()) {
            painter.setPen(grooveColor);
            painter.drawLine(QLineF(x, 0, x, height()));
        }

        // zoomed: which part of the track is shown, along the bottom
        if (m_zoom > 1.0) {
            qreal barHeight = 3;
            QRectF track(0, height() - barHeight, width(), barHeight);
            painter.fillRect(track, QColor(255, 255, 255, 40));
            painter.fillRect(QRectF(m_viewStart * width(), track.top(), width() / m_zoom, barHeight),
                             QColor(255, 255, 255, 150));
        }
        painter.restore();
    } else {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_background);
        painter.drawRoundedRect(rect(), m_radius, m_radius);
    }

    if (m_fileDrop) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(m_fileDropBorderColor);
        painter.setBrush(m_fileDropBackground);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_radius - 1,
                                m_radius - 1);
    }
}

void NWaveformSlider::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        return;
    }

    qreal value = positionAt((qreal)event->x() / width());

    m_followAfter = 0; // a click ends a pan's look elsewhere
    emit sliderMoved(value);
    setValue(value);
}

// Cmd + scroll (Ctrl elsewhere) zooms; zoomed, a sideways scroll moves along the track.
// A plain scroll is left to the window (the volume).
void NWaveformSlider::wheelEvent(QWheelEvent *event)
{
    QPoint angle = event->angleDelta();
    if (!m_hasMedia) {
        event->ignore();
        return;
    }
    if (event->modifiers() & Qt::ControlModifier) {
        if (angle.y() != 0) {
            setZoom(m_zoom * qPow(2.0, angle.y() / 480.0), event->position().x() / width());
        }
        event->accept();
        return;
    }
    if (m_zoom > 1.0 && qAbs(angle.x()) > qAbs(angle.y())) {
        // trackpads give pixels; a mouse's tilt wheel only steps
        qreal dx = !event->pixelDelta().isNull() ? event->pixelDelta().x() : angle.x() / 4.0;
        m_viewStart -= dx / (m_zoom * width());
        clampView();
        m_followAfter = QDateTime::currentMSecsSinceEpoch() + FOLLOW_PAUSE_MSEC;
        update();
        event->accept();
        return;
    }
    event->ignore();
}

bool NWaveformSlider::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::NativeGesture && m_hasMedia && isVisible()) {
        QNativeGestureEvent *gesture = static_cast<QNativeGestureEvent *>(event);
        QPoint pos = mapFromGlobal(gesture->globalPos());
        if (gesture->gestureType() == Qt::ZoomNativeGesture && rect().contains(pos)) {
            setZoom(m_zoom * (1.0 + gesture->value()), (qreal)pos.x() / width());
            return true;
        }
    }
    return QAbstractSlider::eventFilter(watched, event);
}

int NWaveformSlider::waveWidth() const
{
    return qRound(width() * m_zoom);
}

// anchorX: the point that stays put, a fraction of the widget's width. While playing that's
// the playhead, if it's in view, so the music being played doesn't slide away.
void NWaveformSlider::setZoom(qreal zoom, qreal anchorX)
{
    zoom = qBound(1.0, zoom, MAX_ZOOM);
    if (qAbs(zoom - 1.0) < 0.02) {
        zoom = 1.0;
    }
    if (zoom == m_zoom) {
        return;
    }
    qreal playhead = ((qreal)value() / maximum() - m_viewStart) * m_zoom;
    if (!m_pausedState && playhead >= 0.0 && playhead <= 1.0) {
        anchorX = playhead;
    }
    qreal anchor = m_viewStart + anchorX / m_zoom; // the track position there
    m_zoom = zoom;
    m_viewStart = anchor - anchorX / m_zoom;
    clampView();
    checkForUpdate();
    update();
}

void NWaveformSlider::clampView()
{
    m_viewStart = qBound(0.0, m_viewStart, 1.0 - 1.0 / m_zoom);
}

// zoomed, the view turns a page when the playhead nears its right edge, or is out of view
// (a seek, a new track): turning pages, not sliding, keeps a click's target under the mouse
void NWaveformSlider::followPlayhead()
{
    if (m_zoom <= 1.0 || QDateTime::currentMSecsSinceEpoch() < m_followAfter) {
        return;
    }
    qreal span = 1.0 / m_zoom;
    qreal pos = (qreal)value() / maximum();
    if (pos < m_viewStart || pos > m_viewStart + span * (1.0 - PAGE_MARGIN)) {
        m_viewStart = pos - span * PAGE_MARGIN;
        clampView();
        update();
    }
}

void NWaveformSlider::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::StyleChange) {
        m_needsUpdate = true;
    }
    QWidget::changeEvent(event);
}

void NWaveformSlider::setValue(qreal value)
{
    QAbstractSlider::setValue(value * maximum());
    followPlayhead();
}

// a new track keeps the zoom, and starts at its beginning
void NWaveformSlider::setMedia(const QString &file)
{
    init();
    m_viewStart = 0.0;
    m_followAfter = 0;

    if (file.isEmpty() || !QFile(file).exists()) {
        m_hasMedia = false;
        return;
    }

    m_hasMedia = true;
    m_waveBuilder->start(file);
}

// STYLESHEET PROPERTIES >>
int NWaveformSlider::radius() const
{
    return m_radius;
}

void NWaveformSlider::setRadius(int radius)
{
    m_radius = radius;
}

QBrush NWaveformSlider::background() const
{
    return m_background;
}

void NWaveformSlider::setBackground(QBrush brush)
{
    m_background = brush;
}

QBrush NWaveformSlider::waveBackground() const
{
    return m_waveBackground;
}

void NWaveformSlider::setWaveBackground(QBrush brush)
{
    m_waveBackground = brush;
}

QColor NWaveformSlider::waveBorderColor() const
{
    return m_waveBorderColor;
}

void NWaveformSlider::setWaveBorderColor(QColor color)
{
    m_waveBorderColor = color;
}

QBrush NWaveformSlider::progressPlayingBackground() const
{
    return m_progressPlayingBackground;
}

void NWaveformSlider::setProgressPlayingBackground(QBrush brush)
{
    m_progressPlayingBackground = brush;
}

QBrush NWaveformSlider::progressPausedBackground() const
{
    return m_progressPausedBackground;
}

void NWaveformSlider::setProgressPausedBackground(QBrush brush)
{
    m_progressPausedBackground = brush;
}

QBrush NWaveformSlider::remainingPlayingBackground() const
{
    return m_remainingPlayingBackground;
}

void NWaveformSlider::setRemainingPlayingBackground(QBrush brush)
{
    m_remainingPlayingBackground = brush;
}

QBrush NWaveformSlider::remainingPausedBackground() const
{
    return m_remainingPausedBackground;
}

void NWaveformSlider::setRemainingPausedBackground(QBrush brush)
{
    m_remainingPausedBackground = brush;
}

QColor NWaveformSlider::groovePlayingColor() const
{
    return m_groovePlayingColor;
}

void NWaveformSlider::setGroovePlayingColor(QColor color)
{
    m_groovePlayingColor = color;
}

QColor NWaveformSlider::groovePausedColor() const
{
    return m_groovePausedColor;
}

void NWaveformSlider::setGroovePausedColor(QColor color)
{
    m_groovePausedColor = color;
}

QString NWaveformSlider::playingComposition() const
{
    return ENUM_TO_STR(N, CompositionMode, m_playingComposition);
}

void NWaveformSlider::setPlayingComposition(const QString &mode)
{
    m_playingComposition = (QPainter::CompositionMode)STR_TO_ENUM(N, CompositionMode,
                                                                  mode.toLatin1());
}

QString NWaveformSlider::pausedComposition() const
{
    return ENUM_TO_STR(N, CompositionMode, m_pausedComposition);
}

void NWaveformSlider::setPausedComposition(const QString &mode)
{
    m_pausedComposition = (QPainter::CompositionMode)STR_TO_ENUM(N, CompositionMode,
                                                                 mode.toLatin1());
}

QColor NWaveformSlider::fileDropBorderColor() const
{
    return m_fileDropBorderColor;
}

void NWaveformSlider::setFileDropBorderColor(QColor color)
{
    m_fileDropBorderColor = color;
}

QBrush NWaveformSlider::fileDropBackground() const
{
    return m_fileDropBackground;
}

void NWaveformSlider::setFileDropBackground(QBrush brush)
{
    m_fileDropBackground = brush;
}
// << STYLESHEET PROPERTIES

// DRAG & DROP >>
void NWaveformSlider::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls() && !event->mimeData()->urls().isEmpty()) {
        event->acceptProposedAction();
        m_fileDrop = true;
        update();
    } else {
        event->ignore();
    }
}

void NWaveformSlider::dragMoveEvent(QDragMoveEvent *event)
{
    event->acceptProposedAction();
}

void NWaveformSlider::dragLeaveEvent(QDragLeaveEvent *event)
{
    event->accept();
    m_fileDrop = false;
    update();
}

void NWaveformSlider::dropEvent(QDropEvent *event)
{
    const QMimeData *data = event->mimeData();
    if (data->hasUrls()) {
        QList<NPlaylistDataItem> dataItems;
        foreach (QUrl url, data->urls()) {
            dataItems << NUtils::dirListRecursive(url.toLocalFile());
        }
        emit filesDropped(dataItems);
    }

    event->acceptProposedAction();

    m_fileDrop = false;
    update();
}

QStringList NWaveformSlider::mimeTypes() const
{
    QStringList qstrList;
    qstrList.append("text/uri-list");
    return qstrList;
}
// << DRAG & DROP
