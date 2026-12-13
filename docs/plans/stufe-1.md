# Plan Stufe 1: Lampe per Handy steuern

Stand: 2026-12-13, Fassung 2 (nach Plan-Review durch Agenten, alle 15 Befunde
übernommen). Grundlage: `CLAUDE.md` und die Bedienseite `main/web/index.html`.

## Ziel

Der echte Node lässt sich per Handy bedienen, auch ohne Lampe:
WLAN einrichten, Bedienseite vom Node, Werte gehen als DMX raus (per Selbsttest
nachgewiesen), Szenen und letzter Zustand überleben einen Neustart.

Nicht in Stufe 1: Update über WLAN (nur die Speicheraufteilung dafür), Logs über WLAN,
Effekte, Art-Net/sACN. Neu in Stufe 1 (aus Stufe 2 vorgezogen): Temperaturanzeige, weil
die Seite sie ohnehin zeigt und der Sensor im Chip steckt.

## Fertig, wenn

1. Erster Start: WLAN `Pocket-DMX-Setup` (offen) erscheint, Captive Portal öffnet die
   Seite, Heimnetz aus der Liste wählen, Passwort eingeben, Node verbindet sich.
2. `http://pocket-dmx.local` zeigt die Bedienseite mit „Verbunden“; jede Bedienung
   ändert die Kanalanzeige sofort. Die Anzeige zeigt die Werte, die der Node
   tatsächlich in seinen Sendepuffer geschrieben hat (vom Node zurückgemeldet).
3. Zwei Handys gleichzeitig: beide sehen jede Änderung, auch wenn eines nur zuschaut.
4. Stromlos machen und wieder einschalten: letzter Zustand ist zurück, Strobe = 0; die
   Seite verbindet sich von selbst neu (kein Demo-Modus).
5. Heimnetz weg: nach ca. 60 s erscheint zusätzlich das Einrichtungs-WLAN; Steuern
   darüber geht flüssig; kommt das Heimnetz zurück, verbindet sich der Node wieder.
6. DMX-Selbsttest auf dem Node besteht: Startcode, alle Slot-Werte, BREAK >= 92 µs,
   MAB >= 12 µs (echt gemessen), Frame-Abstand wie eingestellt.
7. Tests auf dem PC grün; eigene Komponenten bauen ohne Warnungen (fremde Komponenten
   aus dem Component-Manager ausgenommen).

## Projektaufbau

```
CMakeLists.txt, sdkconfig.defaults, partitions.csv
main/                 app_main: Start, Verdrahtung der Komponenten
main/web/index.html   Bedienseite (beim Bauen gzip-komprimiert eingebettet:
                      eigener CMake-Schritt + target_add_binary_data(... BINARY DEPENDS ...),
                      ausgeliefert mit Content-Encoding: gzip)
components/
  pdmx_core/          reines C ohne ESP-Abhängigkeiten (außer cJSON) -> auf dem PC testbar
                      Lichtzustand, Berechnung der DMX-Werte, Nachrichten (JSON)
  pdmx_dmx/           DMX-Sender (UART) + Selbsttest
  pdmx_store/         NVS: Einstellungen, letzter Zustand (entprellt), Szenen
  pdmx_net/           WLAN (Heimnetz + Einrichtungs-WLAN), DNS fürs Captive Portal, mDNS
  pdmx_web/           HTTP-Server, Bedienseite, WebSocket, /api/*
  pdmx_led/           Status-LED GPIO21
test/host/            Tests auf dem PC (CMake + Unity aus ESP-IDF + cJSON, Host-GCC)
tools/serial_log.py   serielle Ausgabe mit Zeitlimit mitschneiden (DTR/RTS vor dem
                      Öffnen auf False, sonst Reset in den Bootloader)
docs/protocol.md      Nachrichtenformat (englisch, wird committet)
```

Externe Komponenten über den Component-Manager (`main/idf_component.yml`,
`dependencies.lock` wird committet): `espressif/mdns`, `espressif/cjson` (beide nicht
mehr in IDF 6.1.1 enthalten, geprüft). DNS-Server: eigener kleiner UDP-Server nach dem
Muster des IDF-Beispiels `captive_portal`, gebunden an die AP-Adresse.

## Speicheraufteilung (8 MB)

