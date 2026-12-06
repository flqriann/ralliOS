#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>

#include <gst/gst.h>

// PCM-Ausgabe (S16LE) für einen Android-Auto-Audiokanal. Mehrere Instanzen
// laufen gleichzeitig; ALSA-dmix mischt sie (siehe S31audio).
class PcmOutput
{
public:
    // equalize: Equalizer anwenden (nur Musik, nicht Navi-/Systemansagen)
    PcmOutput(int sampleRate, int channels, bool equalize = false);
    ~PcmOutput();

    int sampleRate() const { return m_rate; }
    int channels() const { return m_channels; }

    void start();
    void write(const uint8_t *data, size_t size);
    void stop();

private:
    int m_rate;
    int m_channels;
    bool m_equalize;
    std::mutex m_mutex;
    GstElement *m_pipeline = nullptr;
    GstElement *m_appsrc = nullptr;
};
