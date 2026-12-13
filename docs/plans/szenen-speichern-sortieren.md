# Plan: Szenen speichern und sortieren

Stand: 2026-12-13. Ersetzt das verworfene Konzept `szenen-bearbeiten.md` für diesen Schritt.
Umfang nur: geänderte Szene speichern, Reihenfolge ändern, Löschen ohne Fehlgriff.
Nicht in diesem Schritt: Umbenennen, Szenen-IDs, aktive Szene in der Firmware.

## Bedienung (alles im Kachelraster, 3 Spalten)

Vom Eigentümer am 2026-12-13 Schritt für Schritt festgelegt:

- Kachel antippen lädt die Szene. Genau eine Kachel ist umrandet: die geladene Szene
  (zuletzt auf diesem Handy geladen oder gespeichert). Der Rahmen bleibt, wenn das Licht danach
  geändert wird.
- Zwei Knöpfe unter den Kacheln:
  - **Als neue Szene speichern**: Name eingeben; ein vorhandener Name wird abgelehnt.
  - **Szene überschreiben**: schreibt das aktuelle Licht in die geladene Szene. Ohne geladene
    Szene ist der Knopf ausgegraut.
- Kein Modus-Knopf. Kacheln lassen sich immer ziehen: mit der Maus sofort, mit dem Finger nach
  kurzem Gedrückthalten (350 ms; ein schneller Wisch scrollt die Seite). Die anderen Kacheln
  machen Platz, beim Loslassen wird die Reihenfolge gespeichert.
- Beim Ziehen liegt über den beiden Knöpfen ein Papierkorb. Kachel dort ablegen löscht sie.
- Nach Löschen, Überschreiben und Anlegen: 15 s lang eine Leiste **Rückgängig** am unteren
  Bildschirmrand. Eine gelöschte Szene kommt an ihren alten Platz zurück.
- Abgelehnt: Pfeile zum Verschieben, eigene Bearbeiten-Liste, ein Knopf „Bearbeiten“/„Anordnen“,
  ein einzelner Knopf „Speichern“.
- Offen: Umbenennen.

## Protokoll (Erweiterung, abwärtskompatibel)

- `{"type":"scene","op":"save","name":N}`: wie bisher (aktuelles Licht).
- `{"type":"scene","op":"save","name":N,"master":M,"spots":[[r,g,b,w]×4],"dims":[d×4]}`:
  speichert die mitgegebenen Werte statt des aktuellen Lichts (für Rückgängig). Alle drei Felder
  zusammen oder keines; sonst Fehler.
- `{"type":"scene","op":"move","name":N,"to":K}`: verschiebt die Szene an Position K
  (0-basiert, wird auf 0..Anzahl-1 begrenzt). Unbekannter Name: Fehler. Danach geht die
  Szenenliste an alle Handys.
- Rückgängig nach Löschen = `save` mit Werten (landet hinten) + `move` an den alten Platz.

## Firmware

- `pdmx_core`: Parser für `move`/`to` und optionale Werte bei `save`; `pdmx_scene_move()`
  nummeriert die Reihenfolge-Zähler (`seq`) aller Szenen neu und meldet, welche Plätze sich
  geändert haben. Speicherformat bleibt (seq steckt schon im Blob) – keine Migration.
- `pdmx_store`: geänderte Plätze schreiben (mehrere Schlüssel).
- `app.c`: neue Aktion verarbeiten, Liste an alle senden.

## Tests und Doku

- PC-Tests: move (vor, zurück, Grenzen, gleicher Platz, unbekannter Name), save mit Werten,
  Parser-Fehlerfälle.
- `tools/node_test.py`: Speichern mit Werten, move, Reihenfolge nach Neustart erhalten.
- `docs/protocol.md`, Simulation in der Bedienseite (Demo-Modus) mit gleicher Logik.

## Selbst festgelegt

- Rückgängig 15 s, nur für die letzte Aktion; Löschen ohne Rückfrage.
- Die geladene Szene merkt sich nur die Seite (ein Bediener), nicht der Node.
- Der Papierkorb liegt über den Knöpfen statt am Bildschirmrand: so springt nichts, und das
  Mitscrollen am unteren Rand beim Ziehen bleibt möglich.
