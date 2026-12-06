---
name: ralliart-design
description: Designregeln für die RalliOS-Oberfläche (Qt/QML auf 1024×600, Ralliart-Stil schwarz/grau/rot). Immer laden, bevor Seiten, Kacheln, Texte, Bilder, Icons oder Animationen in app/qml geändert oder neu gebaut werden – auch bei kleinen Textänderungen.
---

# Ralliart-Design

Verbindliche Vorlage: `docs/design/vorlage-home.png` (Entwurf des Nutzers).
Weicht eine Regel hier von der Vorlage ab, gilt die Vorlage – und die Regel wird angepasst.

Die Oberfläche ist ein Autoradio, keine Website: Alles muss in unter einer
Sekunde erfassbar und mit dem Daumen während der Fahrt bedienbar sein.

## 1. Texte – nur das Nötigste

Vor jedem Text fragen: **Weiß der Nutzer danach mehr, oder kann er etwas tun?**
Wenn nicht: weglassen. Der Nutzer ist technisch versiert – er braucht keine
Erklärungen, wie etwas funktioniert.

- Titel: 1–2 Wörter, Großbuchstaben (`TELEFON`, `MEDIEN`).
- Status: höchstens 3 Wörter (`Nicht verbunden`, `Verbindet …`).
- Keine Erklärsätze, Anleitungen, Hinweise auf Hardware oder Protokolle in der
  Oberfläche. Technische Details nur unter Einstellungen → System.
- Leerer Zustand = ein kurzer Zustand, höchstens eine Aktion. Kein Absatz.
- Zahlen immer mit Einheit, deutsches Format: `14:35`, `25 °C`, `1,2 km`, `500 m`.
- Keine doppelten Infos (Uhrzeit nicht zweimal auf einer Seite).

| Schlecht | Gut |
|---|---|
| „Startet automatisch, sobald ein gekoppeltes Handy in der Nähe ist“ | – (weglassen) |
| „Android Auto ist in diesem Build nicht enthalten“ | `Nicht verfügbar` |
| „Kein Handy verbunden – Telefon → Neues Handy“ | `Nicht verbunden` |
| „Stellt sich mit LAN-Internet von selbst …“ | – (weglassen) |

## 2. Farben

Nur Schwarz, Grau, Rot. Weitere Farben ausschließlich mit fester Bedeutung (Tabelle unten).

| Token | Wert | Verwendung |
|---|---|---|
| `bg` | `#020303` | Hintergrund überall |
| `panel` | `#050606` | Kacheln, Navigationsleiste |
| `line` | `#1a1c1d` | feine Ränder von Kacheln |
| `lineStrong` | `#3b3d3d` | Ränder der unteren Leiste, Trennkanten |
| `text` | `#f2f2f2` | Titel, Werte |
| `dim` | `#8a8c8f` | Untertitel, inaktive Icons |
| `red` | `#e51819` | aktiver Menüpunkt, Hauptaktion, Akzente |
| `redLogo` | `#ee1d23` | nur Logos |
| `ok` | `#5ec56f` | nur: Ankunftszeit/„pünktlich“ in der Navigation |
| `route` | `#65dbff` | nur: Routenlinie auf der Karte (wie Vorlage) |

- Rot sparsam: ein roter Akzent pro Bereich, nie große rote Flächen.
- Nachtmodus dunkelt Weiß auf `#cfcfcf` und Rot auf `#b8001a` ab.

## 3. Layout (1024 × 600)

Aufbau der Startseite wie in der Vorlage:

```
┌─────────────────────────────────────────────────────────────┐
│ RALLIART-Logo        14:35 / Datum        BT  🔊 15         │  Kopfzeile
├────┬───────────────────────┬─────────────┬──────────────────┤
│Nav │                       │  TELEFON    │  MEDIEN          │
│    │   NAVIGATION (Karte)  ├─────────────┴───────┬──────────┤
│    │                       │  Fahrzeugbild        │ EINSTELL.│
├────┴───────────────────────┴─────────────────────┴──────────┤
│  ▱   ▱   ▱        [Mitsubishi-Logo]        ▱   ▱   ▱        │  untere Leiste
└─────────────────────────────────────────────────────────────┘
```

- **Kopfzeile:** Logo links (Bild), Uhrzeit groß + Datum klein zentriert, rechts
  Statusgruppe (Bluetooth, Lautstärke mit Zahl).
  Die Außentemperatur aus der Vorlage (schräges Segment ganz rechts) ist **vorerst
  ausgeblendet** – es gibt noch keinen Sensor. Erst wieder einbauen, wenn der Nutzer
  sagt, dass der Sensor da ist und wie er angeschlossen ist.
- **Linke Leiste:** senkrecht, Icon über Label (Label in Großbuchstaben, klein).
  Aktiv = Icon und Label rot. Dunkles Panel, kleiner Radius.
- **Inhalt:** Kachelraster mit schmalen Fugen (6–8 px). Navigation groß links,
  rechts kleinere Kacheln, das Fahrzeugbild über zwei Spalten.
- **Untere Leiste:** Teil des Touchscreens. Schaltflächen als schräge/trapezförmige
  Segmente mit hellerem 1-px-Rand (`lineStrong`), Mitte Mitsubishi-Logo (nicht antippbar).
  Belegung nur mit Funktionen ohne Fahrzeugbezug, z. B. Schnellziele der Navigation
  („Nach Hause“), Stummschalten, Lautstärke, Nachtmodus/Helligkeit, Rückfahrkamera,
  Equalizer-Vorgabe, Sprachassistent. Jedes Segment: Icon + höchstens ein Wort.
