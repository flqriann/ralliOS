#include "video/IconProvider.h"

#include <QPainter>
#include <QSvgRenderer>

IconProvider::IconProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

// id: "<Pfad unter assets ohne .svg>/<rrggbb>", z. B. "images/Symbole/Home/e51819".
// Das SVG wird als Maske benutzt: seine Form bleibt, die Farbe wird ersetzt.
// So lassen sich Icons einfärben, egal in welcher Farbe sie gezeichnet sind.
QImage IconProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    QString path = id;
    QColor tint = Qt::white;

    const int cut = id.lastIndexOf(QLatin1Char('/'));
    if (cut > 0) {
        const QColor candidate(QLatin1Char('#') + id.mid(cut + 1));
        if (candidate.isValid()) {
            path = id.left(cut);
            tint = candidate;
        }
    }

    auto assetPath = [](const QString &p) {
        return QStringLiteral(":/qt/qml/Ralliart/assets/%1.svg").arg(p);
    };

    QSvgRenderer renderer(assetPath(path));
    if (!renderer.isValid() && cut > 0) {
        // Fallback: ID ohne Farbsuffix (z. B. "icons/home") oder ungültiges Farbsuffix
        const QString altPath = (path == id) ? id.left(cut) : id;
        renderer.load(assetPath(altPath));
        if (renderer.isValid())
            tint = Qt::white;
    }

    QSize out(48, 48);
    if (!requestedSize.isEmpty()) {
        out = requestedSize;
    } else if (requestedSize.width() > 0) {
        const QSizeF def = renderer.isValid() ? renderer.defaultSize() : QSizeF();
        const int h = (def.width() > 0 && def.height() > 0)
                          ? qMax(1, qRound(requestedSize.width() * def.height() / def.width()))
                          : requestedSize.width();
        out = QSize(requestedSize.width(), h);
    } else if (requestedSize.height() > 0) {
        const QSizeF def = renderer.isValid() ? renderer.defaultSize() : QSizeF();
        const int w = (def.width() > 0 && def.height() > 0)
                          ? qMax(1, qRound(requestedSize.height() * def.width() / def.height()))
                          : requestedSize.height();
        out = QSize(w, requestedSize.height());
    }

    QImage image(out, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    if (renderer.isValid()) {
        // Seitenverhältnis des Icons erhalten, mittig platzieren
        QSizeF box = renderer.defaultSize();
        if (box.isEmpty())
            box = out;
        box.scale(out, Qt::KeepAspectRatio);
        const QRectF target((out.width() - box.width()) / 2, (out.height() - box.height()) / 2,
                            box.width(), box.height());
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter, target);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(image.rect(), tint.isValid() ? tint : QColor(Qt::white));
    }
    if (size)
        *size = out;
    return image;
}
