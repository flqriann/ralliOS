#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

class AppSettings;
class QSocketNotifier;

// Telefonate über das Handy (HFP-Freisprechprofil).
//
// Steuerung: bluez-alsa baut die HFP-Verbindung auf und reicht über
// org.bluealsa.RFCOMM1.Open() alle übrigen AT-Befehle durch. Darüber kommen
// Klingeln/Anrufstatus (RING, +CIEV, +CLIP), abgefragt wird die Anrufliste
// mit AT+CLCC; Annehmen = ATA, Auflegen/Ablehnen = AT+CHUP, Wählen = ATD<nr>;,
// Wahlwiederholung = AT+BLDN, Töne = AT+VTS.
//
// Ton: Am Pi gibt es standardmäßig kein Mikrofon. Mit "Ton am Handy" (Standard)
// trennt die App die Sprachverbindung (SCO) zum Auto, sobald das Handy sie
// aufbaut – das Handy nutzt dann Mikrofon und Hörer/Lautsprecher des Handys.
// "Ton im Auto" holt sie zurück (AT+BCC).
//
// Kontakte & Anrufliste: werden pro Verbindung per PBAP (obexd) vom Handy
// gelesen und in /data/ralliart/contacts-<adr>.vcf bzw. history-<adr>.vcf
// zwischengespeichert.
//
// Am Desktop: RHU_CALL_DEMO=1 simuliert Telefon, Kontakte, Anrufliste und Anruf.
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
    Q_PROPERTY(QVariantList contacts READ contacts NOTIFY contactsChanged)
    Q_PROPERTY(QVariantList callHistory READ callHistory NOTIFY historyChanged)
    Q_PROPERTY(bool syncingPhonebook READ syncingPhonebook NOTIFY syncChanged)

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
    QVariantList contacts() const { return m_contactsModel; }
    QVariantList callHistory() const { return m_historyModel; }
    bool syncingPhonebook() const { return m_contactsBusy; }

    Q_INVOKABLE void dial(const QString &number);
    Q_INVOKABLE void redial();
    Q_INVOKABLE void answer();
    Q_INVOKABLE void hangup();      // ablehnen oder auflegen
    Q_INVOKABLE void sendDigit(const QString &digit);
    Q_INVOKABLE void setAudioOnPhone(bool onPhone);
    Q_INVOKABLE QVariantList searchContacts(const QString &query) const;
    Q_INVOKABLE QString lookupContactName(const QString &number) const;
    Q_INVOKABLE void refreshPhonebook();

signals:
    void changed();
    void durationChanged();
    void contactsChanged();
    void historyChanged();
    void syncChanged();

private slots:
    void onInterfacesChanged();

private:
    struct ContactEntry {
        QString name;
        QString number;
        QString key;
        QString searchName;
        QString searchDigits;
    };
    struct HistoryEntry {
        QString name;
        QString number;
        QString direction; // incoming | outgoing | missed
        QString timeText;
    };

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
    void scheduleAudioEnforce();
    QString lookupName(const QString &number) const;
    void loadPhonebookCache(const QString &address);
    void fetchPhonebook(const QString &address);
    void pullPbapFolder(const QString &session, const QString &address, const QString &folder, bool thenHistory);
    void finishPbap();
    void parseVcards(const QByteArray &data);
    void parseHistoryVcards(const QByteArray &data);
    void rebuildContactsModel();
    void rebuildHistoryModel();
    void recordLocalCall(const QString &number, const QString &name, const QString &direction);
    void startDemo();

    AppSettings *m_settings;
    QString m_state = QStringLiteral("idle");
    QString m_number, m_name, m_clipName, m_phoneName;
    QString m_lastCallNumber, m_lastCallName, m_lastCallDirection;
    bool m_lastCallWasActive = false;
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
    QList<ContactEntry> m_contactEntries;
    QVariantList m_contactsModel;
    QList<HistoryEntry> m_historyEntries;
    QVariantList m_historyModel;
    QString m_contactsFor;
    QString m_pbapSession;
    QString m_pbapTmpFile;
    bool m_contactsBusy = false;
    bool m_demo = false;
};