| Name     | Typ           | Offset   | Größe   |
|----------|---------------|----------|---------|
| nvs      | data/nvs      | 0x9000   | 64 KB   |
| otadata  | data/ota      | 0x19000  | 8 KB    |
| phy_init | data/phy      | 0x1B000  | 4 KB    |
| ota_0    | app/ota_0     | 0x20000  | 3 MB    |
| ota_1    | app/ota_1     | 0x320000 | 3 MB    |
| coredump | data/coredump | 0x620000 | 128 KB  |
| (frei)   |               | 0x640000 | ~1,75 MB|

Kein `factory`-Bereich: Erstflash per USB schreibt `ota_0` und leeres otadata (bootet).

## sdkconfig.defaults (Auszug)

`IDF_TARGET=esp32s3`, `ESPTOOLPY_FLASHSIZE_8MB`, `PARTITION_TABLE_CUSTOM` +
`partitions.csv`, `ESP_CONSOLE_USB_SERIAL_JTAG` (primäre Konsole), `FREERTOS_HZ=1000`,
`HTTPD_WS_SUPPORT=y`, `LWIP_MAX_SOCKETS=16`, `ESP_COREDUMP_ENABLE_TO_FLASH` (ELF),
`UART_ISR_IN_IRAM=y` (NVS-Schreiben hält sonst UART-Interrupts an),
`ESP_DEFAULT_CPU_FREQ_MHZ_160`, Task-Watchdog an. Zur Laufzeit:
`esp_wifi_set_storage(WIFI_STORAGE_RAM)` (Zugangsdaten nur in unserem NVS-Bereich).

## Lichtzustand und DMX-Werte (`pdmx_core`)

- Zustand: `master`, `blackout`, `strobe`, `spots[4][4]` (R,G,B,W), `dims[4]`.
- Konfiguration: `dmx_addr` (1..495), `frame_mode` (kurz | 512), `frame_interval_ms`
  (geklemmt auf mindestens die Dauer eines Frames: 512 Slots ≈ 22,7 ms).
- Berechnung der 18 Werte ab `dmx_addr`:
  - Kanal 1 = blackout ? 0 : master
  - Kanäle 2-17 = blackout ? 0 : (farbe × dim + 127) / 255 (gleich `Math.round` der Seite)
  - Kanal 18 = blackout ? 0 : strobe
- Strobe wird nie wiederhergestellt (Start immer 0). Szene laden hebt Blackout auf.
- Eine Stelle „Ausgabe-Pipeline“: Zustand -> (später: Effekte) -> 512-Slot-Puffer.

## Nachrichtenformat (WebSocket `/ws`, JSON) – vor Schritt 2 in `docs/protocol.md` festschreiben

Server -> Client
- `{"type":"state", master, blackout, strobe, spots, dims, dmx:[18]}` bei Verbindung und
  nach jeder Änderung an alle Clients, gebündelt (max. 20/s). `dmx` = aus dem Sendepuffer
  zurückgelesene Werte (Kanalanzeige nutzt diese, wenn verbunden).
- Szenen nur bei Verbindung und nach Szenen-Aktionen: `{"type":"state", scenes:[{name,
  master, spots, dims}]}` (die Seite übernimmt Felder per `Object.assign`).
- `{"type":"info","info":{version, ip, rssi, temp, uptime, fps, ssid, addr, mode,
  frame, interval}}` bei Verbindung, alle 5 s und sofort nach `config`. `mode`:
  `sta` | `ap` | `apsta`.
- `{"type":"error","msg":"…"}` z. B. bei 17. Szene, ungültigem Namen.

Client -> Server
- `{"type":"set", master|blackout|strobe}`
- `{"type":"set", spot:0..3|"all", rgbw:[4]}`, `{"type":"set", spot:0..3|"all", dim}`
- `{"type":"scene", op:"save"|"load"|"delete", name}` (max. 16 Szenen; Name 1-24
  Unicode-Zeichen, max. 96 Byte UTF-8; ungültiges UTF-8 wird abgelehnt, nicht gekürzt)
- `{"type":"config", addr?, frame?:"short"|"full", interval?}`
- Ungültige Nachrichten: verworfen, Werte geklemmt, `error` an den Absender.

HTTP
- `GET /` (gzip), `GET /api/wifi/scan` -> `[{ssid,rssi}]` (nacktes Array, aus Cache),
  `POST /api/wifi {ssid,pass}`, `POST /api/reboot`, `POST /api/selftest` -> JSON-Ergebnis,
  `/api/ota` -> 501 in Stufe 1.
