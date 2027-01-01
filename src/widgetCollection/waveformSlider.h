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

#ifndef N_WAVEFORM_SLIDER_H
#define N_WAVEFORM_SLIDER_H

#include <QAbstractSlider>
#include <QPainter>
#include <QVector>

struct NPlaylistDataItem;
class NWaveformBuilderInterface;

class NWaveformSlider : public QAbstractSlider
{
    Q_OBJECT
    // clang-format off
    Q_PROPERTY(int radius READ radius WRITE setRadius)
    Q_PROPERTY(QBrush background READ background WRITE setBackground)
    Q_PROPERTY(QBrush wave_background READ waveBackground WRITE setWaveBackground)
    Q_PROPERTY(QColor wave_border_color READ waveBorderColor WRITE setWaveBorderColor)
    Q_PROPERTY(QBrush progress_playing_background READ progressPlayingBackground WRITE setProgressPlayingBackground)
    Q_PROPERTY(QBrush progress_paused_background READ progressPausedBackground WRITE setProgressPausedBackground)
    Q_PROPERTY(QBrush remaining_playing_background READ remainingPlayingBackground WRITE setRemainingPlayingBackground)
    Q_PROPERTY(QBrush remaining_paused_background READ remainingPausedBackground WRITE setRemainingPausedBackground)
    Q_PROPERTY(QString playing_composition READ playingComposition WRITE setPlayingComposition)
    Q_PROPERTY(QString paused_composition READ pausedComposition WRITE setPausedComposition)
    Q_PROPERTY(QColor groove_playing_background READ groovePlayingColor WRITE setGroovePlayingColor)
    Q_PROPERTY(QColor groove_paused_background READ groovePausedColor WRITE setGroovePausedColor)
    Q_PROPERTY(QColor file_drop_border_color READ fileDropBorderColor WRITE setFileDropBorderColor)
    Q_PROPERTY(QBrush file_drop_background READ fileDropBackground WRITE setFileDropBackground)
    // clang-format on

private:
    NWaveformBuilderInterface *m_waveBuilder;
    QImage m_backgroundImage;
    QImage m_progressPlayingImage;
    QImage m_progressPausedImage;
    QImage m_remainingPlayingImage;
    QImage m_remainingPausedImage;
    QTimer *m_timer;
    bool m_pausedState;
    QSize m_oldSize;
    int m_oldBuilderIndex;
    float m_oldBuilderPos;
    bool m_hasMedia;
    bool m_needsUpdate;
    bool m_rgbMode;
    QByteArray m_clipTimeline; // clipped samples per N_CLIP_BIN_SECONDS, empty: none known
    double m_clipDuration;
    QString m_colorScheme; // "rgb", "vivid", "accent", "blue", "3band" or "skin"
    QColor m_accentColor;
    QColor bandColor(qreal low, qreal mid, qreal high) const;

    // zoom: 1 shows the whole track; above it the wave is drawn wider than the widget and
    // a window of it is shown, starting at m_viewStart (a fraction of the track)
    qreal m_zoom;
    qreal m_oldZoom;
    qreal m_viewStart;
    qint64 m_followAfter; // a pan stops the view following the playhead until then (msec)
    int waveWidth() const;
    void setZoom(qreal zoom, qreal anchorX);
    void clampView();
    void followPlayhead();
    bool eventFilter(QObject *watched, QEvent *event);

    void drawRgbWave(QImage &image);
    void drawThreeBandWave(QImage &image);
    void drawClipMarks(QImage &image);
    void mousePressEvent(QMouseEvent *event);
    void wheelEvent(QWheelEvent *event);
    void paintEvent(QPaintEvent *event);
    void resizeEvent(QResizeEvent *event);
    void changeEvent(QEvent *event);
    void init();

public:
    NWaveformSlider(QWidget *parent = 0);
    ~NWaveformSlider();
    QSize sizeHint() const;
    qreal zoom() const { return m_zoom; }
    // the track position (0..1) under x, a fraction of the widget's width
    qreal positionAt(qreal x) const { return qBound(0.0, m_viewStart + x / m_zoom, 1.0); }

public slots:
    void setMedia(const QString &file);
    void setPausedState(bool);
    void setValue(qreal value);
    void setRgbMode(bool enabled);
    // red marks where the track clips; an empty timeline turns them off
    void setClipTimeline(const QByteArray &timeline, double durationSec);
    void setColorScheme(const QString &scheme, const QColor &accent);

private slots:
    void checkForUpdate();
    void setValue(int){};

signals:
    void sliderMoved(qreal value);

    // DRAG & DROP >>
private:
    bool m_fileDrop;

protected:
    QStringList mimeTypes() const;
    virtual void dragEnterEvent(QDragEnterEvent *event);
    virtual void dragMoveEvent(QDragMoveEvent *event);
    virtual void dragLeaveEvent(QDragLeaveEvent *event);
    virtual void dropEvent(QDropEvent *event);

signals:
    void filesDropped(const QList<NPlaylistDataItem> &dataItems);
    // << DRAG & DROP

    // STYLESHEET PROPERTIES >>
private:
    int m_radius;
    QBrush m_background;
    QBrush m_waveBackground;
    QColor m_waveBorderColor;
    QBrush m_progressPlayingBackground;
    QBrush m_progressPausedBackground;
    QBrush m_remainingPlayingBackground;
    QBrush m_remainingPausedBackground;
    QColor m_groovePlayingColor;
    QColor m_groovePausedColor;
    QPainter::CompositionMode m_playingComposition;
    QPainter::CompositionMode m_pausedComposition;
    QColor m_fileDropBorderColor;
    QBrush m_fileDropBackground;

public:
    int radius() const;
    void setRadius(int radius);

    QBrush background() const;
    void setBackground(QBrush brush);

    QBrush waveBackground() const;
    void setWaveBackground(QBrush brush);

    QColor waveBorderColor() const;
    void setWaveBorderColor(QColor color);

    QBrush progressPlayingBackground() const;
    void setProgressPlayingBackground(QBrush brush);

    QBrush progressPausedBackground() const;
    void setProgressPausedBackground(QBrush brush);

    QBrush remainingPlayingBackground() const;
    void setRemainingPlayingBackground(QBrush brush);

    QBrush remainingPausedBackground() const;
    void setRemainingPausedBackground(QBrush brush);

    QString playingComposition() const;
    void setPlayingComposition(const QString &mode);

    QString pausedComposition() const;
    void setPausedComposition(const QString &mode);

    QColor groovePlayingColor() const;
    void setGroovePlayingColor(QColor color);

    QColor groovePausedColor() const;
    void setGroovePausedColor(QColor color);

    QColor fileDropBorderColor() const;
    void setFileDropBorderColor(QColor color);

    QBrush fileDropBackground() const;
    void setFileDropBackground(QBrush brush);
    // << STYLESHEET PROPERTIES
};

#endif
