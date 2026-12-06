#include "video/FrameSource.h"

#include <QMetaObject>

FrameSource::FrameSource(QObject *parent)
    : QObject(parent)
{
}

void FrameSource::setCrop(const QRectF &normalizedCrop)
{
    QMutexLocker lock(&m_mutex);
    m_crop = normalizedCrop;
}

QRectF FrameSource::crop() const
{
    QMutexLocker lock(&m_mutex);
    return m_crop;
}

void FrameSource::pushFrame(const QImage &image)
{
    ++m_count;
    {
        QMutexLocker lock(&m_mutex);
        m_frame = image;
        ++m_seq;
    }
    if (!m_notifyPending.exchange(true, std::memory_order_acq_rel)) {
        QMetaObject::invokeMethod(this, [this] { onFramePushed(); }, Qt::QueuedConnection);
    }
}

void FrameSource::onFramePushed()
{
    m_notifyPending.store(false, std::memory_order_release);
    bool hasFrame = false;
    QSize size;
    {
        QMutexLocker lock(&m_mutex);
        hasFrame = !m_frame.isNull();
        size = m_frame.size();
    }
    if (!hasFrame)
        return;
    if (!m_active) {
        m_active = true;
        emit activeChanged();
    }
    if (size != m_size) {
        m_size = size;
        emit frameSizeChanged();
    }
    emit frameAvailable();
}

void FrameSource::clear()
{
    {
        QMutexLocker lock(&m_mutex);
        m_frame = QImage();
        ++m_seq;
    }
    QMetaObject::invokeMethod(this, [this] {
        bool isEmpty = false;
        {
            QMutexLocker lock(&m_mutex);
            isEmpty = m_frame.isNull();
        }
        if (!isEmpty)
            return;
        if (m_active) {
            m_active = false;
            emit activeChanged();
        }
        if (m_size != QSize()) {
            m_size = QSize();
            emit frameSizeChanged();
        }
        emit frameAvailable();
    }, Qt::QueuedConnection);
}

QImage FrameSource::takeFrame(quint64 *lastSeq, bool *isNew)
{
    QMutexLocker lock(&m_mutex);
    const bool changed = !lastSeq || *lastSeq != m_seq;
    if (isNew)
        *isNew = changed;
    if (lastSeq)
        *lastSeq = m_seq;
    return changed ? m_frame : QImage();
}
