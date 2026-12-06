#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>

class AppSettings;
class QSocketNotifier;

// Telefonate über das Handy (HFP-Freisprechprofil).
//
// Steuerung: bluez-alsa baut die HFP-Verbindung auf und reicht über
// org.bluealsa.RFCOMM1.Open() alle übrigen AT-Befehle durch. Darüber kommen
// Klingeln/Anrufstatus (RING, +CIEV, +CLIP), abgefragt wird die Anrufliste
// mit AT+CLCC; Annehmen = ATA, Auflegen/Ablehnen = AT+CHUP, Töne = AT+VTS.
//
// Ton: Am Pi gibt es kein Mikrofon. Mit "Ton am Handy" (Standard) trennt die
// App die Sprachverbindung (SCO) zum Auto, sobald das Handy sie aufbaut –
// das Handy schaltet das Gespräch dann auf Hörer/Mikrofon des Handys um.
// "Ton im Auto" holt sie zurück (AT+BCC).
//
// Namen: Kontakte werden einmal pro Verbindung per PBAP (obexd) vom Handy
// gelesen und in /data/ralliart/contacts-<adresse>.vcf zwischengespeichert.
//
// Am Desktop: RHU_CALL_DEMO=1 simuliert einen eingehenden Anruf.
class CallManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)          // idle | incoming | dialing | alerting | active | held
    Q_PROPERTY(QString number READ number NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)            // leer, wenn unbekannt
    Q_PROPERTY(QString phoneName READ phoneName NOTIFY changed)  // Name des Handys
    Q_PROPERTY(int duration READ duration NOTIFY durationChanged) // Sekunden seit Annehmen
    Q_PROPERTY(bool audioOnPhone READ audioOnPhone NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)     // HFP-Handy verbunden

public:
    explicit CallManager(AppSettings *settings, QObject *parent = nullptr);
    ~CallManager() override;

    QString state() const { return m_state; }
    QString number() const { return m_number; }
    QString name() const { return m_name; }
    QString phoneName() const { return m_phoneName; }
    int duration() const;
    bool audioOnPhone() const { return m_audioOnPhone; }
    bool available() const { return m_fd >= 0 || m_demo; }

    Q_INVOKABLE void answer();
    Q_INVOKABLE void hangup();      // ablehnen oder auflegen
    Q_INVOKABLE void sendDigit(const QString &digit);
    Q_INVOKABLE void setAudioOnPhone(bool onPhone);

signals:
    void changed();
    void durationChanged();

private slots:
    void onInterfacesChanged();

private:
    void scan();
    void openRfcomm(const QString &path, const QString &address);
    void closeRfcomm();
    void onReadable();
    void handleLine(const QString &line);
    void sendAt(const QByteArray &cmd);
    void pumpAtQueue();
    bool writeAtRaw(const QByteArray &cmd);
    void requestCallList();
    void applyCallList();
    void setState(const QString &state, const QString &number, const QString &clipName);
    void enforceAudioRoute();
    QString lookupName(const QString &number) const;
    void loadContacts(const QString &address);
    void fetchContacts(const QString &address);
    void finishPbap();
    void parseVcards(const QByteArray &data);
    void startDemo();

    AppSettings *m_settings;
    QString m_state = QStringLiteral("idle");
    QString m_number, m_name, m_clipName, m_phoneName;
    bool m_audioOnPhone = true;
    QElapsedTimer m_activeSince;
    QTimer m_durationTimer;
    QTimer m_pollTimer;       // Anrufliste, solange ein Anruf läuft
    QTimer m_clccDebounce;
    QTimer m_clccTimer;       // Timeout für laufenden AT-Befehl (AT+CLCC etc.)
    QTimer m_audioTimer;      // Ton am Handy halten
    QTimer m_rescanTimer;

    // RFCOMM (bluez-alsa)
    QString m_rfcommPath, m_openingPath, m_address;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QByteArray m_buffer;
    QList<QByteArray> m_atQueue;
    QByteArray m_atCurrent;
    bool m_clccPending = false;
    QList<QStringList> m_clcc;   // gesammelte +CLCC-Zeilen bis OK

    QHash<QString, QString> m_contacts;   // Nummer (letzte 9 Ziffern) -> Name
    QString m_contactsFor;
    QString m_pbapSession;
    QString m_pbapTmpFile;
    bool m_contactsBusy = false;
    bool m_demo = false;
};
