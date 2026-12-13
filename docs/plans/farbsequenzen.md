# Plan: Farbsequenzen pro Spot

Stand: 2026-12-13. Bedienung vom Eigentümer anhand der Demo bestätigt:
https://claude.ai/artifact/NNY6MwWJR647baYZmWHaEc (Kopie der Bedienseite, nur Demo-Modus).

## Was der Eigentümer festgelegt hat

- Jeder der 4 Spots hat entweder eine Farbe oder eine Sequenz aus Farben, jeder Spot für sich.
  Anzahl der Farben beliebig (etwa 1–5, kein hartes Limit für den Bediener).
- Jeder Spot hat eigene Werte für:
  - **Zeit pro Farbe**: 0,2 s bis 1 min.
  - **Überblenden**: Anteil dieser Zeit für den Übergang. 0 % = harter Wechsel, 100 % = nur
    Überblenden, 50 % = halbe Zeit überblenden, halbe Zeit Farbe halten.
- Ein Knopf Abspielen/Stopp neben „Alle Spots gleich“. Gestoppt zeigt jeder Spot die gewählte
  Farbe (die, die gerade eingestellt wird).
- Farben als Punkte unter dem Spot-Titel, „+“ hängt eine Kopie der gewählten Farbe dahinter an,
  Ziehen ordnet um, beim Ziehen wird „+“ zum Papierkorb.
- Szenen speichern die Sequenzen. Kacheln mit mindestens einer Sequenz zeigen ein Film-Symbol vor
  dem Namen; die Mini-Lampe zeigt einen Spot mit Sequenz als geteilten Punkt mit allen Farben.
- Play/Stopp-Symbol groß (in der Demo umgesetzt).

## Selbst festgelegt

- **Die Sequenz läuft im Node**, nicht im Handy: Sie läuft ohne Handy weiter und nach einem
  Neustart wieder an. Die Seite zeigt sie in der Vorschau mit derselben Rechnung.
- **Obergrenze 8 Farben pro Spot** (technisch; die Seite blendet „+“ bei 8 aus). Begründung: die
  Rückgängig-Nachricht nach Überschreiben/Löschen muss in eine WebSocket-Nachricht passen (siehe
  Protokoll), und mehr als 5 hat der Eigentümer nicht genannt.
- **Eine gemeinsame Uhr** für alle Spots, Start beim Laden einer Szene, beim Abspielen und beim
  Einschalten. Spots mit gleicher Zeit laufen im Gleichtakt.
- Helligkeit pro Spot, Gesamt, Strobe und Blackout wirken wie heute auf die laufende Farbe.
- **Blackout hält die Uhr nicht an** (die Sequenz läuft dunkel weiter). Einfacher, kein Fall,
  der auffällt.
- Abspielen/Stopp wird mit dem letzten Zustand gespeichert, nicht in der Szene. Laden einer Szene
  startet immer das Abspielen.
- Weiß-Umrechnung („Weiß-LEDs für blasse Farben nutzen“) bleibt in der Seite: Jede Farbe einer
  Sequenz wird beim Einstellen umgerechnet und als RGBW gespeichert. Beim Überblenden mischt der
  Node die RGBW-Werte linear.

## Datenmodell (pdmx_core)

```c
#define PDMX_SEQ_MAX 8
typedef struct {
    uint8_t n;                    /* 1..PDMX_SEQ_MAX colours */
    uint8_t c[PDMX_SEQ_MAX][4];   /* RGBW; unused entries are zero (memcmp, pack) */
    uint16_t t_ms;                /* time per colour: 200..60000 ms */
    uint8_t fade;                 /* 0..100 % */
} pdmx_seq_t;
```

- `pdmx_light_t`: `seq[4]`, `cur[4]` (gewählte Farbe je Spot), `play`. Das Feld `spots` entfällt
  im Zustand und in der Szene; „die Farbe eines Spots“ ist immer `c[cur]` (Zustand) bzw. `c[0]`
  (Szene). So gibt es die Farbe nur einmal.
- `cur` wird gekürzt, wenn `n` schrumpft; Laden einer Szene setzt `cur` auf 0.
- Alte Nachrichten bleiben gültig: `set` mit `rgbw` ändert `c[cur]` des Spots (bei `"all"`
  bei jedem Spot dessen gewählte Farbe). `rgbw` und `seq` in derselben Nachricht: Fehler.
- Zeit in ms als ganze Zahl; die Seite übernimmt den Wert des Nodes (keine Rundungsdifferenzen
  zwischen Vorschau und Lampe).

