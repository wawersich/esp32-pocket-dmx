# Konzept: Szenen bearbeiten

Stand: 2026-12-13. Nur Konzept, noch nichts umgesetzt.

> **Verworfen (2026-12-13):** Der Eigentümer hat die Umsetzung als eigene Bearbeiten-Liste
> abgelehnt: Die normale Ansicht zeigt Kacheln zu dritt, die Bearbeitung soll im selben
> Kachelraster stattfinden. Teile (Rückgängig statt Rückfrage, Speichern bei geänderter Szene)
> können in den neuen Entwurf einfließen.

Schreibweise: Texte, die so auf dem Bildschirm stehen, sind **fett** gesetzt, ohne
Anführungszeichen drumherum. Szenennamen stehen in „…“, zum Beispiel
**„Party“ gelöscht.** Knöpfe sind als Knopf **Speichern** bezeichnet.

## 1. Warum das heutige Bearbeiten scheitert

Heute gibt es unter den Szenen zwei Knöpfe: **Szene speichern** und **Bearbeiten**.
**Bearbeiten** schaltet aber nur einen Löschmodus ein. In diesem Modus löscht ein
Tipp auf eine Szene sie sofort, ohne Rückfrage und ohne Rückgängig.

Das geht aus drei Gründen schief:

- **Das Wort weckt eine andere Erwartung.** Bearbeiten heißt für die meisten: Ich
  ändere etwas an der Szene, also Farben oder Namen. Niemand erwartet, dass der
  nächste Tipp etwas zerstört.
- **Ein Tipp bedeutet plötzlich etwas anderes.** Sonst lädt ein Tipp die Szene. Im
  Modus löscht derselbe Tipp. Der Hinweis dafür ist klein (rötlicher Rand, kleines ×,
  eine graue Zeile). Wer gerade auf die Lampe schaut, sieht ihn nicht.
- **Kein Weg zurück.** Ein Fehlgriff ist endgültig.

Dazu kommt: Farben einer Szene ändern geht heute nur über einen Umweg. Man lädt die
Szene, ändert das Licht und speichert unter genau demselben Namen neu. Das errät
niemand.

### Welche Vorstellung Nutzer mitbringen

- **Handy-Startbildschirm und Fotoalben:** Antippen öffnet. Ordnen und Löschen ist
  ein eigener, deutlich sichtbarer Zustand. Auf dem iPhone wackeln dann alle Symbole.
- **Listen in iOS und Android (Erinnerungen, Wiedergabelisten, Mail):** Rechts oben
  steht **Bearbeiten**. Danach erscheint eine andere Ansicht mit Löschknopf und
  Verschiebemöglichkeit an jeder Zeile. Löschen braucht dort immer einen eigenen
  Knopf, nie einen Tipp auf den Eintrag selbst.
- **Dokumente (Notizen, Textverarbeitung):** Man öffnet etwas, ändert es, und die App
  zeigt „geändert“. Gespeichert wird erst auf Wunsch. Wer nicht speichert, verliert
  nur die Änderung, nicht das Original.
- **Licht-Apps wie Hue:** Eine Szene ist ein Knopf, der Licht herstellt. Wer eine
  Szene ändern will, sucht sie und erwartet dort Bearbeiten oder Speichern.

Daraus folgt: Antippen lädt, immer. Verwalten (umbenennen, ordnen, löschen) gehört in
eine eigene Ansicht mit eigenen, beschrifteten Knöpfen. Farben ändern folgt dem
Dokument-Muster.

### Eine Besonderheit dieses Geräts

Das Licht ist **gemeinsam**. Jede Reglerbewegung geht sofort an die Lampe und an alle
verbundenen Handys. Es gibt also keinen privaten Entwurf, an dem ein Handy still
arbeiten könnte. Was man ändert, ist immer das echte Licht. Das entscheidet die
wichtigste Frage weiter unten: Ein eigener Bearbeiten-Zustand für Farben wäre nur
Schein. Ehrlicher und einfacher ist: Die Lampe zeigt eine Szene, man ändert das
Licht, und die Seite sagt „geändert – speichern?“.

## 2. Drei Ansätze

### A: Wackel-Modus wie auf dem Startbildschirm

Langes Drücken auf eine Szene oder ein Tipp auf **Bearbeiten** lässt alle Kacheln
wackeln. Jede bekommt ein ×. Kacheln lassen sich ziehen. Ein Tipp auf den Namen
benennt um. **Fertig** beendet den Modus.

