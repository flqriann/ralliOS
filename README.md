# RalliOS – Ralliart Head Unit

Eigenes, minimales Linux für einen **Raspberry Pi 4B** als Radio-Ersatz im
**Mitsubishi Colt**: schneller, flackerfreier Start mit nativem Boot-Logo,
read-only System mit Hardware-Watchdog, eigene Qt-6.8-Oberfläche im
Ralliart-Look (Schwarz/Grau/Rot), **Offline-Navigation** und **Android Auto**
(per Kabel und kabellos).

![Startseite](docs/screenshot-home.png)

| Navigation | Medien |
|---|---|
| ![Navigation](docs/screenshot-nav.png) | ![Medien](docs/screenshot-media.png) |

| Telefon | Equalizer |
|---|---|
| ![Telefon](docs/screenshot-phones.png) | ![Equalizer](docs/screenshot-eq.png) |

## Was drin ist

| Bereich | Umsetzung | Stand |
|---|---|---|
| Basis-OS | Buildroot 2025.02 LTS, BusyBox-Init, eudev, glibc, read-only Root, Hardware-Watchdog (`S22watchdog`, 15 s) | fertig, auf Pi 4B getestet |
| Schnellstart & Splash | `vc4`/`v3d` fest im Kernel, nativer C-Framebuffer-Splash (`ralliart-splash`, 32-Bit `XRGB8888`), nahtloser Übergang in Qt, progressives Nachladen | fertig, auf Pi 4B getestet |
| Grafik/Touch | Qt 6.8 `eglfs_kms` direkt auf KMS/DRM (Mesa V3D + persistenter Shader-Cache), `libinput`-Touch (1024×600) | fertig, auf Pi 4B getestet |
| Oberfläche | Ralliart-Design (Schrift *Inter*): Start, Navigation, Medien, Telefon, Equalizer, Apps, Einstellungen + verstecktes Service-Menü (5× auf Version) | fertig |
| Offline-Navigation | MapLibre Native Qt (Vektorkarten), Valhalla-Routing, SQLite-Adresssuche, Piper-Sprachansagen (`de_DE-kerstin-low`), GPS-Empfänger | fertig, auf Pi 4B getestet |
| Android Auto (USB) | `aasdk` (opencardev, gepinnt) + eigene Dienste, H.264 per HW-Decoder (`v4l2h264dec`) | implementiert |
| Android Auto (kabellos) | Bluetooth-RFCOMM-Handshake über BlueZ `ProfileManager1` + 5-GHz-AP (`hostapd`) + TCP `5288` (`IP_FREEBIND`) | implementiert |
| Audio | ALSA `dmix` + `softvol` „Master“, Auto-Wahl USB-DAC > I²S > Klinke, dynamisches Mehrkanal-/7.1-Upmixing (z. B. C-Media CM6206 / `ICUSBAUDIO7D`) | fertig, auf Pi 4B getestet |
| Equalizer | 10 Bänder ±12 dB + Vorgaben, wirkt auf Android Auto und Bluetooth-Musik | fertig |
| Bluetooth | BlueZ: Kopplung, AVRCP-Titel/Position/Steuerung, A2DP über App/EQ, HFP über `bluez-alsa`, Auto-Reconnect beim Start | fertig |
| Telefonliste | Pro Handy wählbar: Telefon, Musik, Android Auto (CarPlay wird erkannt, ist aber ohne Apple-Lizenzchip nicht möglich) | fertig |
| Rückfahrkamera | UVC-Kamera, automatisch über Rückfahrlicht-Signal (GPIO 17), Sicherheitshinweis | fertig |
| Zündung / Strom / Licht | GPIO 22 Zündung (20 s Nachlauf), GPIO 27 Licht/Klemme 58 → Nachtmodus, GPIO 24 Amp-Remote (verzögert), GPIO 26 `gpio-poweroff`-Selbsthaltung | fertig |
| Lenkradtasten | Medien-/Lautstärketasten (USB-HID) → lokal bzw. an Android Auto | Basis da |
| FM-Radio | Oberfläche vorbereitet, Tuner-Modul (z. B. Si4703) fehlt noch | geplant |

## Schnellstart

### 1. Image bauen (WSL2 / Linux) oder fertiges Release laden

Jeder Push auf `main` baut über GitHub Actions (`.github/workflows/build-release.yml`)
automatisch ein fertiges `sdcard.img.xz` inkl. `SHA256SUMS.txt` als GitHub Release.

Lokal unter Windows in **Ubuntu-24.04-WSL**:

```bash
sudo apt install -y build-essential git rsync bc cpio unzip wget file python3 libncurses-dev perl
```

```bash
cd /mnt/c/Users/flori/Documents/RalliartDisplay/RalliOS && ./build.sh config
./build.sh
```

