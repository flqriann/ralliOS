#pragma once

#include <QImage>
#include <atomic>
#include <QMutex>
#include <QObject>
#include <QRectF>
#include <QtQml/qqmlregistration.h>

// Thread-sichere Übergabe von Videobildern (Decoder-Thread -> Render-Thread).
// Genutzt für Android Auto und die Rückfahrkamera.
class FrameSource : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("wird vom Backend bereitgestellt")
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY frameSizeChanged)

public:
    explicit FrameSource(QObject *parent = nullptr);

    // Darf aus beliebigen Threads aufgerufen werden.
    void pushFrame(const QImage &image);
    void clear();

    // Anzuzeigender Ausschnitt des Bildes (normiert 0..1), z. B. ohne AA-Ränder.
    void setCrop(const QRectF &normalizedCrop);
    QRectF crop() const;

    QImage takeFrame(quint64 *lastSeq, bool *isNew);
    bool active() const { return m_active; }
    QSize frameSize() const { return m_size; }
    int frameCount() const { return m_count.load(); }   // gelieferte Bilder (Statistik)

signals:
    void frameAvailable();
    void activeChanged();
    void frameSizeChanged();

private:
    void onFramePushed();

    std::atomic<int> m_count{0};
    std::atomic<bool> m_notifyPending{false};
    mutable QMutex m_mutex;
    QImage m_frame;
    quint64 m_seq = 0;
    bool m_active = false;
    QSize m_size;
    QRectF m_crop{0, 0, 1, 1};
};
