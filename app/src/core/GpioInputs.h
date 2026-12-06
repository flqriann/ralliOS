#pragma once

#include <QObject>
#include <QVector>

class QSocketNotifier;

// Liest die Fahrzeugsignale (Zündung, Rückwärtsgang, Beleuchtung).
// Die Pins werden per Device-Tree-Overlay "gpio-key" zu Tasten (siehe
// board/rpi4/config.txt); hier werden die evdev-Geräte direkt gelesen,
// inklusive Anfangszustand (EVIOCGKEY) – ohne zusaetzliche Bibliotheken.
class GpioInputs : public QObject
{
    Q_OBJECT
public:
    enum Line { Ignition = 0, Reverse = 1, Lights = 2, LineCount = 3 };
    Q_ENUM(Line)

    explicit GpioInputs(QObject *parent = nullptr);
    ~GpioInputs() override;

    bool available(Line line) const { return m_available[line]; }
    bool state(Line line) const { return m_state[line]; }

signals:
    void lineChanged(GpioInputs::Line line, bool active);

private:
    void scan();
    void readDevice(int fd);

    struct Device { int fd; QSocketNotifier *notifier; };
    QVector<Device> m_devices;
    bool m_available[LineCount] = {false, false, false};
    bool m_state[LineCount] = {false, false, false};
};
