# Plan: Weißabgleich von RGB gegen die weißen LEDs

Stand: 2026-12-14.

## Ausgangslage

Der Haken „Weiß-LEDs für blasse Farben nutzen“ ersetzt den blassen Anteil einer Farbe durch die
weißen LEDs. An der Lampe sind die weißen LEDs aber viel dunkler als Rot, Grün und Blau zusammen;
der Ersatz kostet viel Helligkeit und passt nicht (Eigentümer, 2026-12-14).

## Was der Eigentümer festgelegt hat

- **Der Haken entfällt.** Die Seite verhält sich immer wie heute bei ausgeschaltetem Haken: Farben
  kommen aus Rot, Grün und Blau, die weißen LEDs stellt man mit dem eigenen Regler „Weiß“ dazu.
- **Der Abgleich-Dialog bleibt, wie er ist** (Rot, Grün, Blau, Helligkeit, „Vergleich an der Lampe
  zeigen“, „Speichern“). Man stellt die RGB-Mischung ein, die wie die weißen LEDs aussieht.
  Der Helligkeitsregler gleicht nur die Helligkeit für den Vergleich an.
- **Gespeichert wird auch die Helligkeit** (zum späteren Nachjustieren); auf die Korrektur wirkt sie
  nicht. Genutzt wird nur das Mischverhältnis.
- **Korrigiert wird RGB, sodass ein korrektes Weiß entsteht** – nur der Weißanteil einer Farbe, mit
  gleitendem Übergang: reines Weiß voll korrigiert, reine Farben gar nicht, dazwischen anteilig.

## Rechnung

- Gespeichert werden **Mischverhältnis und Helligkeit getrennt** (Plan-Review): `config.white` =
  Mischung auf volle Stärke hochgerechnet (größter Wert 255), `config.white_level` = Helligkeit aus dem
  Dialog. Sonst verfälscht eine dunkel eingestellte Mischung durch Rundung das Verhältnis (bei
  Helligkeit 10 würde aus 169/198/131 nur 9/10/7). Der Node rechnet ein ankommendes `white` immer auf
  größten Wert 255 hoch; ältere Seiten ohne `white_level` funktionieren also weiter. Der heute
  gespeicherte Wert 169/198/131 wird beim ersten Laden zu 218/255/169 mit Helligkeit 198.
- Verhältnis `k = white / 255` (z. B. 0,854 / 1 / 0,662). Ist `white` 0/0/0 (sollte nicht vorkommen),
  wird nicht korrigiert; „Speichern“ ist bei Helligkeit 0 gesperrt.
- Farbe `(r, g, b)`: Weißanteil `m = min(r, g, b)`, Buntanteil `(r−m, g−m, b−m)`.
  Ausgabe = Buntanteil + `m · k` (je Kanal gerundet).
  - Weiß 255/255/255 → 218/255/169. Rot 255/0/0 → unverändert. Hellrosa 255/180/180 → Weißanteil 180
    korrigiert: 255−180 + 154 = 229, 180, 119.
  - Rundung je Kanal: `(m · white_i + 127) / 255` (ganzzahlig), in der Seite `Math.round(m · white_i / 255)`,
    gleiche Ergebnisse. Feste Beispiele in PC-Test und Seitentest identisch.
  - Folgen, dem Eigentümer zu sagen: Volles RGB-Weiß verliert dadurch etwa 20 % Helligkeit
    (218/255/169). Ist ein Kanal der kleinste, kann sein Erhöhen einen anderen Ausgabekanal leicht
    senken (z. B. Cyan 0/255/255, Rot auf 100 → Blau 221) – Folge der Formel, stetig.
  - Stetig: Bei steigendem Weißanteil wächst die Korrektur gleichmäßig mit (der gewünschte gleitende
    Übergang), es gibt keine Sprünge.
- Der weiße Kanal (W) bleibt unverändert. `w = 255/255/255` (Grundeinstellung) ändert nichts.

- **Pro Spot ein eigener Abgleich** (Eigentümer, 2026-12-14, Nachtrag): Jeder der vier Spots hat seine
  eigene Mischung und Helligkeit. Beim Vergleich zeigt der gewählte Spot die RGB-Mischung, die anderen
  drei die weißen LEDs.

## Selbst festgelegt

- **Pro Spot:** Im Dialog wählt man den Spot (Knöpfe 1–4); Regler und Vergleich gelten für diesen Spot.
  Änderungen an mehreren Spots bleiben bis „Speichern“ erhalten, „Speichern“ speichert alle geänderten.
  Der bisherige gemeinsame Abgleich gilt nach dem Update für alle vier Spots. Protokoll:
  `config` mit `spot` (ohne `spot`: alle Spots), `info.white` = 4 Mischungen, `info.white_level` = 4 Werte,
  `cal` mit `spot`.