- Vorteil: Jeder iPhone-Nutzer kennt es. Alles passiert dort, wo die Szenen sind.
- Nachteil: Es ist im Kern der heutige Fehler. Ein Tipp auf die Kachel macht
  plötzlich etwas anderes. Ziehen in einem Raster mit drei Spalten ist im Browser
  auf dem iPhone fummelig und anfällig. Langes Drücken findet man nicht von selbst,
  und mit VoiceOver geht es nicht. Farben ändern löst der Ansatz gar nicht.

### B: Menü an jeder Kachel

Jede Kachel bekommt einen kleinen Knopf **⋯**. Er öffnet ein Menü: Umbenennen, Mit
aktuellem Licht überschreiben, Nach vorne, Nach hinten, Löschen.

- Vorteil: Kein Modus. Jede Aktion ist beschriftet.
- Nachteil: Bei drei Kacheln pro Reihe sind die Kacheln etwa 100 Pixel breit. Ein
  zweiter Knopf mit 44 Pixeln in der Ecke führt zu Fehlgriffen zwischen Laden und
  Menü. Das Raster wird unruhig. „Mit aktuellem Licht überschreiben“ ist abstrakt.
  Verschieben über ein Menü braucht pro Schritt zwei Tipps.

### C: Szene wie ein Dokument, Verwalten in einer eigenen Liste (Empfehlung)

Drei Teile mit klarer Aufgabe:

1. **Antippen lädt.** Immer, ohne Ausnahme.
2. **Oben in der festen Leiste steht die geladene Szene.** Sobald man das Licht
   ändert, steht dort „geändert“ und ein Knopf **Speichern**. So ändert man Farben.
3. **Bearbeiten öffnet eine eigene Liste** über dem Bildschirm, wie in
   iOS-Erinnerungen: Name antippen zum Umbenennen, Pfeile zum Verschieben,
   Papierkorb zum Löschen. Löschen lässt sich rückgängig machen.

- Vorteil: Kein Tipp ändert je seine Bedeutung. Die Liste ist eine andere Ansicht mit
  Überschrift, man kann sie nicht mit dem Hauptbildschirm verwechseln. Farben ändern
  geht mit den Reglern, die man schon kennt. Der Knopf zum Speichern bleibt sichtbar,
  während man an den Farben dreht. Alles funktioniert mit VoiceOver.
- Nachteil: Die feste Leiste oben wird eine Zeile höher. Der Node muss sich merken,
  welche Szene geladen ist. Rückgängig braucht zusätzliche Nachrichten an den Node.

### Entscheidung: C

C ist der einzige Ansatz, der alle fünf Wünsche abdeckt, ohne dass ein Tipp je
seine Bedeutung wechselt. Er passt zum gemeinsamen Licht: Man arbeitet am echten
Licht und entscheidet dann, ob es in die Szene soll. Er nutzt zwei Muster, die
jeder Handy-Nutzer kennt: die Bearbeiten-Liste und „geändert / Speichern“.

## 3. Das empfohlene Konzept im Detail

### Grundregeln

- Ein Tipp auf eine Szenen-Kachel lädt die Szene. Das gilt immer.
- Nichts wird ohne einen beschrifteten Knopf überschrieben oder gelöscht.
- Überschreiben und Löschen lassen sich rückgängig machen. Ebenso das Laden, wenn
  dabei ein Licht verloren ginge, das in keiner Szene gespeichert ist.
- Umbenennen und Verschieben brauchen kein Rückgängig: Man tippt den alten Namen
  wieder ein oder tippt den anderen Pfeil.
- Es gibt höchstens eine aktive Szene: die zuletzt geladene oder gespeicherte. Sie
  gilt für das Licht, nicht für ein Handy. Alle Handys zeigen also dieselbe.

### Hauptbildschirm

**Abschnitt Szenen:**

- Überschrift **Szenen** links, rechts daneben der Knopf **Bearbeiten** (wie in
  iOS-Listen).
- Das Raster mit drei Kacheln pro Reihe bleibt, wie es ist.
- Die aktive Szene hat einen hellen Rahmen. Ist das Licht seitdem geändert, ist der
  Rahmen gestrichelt.
- Darunter, über die ganze Breite: Knopf **Als neue Szene speichern**.
- Ohne Szenen steht statt des Rasters: **Noch keine Szenen. Stell ein Licht ein und
  tippe auf „Als neue Szene speichern“.**

**Szenen-Zeile in der festen Leiste oben:**

Sie steht direkt unter **Alle Spots** und **Blackout** und ist immer da. Sie ist eine
Zeile hoch (44 Pixel) und ändert nie ihre Höhe. Sonst würde der Inhalt darunter
springen, etwa wenn ein anderes Handy die Szene löscht, während man gerade einen
Regler zieht.

