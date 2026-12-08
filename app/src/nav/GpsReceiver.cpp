#include "GpsReceiver.h"

#include <QSocketNotifier>
#include <QTimer>
#include <QTimeZone>

#include <cmath>
#include <optional>
#include <utility>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace {
constexpr qint64 kTimeResyncMs = 10 * 60 * 1000;

bool isHexDigit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}

// NMEA "ddmm.mmmm" / "dddmm.mmmm" -> Dezimalgrad
std::optional<double> nmeaToDegrees(const QByteArray &value, const QByteArray &hemisphere, bool isLat)
{
    if (isLat) {
        if (hemisphere != "N" && hemisphere != "S")
            return std::nullopt;
    } else {
        if (hemisphere != "E" && hemisphere != "W")
            return std::nullopt;
    }
    bool ok = false;
    const double raw = value.toDouble(&ok);
    if (!ok || !std::isfinite(raw) || raw < 0.0)
        return std::nullopt;
    const int degrees = int(raw / 100.0);
    const double minutes = raw - degrees * 100.0;
    const int maxDeg = isLat ? 90 : 180;
    if (degrees < 0 || degrees > maxDeg || minutes < 0.0 || minutes >= 60.0)
        return std::nullopt;
    double result = degrees + minutes / 60.0;
    if (result > maxDeg)
        return std::nullopt;
    if (hemisphere == "S" || hemisphere == "W")
        result = -result;
    return result;
}

bool checksumOk(const QByteArray &line)
{
    const int star = line.lastIndexOf('*');
    if (star < 1 || star + 3 != line.size())
        return false;
    if (!isHexDigit(line.at(star + 1)) || !isHexDigit(line.at(star + 2)))
        return false;
    quint8 sum = 0;
    for (int i = 1; i < star; ++i)
        sum ^= quint8(line.at(i));
    bool ok = false;
    const int expected = line.mid(star + 1, 2).toInt(&ok, 16);
    return ok && expected == sum;
}
} // namespace

GpsReceiver::GpsReceiver(QObject *parent)
    : QObject(parent)
    , m_device(qEnvironmentVariableIsSet("RHU_GPS_DEVICE") ? qEnvironmentVariable("RHU_GPS_DEVICE")
                                                           : QStringLiteral("/dev/ttyACM0"))
{
    m_retry = new QTimer(this);
    m_retry->setInterval(2000);
    connect(m_retry, &QTimer::timeout, this, &GpsReceiver::tryOpen);

    m_statusLog = new QTimer(this);
    m_statusLog->setInterval(30000);
    connect(m_statusLog, &QTimer::timeout, this, &GpsReceiver::logStatus);
    m_statusLog->start();
    m_watchdog = new QTimer(this);
    m_watchdog->setSingleShot(true);
    m_watchdog->setInterval(5000);
    connect(m_watchdog, &QTimer::timeout, this, [this] { setFix(false); });

#ifdef Q_OS_UNIX
    // Progressiv nach dem ersten UI-Frame öffnen
    QTimer::singleShot(450, this, [this] {
        tryOpen();
        m_retry->start();
    });
#endif
}

GpsReceiver::~GpsReceiver()
{
    closeDevice();
}

void GpsReceiver::tryOpen()
{
#ifdef Q_OS_UNIX
    if (m_fd >= 0 || m_simulated)
        return;
    const int fd = ::open(m_device.toLocal8Bit().constData(), O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return;

    termios tio {};
    if (tcgetattr(fd, &tio) == 0) {
        cfmakeraw(&tio);
        cfsetispeed(&tio, B9600);   // u-blox 7 Standard; bei CDC-ACM ohnehin egal
        cfsetospeed(&tio, B9600);
        tio.c_cflag |= CLOCAL | CREAD;
        tcsetattr(fd, TCSANOW, &tio);
    }

    m_fd = fd;
    m_buffer.clear();
    m_gsv.clear();
    m_notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &GpsReceiver::readData);
    m_retry->stop();
    qInfo("GPS: %s geöffnet", qPrintable(m_device));
    emit statusChanged();
#endif
}

void GpsReceiver::closeDevice()
{
#ifdef Q_OS_UNIX
    if (m_fd < 0)
        return;
    delete m_notifier;
    m_notifier = nullptr;
    ::close(m_fd);
    m_fd = -1;
    m_satellites = 0;
    m_inView = 0;
    m_bestSnr = 0;
    m_gsv.clear();
    m_fix = false;
    emit statusChanged();
#endif
}

void GpsReceiver::readData()
{
#ifdef Q_OS_UNIX
    constexpr int kMaxBuffer = 8192;
    constexpr int kMaxReads = 32;
    char chunk[512];
    for (int reads = 0; reads < kMaxReads; ++reads) {
        const ssize_t n = ::read(m_fd, chunk, sizeof chunk);
        if (n > 0) {
            m_buffer.append(chunk, int(n));
            if (m_buffer.size() > kMaxBuffer)
                m_buffer.remove(0, m_buffer.size() - kMaxBuffer);
            continue;
        }
        if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
            // Empfänger abgezogen
            qInfo("GPS: Empfänger getrennt");
            closeDevice();
            m_retry->start();
            return;
        }
        break;
    }
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        if (line.startsWith('$'))
            parseLine(line);
    }
    if (m_buffer.size() > 4096)   // Müll ohne Zeilenende
        m_buffer.clear();
#endif
}

