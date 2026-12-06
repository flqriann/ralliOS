# Ralliart Head Unit (RTOS)

Eigenes, minimales Linux für einen **Raspberry Pi 4B** als Radio-Ersatz im
**Mitsubishi Colt**: schneller Start, read-only System, eigene Qt6-Oberfläche im
Ralliart-Look (Schwarz/Carbon/Rot) und **Android Auto** (per Kabel und kabellos).

![Startseite](docs/screenshot-home.png)
![Telefonliste](docs/screenshot-phones.png)

## Was drin ist

| Bereich | Umsetzung | Stand |
|---|---|---|
| Basis-OS | Buildroot 2025.02 LTS, BusyBox-Init, eudev, glibc, read-only Root | fertig, ungetestet auf Hardware |
| Grafik/Touch | Qt 6 eglfs direkt auf KMS/DRM (Mesa V3D), libinput-Touch | fertig |
| Oberfläche | Car-HUD-Design (Entwürfe: `docs/design/`): Start, Apps, Medien, Telefon, Equalizer, Einstellungen | fertig, am Desktop getestet |
| Android Auto (USB) | aasdk (opencardev, gepinnt) + eigene Dienste, H.264 per HW-Decoder (v4l2h264dec) | implementiert, auf Hardware zu testen |
| Android Auto (kabellos) | Bluetooth-RFCOMM-Handshake über BlueZ `ProfileManager1` + 5-GHz-AP (hostapd) + TCP 5288 | implementiert, auf Hardware zu testen |
| Audio | ALSA dmix + softvol „Master“, Auto-Wahl USB-DAC > I²S > Klinke | fertig |
| Bluetooth | BlueZ: Kopplung, AVRCP-Titel/Position/Steuerung, Musik (A2DP) über die App mit Equalizer, Telefonie (HFP) über bluez-alsa | fertig |
| Telefonliste | Pro Handy wählbar: Telefon, Musik, Android Auto (CarPlay wird erkannt, ist aber ohne Apple-Lizenzchip nicht möglich) | fertig |
| Wiederverbinden | Beim Start werden die gekoppelten Handys der Reihe nach angefragt (zuletzt verbundenes zuerst), ca. 2–3 Minuten lang | fertig |
| Equalizer | 10 Bänder ±12 dB + Vorgaben, wirkt auf Android Auto und Bluetooth-Musik | fertig |
| FM-Radio | Seite vorbereitet, Empfangsmodul (z. B. Si4703) fehlt noch | geplant |
| Rückfahrkamera | UVC-Kamera, automatisch über Rückfahrlicht-Signal, Hilfslinien | fertig |
| Zündung/Abschalten | GPIO über `gpio-key`-Overlay, Countdown, `gpio-poweroff`-Selbsthaltung | fertig |
| Tag/Nacht | Klemme 58 → Nachtmodus für UI, Display-Helligkeit und Android Auto | fertig |
| Lenkradtasten | Medien-/Lautstärketasten (USB-HID) → lokal bzw. an Android Auto | Basis da |

## Schnellstart

### 1. Image bauen (WSL2 / Linux)

Unter Windows in der vorhandenen **Ubuntu-24.04-WSL**:

```bash
sudo apt install -y build-essential git rsync bc cpio unzip wget file python3 libncurses-dev perl
```

```bash
cd /mnt/c/Users/flori/Documents/RalliartDisplay/RTOS && ./build.sh config
```

```bash
./build.sh
```

Der erste Build lädt alles herunter und baut Toolchain, Kernel, Qt 6 … – rechne mit
**1–3 Stunden**. Gebaut wird in `~/ralliart-build` (Linux-Dateisystem, viel schneller als
`/mnt/c`). Danach dauert `./build.sh app` nur noch Sekunden bis Minuten.

Direkt aus Windows (PowerShell) geht es auch, mit sauberem `PATH` und Log in `~/ralliart-build/`:

