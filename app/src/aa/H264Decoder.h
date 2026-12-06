#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>

#include <gst/gst.h>

class FrameSource;

// H.264-Strom von Android Auto -> GStreamer -> RGB-Bilder in eine FrameSource.
// Auf dem Pi 4 dekodiert v4l2h264dec in Hardware (bcm2835-codec).
class H264Decoder
{
public:
    explicit H264Decoder(FrameSource *target);
    ~H264Decoder();

    bool start();
    void push(const uint8_t *data, size_t size, uint64_t timestampUs);
    void stop();
    int decodedFrames() const;

private:
    FrameSource *m_target;
    std::mutex m_mutex;
    GstElement *m_pipeline = nullptr;
    GstElement *m_appsrc = nullptr;
};