| Zustand                          | Links                       | Rechts              |
|----------------------------------|-----------------------------|---------------------|
| Keine Szene aktiv                | **Eigenes Licht** (grau)    | –                   |
| Szene geladen, Licht unverändert | **Szene „Party“**           | –                   |
| Licht seitdem geändert           | **„Party“ · geändert**      | Knopf **Speichern** |

- Preis: Die feste Leiste ist heute etwa 170 Pixel hoch und wird etwa 50 Pixel höher.
  Auf einem kleinen iPhone bleibt darunter weniger Platz für die Regler (siehe
  offene Frage 3).
- Geändert heißt: Gesamt, eine Spot-Farbe oder eine Spot-Helligkeit weicht von der
  gespeicherten Szene ab. Blackout und Strobe zählen nicht, denn sie werden in
  Szenen nicht gespeichert. Stellt man den alten Wert wieder her, verschwindet
  „geändert“ von selbst.
- Ein Tipp auf den Namen öffnet die Liste **Szenen bearbeiten**, mit dieser Szene
  hervorgehoben. So findet man Umbenennen und Löschen auch von oben.
- Lange Namen werden mit „…“ gekürzt. Der Knopf bleibt immer ganz sichtbar.
- Der Knopf **Speichern** steht rechts außen in seiner eigenen Zeile, nicht direkt
  neben **Blackout**.

### Aufgabe: Szene laden

1. Kachel antippen.
2. Die Lampe zeigt die Szene. Ein Blackout endet. Strobe bleibt, wie er ist (wie
   heute).
3. Oben steht **Szene „Chill“**. Die Kachel hat den hellen Rahmen.

Schutz vor Verlust: War das bisherige Licht in **keiner** Szene gespeichert (also
eigenes Licht oder eine geänderte Szene), erscheint unten die Meldung
**„Chill“ geladen.** mit dem Knopf **Rückgängig**. Rückgängig stellt das vorherige
Licht wieder her, auch einen Blackout, und oben wieder **„Party“ · geändert**. Wer
nur zwischen gespeicherten Szenen wechselt, sieht diese Meldung nie. Das Laden bleibt
also ein Tipp, ohne Rückfrage.

### Aufgabe: Neue Szene speichern

1. Licht einstellen.
2. Knopf **Als neue Szene speichern** tippen.
3. Ein Blatt fährt von unten hoch:
   - Titel **Neue Szene**, rechts oben Knopf **Abbrechen**.
   - Satz: **Speichert das Licht, das die Lampe gerade zeigt.**
   - Feld **Name**, vorausgefüllt mit **Szene 4** (die nächste freie Nummer), Text
     markiert. Man kann sofort tippen oder den Vorschlag behalten.
   - Knopf **Speichern**.
4. Die neue Szene steht am Ende des Rasters und ist ab jetzt die aktive Szene.

Sonderfälle im Blatt:

- **Name gibt es schon:** Unter dem Feld steht **„Party“ gibt es schon.** Der Knopf
  **Speichern** ist ausgegraut. Daneben erscheint Knopf **Ersetzen**. Er
  überschreibt „Party“ mit dem aktuellen Licht; Name und Platz bleiben, „Party“ wird
  aktive Szene. Danach kommt die Meldung **„Party“ ersetzt.** mit **Rückgängig**.
  Rückgängig holt die alten Werte von „Party“ zurück und macht wieder die Szene aktiv,
  die vorher aktiv war. So bleibt der bekannte Weg „unter gleichem Namen speichern“
  erhalten, aber nie mehr aus Versehen.
- **Leerer Name:** Knopf **Speichern** ist ausgegraut.
- **16 Szenen vorhanden:** Das Blatt öffnet trotzdem und sagt: **Alle 16 Plätze sind
  belegt. Gib den Namen einer Szene ein, um sie zu ersetzen, oder lösche eine unter
  „Bearbeiten“.**

Groß- und Kleinschreibung zählen beim Vergleich der Namen nicht: „party“ gilt als
derselbe Name wie „Party“.

### Aufgabe: Farben einer Szene ändern

1. Szene antippen. Oben steht **Szene „Party“**.
2. Mit den gewohnten Reglern Farben, Helligkeit oder Gesamt ändern. Oben wechselt
   die Zeile zu **„Party“ · geändert** und zeigt Knopf **Speichern**.
3. **Speichern** tippen. Die Szene hat jetzt das neue Licht. Unten erscheint
   **„Party“ gespeichert.** mit **Rückgängig**.

Was, wenn man nicht speichern will?

- Einfach weitermachen. Die Szene bleibt unverändert. Oben steht weiter „geändert“
  als Erinnerung.
- Zurück zur gespeicherten Fassung: die Kachel „Party“ noch einmal antippen. Das ist
  Laden, also nichts Neues zu lernen. Weil das geänderte Licht in keiner Szene
  steckt, gibt es dabei Rückgängig.

