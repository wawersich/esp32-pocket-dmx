# Plan: Firmware-Update über WLAN

Stand: 2026-12-14.

## Was der Eigentümer festgelegt hat

- Update über WLAN aus der Bedienseite (Einstellungen → „Firmware-Update“).
- **Kein Update-Passwort:** Jeder, der die Seite erreicht, darf ein Update machen (Eigentümer,
  2026-12-14). Das Passwortfeld entfällt.

## Folgen, festgehalten

- Die Seite erreicht, wer im Heimnetz ist, und wer im eigenen WLAN `Pocket-DMX` ist (Passwort
  `12345678`, steht in der README). Beide dürfen also Firmware aufspielen.
- Fremde Webseiten dürfen es nicht: Der Node nimmt das Update nur an, wenn der Host-Header der Node
  selbst ist, die Herkunft (`Origin`) dazu passt und die Datei als `application/octet-stream` kommt.
  Diese Art kann eine fremde Seite im Browser nicht ohne Rückfrage beim Node senden, und der Node
  erlaubt sie nicht (gleiches Prinzip wie die JSON-Pflicht der übrigen POSTs).
- **Lücke im heutigen Code (Plan-Review):** Die Host-Prüfung lässt jeden Namen `pocket-dmx.<beliebig>`
  durch (gedacht für Router-Namen wie `pocket-dmx.fritz.box`). Eine fremde Seite unter
  `pocket-dmx.boese.example` könnte ihren Namen per DNS auf den Node umbiegen (DNS-Rebinding) und
  Host- und Herkunftsprüfung bestehen – heute schon für Steuerung und WLAN-Daten, mit Update auch für
  Firmware. Neu: nur `pocket-dmx`, `pocket-dmx.local`, eigene IP, IP des eigenen WLANs, und
  `pocket-dmx.` mit einer festen Liste lokaler Router-Endungen (`lan`, `home`, `home.arpa`,
  `localdomain`, `internal`, `fritz.box`, `speedport.ip`; nicht `box`, das ist eine öffentliche
  Endung, Review 2026-12-14). Gilt für alle Anfragen.

## Selbst festgelegt

- **Nur Firmware dieses Projekts:** Der Node liest den Anfang der Datei und prüft vor dem Schreiben:
  Kennbyte einer ESP-Firmware (`0xE9`), Chip ESP32-S3, Projektname `esp32-pocket-dmx` in der
  Programmbeschreibung (`esp_app_desc_t`). Sonst Ablehnung, nichts wird geschrieben. Am Ende prüft
  `esp_ota_end` die Prüfsumme der ganzen Datei; erst dann wird umgeschaltet.
- **Größe:** `Content-Length` muss da sein und darf den Firmware-Bereich (3 MB) nicht übersteigen.
- **Nur ein Update gleichzeitig.** Der Webserver bearbeitet Anfragen nacheinander; ein zweites Update
  wartet also, bis das erste fertig ist. Nach einem erfolgreichen Update (Umschalten auf die neue
  Firmware) lehnt der Node bis zum Neustart jedes weitere ab (`ota_busy`), sonst würde es die eben
  geschriebene Firmware überschreiben. Läuft die eigene Firmware noch auf Probe (siehe unten),
  verweigert ESP-IDF ein Update; das wird ebenfalls `ota_busy` („bitte kurz warten“).
- **Abbruch:** Jeder Ausstieg (Verbindung weg, Zeitüberschreitung, Schreib- oder Prüffehler) ruft
  `esp_ota_abort` auf; sonst wäre jedes weitere Update bis zum Neustart blockiert. Zeitüberschreitung
  beim Empfang: höchstens 6 × 5 s am Stück, dann Abbruch.
- **Prüfung des Anfangs:** Die ersten 288 Byte (Kopf, erstes Segment, Programmbeschreibung) werden
  gesammelt, bevor geprüft wird – `httpd_req_recv` liefert auch kleinere Stücke. Puffer 4 KB auf dem
  Heap (der Webserver hat nur 8 KB Stack).
