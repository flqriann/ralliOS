#pragma once

#include <QQuickImageProvider>

// Einfärbbare SVG-Icons für QML: "image://icon/<name>/<rrggbb>"
// Die SVGs in assets/icons sind weiß (#ffffff) gezeichnet; die Farbe wird ersetzt.
class IconProvider : public QQuickImageProvider
{
public:
    IconProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};