void GpsReceiver::parseLine(const QByteArray &line)
{
    if (m_simulated || !checksumOk(line))
        return;
    const QByteArray body = line.mid(1, line.lastIndexOf('*') - 1);
    const QList<QByteArray> f = body.split(',');
    if (f.isEmpty() || f.first().size() < 5)
        return;
    const QByteArray type = f.first().mid(2);   // GP/GN/GL-Präfix ignorieren
    if (type == "RMC")
        handleRmc(f);
    else if (type == "GGA")
        handleGga(f);
    else if (type == "GSV")
        handleGsv(f);
}

void GpsReceiver::handleGsv(const QList<QByteArray> &f)
{
    // $GPGSV,anzahlNachrichten,nummer,satImBlick,[prn,elev,azim,snr]x4
    if (f.size() < 4)
        return;
    bool okTotal = false, okMsg = false;
    const int total = f[1].toInt(&okTotal);
    const int msg = f[2].toInt(&okMsg);
    if (!okTotal || !okMsg || total <= 0 || msg <= 0 || msg > total)
        return;
    const QByteArray talker = f.first().left(2);
    GsvState &st = m_gsv[talker];
    if (msg == 1)
        st.pendingBest = 0;
    for (int i = 7; i < f.size(); i += 4) {
        bool okSnr = false;
        const int snr = f[i].toInt(&okSnr);
        if (okSnr && snr > st.pendingBest)
            st.pendingBest = snr;
    }
    if (msg == total) {   // letzte Nachricht der Folge
        st.inView = qMax(0, f[3].toInt());
        st.bestSnr = st.pendingBest;
        int totalInView = 0;
        int overallBest = 0;
        for (const GsvState &s : std::as_const(m_gsv)) {
            totalInView += s.inView;
            overallBest = qMax(overallBest, s.bestSnr);
        }
        if (totalInView != m_inView || overallBest != m_bestSnr) {
            m_inView = totalInView;
            m_bestSnr = overallBest;
            emit statusChanged();
        }
    }
}

void GpsReceiver::logStatus()
{
    if (m_fd < 0 || m_simulated)
        return;
    if (m_fix)
        qInfo("GPS: Position mit %d Satelliten", m_satellites);
    else
        // Für eine Position braucht es mind. 4 Satelliten mit ca. 25+ dB-Hz;
        // unter 20 dB-Hz (drinnen, Metalldach) klappt es meist nicht.
        qInfo("GPS: sucht – %d Satelliten sichtbar, bestes Signal %d dB-Hz", m_inView, m_bestSnr);
}

void GpsReceiver::handleRmc(const QList<QByteArray> &f)
{
    // $GPRMC,hhmmss.ss,A,llll.ll,a,yyyyy.yy,a,speed(kn),course,ddmmyy,...
    if (f.size() < 10)
        return;
    m_watchdog->start();

    // Zeit beim ersten Fix sowie periodisch alle 10 Minuten nachstellen
    if ((!m_timeSyncTimer.isValid() || m_timeSyncTimer.elapsed() >= kTimeResyncMs)
        && f[1].size() >= 6 && f[9].size() == 6 && f[2] == "A") {
        const QTime t = QTime::fromString(QString::fromLatin1(f[1].left(6)), QStringLiteral("hhmmss"));
        const QDate d = QDate::fromString(QString::fromLatin1(f[9]), QStringLiteral("ddMMyy")).addYears(100);
        if (t.isValid() && d.isValid() && d.year() >= 2024) {
            m_timeSyncTimer.restart();
            emit timeReceived(QDateTime(d, t, QTimeZone::UTC));
        }
    }

    if (f[2] != "A") {
        setFix(false);
        return;
    }
    const auto lat = nmeaToDegrees(f[3], f[4], true);
    const auto lon = nmeaToDegrees(f[5], f[6], false);
    if (!lat || !lon) {
        setFix(false);
        return;
    }
    m_lat = *lat;
    m_lon = *lon;
    bool okSpeed = false;
    const double knots = f[7].toDouble(&okSpeed);
    if (okSpeed && std::isfinite(knots) && knots >= 0.0)
        m_speed = knots * 1.852;
    // Kurs nur bei Fahrt verlässlich; im Stand letzten Wert behalten
    if (!f[8].isEmpty() && m_speed > 3) {
        bool okCourse = false;
        const double course = f[8].toDouble(&okCourse);
        if (okCourse && std::isfinite(course))
            m_heading = course;
    }
    setFix(true);
    emit positionChanged();
}

void GpsReceiver::handleGga(const QList<QByteArray> &f)
{
    // $GPGGA,time,lat,N,lon,E,quality,numSV,hdop,alt,...
    if (f.size() < 8)
        return;
    const int sats = f[7].toInt();
    if (sats != m_satellites) {
        m_satellites = sats;
        emit statusChanged();
    }
}

void GpsReceiver::setFix(bool fix)
{
    if (m_fix == fix)
        return;
    m_fix = fix;
    emit statusChanged();
}

void GpsReceiver::setSimulatedFix(double lat, double lon, double speedKmh, double heading)
{
    m_watchdog->stop();
    const bool wasSimulated = m_simulated;
    const bool wasFix = m_fix;
    const int wasSats = m_satellites;
    m_simulated = true;
    m_lat = lat;
    m_lon = lon;
    m_speed = speedKmh;
    m_heading = heading;
    m_fix = true;
    if (!wasSimulated)
        m_satellites = 9;
    if (m_simulated != wasSimulated || m_fix != wasFix || m_satellites != wasSats)
        emit statusChanged();
    emit positionChanged();
}

void GpsReceiver::stopSimulation()
{
    if (!m_simulated)
        return;
    m_simulated = false;
    m_fix = false;
    m_satellites = 0;
    emit statusChanged();
}
