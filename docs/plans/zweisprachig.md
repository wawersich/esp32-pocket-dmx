# Plan: Bedienseite auf Deutsch und Englisch

Stand: 2026-12-14.

## Was der Eigentümer festgelegt hat

- Die Bedienseite gibt es auf Deutsch und Englisch.
- Die Sprache lässt sich in der Seite einstellen. Voreinstellung: die Sprache des Browsers.

## Selbst festgelegt (vom Eigentümer am 2026-12-14 mit „ja“ bestätigt)

- **Umschalter in den Einstellungen** (Zahnrad): „Sprache“ mit „Automatisch“, „Deutsch“, „English“.
  Voreinstellung „Automatisch“. Die Namen der Sprachen stehen immer in ihrer eigenen Sprache, damit
  man auch in der falschen Sprache den Rückweg findet.
- **Automatisch:** Die erste Sprache in der Liste des Browsers (`navigator.languages`), die `de` oder
  `en` ist, gewinnt (`de-AT`, `de-CH` zählen als Deutsch). Ist keine von beiden dabei: Englisch.
- **Pro Handy gespeichert** (`localStorage`, Schlüssel `pdmx-lang`, Werte `auto`/`de`/`en`), nicht im
  Node. Wie alle anderen Seitenwerte gilt das je Adresse (pocket-dmx.local und 192.168.4.1 merken sich
  die Wahl getrennt); mit „Automatisch“ als Voreinstellung fällt das nicht auf.
- **Umschalten wirkt sofort**, ohne Neuladen und ohne die Verbindung zum Node zu trennen.
- **Szenennamen** bleiben, wie der Nutzer sie geschrieben hat. Nur die Beispielszenen der Demo werden
  übersetzt.
- **Zahlen:** Deutsch mit Komma (0,4 s, 43,5 °C), Englisch mit Punkt.
- `<html lang>` folgt der gewählten Sprache (Vorlesefunktion, Silbentrennung).

## Seite (`main/web/index.html`)

- Eine Tabelle `L = {de: {...}, en: {...}}` mit kurzen Schlüsseln und eine Funktion `t(key, ...args)`
  für Texte mit Platzhaltern (`{0}`, `{1}`).
- Feste Texte im HTML bekommen `data-i18n="key"` (Inhalt) bzw. `data-i18n-attr="aria-label:key;title:key"`
  (Attribute). `applyLang()` setzt alle beim Start und beim Umschalten; danach `renderAll()`, damit
  auch die Texte aus dem Skript (Meldungen, Infozeilen, Szenen-Hinweise, Farbfelder, Reiter) neu kommen.
- Umfang: alle festen Texte, etwa 50 Stellen im HTML und 140 im Skript: Knöpfe, Beschriftungen,
  `aria-label`/`title`, Platzhalter, Meldungen und Rückfragen, Rückgängig-Leiste, WLAN-Einrichtung,
  Verbindungsstatus, Info-Bereich, Selbsttest, Weiß-Abgleich, Namen der 20 Farbfelder und der Kanäle,
  Demo-Texte.
- Deutsch bleibt Wortlaut für Wortlaut wie heute.
- Englisch: kurze, übliche Begriffe (z. B. „Master“ für „Gesamt“, „Save as new scene“,
  „Overwrite scene“, „Rename scene“, „Undo“, „Use white LEDs for pale colours“).
- Längere englische Texte dürfen das Layout nicht sprengen: bei 320 und 390 px Breite prüfen.

### Ergebnisse des Plan-Reviews (2026-12-14), eingearbeitet

- `data-i18n` nur auf Elementen ohne Kind-Elemente; sonst den Text in ein eigenes `<span>` legen
  (betrifft u. a. den Haken „Weiß-LEDs …“ und den Papierkorb mit Symbol).
- Farbfelder und Kanalregler werden heute einmal beim Start gebaut; sie kommen in Funktionen, die
  `applyLang()` erneut aufruft.
- Texte, die das Skript einmal setzt und nie wieder (Meldungen unter WLAN, Selbsttest, Abgleich,
  Firmware; Netzliste; Verbindungsstatus; Knopf „Verbinden“ nach dem Versuch): Jedes solche Element
  merkt sich Schlüssel und Werte und wird beim Umschalten neu geschrieben. Text, der wörtlich vom Node
  kommt, bleibt, wie er ist.
- Rückgängig-Leiste: Schlüssel und Szenenname merken, Text erst beim Anzeigen bauen. Anführungszeichen
  je Sprache („…“ bzw. “…”).
- Auge an Passwortfeldern: Beschriftung aus dem Zustand (sichtbar/verborgen) ableiten.
- Demo-Szenen nur beim Start der Demo in der aktuellen Sprache anlegen, nicht beim Umschalten
  umbenennen (sonst verliert die geladene Szene ihren Rahmen). Demo-Netznamen und „Heimnetz“ entstehen
  in der Sprache des Augenblicks (beim Start der Demo bzw. beim Suchen) und werden beim Umschalten nicht
  umbenannt; die Prüfung auf deutsche Wörter nimmt Szenennamen aus.
- Seiteneigene Prüfungen (16 Szenen voll, Name vergeben) nutzen dieselben Texte wie die Kennungen des
  Nodes.
- Automatisch: `navigator.languages || [navigator.language]`, nur der erste Teil (`de` aus `de-AT`),
  klein geschrieben; bei „Automatisch“ auf das Ereignis `languagechange` reagieren.
- Interne Werte (Reiter-Kennungen, gespeicherte Werte) bleiben unverändert.
- Szenennamen bekommen kein eigenes `lang`; die Silbentrennung folgt der Seitensprache (in Kauf genommen).