```bash
wsl -d Ubuntu-24.04 -- bash /mnt/c/Users/flori/Documents/RalliartDisplay/RTOS/wsl-build.sh all
```

`./build.sh config` meldet am Ende, ob alle Optionen aus
`buildroot-external/configs/ralliart_rpi4.fragment` übernommen wurden.

### 2. Flashen

Das Image liegt unter `\\wsl$\Ubuntu-24.04\home\<user>\ralliart-build\output\images\sdcard.img`.
Mit dem **Raspberry Pi Imager** → „Eigenes Image verwenden“ auf die SD-Karte schreiben.

### 3. Erster Start

1. Pi bootet direkt in die Oberfläche (keine Konsole auf dem Display).
2. **Telefon → Neues Handy**: Handy koppeln.
3. **Android Auto per Kabel**: Handy anstecken – die AA-Seite öffnet sich automatisch.
4. **Kabellos**: Nach dem Koppeln verbindet sich ein Android-11+-Handy per Bluetooth,
   bekommt die WLAN-Daten des Pi und startet AA über WLAN. Die Zugangsdaten stehen in
   `/data/ralliart/wifi-ap.conf` (beim ersten Start zufällig erzeugt).
5. **SSH (Wartung)** – über das **LAN-Kabel** am Heimnetz: Der Pi holt sich per DHCP eine
   Adresse vom Router und ist als `ralliart.local` erreichbar (die IP steht auch unter
   Apps → Einstellungen → System). Das WLAN bleibt für Android Auto reserviert.
   `ssh -i ~/.ssh/ralliart_ed25519 ralliart@ralliart.local`
   * Anmeldung nur mit Schlüssel (`~/.ssh/ralliart_ed25519`), kein Passwort-Login, kein root-Login.
   * Das Passwort von `ralliart` (für `sudo` und die serielle Konsole) steht in
     `buildroot-external/board/rpi4/users.txt`.
   * Schreiben aufs System: `sudo mount -o remount,rw /` (danach wieder `ro`).
6. **Soundkarte**: Standard ist „Automatisch“ (USB-Soundkarte vor I²S-DAC vor Klinke, auch beim
   späteren Einstecken). Fest wählen: Apps → Einstellungen → Audio → Ausgabe.
   Prüfen per SSH: `cat /proc/asound/cards` und `cat /run/ralliart/asound.conf`.

## Oberfläche am PC entwickeln

Die App baut auch unter Windows (Qt 6.5+, getestet mit 6.11 / MinGW) – ohne Android Auto,
Bluetooth und GStreamer, dafür mit Demo-Handys und Demo-Wiedergabe:

```bash
cmake -S app -B build-desktop -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.11.1/mingw_64
```

```bash
cmake --build build-desktop
```

Oder einfach `app/CMakeLists.txt` im Qt Creator öffnen. Tasten zum Simulieren:
`R` Rückwärtsgang · `I` Zündung · `L` Licht/Nacht · `A` Android-Auto-Seite · `+`/`-` Lautstärke · `Esc` Start.

Screenshots ohne Klicken: `RHU_PAGE=phone RHU_SCREENSHOT=bild.png ralliart-hu --windowed`
(Seiten: home, aa, media, radio, phone, apps, eq, settings, display).


## Aufbau

```
RTOS/
├── build.sh                     Build-Helfer (config, all, app, push)
├── buildroot-external/          BR2_EXTERNAL-Baum
│   ├── configs/ralliart_rpi4.fragment   Paketauswahl (über raspberrypi4_64_defconfig)
│   ├── board/rpi4/
│   │   ├── config.txt           Firmware: KMS, GPIO-Overlays (Zündung, Rückwärts, Licht, Power-Hold, Remote)
│   │   ├── cmdline.txt          Kernel-Parameter (quiet, ro, Display-Modus)
│   │   ├── linux.fragment       Kernel-Ergänzungen
│   │   ├── genimage.cfg         SD-Layout: boot | rootfs (ro) | data
│   │   └── rootfs-overlay/      Init-Skripte, udev, BlueZ, Schrift
│   └── package/
│       ├── aasdk/               Android-Auto-SDK (gepinnter Commit + Hash)
│       └── ralliart-hu/         die Qt-App
├── app/                         Qt6/QML-Anwendung
│   ├── src/aa/                  Android Auto: Entity, Dienste, H.264, PCM, Wireless-Handshake
│   ├── src/core/                Einstellungen, Zündung/GPIO, System
│   ├── src/bluetooth/           BlueZ über D-Bus
│   ├── src/camera/ src/video/ src/audio/ (Lautstärke, Equalizer)
│   └── qml/                     Oberfläche
└── docs/HARDWARE.md             Verkabelung (ISO-Stecker, Optokoppler, Selbsthaltung)
```