Was, wenn man zwischendurch eine andere Szene lädt? Dann ist diese die aktive Szene.
Die Änderungen an „Party“ sind nicht gespeichert. Die Meldung **„Chill“ geladen.**
mit **Rückgängig** holt sie zurück.

Was, wenn man aus einem ganz anderen Licht eine bestehende Szene machen will? Über
**Als neue Szene speichern** den Namen eingeben und **Ersetzen** tippen (siehe oben).

Warum kein eigener Bearbeiten-Zustand für Farben? Weil das Licht gemeinsam ist. Ein
Zustand „Du bearbeitest Party“ mit Fertig und Abbrechen würde einen Entwurf
vortäuschen, den es nicht gibt: Das andere Handy und die Lampe sehen jede Änderung
sofort. Außerdem müsste man daran denken, den Zustand zu starten. Mit der
Geändert-Anzeige gibt es nichts zu starten und nichts zu vergessen.

### Liste „Szenen bearbeiten“

Knopf **Bearbeiten** öffnet ein Blatt über fast den ganzen Bildschirm:

- Titel **Szenen bearbeiten**, rechts oben Knopf **Fertig**.
- Hinweis darunter: **Namen antippen zum Umbenennen. Pfeile verschieben eine Szene.
  Farben änderst du so: Szene laden, Licht anpassen, oben auf „Speichern“ tippen.**
  Der letzte Satz beantwortet genau die Erwartung, mit der du heute auf Bearbeiten
  tippst.
- Eine Zeile pro Szene, etwa 64 Pixel hoch, von links nach rechts:
  - **Papierkorb** (44 × 44 Pixel), links, weit weg von den Pfeilen.
  - **Name** als Eingabefeld, das wie ein Feld aussieht. Direkt darunter ein
    schmaler Streifen in vier Abschnitten mit den Farben der vier Spots. Er ersetzt
    die Mini-Lampe der Kachel, die in der Zeile keinen Platz hätte.
  - **Pfeil hoch** und **Pfeil runter** (je 44 × 44 Pixel).
- So bleiben für den Namen auf einem üblichen iPhone etwa 180 Pixel, auf dem kleinsten
  etwa 130 Pixel. Das reicht für 12 bis 18 Zeichen; der Rest scrollt im Feld.
- Die Reihenfolge der Liste ist die Reihenfolge im Raster: oben in der Liste ist im
  Raster links oben, dann zeilenweise weiter.
- In der Liste lädt nichts. Ein Tipp auf eine Zeile außerhalb der Knöpfe tut nichts.

### Aufgabe: Umbenennen

1. **Bearbeiten** tippen (oder oben auf den Namen der aktiven Szene).
2. Den Namen in der Liste antippen. Die Tastatur öffnet sich.
3. Neuen Namen tippen und mit der Taste **Fertig** auf der Tastatur bestätigen. Auch
   das Wechseln in eine andere Zeile oder **Fertig** oben speichert den Namen.

- Name gibt es schon: Das Feld bekommt einen roten Rand, darunter **Diesen Namen gibt
  es schon.** Verlässt man das Feld trotzdem, springt es auf den alten Namen zurück.
- Leer: dasselbe mit **Der Name darf nicht leer sein.**
- Die Zeile oben und die Kachel zeigen den neuen Namen sofort.

### Aufgabe: Verschieben

1. In **Szenen bearbeiten** den Pfeil hoch oder runter tippen.
2. Die Szene rückt eine Stelle weiter. Die Zeile leuchtet kurz auf und bleibt im
   Blick. Der Finger bleibt auf demselben Pfeil, mehrmaliges Tippen bewegt also
   dieselbe Szene weiter.
3. Bei der ersten Szene ist der Pfeil hoch ausgegraut, bei der letzten der Pfeil
   runter.

### Aufgabe: Löschen

1. In **Szenen bearbeiten** den Papierkorb der Zeile tippen.
2. An der Stelle der Zeile steht jetzt **„Party“ gelöscht.** und rechts Knopf
   **Rückgängig**. Die anderen Zeilen rutschen nicht nach. Ein zweiter Tipp an
   dieselbe Stelle links trifft den Text, nicht den Knopf.
3. **Rückgängig** bringt die Szene mit Namen, Licht und Platz zurück. War sie die
   aktive Szene, ist sie es danach wieder.
4. Diese Platzhalter bleiben, bis man **Fertig** tippt. Es gibt also keine Zeitgrenze,
   und man kann mehrere Löschungen einzeln zurücknehmen.

Keine zusätzliche Rückfrage. Löschen ist schon zwei bewusste Schritte entfernt
(Bearbeiten öffnen, beschrifteten Papierkorb tippen). Rückgängig fängt Fehlgriffe
auf, ohne bei jedem Löschen zu nerven.