## Meldungen vom Node

Heute schickt der Node fertige deutsche Sätze (`msg`). Neu:

- Jede Fehlermeldung bekommt eine **feste Kennung** `code` (Englisch, klein, mit Unterstrich) und
  `msg` wird **englisch** (für Logs und als Rückfall). Die Seite zeigt ihren eigenen Text zur Kennung;
  kennt sie die Kennung nicht, zeigt sie „Der Node hat abgelehnt: {msg}“ / „The node refused: {msg}“.
- Kennungen, die man bei normaler Bedienung sehen kann:
  - WebSocket: `scenes_full`, `scene_gone`, `name_taken`, `store_scene`, `store_config`.
  - `/api/wifi`: `bad_ssid`, `bad_pass`, `pass_length`, `store_wifi`.
  - `/api/ota`: `ota_later`. `/api/selftest`: `selftest_unavailable`.
- Alle übrigen Fehler entstehen nur bei kaputten Nachrichten (z. B. „Ungültige Farbe“). Sie bekommen die
  gemeinsame Kennung `invalid` und eine englische `msg`, die das Feld nennt. Die Seite zeigt
  „Ungültige Nachricht an den Node ({msg})“ bzw. englisch.
- **Selbsttest:** Der Node schickt zusätzlich `result`: `ok`, `bad` (Werte abweichend), `no_signal`,
  `gap` (zwei Pakete zu dicht), `not_run` (Test konnte nicht laufen). Die Zahlen (BREAK, MAB, Abstand,
  Pakete) schickt er schon heute einzeln; die Seite baut den Satz daraus selbst in ihrer Sprache.
- Umsetzung in C (nach Plan-Review vereinfacht): Die Parser geben weiter einen Satz zurück, jetzt
  englisch; ihre Fehler laufen alle unter `invalid`. Nur `pdmx_json_error(code, msg)` bekommt die
  Kennung dazu; die echten Kennungen setzt `app.c`. Logs und Nullprüfungen bleiben unverändert.
- Kennungen, die die Seite bei normaler Bedienung nie sieht (`bad_ssid`, `bad_pass`, `ota_later` –
  die Seite wertet beim Update nur den HTTP-Status aus), bleiben als Rückfall ohne eigenen Seitentext.
- Selbsttest `result` folgt genau der Reihenfolge im Node: `not_run` (Fehlername bleibt in `msg`),
  `no_signal` (kein BREAK gemessen), `gap` (Daten in Ordnung, aber zwei Pakete dichter als
  `min_gap_limit` µs, das der Node mitschickt), sonst `ok` oder `bad` (Zeiten oder Werte abweichend).
- Ältere Seite gegen neuen Node (offener Tab vor dem Update): Die Seite lädt sich nach einem Update
  ohnehin selbst neu. Bis dahin zeigt sie die englische `msg` – harmlos.

## Protokoll und Tests

- `docs/protocol.md`: `code` in Fehlermeldungen und HTTP-Antworten, `result` beim Selbsttest, Liste
  der Kennungen.
- PC-Tests: `pdmx_json_error` mit `code`; Parser-Fehlertexte englisch. (`app.c` läuft nicht auf
  dem PC, seine Kennungen prüft der Node-Test.)
- Node-Test: Fehlerfälle prüfen zusätzlich die erwartete Kennung (`scene_gone`, `name_taken`, `invalid`,
  `scenes_full` beim Speichern einer 17. Szene); Selbsttest liefert `result`; `/api/wifi` mit zu kurzem
  Passwort liefert `pass_length`.
- Seite (ohne Node, mit Testaufbau im Scratchpad):
  - Beide Tabellen haben dieselben Schlüssel, kein Text ist leer.
  - Platzhalter passen (gleiche `{n}` in beiden Sprachen).
  - Englisch eingestellt: kein sichtbarer Text, kein `aria-label`/`title`/Platzhalter enthält mehr
    deutsche Wörter (Prüfliste typischer Wörter und Umlaute), auch nicht in Einstellungen, Meldungen,
    Rückgängig-Leiste, Selbsttest, WLAN-Einrichtung.
  - Automatisch: `de-DE` → Deutsch, `en-US` → Englisch, `fr-FR` → Englisch, `[fr, de]` → Deutsch.
  - Umschalten zur Laufzeit: Seite bleibt verbunden, Auswahl (Spot, Reiter, geladene Szene) bleibt.
  - Bildschirmfotos bei 320 und 390 px in beiden Sprachen, Layout ansehen.
- Vorschau auf claude.ai aktualisieren.

## README

- Bildschirmfoto zweisprachig (Eigentümer, 2026-12-14): `docs/images/screenshot-de.png` in
  `README.de.md`, `docs/images/screenshot-en.png` in `README.md`. Gleicher Aufbau wie das heutige Bild
  (zwei Handy-Bildschirme, aus der Demo; das Skript blendet den Hinweis „Demo“ aus, indem es im
  Browser den Verbindungsstatus auf „verbunden“ setzt, die Seite selbst bekommt dafür nichts); das Skript dafür kommt nach
  `tools/`, damit sich die Bilder nach Änderungen der Seite neu erzeugen lassen.
- Funktionsliste in beiden READMEs um „Bedienseite auf Deutsch und Englisch“ ergänzen. Dabei die
  veralteten Stellen („Firmware noch nicht geschrieben“, „geplant für Version 1“, Farbsequenzen fehlen)
  aktualisieren.

## Nicht Teil dieses Plans

- Weitere Sprachen. Die Tabelle lässt sich später um weitere Sprachen ergänzen.
- Übersetzung des Logs auf der seriellen Konsole (bleibt englisch).