## Ausgabe (app.c)

- **Eine Renderfunktion mit Uhr**: `pdmx_render_universe(l, addr, now_us, u)`. Alle Wege, die
  heute `output_locked` aufrufen (Regler, Laden, Config), und der Takt nutzen sie. Sonst blitzt
  bei jeder Reglerbewegung die gewählte Farbe statt der laufenden auf.
- `pdmx_seq_colour(q, pos_ms, out)` in Ganzzahlen: `F = t*f/100`, `r = pos % t`; `r >= F` → Farbe
  k, sonst `(a*(F-r) + b*r + F/2) / F` (uint32, max ≈ 15 Mio.). Bei f = 0 wird nie geteilt.
- **Fester 20-ms-Takt** (nicht umschalten). Zustands-Rundsendung weiter höchstens alle 50 ms,
  Info und fps nach `esp_timer`-Zeit statt Taktzählern. Der Takt rendert nur die Ausgabe und ruft
  nie `light_changed_locked` auf (sonst Zustandsnachrichten alle 20 ms und nie gespeicherter Zustand,
  weil die 3-s-Entprellung ständig neu startet).
- `pdmx_dmx_set_universe` nur, wenn sich das Universum geändert hat (memcmp). Während des
  Selbsttests hält die Ausgabe der Sequenz an, damit die Datenprüfung aussagekräftig bleibt.
- Uhr: `esp_timer_get_time()` als int64; `t0` wird beim Laden, Abspielen und Start gesetzt.
- **Sperre kurz halten**: Unter `s_mx` nur noch kopieren. NVS-Schreiben (Szenen, Einstellungen)
  und der Aufbau großer JSON-Nachrichten laufen außerhalb. Kurze Hänger durch Flash-Löschen
  (Cache aus) bleiben möglich und werden in der Doku vermerkt.

## Protokoll (Erweiterungen, alte Nachrichten bleiben gültig)

- Farben in Sequenzen kompakt als Hex-Text `"RRGGBBWW"` (halbiert die Größe, viertelt die Zahl
  der JSON-Knoten). Eine Sequenz: `{"c":["ff000000","ffa00000"],"t":400,"f":0}`.
- `set`: `"seq"` (ganze Sequenz für `spot` 0–3 oder `"all"`; gedrosselt ≈ 20/s), `"cur"`
  (gewählte Farbe), `"play"`.
- `state` (Licht): `"seq":[4 Sequenzen]`, `"cur":[4 Zahlen]`, `"play"`, `"pos_ms"`. `spots` bleibt
  als abgeleitetes Feld (= gewählte Farben) für die bestehende Seite und Tests.
- `info`: zusätzlich `"pos_ms"` alle 5 s, damit die Vorschau der Seite nicht wegdriftet.
- `scene` `save` mit Werten (Rückgängig): `"seq"` statt `"spots"`; fehlt `seq`, bekommt jeder Spot
  eine Farbe aus `spots` (alte Form).
- Szenenliste: jede Szene mit `"seq"`; alte Szenen erscheinen als Sequenzen mit einer Farbe.
- **Grenzen**:
  - Eingehend: `WS_MAX_LEN` von 1024 auf 2048 Byte (Rückgängig mit 8 Farben und langem Namen
    braucht bis ≈ 950 Byte in der alten Form).
  - Ausgehend: Szenenliste im schlimmsten Fall (16 × 4 × 8 Farben) mit Hex-Text ≈ 7 KB. Der
    TCP-Sendepuffer (`CONFIG_LWIP_TCP_SND_BUF_DEFAULT`) geht von 5760 auf 16384, sonst kann ein
    langsames Handy einen abgeschnittenen Frame bekommen.
  - Die Szenenliste wird Szene für Szene in einen Puffer gedruckt (pro Szene ein kleiner cJSON-Baum,
    danach gelöscht), aus einer Kopie außerhalb der Sperre. Fehlgeschlagene Allokationen führen zu
    einem Fehler statt zu einer still verkürzten Liste.
  - Nach einer abgelehnten Nachricht geht die Liste nur noch bei Szenen-Nachrichten mit.
- Verschachtelungstiefe: Szenenliste 6–7 Ebenen, Eingang 5, Grenze 16 – passt.

## Speicher (pdmx_store) und Umstellung alter Daten

- Letzter Zustand: Blob-Version 2 (Sequenzen, `cur`, `play`), ≈ 160 Byte. Version 1 wird beim Lesen
  umgewandelt (jeder Spot: 1 Farbe, 2000 ms, 50 %, `play` an). Die Laufposition wird nie gespeichert.
