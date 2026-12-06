#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <functional>
#include <QSettings>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class AppSettings;
class BluezAgent;

// Bluetooth über BlueZ (D-Bus):
//  * Telefonliste: gekoppelte Handys mit den Diensten, die sie anbieten
//    (Telefon/HFP, Musik/A2DP, Android Auto, CarPlay) und welche davon
//    für dieses Handy genutzt werden sollen (pro Handy gespeichert).
//  * Beim Start werden die zuletzt verbundenen Handys der Reihe nach angefragt.
//  * AVRCP: Titel, Position, Steuerung der Musik vom Handy.
// Der Ton läuft über bluez-alsa (A2DP-Wiedergabe: BtAudioPlayer, Telefonie: S42btaudio).
class BluetoothManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)
    Q_PROPERTY(bool pairingMode READ pairingMode WRITE setPairingMode NOTIFY stateChanged)
    Q_PROPERTY(QString adapterName READ adapterName NOTIFY stateChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QString connectedName READ connectedName NOTIFY devicesChanged)
    Q_PROPERTY(QString reconnectName READ reconnectName NOTIFY devicesChanged)
    Q_PROPERTY(QString pairingRequest READ pairingRequest NOTIFY pairingRequestChanged)
    // AVRCP
    Q_PROPERTY(bool playerAvailable READ playerAvailable NOTIFY playerChanged)
    Q_PROPERTY(bool playerPlaying READ playerPlaying NOTIFY playerChanged)
    Q_PROPERTY(QString trackTitle READ trackTitle NOTIFY playerChanged)
    Q_PROPERTY(QString trackArtist READ trackArtist NOTIFY playerChanged)
    Q_PROPERTY(QString trackAlbum READ trackAlbum NOTIFY playerChanged)
    Q_PROPERTY(qint64 trackDuration READ trackDuration NOTIFY playerChanged)
    Q_PROPERTY(qint64 trackPosition READ trackPosition NOTIFY positionChanged)
    // Albumbild vom Handy (AVRCP Cover Art über obexd), leer wenn keins
    Q_PROPERTY(QUrl coverUrl READ coverUrl NOTIFY coverChanged)

public:
    BluetoothManager(AppSettings *settings, QObject *parent = nullptr);
    ~BluetoothManager() override;

    bool available() const { return m_available; }
    bool pairingMode() const { return m_pairingMode; }
    void setPairingMode(bool on);
    QString adapterName() const { return m_adapterName; }
    QVariantList devices() const { return m_devices; }
    QString connectedName() const { return m_connectedName; }
    QString reconnectName() const { return m_reconnectName; }
    QString pairingRequest() const { return m_pairingRequest; }

    bool playerAvailable() const { return !m_playerPath.isEmpty(); }
    bool playerPlaying() const { return m_playerPlaying; }
    QString trackTitle() const { return m_title; }
    QString trackArtist() const { return m_artist; }
    QString trackAlbum() const { return m_album; }
    qint64 trackDuration() const { return m_duration; }
    qint64 trackPosition() const;
    QUrl coverUrl() const { return m_coverUrl; }

    Q_INVOKABLE void connectDevice(const QString &path);
    Q_INVOKABLE void disconnectDevice(const QString &path);
    Q_INVOKABLE void removeDevice(const QString &path);
    Q_INVOKABLE void playerCommand(const QString &command); // Play | Pause | Next | Previous
    // profile: "phone" | "music" | "androidauto"
    Q_INVOKABLE void setProfileEnabled(const QString &path, const QString &profile, bool enabled);

    // Darf dieses Handy Android Auto kabellos starten? (für WirelessBootstrap)
    bool androidAutoAllowed(const QString &devicePath) const;
    bool musicAllowed(const QString &address) const;

    // vom Agent aufgerufen
    bool acceptPairing(const QString &devicePath, const QString &passkey);
    void clearPairingRequest();

signals:
    void stateChanged();
    void devicesChanged();
    void playerChanged();
    void positionChanged();
    void coverChanged();
    void pairingRequestChanged();
    // für die Benachrichtigung oben im Bild
    void phoneConnected(const QString &name);
    void phoneDisconnected(const QString &name);
    // Nutzer hat in der Telefonliste "Trennen" gedrückt (BlueZ-Pfad)
    void disconnectRequested(const QString &path);
    // A2DP-Stream eines Handys läuft an/aus -> BtAudioPlayer
    void musicStreamChanged(const QString &address, bool active);

private slots:
    void onBluezSignal() { m_refreshTimer.start(); }
    // PropertiesChanged: merkt sich, ob das Handy eine neue Position gemeldet hat
    void onPropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void init();
    void refresh();
    void setAdapterProperty(const QString &name, const QVariant &value);
    void startReconnect();
    void reconnectStep();
    void enforceProfiles(const QString &path, const QString &address);
    bool profileEnabled(const QString &address, const QString &profile) const;
    void rememberRecent(const QString &path);
    // Albumbild: BIP-Sitzung zum Handy aufbauen, Bild per Handle laden
    void updateCover(const QString &deviceAddress, quint16 obexPort, const QString &imageHandle);
    void closeCoverSession();
    void setCover(const QUrl &url);

    AppSettings *m_settings;
    QSettings m_store; // bluetooth.conf: Profile pro Handy, zuletzt verbunden
    BluezAgent *m_agent = nullptr;
    QTimer m_refreshTimer;
    QTimer m_pairingTimer;
    QTimer m_reconnectTimer;
    QTimer m_positionTimer;
    bool m_available = false;
    bool m_powered = false;
    bool m_pairingMode = false;
    bool m_reconnectStarted = false;
    QStringList m_reconnectQueue;
    int m_reconnectRounds = 0;
    QString m_reconnectName;
    QString m_adapterPath;
    QString m_adapterName;
    QVariantList m_devices;
    QSet<QString> m_pairedPaths;
    QSet<QString> m_connectedPaths;
    QSet<QString> m_enforced;
    QSet<QString> m_disconnecting;   // "Trennen" gedrückt, noch verbunden
    QSet<QString> m_connecting;      // "Verbinden" gedrückt, noch nicht verbunden
    void setBlocked(const QString &path, bool blocked, std::function<void(bool ok)> then = {});
    bool m_refreshPending = false;
    bool m_refreshQueued = false;
    QHash<QString, quint16> m_obexPorts;
    QSet<QString> m_obexPortPending;
    QSet<QString> m_inflightCoverFiles;
    QString m_connectedName;
    QString m_pairingRequest;
    QString m_playerPath;
    bool m_playerPlaying = false;
    QString m_title, m_artist, m_album;
    qint64 m_duration = 0;
    qint64 m_position = 0;
    bool m_positionFresh = true;     // BlueZ hat eine echte Position vom Handy (sonst selbst weiterzählen)
    QString m_positionTrack;          // Titel, zu dem m_position gehört
    bool m_positionPlaying = false;
    QElapsedTimer m_positionClock;
    QString m_streamingAddress;
    QUrl m_coverUrl;
    QString m_coverSession;   // obexd-Sitzung (Objektpfad)
    QString m_coverDevice;    // Adresse des Handys der Sitzung
    QString m_coverHandle;    // zuletzt geladenes Bild
    bool m_coverSessionPending = false;
    int m_coverSerial = 0;        // eindeutige Dateinamen (Handles beginnen nach Neuverbinden wieder gleich)
    int m_coverSessionFails = 0;
};