- Captive Portal: unbekannte Pfade -> 302 auf `http://192.168.4.1/` **nur**, wenn der
  Host-Header nicht der Node selbst ist (nicht `pocket-dmx.local`, nicht eigene IPs);
  sonst 404.

## Änderungen an der Bedienseite

- **Fehler beheben:** Wiederverbinden darf nie in den Demo-Modus fallen. Demo nur, wenn
  die Seite nicht per `http:` geladen ist; sonst „Getrennt“ anzeigen und alle 2 s neu
  versuchen.
- Kanalanzeige nutzt `dmx` vom Node, wenn verbunden.
- Temperatur nur anzeigen, wenn geliefert.
- `mode = apsta`: „Heimnetz nicht erreichbar – Einrichtungs-WLAN zusätzlich aktiv“.
- DMX-Einstellungen: Paketlänge (kurz / volle 512 Kanäle) und Rate; Knopf „Selbsttest“
  mit Ergebnis.
- Fehlermeldungen (`error`) kurz einblenden.
- Im Einrichtungs-WLAN die WLAN-Einstellungen direkt öffnen.

## DMX-Sender (`pdmx_dmx`)

- UART1, TX = GPIO4, RX nicht belegt; GPIO6 (DE/RE) fest HIGH; 250 kbit/s, 8N2.
  `rx_buffer_size` > 128 (Pflicht im Treiber), `tx_buffer_size` = 0 (blockierend).
- Eigener Task, Kern 1, hohe Priorität, Takt über `vTaskDelayUntil`.
- Ablauf je Frame, BREAK zuerst (deterministisch, Primärweg):
  1. `uart_wait_tx_done` (letztes Stoppbit raus)
  2. `uart_set_line_inverse(TXD)` -> `esp_rom_delay_us(176)` -> zurück
  3. `esp_rom_delay_us(16)` als MAB
  4. `uart_write_bytes` Startcode + Slots
  Verzögerungen durch Interrupts verlängern BREAK/MAB nur, das bleibt normgerecht.
  Kosten: ca. 0,2 ms Warteschleife pro Frame (2 % von Kern 1 bei 100 Hz).
- Frame-Länge: kurz = Startcode + (dmx_addr + 17) Slots; Rückfall „voll“ = 512 Slots.
  Standard-Intervall 10 ms (100 Hz), Mindestabstand Break-zu-Break 1,2 ms eingehalten.
- Doppelpuffer: Logik schreibt, Task kopiert unter kurzem Spinlock zu Frame-Beginn.
  Rücklese-Funktion für die 18 Werte (für `state.dmx`).
- Selbsttest (beim Start und auf Anfrage):
  - Daten: UART2 RX über GPIO-Matrix an GPIO4 (`uart_set_pin(UART_NUM_2, …, 4, …)`),
    250 kbit/s 8N2; Frames über `UART_BREAK`-Ereignis/RX-Timeout trennen, eine evtl.
    angehängte 0x00 tolerieren; Startcode und Slots mit dem Sendepuffer vergleichen.
  - Zeiten: RMT-Empfang an GPIO4 (1 MHz, Filter ~1 µs, Leerlaufschwelle ~2 ms) misst
    BREAK (Low) und MAB (High danach) aus den ersten Symbolen eines Frames sowie den
    Frame-Abstand; 48 Symbole je Block reichen dafür.
  - Ergebnis im Log, per `/api/selftest` und auf der Seite; Fehlschlag = LED-Muster.

## WLAN (`pdmx_net`)

- Immer APSTA, solange das Einrichtungs-WLAN gebraucht wird (Suchen nach Netzen geht nur
  mit STA). Beim Start des AP einmal nach Netzen suchen und das Ergebnis zwischenspeichern;
  „Suchen“ auf der Seite löst eine kurze neue Suche aus.
- Ohne Zugangsdaten: AP `Pocket-DMX-Setup`, offen, 192.168.4.1, DNS beantwortet jede
  Anfrage mit 192.168.4.1.
- Mit Zugangsdaten: STA; Hostname und mDNS `pocket-dmx`, Dienst `_http._tcp`. Kanal des
  Heimnetzes merken und bei Wiederverbindung vorgeben (kein Durchsuchen aller Kanäle).
