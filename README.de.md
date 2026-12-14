# esp32-pocket-dmx

<p align="center"><img src="docs/images/screenshot-de.png" alt="Bedienseite am Handy: Spot mit Farbsequenz und Szenen" width="640"></p>

ESP32-S3-Firmware für einen WLAN-DMX512-Node: eine RGBW-LED-Bar mit 4 Spots per
Smartphone-Browser steuern. Gebaut mit ESP-IDF.

[English version](README.md)

> **Stand: in Benutzung, wird weiterentwickelt.**

## Funktionen

- Webseite fürs Smartphone, direkt vom Node ausgeliefert – keine App nötig; auf Deutsch oder Englisch
  (richtet sich nach dem Browser, in den Einstellungen umstellbar)
- Jeder der 4 Spots einzeln in Rot, Grün, Blau und Weiß mit eigener Helligkeit, oder alle Spots gleich
- Farbsequenzen pro Spot: mehrere Farben mit eigener Zeit pro Farbe und Überblenden
- Gesamthelligkeit, Strobe und Blackout
- Szenen speichern, abrufen, umbenennen und sortieren (Kacheln ziehen); 15 Sekunden rückgängig machbar
- Weißabgleich pro Spot: Rot, Grün und Blau werden auf den Farbton der weißen LEDs des Spots abgestimmt (Weiß und blasse Farben; reine Farben bleiben)
- Stellt nach dem Einschalten den letzten Zustand wieder her
- Wählt sich ins Heimnetz ein; ohne Heimnetz öffnet er ein eigenes WLAN „Pocket-DMX“ (auch für unterwegs)
- Durchgehende, normgerechte DMX512-Ausgabe (ANSI E1.11)
- Firmware-Update über WLAN aus der Seite, mit automatischer Rückkehr zur bisherigen Firmware

## Hardware

### DMX-Node

[ESP32 WLAN DMX Node von Ulrich Radig](https://www.ulrichradig.de/home/index.php/esp32/esp32-wlan-dmx-node):
ein Seeed XIAO ESP32S3 auf einer Trägerplatine mit RS485-Transceiver und 3-poliger
XLR-Buchse. Dieses Projekt ersetzt die Original-Firmware; die Hardware bleibt unverändert.

| Signal                    | GPIO | XIAO-Pin |
|---------------------------|------|----------|
| DMX TX                    | 4    | D3       |
| DMX RX (ungenutzt)        | 5    | D4       |
| RS485-Richtung (DE/RE)    | 6    | D5       |
| Status-LED (XIAO, active low) | 21 | –      |

XLR: Pin 1 = GND, Pin 2 = DMX−, Pin 3 = DMX+.

### Lampe

Fun Generation LED Pot System Bar RGBW (4 Spots, 48 × 1 W RGBW-LEDs).
Die Bar hat keinen 16-Kanal-Modus. Dieses Projekt nutzt den **18-Kanal-Modus**, den
einzigen, in dem alle vier Spots einzeln steuerbar sind:

| Kanal | Funktion                        |
|-------|---------------------------------|
| 1     | Master-Dimmer                   |
| 2–5   | Spot 1: Rot, Grün, Blau, Weiß   |
| 6–9   | Spot 2: Rot, Grün, Blau, Weiß   |
| 10–13 | Spot 3: Rot, Grün, Blau, Weiß   |
| 14–17 | Spot 4: Rot, Grün, Blau, Weiß   |
| 18    | Strobe (0 = aus)                |

**Einstellung an der Lampe:** *Mode* drücken, bis das Display `d.001` zeigt
(DMX-Adresse 1), dann *Setup* drücken und mit *Up*/*Down* `18ch` wählen. Den Node mit einem normalen
3-poligen DMX-Kabel an *DMX In* der Bar anschließen. Hört der Punkt im Display auf zu
blinken, kommt ein gültiges DMX-Signal an.

## Bauen und Flashen

Benötigt [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/get-started/index.html) v6.1.1.

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyACM0 flash
```

Klappt das Flashen nicht, die BOOT-Taste am XIAO gedrückt halten und dabei das USB-Kabel einstecken.
Das erste Flashen muss per USB mit `idf.py flash` passieren (es schreibt auch den Startlader).

## Update über WLAN

Einstellungen (Zahnrad) → „Firmware-Update“: `build/esp32-pocket-dmx.bin` wählen und „Hochladen“ tippen.
Der Node prüft die Datei, schreibt sie neben die laufende Firmware und startet neu. Szenen und
Einstellungen bleiben erhalten. Startet die neue Firmware nicht richtig, kehrt der Node von selbst zur
bisherigen zurück. Ein Update-Passwort gibt es nicht: Wer die Seite öffnen kann, kann auch updaten.

## Erster Start

1. Das Smartphone mit dem WLAN `Pocket-DMX` verbinden, Passwort `12345678`.
2. Auf der sich öffnenden Seite Name und Passwort des Heim-WLANs eingeben.
3. Das Smartphone wieder ins Heim-WLAN holen und `http://pocket-dmx.local` öffnen.

## Ohne Heimnetz (unterwegs)

Findet der Node beim Einschalten sein Heimnetz nicht, öffnet er nach etwa
15 Sekunden sein eigenes WLAN `Pocket-DMX` (Passwort `12345678`). Damit
verbinden und `http://pocket-dmx.local` oder `http://192.168.4.1` öffnen. Auf dem
iPhone erscheint ein Anmeldefenster: „Ohne Internet fortfahren“ wählen. Taucht das
Heimnetz wieder auf, wechselt der Node von selbst dorthin.

## Original-Firmware wiederherstellen

Die Firmware von Ulrich Radig lässt sich jederzeit mit seinem
[Browser-Flasher](https://www.ulrichradig.de/home/uploads/File/WLAN_ART_NET/ESP_WEB_PROG/index.html)
wieder aufspielen (Chrome oder Edge).

## Quellen

- [Anleitung DMX-Node (PDF)](https://www.ulrichradig.de/home/uploads/File/WLAN_ART_NET/ESP_WEB_PROG/Radig_DMX_Node_2.21_Anleitung.pdf)
- [Handbuch der Lampe (Englisch, PDF)](https://images.static-thomann.de/pics/atg/atgdata/document/manual/381853_c_381853_v3_en_online.pdf)
- [Handbuch der Lampe (Deutsch, PDF)](https://images5.static-thomann.de/pics/atg/atgdata/document/manual/381853_c_381853_r1_de_online.pdf)

## Hinweis

Dies ist ein unabhängiges Hobbyprojekt. Es steht in keiner Verbindung zu Ulrich Radig,
Thomann oder Fun Generation. Produktnamen gehören ihren jeweiligen Inhabern.

## Lizenz

MIT, siehe [LICENSE](LICENSE).
