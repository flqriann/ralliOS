#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include "video/FrameSource.h"

// Einzelner Berührungspunkt in Videokoordinaten (z. B. 1280x720 für AA).
struct TouchPoint
{
    int id;
    int x;
    int y;
};

// Empfaenger für Touch-Eingaben auf dem Videobild (Android Auto).
class TouchSink
{
public:
    enum Action { Down, Up, Move, PointerDown, PointerUp };
    virtual ~TouchSink() = default;
    virtual void sendTouch(Action action, int actionIndex, const QList<TouchPoint> &points) = 0;
};

// Zeigt die Bilder einer FrameSource an (Seitenverhaeltnis erhalten,
// optionaler Zuschnitt) und leitet Touch-Eingaben an einen TouchSink weiter.
class VideoFrameItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(FrameSource *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QObject *touchTarget READ touchTarget WRITE setTouchTarget NOTIFY touchTargetChanged)
    Q_PROPERTY(bool mirror READ mirror WRITE setMirror NOTIFY mirrorChanged)
    Q_PROPERTY(bool fill READ fill WRITE setFill NOTIFY fillChanged)

public:
    explicit VideoFrameItem(QQuickItem *parent = nullptr);

    FrameSource *source() const { return m_source; }
    void setSource(FrameSource *source);
    QObject *touchTarget() const { return m_touchTarget; }
    void setTouchTarget(QObject *target);
    bool mirror() const { return m_mirror; }
    void setMirror(bool mirror);
    bool fill() const { return m_fill; }
    void setFill(bool fill);

signals:
    void sourceChanged();
    void touchTargetChanged();
    void mirrorChanged();
    void fillChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void touchEvent(QTouchEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRectF targetRect() const;
    bool mapToVideo(const QPointF &itemPos, TouchPoint &out, int id) const;
    TouchSink *sink() const;

    QPointer<FrameSource> m_source;
    QPointer<QObject> m_touchTarget;
    QImage m_current;
    quint64 m_lastSeq = 0;
    bool m_mirror = false;
    bool m_fill = false;
};