- Kein Erfolg in 60 s oder Verbindung 60 s weg: zusätzlich AP auf demselben Kanal;
  STA-Versuche dann nur alle 45 s (sonst stört das Suchen den AP). STA verbunden ->
  AP nach 30 s Gnadenfrist aus.
- `POST /api/wifi` speichert im NVS und verbindet neu (ohne Neustart).
- Stromsparen: `WIFI_PS_NONE` (Modem-Sleep würde Befehle bis zu 0,3 s verzögern); gegen
  Wärme stattdessen CPU 160 MHz.

## HTTP-Server (`pdmx_web`)

- `max_open_sockets` = 12, `lru_purge_enable` = true (Captive Portal öffnet viele
  Verbindungen), `max_uri_handlers` >= 12, `keep_alive_enable`, `send_wait_timeout` 1 s
  (ein schlafendes Handy darf das Senden an andere nicht aufhalten).
- WebSocket-Clients merken; Senden per `httpd_ws_send_frame_async` über
  `httpd_queue_work`. Wird ein zuhörendes Handy trotzdem verdrängt, verbindet die Seite
  von selbst neu (siehe Änderungen an der Bedienseite).

## Speichern (`pdmx_store`)

- Namespace `cfg`: wifi_ssid, wifi_pass, wifi_chan, dmx_addr, frame_mode, frame_interval.
- Namespace `state`: letzter Zustand als Blob mit Versionsnummer; geschrieben 3 s nach
  der letzten Änderung.
- Namespace `scenes`: Schlüssel `s00`..`s15` (NVS-Schlüssel max. 15 Zeichen), Name im Blob.
- Laden mit Versionsprüfung; unbekannte/defekte Daten -> Standardwerte, kein Absturz.

## Status-LED (GPIO21, active-low)

| Muster | Bedeutung |
|---|---|
| schnell blinkend | Einrichtungs-WLAN aktiv, kein Heimnetz |
| langsam blinkend | verbindet mit Heimnetz |
| an | mit Heimnetz verbunden |
| zweimal kurz, Pause | DMX-Selbsttest fehlgeschlagen |

## Temperatur

Interner Sensor des ESP32-S3 (`esp_driver_tsens`), alle 5 s im `info`.

## Robustheit und Fehlersuche

- Core-Dump in die Flash-Partition, Auswertung mit `idf.py coredump-info`.
- Task-Watchdog an; DMX-Task blockiert nie länger als ein Frame.
- Start-Log nennt Version, Reset-Grund und Ergebnis des Selbsttests.

## Tests

- PC (`test/host`): Kanalberechnung (Blackout, Dims, Startadresse, Grenzen, Rundung wie
  die Seite), Nachrichten parsen/erzeugen (gültig, ungültig, Grenzwerte, UTF-8-Namen,
  `spot:"all"` mit `dim`), Szenen-Verwaltung (16 max., Überschreiben, Löschen, Fehler),
  Zustand speichern/laden (Version, defekte Daten), Intervall-Klemmung.
- Node: DMX-Selbsttest; „Fertig, wenn“ 1-5 manuell mit dem Handy des Eigentümers.
- Bedienseite: Syntaxprüfung, Darstellung in 360/390 px (headless Chromium),
  Wiederverbinden-Verhalten.

## Reihenfolge

1. Gerüst: CMake, `sdkconfig.defaults`, Partitionstabelle, `idf_component.yml`, leeres
   `app_main`, erster Build (holt cJSON/mDNS).
2. `docs/protocol.md` festschreiben; `pdmx_core` + PC-Tests.
3. `pdmx_dmx` + Selbsttest; auf den Node flashen, Selbsttest prüfen.
4. `pdmx_store`.
5. `pdmx_net` (APSTA + Captive Portal, dann STA, mDNS, Rückfall).
6. `pdmx_web` + Änderungen an der Bedienseite.
7. `pdmx_led`, Temperatur, Feinschliff, Review, Test mit dem Eigentümer.

## Risiken

- Lampe verträgt kurze Frames oder 100 Hz nicht -> erst beim Lampentest sichtbar;
  Rückfall 512 Slots / langsamere Rate per Einstellung.
- Captive Portal je nach Handy unterschiedlich -> Notweg: `http://192.168.4.1` aufrufen.
- `espressif/mdns` / `espressif/cjson` brauchen beim ersten Bauen Internet.
- `WIFI_PS_NONE` erhöht den Stromverbrauch etwas (Wärme); Temperatur beobachten.