Wird die aktive Szene gelöscht, steht oben **Eigenes Licht**. Das Licht bleibt, wie
es ist.

### Die Rückgängig-Meldung unten

Für Speichern, Ersetzen und Laden gibt es eine Meldung am unteren Rand. Die heutige
Meldung ist rot, für Fehler gedacht, nicht antippbar und nach 4 Sekunden weg. Es
braucht eine zweite Art:

- Neutral gefärbt, links der Text, rechts Knopf **Rückgängig** (mindestens 44 Pixel
  hoch).
- Sie bleibt, bis man auf diesem Handy etwas anderes bedient, höchstens 30 Sekunden.
  So reicht die Zeit auch mit VoiceOver, ohne dass die Seite VoiceOver erkennen muss
  (das kann eine Webseite nicht).
- Solange sie zu sehen ist, bekommt die Seite unten so viel Platz dazu, dass die
  Meldung nichts verdeckt.
- Eine neue Aktion ersetzt die Meldung. Rückgängig gilt also immer für die letzte
  Aktion.
- Bricht die Verbindung ab, verschwindet sie.
- Fehlermeldungen bleiben rot wie heute.

## 4. Bedienung mit dem Finger auf dem iPhone

- **Kein langes Drücken.** Die Seite schaltet das Menü beim langen Drücken bereits
  ab, ein eigenes langes Drücken wäre also möglich. Es wäre aber unsichtbar, stört
  beim Scrollen und geht mit VoiceOver nicht. Später kann es höchstens eine
  Abkürzung zur Liste werden, nie der einzige Weg.
- **Pfeile statt Ziehen.** Ziehen in einem Raster mit drei Spalten ist im Browser
  fehleranfällig. Ziehen in der Liste ginge, braucht aber automatisches Scrollen im
  Blatt, wenn die Liste länger als der Bildschirm ist. Wie sich das auf dem iPhone
  verhält, müsste erst am Gerät geprüft werden. Bei höchstens 16 Szenen sind Pfeile
  schnell genug, sofort verständlich und funktionieren mit VoiceOver. Ziehen an einem
  Griff lässt sich später ergänzen; die Pfeile bleiben dann als zweiter Weg.
- **Trefferflächen:** Alle Knöpfe mindestens 44 × 44 Pixel. Zwischen Papierkorb und
  Pfeilen liegt die ganze Breite des Namens.
- **Scrollen:** Die Liste scrollt ganz normal, weil es nichts zu ziehen gibt. Die
  Seite dahinter soll nicht mitscrollen, solange ein Blatt offen ist. Das ist beim
  Umsetzen auf dem iPhone zu prüfen; Safari scrollt sonst gern den Hintergrund.
- **Tastatur:** Eingabefelder mit Schriftgröße 16, damit Safari nicht hineinzoomt
  (wie heute). Die Eingabetaste heißt **Fertig**. Die Zeile, in der man tippt, wird
  über die Tastatur geschoben.
- **Feste Leiste:** Die Szenen-Zeile ist immer da und wechselt nie die Höhe.
- **VoiceOver:**
  - Kacheln heißen „Szene Party laden“. Die aktive Kachel wird als „aktuell“
    angesagt, bei Änderungen „aktuell, geändert“.
  - Der Knopf oben heißt „Änderungen in Szene Party speichern“.
  - In der Liste: „Party löschen“, „Party eine Stelle nach vorne“, „Party eine Stelle
    nach hinten“, Eingabefeld „Name von Party“.
  - Nach dem Verschieben bleibt der Fokus auf dem Pfeil. Die neue Stelle wird
    angesagt: „Party, Platz 2 von 8“.
  - Die Rückgängig-Meldung wird beim Erscheinen angesagt.

## 5. Mehrere Handys gleichzeitig

Grundsatz: Das Licht und die aktive Szene gehören allen. Alle Handys zeigen
denselben Stand. Eine Meldung bekommt ein Handy nur, wenn eine fremde Aktion genau
das trifft, woran es gerade arbeitet.