Der erste Build lädt alles herunter und baut Toolchain, Kernel, Qt 6, MapLibre und Valhalla –
rechne mit **1–3 Stunden**. Gebaut wird in `~/ralliart-build` (Linux-Dateisystem, deutlich
schneller als `/mnt/c`). Danach dauert `./build.sh app` bzw. `./wsl-build.sh app` nur noch
Sekunden bis wenige Minuten.

Direkt aus Windows (PowerShell):

```powershell
wsl -d Ubuntu-24.04 -- bash /mnt/c/Users/flori/Documents/RalliartDisplay/RalliOS/wsl-build.sh all
```

### 2. Flashen

Das Image liegt unter `\\wsl$\Ubuntu-24.04\home\<user>\ralliart-build\output\images\sdcard.img`.
Mit dem **Raspberry Pi Imager** → „Eigenes Image verwenden“ auf die SD-Karte schreiben.

### 3. Offline-Kartendaten erstellen & hochladen (optional)

Karten-, Routing- und Suchdaten für eine Region bauen und auf `/data/maps` des Pi kopieren:

```bash
./tools/build-mapdata.sh <region>
./tools/upload-maps.sh <region> <pi-ip>
```

### 4. Erster Start & Wartung

1. Pi bootet direkt mit dem `/// RALLIART`-Logo nahtlos in die Oberfläche (kein Konsolentext).
2. **Telefon → Neues Handy**: Handy koppeln.
3. **Android Auto per Kabel**: Handy anstecken – die AA-Seite öffnet sich automatisch.
4. **Kabellos**: Nach dem Koppeln verbindet sich ein Android-11+-Handy per Bluetooth,
   bekommt die WLAN-Daten des Pi und startet AA über das 5-GHz-WLAN (`192.168.50.1`).
5. **Verstecktes Service-Menü**: Unter **Einstellungen → System** 5× auf `RalliOS 0.1.0` tippen.
   Dort liegen Audio-Ausgabe, AA-Auflösung/DPI, Rechtslenker, Kamera-Optionen, Zündungs-Nachlauf,
   CPU-Temperatur, **Neustart / Ausschalten** sowie die **LAN- und WLAN-SSH-Zugangsdaten**.
6. **SSH (Heimnetz & direkt im Auto)**:
   * Im LAN per Kabel: `ssh -i ~/.ssh/ralliart_ed25519 ralliart@ralliart.local`
   * Im Auto ohne Kabel: Laptop ins Pi-WLAN (`Ralliart-xxxx`, Passwort im Service-Menü) →
     `ssh -i ~/.ssh/ralliart_ed25519 ralliart@192.168.50.1`
   * Anmeldung nur mit Schlüssel (`~/.ssh/ralliart_ed25519`), kein Passwort-Login, kein root-Login.
   * Das `sudo`-Passwort von `ralliart` steht in `buildroot-external/board/rpi4/users.txt`.
   * Schreiben aufs Root-System: `sudo mount -o remount,rw /` (danach wieder `ro`).
7. **Soundkarte**: Standard ist „Automatisch“ (USB-Soundkarte vor I²S-DAC vor Klinke, inkl.
   automatischer Mehrkanal-/7.1-Konfiguration). Fest wählen im Service-Menü → *Audio-Ausgabe*.

## Oberfläche am PC entwickeln

Die App baut auch unter Windows (Qt 6.5+, getestet mit Qt 6.11 / MinGW) – ohne Android Auto,
Bluetooth und GStreamer, dafür mit Demo-Handys und Demo-Wiedergabe:

```bash
cmake -S app -B build-desktop -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.11.1/mingw_64
cmake --build build-desktop
```

Oder `app/CMakeLists.txt` im Qt Creator öffnen. Tasten zum Simulieren:
`R` Rückwärtsgang · `I` Zündung · `L` Licht/Nacht · `A` Android-Auto-Seite · `+`/`-` Lautstärke · `Esc` Start.

Screenshots ohne Klicken:
`RHU_PAGE=phone RHU_SCREENSHOT=bild.png ralliart-hu --windowed`
(Seiten: `home`, `nav`, `aa`, `media`, `radio`, `phone`, `apps`, `eq`, `settings`, `display`).

## Aufbau

