#pragma once

#include <gst/gst.h>

#include <QList>
#include <QString>

class FrameSource;

namespace gstutil {

// Baut eine Pipeline aus einer gst-launch-Beschreibung; nullptr bei Fehler.
GstElement *parsePipeline(const QString &description);

// Verbindet ein appsink (caps: video/x-raw,format=RGBx|BGRx) mit einer FrameSource.
void connectAppSink(GstElement *pipeline, const char *sinkName, FrameSource *target);

// Prueft, ob ein GStreamer-Element verfügbar ist (z. B. "v4l2h264dec").
bool hasElement(const char *factoryName);

// Audio-Ausgabe: alsasink auf dem Fahrzeug, autoaudiosink am Desktop.
QString audioSink();

// Equalizer: Pipelines melden ihr "equalizer-10bands"-Element an und
// bekommen die aktuellen Werte sofort und bei jeder Änderung.
QString equalizerElement(const char *name = "eq"); // Pipeline-Baustein (oder "identity", falls fehlend)
void registerEqualizer(GstElement *pipeline, const char *name = "eq");
void unregisterEqualizer(GstElement *pipeline);
void setEqualizerGains(const QList<double> &gains);

} // namespace gstutil
