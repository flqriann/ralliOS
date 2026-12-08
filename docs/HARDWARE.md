# Hardware & Verkabelung

Bezieht sich auf den ISO-Stecker aus `../Schemen/PINOUT_ISO.jpg`. Alle Fahrzeugsignale
haben 12–14,4 V (beim Starten Spitzen bis über 40 V). **Niemals direkt an die GPIOs!**
Jeder Eingang wird über einen Optokoppler entkoppelt.

## Übersicht

| ISO-Pin | Signal | Pi-GPIO (physischer Pin) | Richtung | Funktion in der Software |
|---|---|---|---|---|
| A4 | Dauerplus (Klemme 30) | – | Versorgung | 12 V → Selbsthaltung → 5-V-Wandler |
| A7 | Zündung (Klemme 15) | GPIO22 (Pin 15) | Eingang | Abschalt-Countdown (20 s / konfigurierbar), Start der Selbsthaltung |
| A3 | Rückfahrscheinwerfer | GPIO17 (Pin 11) | Eingang | Rückfahrkamera einblenden |
| A6 | Beleuchtung (Klemme 58) | GPIO27 (Pin 13) | Eingang | Nachtmodus (UI + Android Auto), Helligkeit |
| A5 | Remote / Automatikantenne | GPIO24 (Pin 18) | Ausgang | Verstärker an/aus |
| – | POWER_HOLD | GPIO26 (Pin 37) | Ausgang | hält die Stromversorgung bis Linux aus ist |
| A8 | Masse (Klemme 31) | GND (Pin 6/9/14/20) | – | gemeinsame Masse |
| B1–B8 | Lautsprecher | – | – | vom 4-Kanal-Verstärker |

Die Pin-Zuordnung steht in `buildroot-external/board/rpi4/config.txt`. Wer andere GPIOs
nimmt, ändert nur diese Datei.

## Stromversorgung mit Selbsthaltung

Der Pi muss nach „Zündung aus“ noch sauber herunterfahren können (sonst droht SD-Karten-
Schaden; das Root-Dateisystem ist zwar read-only, `/data` aber nicht).

```
Klemme 30 ──[Sicherung 5 A]──┬── Relais/High-Side-Schalter ──► 12→5 V Wandler (≥ 5 V / 4 A) ──► Pi 5 V
                             │          ▲ Spule/Gate
Klemme 15 ──[Diode]──────────┼──────────┤
GPIO23 (POWER_HOLD) ─► NPN ──[Diode]────┘   („ODER“-Verknüpfung)
```

* Zündung an → Relais zieht → Pi bootet. Die Firmware setzt GPIO23 sofort auf High
  (`gpio=23=op,dh`), danach hält das Overlay `gpio-poweroff` den Pin.
* Zündung aus → Countdown in der UI (Einstellung „Abschalten nach Zündung aus“) →
  `poweroff` → GPIO23 geht nach dem Herunterfahren auf Low → Relais fällt ab.
* Fertige Module gibt es auch („Pi car power supply“ mit Ignition-Sense, z. B.
  Mausberry, CarPiHat, Waveshare); dann deren Anschlüsse auf GPIO17/GPIO23 legen.
* Wandler mit ausreichend Reserve wählen (Pi 4 + Display + USB-Geräte ≈ 3–4 A) und
  einen Typ mit Kfz-Eingangsbereich (8–36 V) nehmen.

## Eingänge (Optokoppler, z. B. PC817)

Je Signal:

```
               Fahrzeugseite                 │        Pi-Seite
ISO-Pin ──[2,2 kΩ]──► LED-Anode   ┐          │  Kollektor ──► GPIOxx (interner Pull-up)
Masse   ────────────► LED-Kathode ┘ PC817    │  Emitter   ──► GND (Pi)
          1N4148 antiparallel zur LED (Schutz gegen Verpolung)
```

* Signal da (12 V) → Transistor leitet → GPIO liest Low → per `active_low=1` „gedrückt“.
* 2,2 kΩ ergibt ca. 5 mA bei 12 V; eine 15-V-Z-Diode parallel zur LED-Seite schützt
  zusätzlich vor Spitzen.
* Klemme 58 ist beim Colt ein Dauer-12-V-Signal bei Licht an. Ist es gedimmt (PWM),
  einen 10-µF-Kondensator hinter dem Optokoppler ergänzen.

## Ausgänge

* **Verstärker-Remote (GPIO24 → ISO A5):** GPIO → 1 kΩ → NPN (BC547) → schaltet ein
  Kleinrelais oder einen P-MOSFET, der 12 V auf die Remote-Leitung gibt. Die Software
  schaltet den Verstärker vor dem Herunterfahren aus (kein Knacken).
* **POWER_HOLD (GPIO23):** siehe Selbsthaltung.

## Audio

* Die Onboard-Klinke des Pi rauscht hörbar. Besser:
  * **USB-DAC/Soundkarte** (wird automatisch bevorzugt, `S31audio`), oder
  * **I²S-DAC-HAT** (z. B. HiFiBerry DAC+, Overlay in `config.txt` aktivieren).
* Ausgang (Line) → **4-Kanal-Verstärker** (Kfz-Verstärkermodul) → ISO B1–B8.
  Verstärker an Klemme 30 + Remote.
* **Mikrofon** für Telefonie/Google Assistant: USB-Soundkarte mit Mic-Eingang oder
  USB-Mikrofon, möglichst nah am Fahrer (Dachhimmel/A-Säule).
* Gegen Lichtmaschinen-Pfeifen: Masse sternförmig, ggf. Masseschleifen-Filter in
  der Line-Leitung oder isolierter DC/DC-Wandler.

## Display & Touch

* Laut `Modelle/Abmessungen.txt` 16,9 × 9,9 cm → typisches 7"-Panel mit 1024 × 600.
* HDMI + USB-Touch funktioniert ohne Treiberarbeit. Auflösung in
  `board/rpi4/cmdline.txt` (`video=HDMI-A-1:1024x600@60`).
* Helligkeitsregelung geht nur, wenn das Display ein Backlight-Device hat
  (offizielles DSI-Display, manche Panels mit PWM). Sonst wird der Regler ausgegraut.

## Weitere USB-Geräte

| Gerät | Hinweis |
|---|---|
| Android-Handy | Für AA per Kabel: gutes USB-3-Kabel, direkt an den Pi (kein Hub) |
| USB-Stick (Musik) | wird read-only unter `/media/usb-sdX1` eingebunden |
| UVC-Rückfahrkamera | `/dev/video0` (oder analog über USB-Grabber) |