- **Ablehnung kommt an:** Lehnt der Node ab, liest er den Rest der Datei noch ein und verwirft ihn
  (höchstens Bereichsgröße), bevor er antwortet. Sonst setzt die Verbindung zurück und der Browser
  sieht nur „Verbindung abgebrochen“ (genau der heutige Fehler).
- **Größe:** Grenze ist die Größe des Ziel-Bereichs, nicht eine feste Zahl.
- **Schreiben** mit `esp_ota_begin(…, OTA_WITH_SEQUENTIAL_WRITES)`: gelöscht wird Stück für Stück
  beim Schreiben, nicht 3 MB am Stück vorab (sonst stockt alles für Sekunden).
- **Neustart:** Nach Erfolg antwortet der Node `{"ok":true}`, schreibt ausstehende Einstellungen
  (Licht, Szenen) wie beim normalen Neustart und startet nach etwa 1 s neu.
- **Sicherheitsnetz (Rückfall):** `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`. Eine neue Firmware startet
  „auf Probe“. Sie erklärt sich für gültig, wenn sie 30 s läuft und ein Handy die Seite verbunden hat
  (WebSocket mit erstem Zustand), sonst nach 60 s mit laufendem WLAN (Heimnetz oder eigenes) und
  Webserver. Die 30 s verhindern, dass ein schnell verbundenes Handy eine Firmware bestätigt, die kurz
  nach dem Start abstürzt.
  Jeder Neustart während der Probezeit führt zur alten Firmware zurück: Absturz, Strom weg,
  „Neu starten“. Hängt die neue Firmware ohne Absturz, hilft also Aus- und Einschalten. (Der
  Watchdog startet den Chip hier nicht neu; das bleibt so.)
  Der Startlader muss **einmal per USB** neu aufgespielt werden: `idf.py flash`, nicht `app-flash`.
  Nach USB-Flash ist der Speicher für die Bootwahl leer; dann gilt die Firmware ohne Probe. Als gültig
  markiert wird nur, wenn sie wirklich auf Probe läuft (sonst meldet ESP-IDF einen Fehler).
  Anti-Rollback (Versionssperre) bleibt aus.
- **Versionsanzeige:** Heute steht immer „0.1.0“. Neu: „0.1.0-<Git-Kurzstand>“ (beim Konfigurieren
  ermittelt, kann bei Änderungen ohne Commit veralten) und dazu eine **Build-Kennung**: die ersten
  8 Zeichen der Prüfsumme der Firmware (`esp_app_get_elf_sha256`), bei jedem Bauen neu. Die Seite zeigt
  beides; an der Build-Kennung erkennt sie nach dem Neustart, ob die neue Firmware läuft oder der Node
  zur alten zurückgefallen ist (dann Meldung „Die neue Firmware ist nicht gestartet, die alte läuft
  wieder.“).
- **DMX während des Updates:** Die Ausgabe läuft weiter. Beim Schreiben in den Flash stehen Teile des
  Chips kurz still; einzelne Pakete können sich verspäten (verlängerte Pause, zulässig bis 1 s). Die
  Lampe hält ihre Werte. Gemessen über das serielle Log (größter Paketabstand während des Uploads),
  nicht über den Webserver – der ist während des Uploads belegt. Dazu an der Lampe ansehen.
- **Andere Handys während des Uploads:** Der Webserver ist einige Sekunden belegt; andere Handys
  bekommen solange keine Antworten und zeigen nach 12 s ohne Nachricht kurz „Getrennt“. Das hochladende
  Handy unterdrückt diese Anzeige während des Uploads.

## Seite

- Bereich „Firmware-Update“: Dateiauswahl, „Hochladen“, Fortschrittsbalken, darunter die laufende
  Version. Kein Passwortfeld mehr.
