#include "core/GpioInputs.h"

#include <QDir>
#include <QSocketNotifier>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace {
#ifdef Q_OS_LINUX
// Muss zu den keycode=-Werten in config.txt passen
constexpr int kCodes[GpioInputs::LineCount] = {
    KEY_PROG1, // 148 Zündung (Klemme 15)
    KEY_PROG2, // 149 Rückwärtsgang
    KEY_PROG3, // 202 Beleuchtung (Klemme 58)
};

bool testBit(const unsigned long *bits, int bit)
{
    constexpr int bitsPerLong = int(sizeof(unsigned long) * 8);
    return (bits[bit / bitsPerLong] >> (bit % bitsPerLong)) & 1UL;
}
#endif
} // namespace

GpioInputs::GpioInputs(QObject *parent)
    : QObject(parent)
{
    scan();
}

GpioInputs::~GpioInputs()
{
#ifdef Q_OS_LINUX
    for (Device &d : m_devices) {
        if (d.notifier) {
            d.notifier->setEnabled(false);
            delete d.notifier;
            d.notifier = nullptr;
        }
        if (d.fd >= 0) {
            ::close(d.fd);
            d.fd = -1;
        }
    }
#endif
}

void GpioInputs::scan()
{
#ifdef Q_OS_LINUX
    const QStringList nodes = QDir(QStringLiteral("/dev/input")).entryList({QStringLiteral("event*")}, QDir::System);
    for (const QString &node : nodes) {
        const QByteArray path = QByteArrayLiteral("/dev/input/") + node.toLatin1();
        const int fd = ::open(path.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;

        // Nur Host-GPIO-Geräte akzeptieren (keine USB-Tastaturen / HID-Geräte)
        bool isGpioDevice = false;
        input_id id{};
        if (::ioctl(fd, EVIOCGID, &id) >= 0 && id.bustype == BUS_HOST) {
            isGpioDevice = true;
        } else {
            char nameBuf[128] = {};
            if (::ioctl(fd, EVIOCGNAME(sizeof(nameBuf) - 1), nameBuf) >= 0) {
                const QString name = QString::fromLatin1(nameBuf).toLower();
                if (name.contains(QLatin1String("ignition"))
                    || name.contains(QLatin1String("reverse"))
                    || name.contains(QLatin1String("lights"))
                    || name.contains(QLatin1String("gpio"))) {
                    isGpioDevice = true;
                }
            }
        }
        if (!isGpioDevice) {
            ::close(fd);
            continue;
        }

        unsigned long keyBits[KEY_MAX / (8 * sizeof(unsigned long)) + 1] = {};
        unsigned long keyState[KEY_MAX / (8 * sizeof(unsigned long)) + 1] = {};
        bool relevant = false;
        if (::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) >= 0) {
            const bool haveState = ::ioctl(fd, EVIOCGKEY(sizeof(keyState)), keyState) >= 0;
            for (int l = 0; l < LineCount; ++l) {
                if (testBit(keyBits, kCodes[l])) {
                    relevant = true;
                    m_available[l] = true;
                    if (haveState)
                        m_state[l] = testBit(keyState, kCodes[l]);
                }
            }
        }
        if (!relevant) {
            ::close(fd);
            continue;
        }

        auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, [this, fd] { readDevice(fd); });
        m_devices.append({fd, notifier});
    }
#endif
}

void GpioInputs::readDevice(int fd)
{
#ifdef Q_OS_LINUX
    input_event ev[16];
    for (;;) {
        const ssize_t n = ::read(fd, ev, sizeof(ev));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
        }
        if (n <= 0) {
            for (int i = 0; i < m_devices.size(); ++i) {
                if (m_devices[i].fd == fd) {
                    if (m_devices[i].notifier) {
                        m_devices[i].notifier->setEnabled(false);
                        m_devices[i].notifier->deleteLater();
                    }
                    ::close(m_devices[i].fd);
                    m_devices.removeAt(i);
                    break;
                }
            }
            break;
        }
        for (size_t i = 0; i < size_t(n) / sizeof(input_event); ++i) {
            if (ev[i].type != EV_KEY || ev[i].value == 2) // 2 = Autorepeat
                continue;
            for (int l = 0; l < LineCount; ++l) {
                if (ev[i].code == kCodes[l] && m_state[l] != bool(ev[i].value)) {
                    m_state[l] = ev[i].value;
                    emit lineChanged(Line(l), m_state[l]);
                }
            }
        }
    }
#else
    Q_UNUSED(fd)
#endif
}