### Boot-Ablauf (Ziel: Oberfläche in ~5–7 s)

| Schritt | Was passiert |
|---|---|
| Firmware | `boot_delay=0`, kein Splash, keine Auto-Erkennung, `initial_turbo` |
| Kernel | `quiet`, Root direkt read-only, kein fsck, Touch/GPIO-Keys fest einkompiliert |
| `S05data` | `/data` einhängen (repariert/formatiert notfalls selbst) |
| `S10udev`, `S30dbus` | Geräte, Systembus |
| `S31audio` | Soundkarte wählen – **im Hintergrund** |
| `S32ralliart` | **UI startet** (Neustart-Schleife bei Absturz) |
| `S40bluetoothd`, `S42btaudio` | Bluetooth + bluez-alsa (App erkennt BlueZ dynamisch) |
| `S60wifiap` | 5-GHz-Access-Point für Wireless AA |

Weitere Beschleunigung, falls nötig: im Bootloader-EEPROM `BOOT_UART=0` und
`DISABLE_HDMI=1` setzen (einmalig über Raspberry Pi OS mit `rpi-eeprom-config`).

### Warum read-only?

Im Auto fällt der Strom auch mal hart weg. Das Root-Dateisystem wird daher nie
beschrieben; Einstellungen, Bluetooth-Kopplungen und der GStreamer-Cache liegen auf der
kleinen `/data`-Partition.

## Bekannte Grenzen / nächste Schritte

* **Noch nicht auf echter Hardware gebaut/getestet.** Die Desktop-Variante kompiliert und
  läuft; alle Linux-/Android-Auto-Quellen wurden per Compiler-Syntaxcheck gegen die echten
  aasdk-Header (Commit `9bf6adf`), GStreamer, ALSA und QtDBus geprüft. Beim ersten
  Buildroot-Lauf kann es trotzdem noch Kleinigkeiten geben (Linken, Paketoptionen).
* **Mikrofon für Android Auto** (Google Assistant, Telefonie über AA) fehlt noch:
  aasdk-`MicrophoneAudioChannel` + ALSA-Capture ergänzen.
* **Telefonie ohne AA** (Anrufliste, Annehmen per Touch): bluez-alsa spielt den
  HFP-Ton bereits ab; Anrufsteuerung bräuchte oFono.
* **Zero-Copy-Video** (DMA-BUF statt RGB-Kopie) für 1080p; 720p ist mit der aktuellen
  Kopie problemlos.
* Bluetooth-Onboard-Chip und WLAN-AP teilen sich die Antenne; bei Aussetzern im
  Wireless-AA einen USB-WLAN-Stick (5 GHz, AP-fähig) verwenden.

## Rechtliches

* aasdk steht unter **GPLv3** – die App linkt dagegen und ist damit ebenfalls GPLv3,
  sobald du sie weitergibst. Für den Eigenbau egal.
* „Android Auto“, „Mitsubishi“ und „Ralliart“ sind Marken ihrer Inhaber; die Oberfläche
  verwendet keine Original-Logos, nur einen eigenen Schriftzug im Stil.
* Schrift **Orbitron**: SIL Open Font License (`rootfs-overlay/usr/share/fonts/ralliart/OFL.txt`).