- Vorab-Prüfung in der Seite (schnelle Rückmeldung, ersetzt nicht die Prüfung im Node): Datei endet auf
  `.bin`, beginnt mit `0xE9`, Chip-Kennung ESP32-S3 (Byte 12–13 = 9), Projektname `esp32-pocket-dmx`
  (ab Byte 80), höchstens 3 MB.
- Die Seite setzt `Content-Type: application/octet-stream` selbst (Browser melden `.bin` teils anders).
- Meldungen (beide Sprachen): lädt hoch (mit %), „Update erfolgreich. Der Node startet neu …“, nach dem
  Wiederverbinden „Jetzt läuft Version {0}.“; Fehler nach Kennung: `bad_image` („Das ist keine
  Firmware für diesen Node.“), `too_big`, `ota_busy` („Es läuft schon ein Update.“), `ota_failed`
  (Schreiben fehlgeschlagen, alte Firmware läuft weiter), Verbindung abgebrochen.
- Die Seite lädt sich nach dem Neustart schon heute selbst neu, wenn der Node eine neue Seite ausliefert.
  Damit die Meldung „Jetzt läuft Version …“ das Neuladen übersteht, merkt sich die Seite in
  `sessionStorage`, dass ein Update lief und welche Version vorher lief.
- Demo: simuliert wie bisher.

## Protokoll

- `POST /api/ota`, Body = die `.bin`-Datei, `Content-Type: application/octet-stream`, `Content-Length`.
- Antworten: 200 `{"ok":true}`; 400 `bad_image`; 411 ohne Länge; 413 `too_big`; 409 `ota_busy`;
  415 falscher Content-Type; 500 `ota_failed`; 403 fremder Host. Immer mit `code` und englischer `msg`.
- Header `X-Update-Password` entfällt.
- `info.version` trägt die neue Versionsanzeige.

## Tests

- PC-Test: Prüfung des Dateianfangs (Kennbyte, Chip, Projektname) als Funktion in `pdmx_core`.
- Node-Test (kündigt sich an, ändert das Licht nicht, startet den Node aber neu):
  - Feste Testdaten (kein Zufall, der mit `0xE9` beginnen könnte) → 400 `bad_image`, die Antwort
    kommt an, Node läuft weiter, Build-Kennung unverändert.
  - Eigene Datei mit anderem Projektnamen, Prüfsumme und Hash neu berechnet (kleines Skript) →
    400 `bad_image`, Ablehnung vor dem Schreiben.
  - Ein Byte mitten in der Datei verändert → 400/500, alte Firmware läuft weiter.
  - Upload mittendrin abgebrochen, danach ein gutes Update → klappt (Abbruch blockiert nichts).
  - Falscher Content-Type → 415; fremder Host (`pocket-dmx.boese.example`) → 403; zu großes
    `Content-Length` → 413.
  - Echtes Update mit der gerade gebauten Datei → 200, Neustart, neue Build-Kennung, Licht und Szenen
    unverändert; ein zweites Update direkt danach → abgelehnt.
- Einmalig von Hand: Rückfall mit einer Testfirmware, die 3 s nach dem Start absichtlich abstürzt
  (eigener Bau mit Schalter, z. B. `-DPDMX_TEST_CRASH=1` in einem eigenen Build-Ordner). Zwei Fälle:
  erstes Update direkt nach USB-Flash, und nach einem erfolgreichen Update. Der Node muss jeweils mit
  der alten Firmware wiederkommen (serielles Log).
- Seite: `tools/page_test.py` um die neuen Meldungen in beiden Sprachen ergänzen.

## Dokumente

- `docs/protocol.md`, README (Abschnitt „Update über WLAN“: Datei `build/esp32-pocket-dmx.bin`
  in den Einstellungen hochladen; Stand-Zeile anpassen), beide Sprachen.

## Nicht Teil dieses Plans

- Update der Bedienseite allein (sie steckt in der Firmware).
- Automatische Suche nach neuen Versionen im Internet.