| Was passiert                                                          | Was Handy A sieht |
|-----------------------------------------------------------------------|-------------------|
| B lädt „Chill“, während A ungespeicherte Änderungen an „Party“ hat      | Licht und Zeile oben wechseln zu „Chill“. Meldung **Auf einem anderen Handy wurde „Chill“ geladen.** mit **Rückgängig**. Ohne ungespeicherte Änderungen: keine Meldung. |
| B ändert Farben, während „Party“ aktiv ist                              | Beide sehen **„Party“ · geändert**. Beide können speichern; gespeichert wird das Licht, das die Lampe zeigt. |
| B speichert „Party“ mit neuem Licht                                     | Kachel und Farbstreifen ändern sich. Keine Meldung. |
| B löscht „Party“, die aktiv ist                                         | Oben steht **Eigenes Licht**, ohne Sprung. Meldung **„Party“ wurde auf einem anderen Handy gelöscht.** Das Licht bleibt. A kann es als neue Szene speichern. |
| B löscht „Party“, während A in der Liste ihren Namen tippt              | Die Zeile verschwindet, die Tastatur schließt. Meldung wie oben. |
| B löscht „Party“, während A die Liste offen hat, aber nichts daran tut  | Die Zeile verschwindet ohne Meldung. Rückgängig hat nur B. |
| B benennt „Party“ um, während sie aktiv ist                             | Name oben und auf der Kachel ändert sich. Die Szene bleibt aktiv. |
| B benennt „Party“ um, während A ihren Namen tippt                       | Das Feld auf A wird nicht überschrieben, solange A tippt. Wer zuletzt bestätigt, gewinnt. |
| B verschiebt Szenen, während A die Liste offen hat                      | Die Liste auf A ordnet sich neu. Ein Pfeil auf A bezieht sich immer auf die Szene seiner Zeile, nie auf eine Platznummer. |
| A tippt **Speichern**, aber B hat „Party“ gerade gelöscht               | Meldung **Diese Szene gibt es nicht mehr.** Es entsteht keine neue Szene. |
| A tippt **Rückgängig** beim Löschen, aber inzwischen sind 16 Szenen da  | Meldung **Höchstens 16 Szenen. Bitte erst eine löschen.** |
| A tippt **Rückgängig**, aber den Namen gibt es inzwischen wieder        | Die Szene kommt als „Party (2)“ zurück. |
| A speichert eine neue Szene, B auch, und es sind dann 17               | Wer zuerst kommt, bekommt die Szene. Der andere sieht **Höchstens 16 Szenen. Bitte erst eine löschen.** |
| Verbindung bricht ab                                                    | Wie heute halb durchsichtig. Rückgängig-Meldung und Platzhalter verschwinden. Nach dem Wiederverbinden zeigt das Handy den Stand des Nodes. |

Rückgängig bietet nur das Handy an, das die Aktion ausgelöst hat. Ausnahme: B lädt,
während A ungespeicherte Änderungen hat. Dort verliert A Arbeit, also bekommt A das
Rückgängig.

## 6. Was die Firmware dafür braucht

In einfachen Worten:

- **Jede Szene bekommt eine feste Nummer**, die sich nie ändert und nie neu vergeben
  wird. Heute erkennt der Node Szenen am Namen. Mit Umbenennen wäre das wacklig: Ein
  Handy, das noch den alten Namen kennt, würde ins Leere greifen oder eine neue Szene
  anlegen.
- **Der Node merkt sich die aktive Szene** und schickt sie mit dem Licht an alle
  Handys. Er speichert sie mit dem letzten Zustand, sie gilt also auch nach dem
  Einschalten wieder. Ob das Licht geändert ist, rechnet jedes Handy selbst aus dem
  Vergleich mit der Szene.
- **Neue Befehle:** Szene aktualisieren (nur wenn es sie gibt, legt nie eine neue an),
  umbenennen, verschieben. Neue Szene legt nur noch an und überschreibt nie.
- **Rückgängig:** Der Node muss eine gelöschte Szene mit allen Werten an ihrem alten
  Platz zurücknehmen, eine Szene mit mitgeschickten Werten überschreiben und das
  ganze Licht samt Blackout und aktiver Szene in einem Schritt setzen können.
- **Reihenfolge** steht in einem eigenen kleinen Eintrag im Speicher. Verschieben
  schreibt nur diesen einen Eintrag, nicht alle Szenen.
- **Abnutzung des Speichers:** unkritisch. Jede Aktion schreibt höchstens zwei kleine
  Einträge. Beim Bedienen der Regler wird nichts in Szenen geschrieben.
- **Alte Szenen** aus der jetzigen Firmware werden beim ersten Start übernommen, in
  ihrer bisherigen Reihenfolge.
- Die Demo in der Bedienseite muss die neuen Befehle genauso nachbilden, und die
  Protokollbeschreibung muss angepasst werden.

## 7. Offene Fragen an den Eigentümer

1. **Löschen: nur Rückgängig oder zusätzlich eine Rückfrage?**
   Empfehlung: nur Rückgängig. Löschen liegt schon hinter Bearbeiten und einem
   beschrifteten Papierkorb, und Rückgängig bleibt bis Fertig möglich. Eine Rückfrage
   bei jedem Löschen wird schnell zum Reflex-Tipp und schützt dann nicht mehr.