- Szenen: Blob-Version 2 mit variabler Länge (nur belegte Farben), höchstens ≈ 250 Byte. Version 1
  wird beim Lesen umgewandelt und beim nächsten Speichern dieser Szene als Version 2 geschrieben.
- NVS-Platz: 16 × 250 B ≈ 4 KB von 64 KB.

## Bedienseite

- Aus der Demo übernehmen: Farbpunkte, Ziehen/Papierkorb (gemeinsamer Ziehen-Code mit den
  Kacheln), Regler, Abspielen/Stopp, Vorschau-Animation (nur Farbwerte der vorhandenen Spot-
  Elemente ändern), Film-Symbol, geteilte Punkte in der Mini-Lampe.
- Die Seite rechnet die Vorschau selbst mit derselben Formel; `pos_ms` aus Zustand und Info hält
  sie im Takt mit der Lampe.
- Der Echo-Schutz der Seite (eigene Änderung nicht vom Echo des Nodes überschreiben lassen)
  bekommt `seq` und `cur` dazu, sonst springen Punkte und Regler beim Ziehen zurück.
- „+“ verschwindet bei 8 Farben.
- Rückgängig (Überschreiben/Löschen) nimmt die Sequenzen mit.

## Tests

- PC:
  - Sequenz-Farbe zu festen Zeitpunkten (0 %: harter Wechsel; 50 %: bei 1/4 halb, ab 1/2 rein;
    100 %: hält nie), Ausgabe mit Gesamt-Änderung mitten im Lauf.
  - Parser: `seq`, `cur`, `play`, Grenzen (0 und 9 Farben, Zeit und Überblenden außerhalb, Hex
    ungültig), `seq` mit Spot „all“, `rgbw` + `seq` zusammen, Speichern mit Werten ohne `seq`.
  - `cur` wird gekürzt, wenn die Farbanzahl schrumpft.
  - Alte Blobs (Version 1) als feste Bytefolgen für Zustand und Szene → Umwandlung; Pack/Unpack v2.
  - Größte Szenenliste und größte Rückgängig-Nachricht gegen die Grenzen.
- Node (`tools/node_test.py`): Sequenz setzen und zurücklesen, Szene mit Sequenz speichern/laden,
  Neustart behält Sequenz und `play`, DMX-Werte ändern sich bei laufender Sequenz, Rückgängig-
  Nachricht in Maximalgröße, 16 volle Szenen kommen vollständig an (freier Speicher in der Info),
  Selbsttest bei laufender Sequenz, alle bisherigen Tests bleiben grün.
- Seite: Klickabläufe der Demo am PC mit Schein-Node (Prüfaufbau aus dem letzten Review).
- An der Lampe (Eigentümer): Wirkung der Übergänge, ob 20 ms weich genug sind.

## Zeit ändern während des Laufs (Eigentümer, 2026-12-13)

- Eine neue Zeit wirkt sofort, nicht erst nach Ablauf der alten: „Wenn die Farbe mit einer Minute
  läuft, möchte ich nicht eine Minute warten, bis ich einen neuen Wert sehe.“
- Umsetzung: Jeder Spot hat einen eigenen Startpunkt. Beim Ändern der Zeit bleibt die laufende Farbe
  und ihr Fortschritt in Prozent erhalten (z. B. halb übergeblendet), der Rest läuft mit der neuen
  Zeit. Von 1 min auf 1 s gestellt, kommt die nächste Farbe also nach höchstens 1 s.
- Folge: Spots mit gleicher Zeit wechseln danach nicht mehr zwingend genau zusammen. Laden einer
  Szene und Abspielen setzen alle Startpunkte wieder gleich.

## Start einer Sequenz (Eigentümer, 2026-12-13)

- Beim Laden einer Szene, bei „Abspielen“ und beim Einschalten beginnt jede Sequenz mit der ersten
  Farbe in voller Stärke. Technisch beginnt die Uhr direkt hinter dem Einblenden der ersten Farbe.

## Reihenfolge

1. pdmx_core: Datenmodell, Rechnung, Parser, JSON, Blobs + PC-Tests.
2. pdmx_store/app.c: Speichern, Umwandlung, Takt, Uhr.
3. Bedienseite aus der Demo übernehmen, Protokoll-Doku.
4. Flashen, Node-Test, Review durch Agenten, Eigentümer probiert an der Lampe.
