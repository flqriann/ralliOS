#include "video/VideoFrameItem.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>

VideoFrameItem::VideoFrameItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

void VideoFrameItem::setSource(FrameSource *source)
{
    if (m_source == source)
        return;
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    if (m_source)
        connect(m_source, &FrameSource::frameAvailable, this, &QQuickItem::update);
    m_current = QImage();
    m_lastSeq = 0;
    update();
    emit sourceChanged();
}

void VideoFrameItem::setTouchTarget(QObject *target)
{
    if (m_touchTarget == target)
        return;
    m_touchTarget = target;
    const bool enabled = sink() != nullptr;
    setAcceptTouchEvents(enabled);
    setAcceptedMouseButtons(enabled ? Qt::LeftButton : Qt::NoButton);
    emit touchTargetChanged();
}

void VideoFrameItem::setMirror(bool mirror)
{
    if (m_mirror == mirror)
        return;
    m_mirror = mirror;
    update();
    emit mirrorChanged();
}

void VideoFrameItem::setFill(bool fill)
{
    if (m_fill == fill)
        return;
    m_fill = fill;
    update();
    emit fillChanged();
}

TouchSink *VideoFrameItem::sink() const
{
    return dynamic_cast<TouchSink *>(m_touchTarget.data());
}

QRectF VideoFrameItem::targetRect() const
{
    if (m_current.isNull() || !m_source)
        return QRectF();
    const QRectF crop = m_source->crop();
    const QSizeF video(m_current.width() * crop.width(), m_current.height() * crop.height());
    if (m_fill || video.isEmpty())
        return boundingRect();
    const QSizeF scaled = video.scaled(size(), Qt::KeepAspectRatio);
    return QRectF((width() - scaled.width()) / 2, (height() - scaled.height()) / 2, scaled.width(), scaled.height());
}

void VideoFrameItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry != oldGeometry)
        update();
}

QSGNode *VideoFrameItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(oldNode);

    bool isNew = false;
    if (m_source) {
        const QImage frame = m_source->takeFrame(&m_lastSeq, &isNew);
        if (isNew)
            m_current = frame;
    }

    if (m_current.isNull()) {
        delete node;
        return nullptr;
    }

    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }

    // Nur bei neuem Frame (oder fehlender Textur) hochladen. Die alte gibt setTexture()
    // selbst frei, weil der Knoten die Textur besitzt (setOwnsTexture).
    if (isNew || !node->texture()) {
        if (auto *tex = window() ? window()->createTextureFromImage(m_current) : nullptr) {
            node->setTexture(tex);
        } else {
            delete node;
            return nullptr;
        }
    }

    const QRectF crop = m_source ? m_source->crop() : QRectF(0, 0, 1, 1);
    node->setSourceRect(QRectF(crop.x() * m_current.width(), crop.y() * m_current.height(),
                               crop.width() * m_current.width(), crop.height() * m_current.height()));
    node->setRect(targetRect());
    node->setTextureCoordinatesTransform(m_mirror ? QSGSimpleTextureNode::MirrorHorizontally
                                                  : QSGSimpleTextureNode::NoTransform);
    return node;
}

bool VideoFrameItem::mapToVideo(const QPointF &itemPos, TouchPoint &out, int id) const
{
    const QRectF target = targetRect();
    if (!target.isValid() || !m_source || m_current.isNull())
        return false;
    const QRectF crop = m_source->crop();
    double nx = qBound(0.0, (itemPos.x() - target.x()) / target.width(), 1.0);
    if (m_mirror)
        nx = 1.0 - nx;
    const double ny = qBound(0.0, (itemPos.y() - target.y()) / target.height(), 1.0);
    // Koordinaten im vollen Videobild (inkl. Ränder, die abgeschnitten werden)
    out.id = id;
    out.x = qBound(0, int((crop.x() + nx * crop.width()) * m_current.width()), m_current.width() - 1);
    out.y = qBound(0, int((crop.y() + ny * crop.height()) * m_current.height()), m_current.height() - 1);
    return true;
}

void VideoFrameItem::touchEvent(QTouchEvent *event)
{
    TouchSink *s = sink();
    if (!s || !targetRect().isValid()) {
        event->ignore();
        return;
    }

    QList<TouchPoint> active;
    QList<TouchPoint> pressed;
    QList<TouchPoint> released;
    const auto &tps = event->points();
    for (int i = 0; i < tps.size(); ++i) {
        const QEventPoint &p = tps.at(i);
        TouchPoint tp;
        if (!mapToVideo(p.position(), tp, p.id()))
            continue;
        if (p.state() == QEventPoint::Pressed) {
            pressed.append(tp);
        } else if (p.state() == QEventPoint::Released) {
            active.append(tp);
            released.append(tp);
        } else {
            active.append(tp);
        }
    }

    if (event->type() == QEvent::TouchCancel) {
        QList<TouchPoint> all = active;
        all.append(pressed);
        if (!all.isEmpty())
            s->sendTouch(TouchSink::Up, 0, all);
        event->accept();
        return;
    }

    for (const TouchPoint &p : std::as_const(pressed)) {
        active.append(p);
        const int idx = active.size() - 1;
        s->sendTouch(active.size() == 1 ? TouchSink::Down : TouchSink::PointerDown, idx, active);
    }

    if (pressed.isEmpty() && released.isEmpty() && !active.isEmpty())
        s->sendTouch(TouchSink::Move, 0, active);

    for (const TouchPoint &r : std::as_const(released)) {
        int idx = -1;
        for (int i = 0; i < active.size(); ++i) {
            if (active.at(i).id == r.id) {
                idx = i;
                break;
            }
        }
        if (idx < 0)
            continue;
        s->sendTouch(active.size() == 1 ? TouchSink::Up : TouchSink::PointerUp, idx, active);
        active.removeAt(idx);
    }

    event->accept();
}

// Maus = ein Finger (Desktop-Tests)
void VideoFrameItem::mousePressEvent(QMouseEvent *event)
{
    TouchSink *s = sink();
    TouchPoint tp;
    if (!s || !mapToVideo(event->position(), tp, 0)) {
        event->ignore();
        return;
    }
    s->sendTouch(TouchSink::Down, 0, {tp});
    event->accept();
}

void VideoFrameItem::mouseMoveEvent(QMouseEvent *event)
{
    TouchPoint tp;
    if (TouchSink *s = sink(); s && mapToVideo(event->position(), tp, 0))
        s->sendTouch(TouchSink::Move, 0, {tp});
}

void VideoFrameItem::mouseReleaseEvent(QMouseEvent *event)
{
    TouchPoint tp;
    if (TouchSink *s = sink(); s && mapToVideo(event->position(), tp, 0))
        s->sendTouch(TouchSink::Up, 0, {tp});
}