```
RalliOS/
├── build.sh / wsl-build.sh        Build-Helfer (config, all, app, push)
├── .github/workflows/             Automatischer CI-Build & GitHub-Release
├── tools/                         QML-Check (Qt 6.8), Offline-Kartenbau & Upload
├── buildroot-external/            BR2_EXTERNAL-Baum
│   ├── configs/ralliart_rpi4.fragment   Paketauswahl (über raspberrypi4_64_defconfig)
│   ├── board/rpi4/
│   │   ├── config.txt             Firmware: KMS, 1024×600, GPIO-Overlays, Power-Hold
│   │   ├── cmdline.txt            Kernel-Parameter (quiet, ro, 32-Bit-HDMI-Modus)
│   │   ├── linux.fragment         Kernel-Optionen (vc4/v3d/Touch/GPIO fest einkompiliert)
│   │   ├── busybox.fragment       BusyBox-Optionen (u. a. Watchdog)
│   │   ├── genimage.cfg           SD-Layout: boot | rootfs (ro) | data
│   │   └── rootfs-overlay/        Init-Skripte, udev, BlueZ, Session-Wrapper
│   └── package/
│       ├── aasdk/                 Android-Auto-SDK (gepinnter Commit + Hash)
│       ├── maplibre-native-qt/    Offline-Vektorkarten
│       ├── valhalla/              Offline-Routing-Engine
│       ├── piper-bin/             Deutsche TTS-Sprachausgabe
│       └── ralliart-hu/           Qt-App + nativer C-Boot-Splash
├── app/                           Qt6/QML-Anwendung
│   ├── src/splash/                Minimaler C-Framebuffer-Splash (ralliart-splash)
│   ├── src/aa/                    Android Auto: Entity, Dienste, H.264, PCM, Wireless
│   ├── src/nav/                   MapLibre, Valhalla, SQLite-Suche, Piper, GPS
│   ├── src/core/                  Einstellungen, Zündung/GPIO, System, WLAN-AP-Info
│   ├── src/bluetooth/             BlueZ über D-Bus
│   ├── src/camera/ src/video/ src/audio/ (Lautstärke, Mehrkanal-ALSA, Equalizer)
│   └── qml/                       Oberfläche (1024×600, Qt-6.8-kompatibel)
└── docs/HARDWARE.md               Verkabelung (ISO-Stecker, Optokoppler, Selbsthaltung)
```

### Boot-Ablauf (schnell & progressiv)

| Schritt | Was passiert |
|---|---|
| Firmware | `boot_delay=0`, `disable_splash=1`, `initial_turbo=20`, fester `1024×600`-HDMI-Modus |
| Kernel | `quiet`, Root direkt `ro`, kein `fsck`, `vc4`/`v3d`/Touch/GPIO fest einkompiliert, 32-Bit-Framebuffer |
| `S00splash` | Zeichnet das `/// RALLIART`-Logo in <15 ms auf `/dev/fb0` (leert es beim Ausschalten auf Schwarz) |
| `S05data` | `/data` einhängen (repariert/formatiert notfalls selbst) |
| `S06dbus-daemon` | System-D-Bus starten |
| `S07udev` | Synchron nur `input`/`drm`/`hid` für sofortigen Touch & Grafik; Rest asynchron im Hintergrund |
| `S08ralliart` | **UI startet** nahtlos über dem Splash; Karte, AA und GPS laden progressiv nach |
| Hintergrund | `S11clock`, `S20..S25` (Syslog/Avahi), `S22watchdog` (15 s), `S31audio`, `S40..S60` (BT, LAN, 5-GHz-WLAN-AP) |

### Warum read-only?

Im Auto fällt der Strom auch mal hart weg. Das Root-Dateisystem bleibt daher dauerhaft
schreibgeschützt; Einstellungen, Bluetooth-Kopplungen, Offline-Karten, Mesa-Shader-Cache
und GStreamer-Cache liegen auf der `/data`-Partition.

## Bekannte Grenzen / nächste Schritte

* **Mikrofon für Android Auto** (Google Assistant, Telefonie über AA):
  `MicrophoneAudioChannel` + ALSA-Capture noch zu ergänzen.
* **Telefonie ohne AA** (Anrufliste, Annehmen per Touch): `bluez-alsa` spielt den
  HFP-Ton bereits ab; direkte Anrufsteuerung bräuchte oFono.
* **Zero-Copy-Video** (DMA-BUF statt RGB-Kopie) für 1080p; 720p läuft mit der aktuellen
  Kopie problemlos.
* Bluetooth-Onboard-Chip und WLAN-AP teilen sich die Antenne; bei Aussetzern im
  Wireless-AA empfiehlt sich ein AP-fähiger 5-GHz-USB-WLAN-Stick.
* **In-Car-Updates ohne Laptop**: Aktuell per SSH über das eigene Pi-WLAN (`192.168.50.1`);
  USB-Stick- oder OTA-Updates mit Pi-4-`tryboot`-A/B-Partitionen als nächster Ausbauschritt.

## Rechtliches

* `aasdk` steht unter **GPLv3** – die App linkt dagegen und ist damit ebenfalls GPLv3,
  sobald du sie weitergibst.
* „Android Auto“, „Mitsubishi“ und „Ralliart“ sind Marken ihrer Inhaber.
* Kartendaten: © OpenStreetMap-Mitwirkende (ODbL); Routing: Valhalla (MIT);
  Kartenrenderer: MapLibre Native (BSD); Sprachsynthese: Piper (`de_DE-kerstin-low`).
* Schrift **Inter**: SIL Open Font License (OFL).