- Radien klein: 6–8 px (nicht die großen 22-px-Radien der alten Oberfläche).
- Touch-Ziele mindestens 48 × 48 px.

## 4. Kacheln

- Titel oben links (Großbuchstaben, 14 px, `text`), Untertitel darunter (12 px, `dim`).
- Hintergrund entweder flach (`panel`) oder Foto/Grafik mit dunklem Verlauf zur
  Textseite hin, damit Text immer lesbar bleibt.
- Kein Glas-/Unschärfe-Look als Standard, keine Schatten auf Kacheln.
- Ganze Kachel ist antippbar und öffnet die passende Seite.

## 5. Typografie und Icons

- Schrift: **Inter** für alles (Uhrzeit Medium, Titel SemiBold in Großbuchstaben
  mit etwas Laufweite). Orbitron nicht verwenden.
- Logos (Ralliart, Mitsubishi) immer als Bilddatei, nie nachgesetzt.
- Icons: die Icons des Nutzers aus `app/assets/images/Symbole/` (Linien-Icons),
  weiß/grau, aktiv rot. Fehlende im selben Stil ergänzen.

## 6. Bilder und Grafiken

Reihenfolge der Quellen:
1. Bilder des Nutzers aus `app/assets/images/` (Fahrzeugfoto, Logos, Hintergründe).
2. Selbst erzeugte Grafik (QML Shape/Canvas oder SVG), z. B. Lichtstreifen, Muster.
3. Fotos aus dem Netz nur mit freier Lizenz (z. B. Unsplash, Pexels) – Quelle in
   `app/assets/images/QUELLEN.md` eintragen.

Vorhandene Bilder des Nutzers (`app/assets/images/`) – zuerst diese verwenden:

| Datei | Verwendung |
|---|---|
| `Banner.png` | Ralliart-Logo in der Kopfzeile (schwarzer Hintergrund, passt auf `bg`) |
| `MitsubishiMotors.svg` | Logo in der Mitte der unteren Leiste |
| `Car.png` | Fahrzeugbild-Kachel |
| `StreetNight.png` | Hintergrund Telefon-Kachel |
| `MedienHintergrund.png` | Hintergrund Medien-Kachel (ohne Albumbild) |
| `SettingsBG.png` | Hintergrund Einstellungen-Kachel |
| `AndroidAuto.webp` | Android-Auto-Symbol |
| `Symbole/*.svg` | Icons (Home, Musik, Telefon, Einstellungen, Bluetooth, Lautstärke, Wetter) |

Technische Hinweise zu diesen Dateien:
- Das Pi-Image kann kein WebP lesen → `AndroidAuto.webp` als PNG-Kopie einbinden.
- Die Icons in `Symbole/` sind schwarz bzw. ohne Farbangabe gezeichnet → beim
  Einfärben als Maske behandeln (Form übernehmen, Farbe setzen), nicht per Textersetzung.
- Fehlt ein Icon, im selben Stil ergänzen (Linie, 2 px bei 32er-Raster).

Nie verwenden: verzerrte Bilder (immer `PreserveAspectCrop`, nie strecken),
sichtbar KI-generierte Bilder, fremde Markenlogos außer Ralliart/Mitsubishi/Android Auto.

## 7. Bewegung

Ruhig und kurz: 160 / 280 / 480 ms, `Easing.OutCubic`. Keine Daueranimationen, die
beim Fahren ablenken – erlaubt sind nur Statusanzeigen (Pegelbalken bei Musik,
pulsierender Verbindungspunkt).

## 8. Navigation (Darstellung wie Google Maps)

- Karte dunkel (OpenStreetMap, dunkles Kartenthema), Fahrzeugpfeil mittig unten.
- **Manöverkarte** oben links: Abbiegepfeil, Distanz groß (`500 m`), Straße darunter.
  Darunter bei Bedarf Spurempfehlung: Spurpfeile, empfohlene weiß, andere grau.
- **Ankunftskarte** unten links: Restzeit (`ok`-Grün), darunter Ankunftszeit · Restdistanz.
- Ansagen optional, an/aus direkt auf der Navigationsseite. Stimme: Piper
  `de_DE-kerstin-low` (die Ford-Stimme ist lizenziert und darf nicht verwendet werden).
  Ansagen kurz und im Navi-Stil: „In 200 Metern rechts abbiegen.“
- Ist Android Auto verbunden: Navigationskachel zeigt Android Auto statt der eigenen Karte.

## 9. Was nicht in die Oberfläche gehört

- Keine Fahrzeugdaten oder -steuerung (Drehzahl, Motortemperatur, OBD, Klima …).
- Keine technischen Interna (Protokollnamen, Pfade, Gerätenamen) außerhalb von
  Einstellungen → System.

## 10. Technik

- Ziel ist Qt 6.8 (Pi-Image). Nach QML-Änderungen `tools/check-qml.sh` laufen
  lassen bzw. `./build.sh app` – der Build prüft gegen Qt 6.8.
- Feste Größen auf 1024 × 600 auslegen; Farben und Zeiten nur über `Theme.qml`.