- **Im Node, direkt vor der Ausgabe** (`pdmx_compute_channels` und `pdmx_render_universe` bekommen den
  Abgleich als Parameter; nach Sequenz und vor Spot-Helligkeit). Ein neuer Abgleich wirkt sofort
  (der Node gibt nach jeder Einstellung neu aus).
  Gilt damit für alles: Einzelfarben, Szenen, Farbsequenzen (auch während des Überblendens).
  Gespeicherte Farben bleiben unverändert; ein neuer Abgleich wirkt sofort überall.
- **Die Seite rechnet dieselbe Formel**, damit „Gesendet: Rot … Weiß …“ die Werte zeigt, die wirklich an
  die Lampe gehen. Die Lampenvorschau zeigt weiter die gewünschte Farbe.
- **Vergleich an der Lampe macht der Node selbst** (Plan-Review): neue Nachricht
  `{"type":"cal","show":[r,g,b]}`. Solange sie gilt, gibt der Node statt des Lichts aus: Gesamt 255,
  Spot 1+2 nur weiße LEDs voll, Spot 3+4 die Mischung **unkorrigiert**, Strobe 0. Das eingestellte
  Licht bleibt unverändert (nichts wird gespeichert, keine Sequenz angehalten). Ende mit
  `{"type":"cal","show":null}` oder automatisch, wenn 15 s keine `cal`-Nachricht kam – die Seite
  wiederholt sie alle 5 s, solange der Vergleich an ist. Damit endet ein Vergleich auch, wenn das Handy
  weg ist, die Seite geschlossen wird oder der Strom ausfällt. Die heutige Rückgabe des Lichts in der
  Seite (`calKeep`, `calRestore`, `sessionStorage` `pdmx-cal`) entfällt.
- **Zurücksetzen:** Knopf „Zurücksetzen“ im Dialog stellt die Regler auf 255/255/255 (keine Korrektur);
  wirksam erst mit „Speichern“, wie jede Änderung im Dialog. (Zusatz von mir, dem Eigentümer nennen.)
- **Dein heutiger Abgleich 169/198/131 bleibt** und wirkt ab dem Update als Korrektur.
- **Texte:** Der Erklärtext im Dialog wird neu (beide Sprachen): die weißen LEDs haben einen eigenen
  Farbton; die Mischung einstellen, die genauso aussieht; die Helligkeit nur zum Vergleichen; danach
  stimmt der Node Rot, Grün und Blau so ab, dass Weiß und blasse Farben diesen Weißton bekommen.
- **Haken weg:** Regler „Farbe“ (Stärke von Rot/Grün/Blau) und „Weiß“ immer sichtbar auf den Reitern
  Kreis, Fläche, Leisten (heute nur ohne Haken). Alles, was am Haken hängt, wird entfernt (Element,
  Texte, Umrechnung in die weißen LEDs, `pdmx-auto`). Farbfelder und Weißton-Reiter setzen ihre Farben
  wie bisher (auch mit W-Anteil); früher gespeicherte Farben behalten ihren W-Anteil.
- **Demo:** Die Kanalanzeige in den Einstellungen rechnet in der Demo dieselbe Korrektur und den
  Vergleich nach.

## Tests

- PC: Korrekturformel (Weiß, reine Farben, Pastell, Grundeinstellung = keine Änderung, Rundung,
  Grenzen 0/255, Abgleich 0/0/0 = keine Korrektur), Ausgabe mit Sequenz und Spot-Helligkeit,
  Vergleichsausgabe, Hochrechnen von `white` auf 255 und Übernahme alter Werte, `cal`-Nachricht lesen.
- Seite: gleiche Formel wie der Node (feste Beispiele), Haken weg, Regler sichtbar, Texte in beiden Sprachen.
- Node-Test: setzt zu Beginn den Abgleich auf 255/255/255 und stellt am Ende (auch bei Fehlern) den alten
  wieder her, damit die bestehenden Prüfungen gelten. Neu: Abgleich gesetzt → DMX-Werte korrigiert;
  `cal` an → Vergleichswerte, Licht unverändert; endet nach 15 s ohne Wiederholung und mit `show:null`.
- An der Lampe (Eigentümer): Weiß aus RGB gegen die weißen LEDs, Pastellfarben, reine Farben.

## Dokumente

- `docs/protocol.md` (`cal`, Bedeutung von `config.white` und `white_level`; „nur für die Seite“ stimmt nicht mehr), README (Funktion „Weißabgleich“), beide Sprachen.
