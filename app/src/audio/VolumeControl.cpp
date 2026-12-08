#include "audio/VolumeControl.h"

#include "core/AppSettings.h"

#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

#include <cmath>

#ifdef RHU_HAVE_ALSA
#include <alsa/asoundlib.h>
#endif

namespace {
const QString kAsoundConf = QStringLiteral("/run/ralliart/asound.conf");
const QString kAudioScript = QStringLiteral("/etc/init.d/S31audio");

QString audioConfPath() { return AppSettings::dataDir() + QStringLiteral("/audio.conf"); }

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Verständlicher Name für eine Karte aus /proc/asound/cards
QString friendlyName(const QString &id, const QString &driver, const QString &description)
{
    if (id == QLatin1String("Headphones"))
        return QObject::tr("Klinke (Pi)");
    if (id.startsWith(QLatin1String("vc4hdmi")))
        return id.endsWith(QLatin1Char('1')) ? QStringLiteral("HDMI 2") : QStringLiteral("HDMI");
    if (driver == QLatin1String("USB-Audio"))
        return QStringLiteral("USB: ") + description;
    return description.isEmpty() ? id : description;
}
} // namespace

VolumeControl::VolumeControl(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_volume(qBound(0, settings->volume, 100))
{
    // Kartenliste/aktive Karte regelmäßig prüfen: USB-Soundkarten können später
    // auftauchen, S31audio schaltet dann um -> Mixer neu öffnen.
    m_refreshTimer.setInterval(2000);
    connect(&m_refreshTimer, &QTimer::timeout, this, &VolumeControl::refresh);
    m_refreshTimer.start();
    refresh();
}

VolumeControl::~VolumeControl()
{
    closeMixer();
}

void VolumeControl::refresh()
{
    // Auswahl aus audio.conf
    QString output = QStringLiteral("auto");
    for (const QByteArray &line : readFile(audioConfPath()).split('\n')) {
        if (line.startsWith("AUDIO_CARD="))
            output = QString::fromUtf8(line.mid(11)).trimmed();
    }

    // Karten: " 1 [Device         ]: USB-Audio - USB Audio Device"
    QVariantList outputs;
    static const QRegularExpression re(QStringLiteral(R"(^\s*\d+\s+\[(\S+)\s*\]:\s*(\S+)\s+-\s+(.*)$)"));
    for (const QByteArray &line : readFile(QStringLiteral("/proc/asound/cards")).split('\n')) {
        const auto m = re.match(QString::fromUtf8(line));
        if (!m.hasMatch())
            continue;
        outputs.append(QVariantMap{{QStringLiteral("id"), m.captured(1)},
                                   {QStringLiteral("name"), friendlyName(m.captured(1), m.captured(2), m.captured(3).trimmed())}});
    }
    if (!outputs.isEmpty())
        outputs.prepend(QVariantMap{{QStringLiteral("id"), QStringLiteral("auto")}, {QStringLiteral("name"), tr("Automatisch")}});

    // aktive Karte aus der erzeugten asound.conf
    QString active;
    const QByteArray conf = readFile(kAsoundConf);
    const int pos = conf.indexOf("Karte: ");
    if (pos >= 0) {
        const int start = pos + 7;
        const int end = conf.indexOf('\n', start);
        active = QString::fromUtf8(end >= 0 ? conf.mid(start, end - start) : conf.mid(start)).trimmed();
    }

    const bool cardChanged = active != m_activeCard;
    if (outputs != m_outputs || output != m_output || cardChanged) {
        m_outputs = outputs;
        m_output = output;
        m_activeCard = active;
        emit outputsChanged();
    }
    if (cardChanged)
        closeMixer();
    if (!m_mixer) {
        openMixer();
        return;
    }
#ifdef RHU_HAVE_ALSA
    // Stimmen Regler und Ausschalter noch? Unabhängig vom eigenen Mixer lesen:
    // S31audio/alsactl restore können "Master" löschen und neu anlegen – dann
    // zeigt unser Mixer-Element ins Leere und Schreiben wirkt nicht mehr.
    long master = -1;
    int switchOn = -1;
    snd_ctl_t *ctl = nullptr;
    if (snd_ctl_open(&ctl, "default", 0) == 0) {
        snd_ctl_elem_value_t *v;
        snd_ctl_elem_value_alloca(&v);
        snd_ctl_elem_value_set_interface(v, SND_CTL_ELEM_IFACE_MIXER);
        snd_ctl_elem_value_set_name(v, "Master");
        if (snd_ctl_elem_read(ctl, v) == 0)
            master = snd_ctl_elem_value_get_integer(v, 0);
        snd_ctl_elem_value_clear(v);
        snd_ctl_elem_value_set_interface(v, SND_CTL_ELEM_IFACE_MIXER);
        snd_ctl_elem_value_set_name(v, "Speaker Playback Switch");
        if (snd_ctl_elem_read(ctl, v) == 0)
            switchOn = snd_ctl_elem_value_get_boolean(v, 0);
        snd_ctl_close(ctl);
    }
    const int wantOn = (m_muted || m_volume == 0) ? 0 : 1;
    const bool masterChanged = master >= 0 && master != m_appliedRaw;
    const bool switchChanged = switchOn >= 0 && switchOn != wantOn;
    if (masterChanged || switchChanged) {
        if (masterChanged)
            qInfo("Lautstärke: Regler extern verändert (%ld statt %ld) - neu setzen", master, m_appliedRaw);
        else
            qInfo("Lautstärke: Stummschalter extern verändert (%d statt %d) - neu setzen", switchOn, wantOn);
        closeMixer();
        openMixer();   // setzt den Wert der App
    }
#endif
}

void VolumeControl::setOutput(const QString &cardId)
{
    static const QRegularExpression validId(QStringLiteral(R"(^[A-Za-z0-9_-]+$)"));
    if (cardId != QLatin1String("auto")) {
        if (!validId.match(cardId).hasMatch()) {
            qWarning("Lautstärke: ungültige Karten-ID '%s'", qPrintable(cardId));
            return;
        }
        if (!m_outputs.isEmpty()) {
            bool known = false;
            for (const QVariant &entry : std::as_const(m_outputs)) {
                if (entry.toMap().value(QStringLiteral("id")).toString() == cardId) {
                    known = true;
                    break;
                }
            }
            if (!known) {
                qWarning("Lautstärke: unbekannte Karten-ID '%s'", qPrintable(cardId));
                return;
            }
        }
    }

    QSaveFile f(audioConfPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write("AUDIO_CARD=" + cardId.toUtf8() + '\n');
        if (!f.commit())
            qWarning("Lautstärke: audio.conf konnte nicht gespeichert werden");
    }
    m_output = cardId;
    emit outputsChanged();
    if (QFile::exists(kAudioScript)) {
        if (m_applyProc)
            m_applyPending = true;
        else
            runAudioApply();
    }
}

void VolumeControl::runAudioApply()
{
    if (m_applyProc)
        return;
    auto *proc = new QProcess(this);
    m_applyProc = proc;
    auto finish = [this, proc] {
        if (m_applyProc != proc)
            return;
        m_applyProc = nullptr;
        proc->deleteLater();
        if (m_applyPending) {
            m_applyPending = false;
            runAudioApply();
        } else {
            refresh();
        }
    };
    connect(proc, &QProcess::finished, this, [finish](int, QProcess::ExitStatus) { finish(); });
    connect(proc, &QProcess::errorOccurred, this, [finish, proc](QProcess::ProcessError err) {
        qWarning("Lautstärke: S31audio apply fehlgeschlagen (%d)", int(err));
        if (proc->state() == QProcess::NotRunning)
            finish();
    });
    proc->start(kAudioScript, {QStringLiteral("apply")});
}

void VolumeControl::closeMixer()
{
#ifdef RHU_HAVE_ALSA
    if (m_mixer)
        snd_mixer_close(static_cast<snd_mixer_t *>(m_mixer));
#endif
    m_mixer = nullptr;
    m_elem = nullptr;
    m_switches.clear();
}

bool VolumeControl::openMixer()
{
#ifdef RHU_HAVE_ALSA
    snd_config_update(); // asound.conf kann sich geändert haben
    snd_mixer_t *mixer = nullptr;
    if (snd_mixer_open(&mixer, 0) < 0)
        return false;
    if (snd_mixer_attach(mixer, "default") < 0 || snd_mixer_selem_register(mixer, nullptr, nullptr) < 0
        || snd_mixer_load(mixer) < 0) {
        snd_mixer_close(mixer);
        return false;
    }

    snd_mixer_elem_t *found = nullptr;
    // Mit unserer asound.conf gibt es den softvol-Regler "Master" (entsteht erst,
    // wenn S31audio die Karte öffnet). Dann nur ihn nehmen – sonst würde die App
    // kurz nach dem Start den Hardware-Regler erwischen und behalten.
    const bool ownConf = QFile::exists(kAsoundConf);
    QList<const char *> names{"Master"};
    if (!ownConf)
        names << "PCM" << "Digital" << "Headphone" << "Speaker";
    snd_mixer_selem_id_t *sid;
    snd_mixer_selem_id_alloca(&sid);
    for (const char *name : std::as_const(names)) {
        snd_mixer_selem_id_set_index(sid, 0);
        snd_mixer_selem_id_set_name(sid, name);
        snd_mixer_elem_t *e = snd_mixer_find_selem(mixer, sid);
        if (e && snd_mixer_selem_has_playback_volume(e)) {
            found = e;
            break;
        }
    }
    if (!found) {
        snd_mixer_close(mixer);
        return false;
    }
    m_mixer = mixer;
    m_elem = found;
    m_switches.clear();
    // nur Ausgänge – "Mic"/"Line" haben auch Playback-Schalter (Mithören), die müssen aus bleiben
    static const QStringList outputs = {QStringLiteral("Speaker"), QStringLiteral("PCM"), QStringLiteral("Headphone"),
                                        QStringLiteral("Master"), QStringLiteral("Digital"), QStringLiteral("Front"),
                                        QStringLiteral("Surround"), QStringLiteral("Center"), QStringLiteral("LFE"),
                                        QStringLiteral("Side")};
    for (snd_mixer_elem_t *e = snd_mixer_first_elem(mixer); e; e = snd_mixer_elem_next(e))
        if (snd_mixer_selem_has_playback_switch(e) && outputs.contains(QString::fromLatin1(snd_mixer_selem_get_name(e))))
            m_switches.append(e);
    qInfo("Lautstärke: Regler '%s', %lld Stummschalter", snd_mixer_selem_get_name(found), qlonglong(m_switches.size()));
    apply(false);
    return true;
#else
    return true;
#endif
}

void VolumeControl::setVolume(int volume)
{
    volume = qBound(0, volume, 100);
    if (volume == m_volume)
        return;
    m_volume = volume;
    m_settings->setProperty("volume", volume);
    apply();
    emit volumeChanged();
}

void VolumeControl::setMuted(bool muted)
{
    if (muted == m_muted)
        return;
    m_muted = muted;
    apply();
    emit mutedChanged();
}

long VolumeControl::expectedRaw() const
{
#ifdef RHU_HAVE_ALSA
    auto *elem = static_cast<snd_mixer_elem_t *>(m_elem);
    if (!elem)
        return 0;
    long min = 0, max = 0;
    snd_mixer_selem_get_playback_volume_range(elem, &min, &max);
    // Sanft gebogene Kennlinie auf dem softvol-Regler für feine Regelung im unteren Bereich
    const double norm = m_muted ? 0.0 : std::pow(m_volume / 100.0, 1.5);
    return min + long(norm * (max - min) + 0.5);
#else
    return 0;
#endif
}

void VolumeControl::apply(bool allowReopen)
{
#ifdef RHU_HAVE_ALSA
    auto *elem = static_cast<snd_mixer_elem_t *>(m_elem);
    if (!elem)
        return;
    m_appliedRaw = expectedRaw();
    bool failed = snd_mixer_selem_set_playback_volume_all(elem, m_appliedRaw) < 0;
    // Stumm/0 %: Ausgang der Karte wirklich abschalten
    const int on = (m_muted || m_volume == 0) ? 0 : 1;
    for (void *s : std::as_const(m_switches)) {
        if (snd_mixer_selem_set_playback_switch_all(static_cast<snd_mixer_elem_t *>(s), on) < 0)
            failed = true;
    }
    if (failed) {
        qWarning("Lautstärke: ALSA-Mixer-Zugriff fehlgeschlagen - Mixer neu öffnen");
        closeMixer();
        if (allowReopen)
            openMixer();
    }
#else
    Q_UNUSED(allowReopen)
#endif
}