2. **Verschieben: Pfeile oder Ziehen?**
   Empfehlung: zuerst nur Pfeile. Ziehen später ergänzen, falls dir das Verschieben
   zu umständlich ist.
3. **Szenen-Zeile oben immer zeigen (auch „Eigenes Licht“) oder nur bei aktiver Szene?**
   Immer zeigen kostet dauerhaft etwa 50 Pixel Höhe in der festen Leiste. Nur bei
   aktiver Szene spart den Platz, dafür springt der Inhalt, wenn die Zeile kommt oder
   geht, zum Beispiel wenn ein anderes Handy die Szene löscht, während du einen Regler
   ziehst. Empfehlung: immer zeigen.
4. **Soll die Anzeige „Party“ · geändert mit dem Knopf Speichern stehen bleiben, bis
   man eine andere Szene lädt?**
   Folge: Der Knopf steht dann oft dauerhaft in der festen Leiste, auch nach einem
   Neustart. Ein versehentlicher Tipp überschreibt die Szene; Rückgängig holt sie
   zurück, aber nur bis zur nächsten Bedienung. Empfehlung: ja, stehen lassen. Es ist
   der einzige Ort, an dem man Änderungen in die Szene übernimmt, und ein Knopf zum
   Ausblenden würde die Leiste nur voller machen.
5. **Meldung auf deinem Handy, wenn ein anderes Handy eine Szene lädt?**
   Empfehlung: nur, wenn du dabei ungespeicherte Änderungen verlierst (siehe
   Abschnitt 5). Sonst wären Partys mit zwei Handys voller Meldungen.

## Anhang: Technik für die Umsetzung

### Bezeichner und Reihenfolge

- Neues Feld `id` pro Szene, `uint32`, aus einem Zähler `next_id`, der nie
  zurückgesetzt wird. Weder der Slot (wird wiederverwendet) noch `seq` (heute
  „größtes + 1“, wiederholt sich nach dem Löschen der neuesten Szene) taugen dafür.
  `id` 0 heißt „keine Szene“.
- `seq` entfällt. Die Reihenfolge steht in einem Meta-Blob.

### Speicher (NVS, Partition 64 KB)

- Namespace `scenes`:
  - `s00`..`s15`: Szenen-Blob, Version 2: `id`, Name, master, spots, dims.
  - `meta`: Version, `next_id` (u32), Anzahl, Slot-Indizes in Anzeigereihenfolge
    (16 Byte).
- Schreibzugriffe pro Aktion:

  | Aktion       | Schreibt                         |
  |--------------|----------------------------------|
  | create       | Szenen-Blob, dann `meta`         |
  | update       | Szenen-Blob                      |
  | rename       | Szenen-Blob                      |
  | move         | `meta`                           |
  | delete       | Szenen-Blob löschen, dann `meta` |
  | restore      | Szenen-Blob, dann `meta`         |

- Beim Start abgleichen: Slots, die nicht in `meta` stehen, hinten anhängen;
  Einträge in `meta` ohne gültigen Slot verwerfen; `next_id` mindestens auf
  größte `id` + 1. So bleibt ein Stromausfall zwischen zwei Schreibzugriffen folgenlos.
- Übernahme alter Daten: Szenen-Blobs der Version 1 (mit `seq`) beim Start lesen,
  nach `seq` sortieren, `id` 1, 2, 3 … vergeben, als Version 2 zurückschreiben und
  `meta` anlegen. Fehlt `meta` ganz, gilt dasselbe.
- Abnutzung: Ein Szenen-Blob belegt etwa 6 NVS-Einträge zu 32 Byte, eine Seite hat
  126. Bei 15 nutzbaren Seiten wird jede Seite grob alle 300 Szenen-Aktionen einmal
  gelöscht. Selbst 1000 Aktionen am Tag bleiben über viele Jahrzehnte weit unter
  100.000 Löschzyklen. Kein Entprellen nötig, da nur einzelne Aktionen schreiben.
- Aktive Szene: als `scene_id` (u32, 0 = keine) im Zustands-Blob `light`, Version 2,
  mit dem bestehenden Entprellen. Version-1-Blob beim Lesen mit `scene_id` 0
  übernehmen.

### Nachrichten

Server an Client:

```json
{"type":"state","scenes":[{"id":7,"name":"Party","master":200,
  "spots":[[...],[...],[...],[...]],"dims":[255,255,255,255]}]}
{"type":"state","master":230,"blackout":false,"strobe":0,"spots":[...],
 "dims":[...],"dmx":[...],"scene":7}
```

- `scenes` in Anzeigereihenfolge.
- `scene` im Licht-Zustand: `id` der aktiven Szene oder `null`.

