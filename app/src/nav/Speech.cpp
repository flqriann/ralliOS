#include "Speech.h"

#include <QFileInfo>
#include <QProcess>
#include <QTimer>

namespace {
const QString kPiper = QStringLiteral("/usr/lib/piper/piper");
const QString kModel = QStringLiteral("/usr/share/piper/de_DE-kerstin-low.onnx");
const QString kAudioReady = QStringLiteral("/run/ralliart/audio-ready");
}

Speech::Speech(QObject *parent)
    : QObject(parent)
    , m_available(QFileInfo::exists(kPiper) && QFileInfo::exists(kModel))
{
    // Ende der Ansage abschätzen (Piper meldet es nicht): ~75 ms pro Zeichen
    m_done = new QTimer(this);
    m_done->setSingleShot(true);
    connect(m_done, &QTimer::timeout, this, [this] {
        if (m_speaking) {
            m_speaking = false;
            emit speakingChanged();
        }
    });
    if (m_available) {
        if (QFileInfo::exists(kAudioReady)) {
            ensureRunning();   // Modell vorladen
        } else {
            // Audio-Dienst braucht beim Start evtl. einen Moment (max. 10 s warten)
            m_readyRetry = new QTimer(this);
            m_readyRetry->setInterval(500);
            connect(m_readyRetry, &QTimer::timeout, this, [this] {
                if (isRunning()) {
                    m_readyRetry->stop();
                    return;
                }
                if (QFileInfo::exists(kAudioReady) || ++m_readyAttempts >= 20) {
                    m_readyRetry->stop();
                    ensureRunning();
                }
            });
            m_readyRetry->start();
        }
    }
}

Speech::~Speech()
{
    stopProcesses();
}

bool Speech::isRunning() const
{
    return m_piper && m_aplay
           && m_piper->state() != QProcess::NotRunning
           && m_aplay->state() != QProcess::NotRunning;
}

void Speech::stopProcesses()
{
    if (m_piper) {
        m_piper->disconnect(this);
        if (m_piper->state() != QProcess::NotRunning) {
            m_piper->closeWriteChannel();
            if (!m_piper->waitForFinished(500)) {
                m_piper->kill();
                m_piper->waitForFinished(500);
            }
        }
        delete m_piper;
        m_piper = nullptr;
    }
    if (m_aplay) {
        m_aplay->disconnect(this);
        if (m_aplay->state() != QProcess::NotRunning) {
            m_aplay->terminate();
            if (!m_aplay->waitForFinished(500)) {
                m_aplay->kill();
                m_aplay->waitForFinished(500);
            }
        }
        delete m_aplay;
        m_aplay = nullptr;
    }
}

void Speech::ensureRunning()
{
    if (isRunning())
        return;
    stopProcesses();

    m_piper = new QProcess(this);
    m_aplay = new QProcess(this);
    m_piper->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_aplay->setProcessChannelMode(QProcess::ForwardedErrorChannel);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString existingLd = env.value(QStringLiteral("LD_LIBRARY_PATH"));
    env.insert(QStringLiteral("LD_LIBRARY_PATH"),
               existingLd.isEmpty() ? QStringLiteral("/usr/lib/piper")
                                    : QStringLiteral("/usr/lib/piper:") + existingLd);
    m_piper->setProcessEnvironment(env);
    m_piper->setStandardOutputProcess(m_aplay);

    auto onChildFinished = [this] {
        if (m_piper && m_piper->state() == QProcess::NotRunning
            && m_aplay && m_aplay->state() != QProcess::NotRunning) {
            m_aplay->terminate();
        } else if (m_aplay && m_aplay->state() == QProcess::NotRunning
                   && m_piper && m_piper->state() != QProcess::NotRunning) {
            m_piper->closeWriteChannel();
            m_piper->terminate();
        }
    };
    connect(m_piper, &QProcess::finished, this, onChildFinished);
    connect(m_aplay, &QProcess::finished, this, onChildFinished);

    // Kerstin "low" liefert 16 kHz mono
    m_piper->start(kPiper, {
        QStringLiteral("--model"), kModel,
        QStringLiteral("--espeak_data"), QStringLiteral("/usr/lib/piper/espeak-ng-data"),
        QStringLiteral("--sentence_silence"), QStringLiteral("0.1"),
        QStringLiteral("--output-raw"),
    });
    m_aplay->start(QStringLiteral("aplay"), {
        QStringLiteral("-q"),
        QStringLiteral("-D"), QStringLiteral("default"),
        QStringLiteral("-r"), QStringLiteral("16000"),
        QStringLiteral("-f"), QStringLiteral("S16_LE"),
        QStringLiteral("-t"), QStringLiteral("raw"),
        QStringLiteral("-c"), QStringLiteral("1"),
    });
}

void Speech::say(const QString &text)
{
    const QString line = text.simplified();
    if (line.isEmpty())
        return;
    qInfo("Ansage: %s", qPrintable(line));
    const int duration = 600 + int(line.size() * 75);
    const int remaining = m_done->isActive() ? qMax(0, m_done->remainingTime()) : 0;
    m_done->start(remaining + duration);
    if (!m_speaking) {
        m_speaking = true;
        emit speakingChanged();
    }
    if (!m_available)
        return;
    if (m_readyRetry)
        m_readyRetry->stop();
    ensureRunning();
    if (m_piper && m_piper->state() != QProcess::NotRunning)
        m_piper->write(line.toUtf8() + '\n');
}