Client an Server (alle Szenen-Befehle außer `create` über `id`):

```json
{"type":"scene","op":"load","id":7}
{"type":"scene","op":"create","name":"Party"}
{"type":"scene","op":"update","id":7}
{"type":"scene","op":"update","id":7,"master":200,"spots":[...],"dims":[...]}
{"type":"scene","op":"rename","id":7,"name":"Chill"}
{"type":"scene","op":"move","id":7,"to":0}
{"type":"scene","op":"delete","id":7}
{"type":"scene","op":"restore","id":7,"name":"Party","master":200,
 "spots":[...],"dims":[...],"at":2,"active":true}
{"type":"set","master":230,"spots":[...],"dims":[...],"blackout":false,"scene":7}
{"type":"set","scene":3}
```

| op        | Wirkung | Aktive Szene danach | Fehler |
|-----------|---------|---------------------|--------|
| `load`    | wie heute | `id` | **Diese Szene gibt es nicht mehr.** |
| `create`  | neue Szene aus dem aktuellen Licht, am Ende | neue `id` | Name vorhanden: **Diesen Namen gibt es schon.**; voll: **Höchstens 16 Szenen. Bitte erst eine löschen.** |
| `update` ohne Werte | Szene aus dem aktuellen Licht überschreiben (Speichern, Ersetzen) | `id` | Szene fehlt: **Diese Szene gibt es nicht mehr.** |
| `update` mit Werten | Szene mit diesen Werten überschreiben (Rückgängig) | unverändert | wie oben |
| `rename`  | Name ändern | unverändert | Name vorhanden, ungültig, Szene fehlt |
| `move`    | an Position `to` (0-basiert, Position nach dem Verschieben), auf gültigen Bereich begrenzt | unverändert | Szene fehlt |
| `delete`  | löschen | `null`, falls es die aktive war | Szene fehlt |
| `restore` | Rückgängig nach Löschen: alte `id` (nie neu vergeben, also frei), Platz `at` (begrenzt) | `id`, wenn `active` | voll; Name vorhanden: als „Name (2)“, „(3)“ … anlegen, auf 24 Zeichen gekürzt |

- `set` lernt `spots` (4 × RGBW) und `dims` (4 Werte) als ganze Felder sowie
  `scene` (`id` oder `null`) zum Setzen der aktiven Szene. Alles in einer Nachricht,
  damit nur ein Zustand an alle geht. Eine `scene`-`id`, die es nicht gibt, wird zu
  `null`. Ein `set` ohne `scene` lässt die aktive Szene unverändert.
- Rückgängig nach Laden: ein `set` mit master, spots, dims, blackout und `scene` des
  vorherigen Zustands. Strobe ändert ein Laden nicht, also auch nicht das
  Rückgängig.
- Rückgängig nach Ersetzen: `update` mit den alten Werten, dann `set` mit nur
  `scene` = vorher aktive Szene (oder `null`).
- Rückgängig nach Speichern: `update` mit den alten Werten; die aktive Szene bleibt.
- Namen: 1-24 Zeichen wie heute, vorne und hinten Leerzeichen entfernen.
  Eindeutigkeit ohne Rücksicht auf Groß- und Kleinschreibung (ASCII reicht; Umlaute
  genau vergleichen).
- Der alte `save` mit Überschreiben fällt weg. Seite und Firmware werden immer
  zusammen ausgeliefert, Rückwärtskompatibilität der Nachrichten ist nicht nötig.
- Bestätigung: Das auslösende Handy zeigt die Rückgängig-Meldung sofort. Kommt ein
  `error`, ersetzt die Fehlermeldung sie.
- Woher ein Handy weiß, dass ein anderes geladen oder gelöscht hat: Es vergleicht
  die aktive Szene und die Liste mit seinem eigenen letzten Befehl.

### Bedienseite

- Neue Meldungsart mit Knopf, bis zur nächsten Bedienung oder 30 s,
  `role="status"`, unten Platz reservieren solange sichtbar.
- Platzhalter für gelöschte Zeilen in der Liste, lokal auf dem Handy, bis Fertig.
- Die Demo (Simulation in der Seite) bildet `create`, `update`, `rename`, `move`,
  `delete`, `restore`, das erweiterte `set` und die aktive Szene nach.
- `docs/protocol.md` entsprechend anpassen.
- Host-Tests: `id` nie doppelt (auch nach Löschen der neuesten Szene), `update`
  legt nie an, `rename` auf vorhandenen Namen schlägt fehl (auch nur anders groß
  geschrieben), `move` an den Rändern, `restore` mit Namenskonflikt und bei
  16 Szenen, Abgleich `meta` gegen Slots nach simuliertem Stromausfall, Übernahme
  von Version-1-Blobs.
