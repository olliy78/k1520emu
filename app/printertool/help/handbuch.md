# K1520 Printer — Handbuch

Version {{VERSION}}

K1520 Printer ist ein **Hardware-Emulator der Nadeldrucker aus den Produktlinien K631x und
SD 1157**. Es ist kein
Textfilter: im Drucker läuft die **Original-Firmware** auf einem emulierten Z80, und das Blatt
entsteht **Punkt für Punkt**, so wie der Nadelkopf die Punkte setzt. Ein Rechner-Emulator
(A5120, K8915, PRG 710, PC 1715, P8000, MC80) oder ein beliebiges Terminalprogramm schickt dem
Drucker seine Zeichen über eine serielle Leitung (Telnet oder RFC 2217).

Nachgebildet sind **SD 1157/264**, **K6316**, **K6313**, **K6314** (Breitversion des K6313) und **K6311**, jeweils mit den
Original-EPROMs, die im Katalog stehen.

Wo was steht:

* Die ersten Schritte stehen in *Der übliche Weg*.
* Die Bedienelemente des Fensters beschreibt *Das Fenster*.
* Wie ein Drucker aus Grundgerät, Interface-Kassette und Speicherkassette entsteht, steht in
  *Die drei Teile des Druckers*; welche Grundgeräte es gibt und was von ihnen belegt ist, in
  *Die Grundgeräte* und in *Was nachgebildet ist und was nicht*.
* Welche Firmware läuft und wie man sie wechselt, erklärt *Die Speicherkassette (EPROM-Wahl)*.
* Tasten, Lampen und Einschalttests je Gerät stehen in *Bedienfeld und Einschalttests*.
* Wenn etwas nicht klappt, hilft *Fehlersuche*.

## Der übliche Weg

Ein Rechner-Emulator soll auf dem Drucker ausdrucken. Beispiel: der A5120 mit seiner
Druckerschnittstelle.

1. K1520 Printer starten (`bash run_k1520printer.sh`). Das Fenster zeigt ein leeres Blatt und
   den SD 1157/264 im Zustand *online*.
2. Im Reiter *Drucker* das **Grundgerät** wählen, darunter die **Interface-Kassette** (IFSS oder
   V.24) und die **Speicherkassette**; die Vorgabe ist meist richtig (siehe *Die Speicherkassette
   (EPROM-Wahl)*). Jeder Wechsel legt den Drucker neu an und leert das Blatt; das Programm
   fragt vorher.
3. Im Reiter *Schnittstellen* steht die eine Schnittstelle des Druckers, die der gewählten
   Interface-Kassette (IFSS oder V.24). Ausgeliefert ist sie **Telnet-Server auf `127.0.0.1`, Port 5000**, eingeschaltet.
4. Im Rechner-Emulator die Druckerschnittstelle als **Client** auf `127.0.0.1` und den Port
   des Druckers einstellen und *Verbinden* drücken (beim A5120 *Einstellungen ▸ Schnittstellen*,
   Block *Drucker*, Telnet, Client, `127.0.0.1`, Port 5000).
5. Im Gastsystem etwas ausdrucken, zum Beispiel `TYPE DATEI.TXT` auf den Drucker umleiten oder
   ein Programm, das auf den Drucker schreibt. Das Blatt füllt sich zeilenweise; der Druckkopf
   ist als rotes Band zu sehen.
6. Das Ergebnis mit *Datei ▸ Blatt als PDF speichern…* (`Strg+Umschalt+D`) oder
   *Blatt drucken…* (`Strg+Umschalt+P`) ausgeben. *Blatt leeren* (`Strg+Umschalt+L`) beginnt
   ein neues Blatt.

Ohne Rechner-Emulator geht es auch mit einem Terminalprogramm: `telnet 127.0.0.1 5000`, Text
eintippen, mit Eingabe bestätigen. Die Zeile wird gedruckt, sobald ein Zeilenende ankommt.

## Das Fenster

* **Mitte: das Blatt.** Weißes Papier, schwarze Punkte, wie am Gerät: der **Druckkopf** sitzt
  unten auf der Zeile, die gerade entsteht, und verdeckt sie auf sieben Zeichen Breite (das
  gedruckte Zeichen und je drei daneben; die rote Nadelreihe leuchtet, solange er druckt). Die
  fertigen Zeilen darüber sind lesbar und wandern mit dem Papier nach oben (*Blatt folgen*, Vorgabe).
  Nach dem Start schaut nur der obere Rand des Blatts aus dem Drucker; darüber liegt die Tischplatte.
  Das Dreieck auf der Schiene am unteren Rand zeigt die x-Position des Wagens (Statuszeile: Zoll
  und Spalte bei 10 Zeichen je Zoll).
* **Rechts oben: die Einstellungen** mit den Reitern *Drucker*, *DIL-Schalter* (K6313, K6314, K6316
  K6311; am IFSS-Modul des K6311 steht dort nur, dass es keine Schalter hat und fest mit 9600 Bd 7O1 arbeitet) und *Schnittstellen*.
* **Rechts unten: das Bedienfeld** mit Netzschalter, Lampen, Tasten und Schaltern des Druckers.
  Es wird aus dem gewählten Grundgerät gebaut und sieht je Gerät anders aus.
* **Titelzeile:** Grundgerät und Interface-Kassette, z. B. *Drucker K6313 (V.24)*.
* **Statuszeile** (rechtsbündig, wie bei den Rechner-Emulatoren): Grundgerät mit Interface, die
  Schnittstellenwerte (z. B. *9600 8N1 DTR*: Baudrate und Format so, wie die Firmware die Schnittstelle nach den
  DIL-Schaltern beim Netz-Ein eingestellt hat, dazu die Flusssteuerung nach den DIL-Schaltern; man muss die
  Gegenstelle also nicht von Hand mit den Schaltern abgleichen), Zustand (online,
  offline, Netz aus, FEHLER), die Größe des bedruckten Blatts in Zoll (Tooltip: in Punkten und das Raster je
  Zoll) und die Schnittstelle mit *verbunden* oder *nicht verbunden* (Tooltip: Server-Port und Gegenstelle).
  Links erscheinen kurze Meldungen.
* **Symbolleiste:** PDF, Drucken, Netz, Leeren, Einpassen, Kleiner/Größer (Lupe), Folgen, Endlospapier,
  Leselinien und Handbuch. *Neustart* steht nur im Menü *Drucker*: Netz aus und wieder ein tut dasselbe.

Das Blatt lässt sich mit dem Mausrad oder dem Rollbalken zurückrollen, um den Ausdruck von
Anfang an zu lesen. Das beendet *Blatt folgen*: der Kopf ist dann nur noch als Dreieck auf der
Schiene zu sehen, und neue Zeilen verschieben die Ansicht nicht. Wer wieder bis ans Ende rollt
oder *Folgen* einschaltet, springt auf die neueste Zeile, und der Kopf erscheint wieder. Mit
**Strg + Mausrad** lässt es sich vergrößern; *Blatt einpassen* passt es der Fensterbreite an. Breite und
Seitenhöhe sind die des eingelegten Papiers (Reiter *Drucker*, *Papier*); die gestrichelte Linie zwischen
zwei Seiten ist die Perforation. Die Punkte werden in der Größe des Nadelabdrucks gezeichnet und gehen wie auf
Papier ineinander über; auch eingepasst bleibt die Schrift dadurch schwarz und lesbar. Das
Blatt erscheint im richtigen Seitenverhältnis, obwohl die Drucker waagerecht feiner auflösen
als senkrecht.

Zwei Schalter im Menü *Ansicht* und in der Symbolleiste ändern das Aussehen des Papiers:

* **Endlospapier** (Vorgabe an): links und rechts das Führungslochband, je 1/2 Zoll breit, mit den
  Löchern der Traktoren und einer dünnen gestrichelten Linie als Perforation. Nur im Bild – im PDF
  und im Ausdruck gibt es das Lochband nicht.
* **Leselinien (Tabellierpapier)**: vorgedruckte hellgrüne Streifen von je 1/6 Zoll, abwechselnd mit
  weißen, ab der Oberkante jeder Seite. Sie sind unabhängig vom Zeilenabstand, den der Drucker
  gerade fährt, und erscheinen auch im PDF und im Ausdruck.

*Datei ▸ Standard zurücksetzen* stellt Fenstergröße, Kästen (Einstellungen oben, Bedienfeld
unten rechts), *Einpassen*, *Folgen*, *Endlospapier*, *Leselinien*, *Summer hörbar*, Tempo, Formularlänge und die
DIL-Schalter wie nach der Installation her und überschreibt die gespeicherte Konfiguration. Die DIL-Schalter stehen danach auf
der Werkseinstellung, bei der V.24-Kassette auf **9600 Baud, 8 Datenbits, ohne Parität, 1 Stoppbit, DTR-Protokoll**; die
Firmware liest sie beim nächsten Netz-Ein. Grundgerät, Interface-Kassette, Speicherkassette, Schnittstellen und das Blatt
bleiben.

### Der Reiter *Drucker*

* **Grundgerät.** Wechsel legt den Drucker neu an (Rückfrage); das Blatt wird dabei geleert,
  speichern Sie es vorher als PDF. Nicht wählbare Geräte stehen grau mit dem Grund im Tooltip.
* **Interface-Kassette.** Nur die Kassetten, die es für das gewählte Grundgerät gibt (IFSS, V.24).
  Beim SD 1157 ist das der Schalterblock des Druckers (er legt fest, ob die Firmware IFSS oder
  V.24 benutzt), beim K6316 das Schnittstellenmodul, bei den anderen Geräten die Kassette in der
  Steckbucht. Ein Wechsel startet den Drucker neu; die Speicherkassette bleibt, wenn sie auch an
  der neuen Kassette läuft, sonst gilt deren Vorgabe.
* **Speicherkassette.** Immer sichtbar, auch wenn es nur einen Satz gibt. Angeboten werden nur
  EPROM-Sätze, die in diesem Grundgerät **und** an dieser Interface-Kassette laufen; die Vorgabe
  ist markiert. Was die Sätze unterscheidet, steht in *Die Speicherkassetten im Überblick*. Ein
  Wechsel startet den Drucker neu.
* **Tempo.** Rechengeschwindigkeit gegenüber dem echten Drucker (Echtzeit, 2 ×, 5 ×, 10 ×, unbegrenzt). Beim Drucken über die
  Schnittstelle gilt: **der Drucker mindestens so schnell wie der Rechner.** Solange eine Schnittstelle verbunden ist, rechnen
  beide Programme in Scheiben von höchstens 2 ms Maschinenzeit, damit das „Halt“ des Druckers (DC3 bzw. DTR) rechtzeitig
  beim Rechner ankommt. Erprobt am 23.11.2026:

  | Rechner : Drucker | Ergebnis |
  |---|---|
  | gleich, bis 10 × | K6313, K6314, K6316 und K6311 fehlerfrei; **SD 1157 nur bei Echtzeit** (schon bei 2 × fehlten einzelne Zeichen) |
  | Drucker schneller (z. B. 1 × : 10 ×) | **alle fehlerfrei**, auch der SD 1157 – so lassen sich lange Dokumente schneller drucken |
  | Rechner schneller (z. B. 10 × : 1 ×) | **nicht verwendbar**: der Rechner sendet in der Zeit, bis das „Halt“ ankommt, tausende Zeichen; ganze Seiten fehlen |

  *Unbegrenzt* ist zum Drucken nicht geeignet.
* **Papier.** Das eingelegte Papierformat; angeboten wird nur, was das Gerät aufnimmt:

  | Grundgerät | Papier |
  |---|---|
  | K6313, K6311 | A4 hoch |
  | K6316 | A4 hoch (andere Formate nicht belegt) |
  | K6314 | B3 hoch (Vorgabe), A4 hoch, A4 quer, A3 hoch |
  | SD 1157/264 | A3 quer (Vorgabe), A4 hoch, A4 quer, A3 hoch, B3 hoch, A2 hoch |

  Eine volle Zeile des K6314 (136 Zeichen = 13,6 Zoll) passt auf B3 hoch, nicht auf A3 hoch oder
  A4 quer; was neben das Papier gedruckt würde, geht verloren wie am Gerät. Das Papier bestimmt
  Breite und Seitenhöhe im Bild, im PDF und im Ausdruck. Die linke Papierkante liegt
  0,15 Zoll vor der ersten Spalte (am Gerät nicht belegt).
* **Formularlänge** (nur SD 1157/264): 4, 6, 8 oder 12 Zoll, der Schalter BCH.5..4. Er sagt der
  Firmware, wie weit der Formularvorschub (FF) fährt; die Seitenhöhe im Bild bleibt die des
  Papiers.

### Der Reiter *Schnittstellen*

Derselbe Reiter wie in den Rechner-Emulatoren, siehe *Schnittstellen und Verbindung*.
Unten im Block lässt sich der **Monitor** aufklappen: er zeigt mit Zeitstempel, was beim Drucker
ankommt (`← herein`), was er zurückschickt (`→ hinaus`, etwa `<DC3>`/`<DC1>`), wie seine
Leitungen wechseln (`DTR↓`) und welches Format seine Firmware eingestellt hat. Kommt dort nichts
herein, sendet der Rechner nicht oder die Verbindung stimmt nicht; kommt etwas herein und es wird
nicht gedruckt, liegt es am Drucker. Derselbe Monitor steht im Rechner-Emulator.

## Die drei Teile des Druckers

Ein Drucker besteht aus **drei Teilen**, wie am echten Gerät:

1. dem **Grundgerät**: Druckwerk, Steuerplatine und Bedienfeld (SD 1157/264, K6316, K6313,
   K6314, K6311),
2. der **Interface-Kassette**: die Schnittstelle zum Rechner, **V.24** oder **IFSS**
   (Stromschleife). Centronics, Commodore und Atari gab es auch; sie sind nicht nachgebildet,
3. der **Speicherkassette**: der EPROM-Satz mit der Firmware, dazu bei den K631x ein Zusatz-RAM
   (die 10-KiB-Platine 05-260-6111-0 / BIMAR 6312 oder das 16-KiB-Modul SDM 80-5).

Die drei Auswahlfelder im Reiter *Drucker* hängen voneinander ab: das Grundgerät bestimmt, welche
Interface-Kassetten es gibt, Grundgerät und Interface bestimmen, welche Speicherkassetten
laufen. Was an welcher Kassette läuft, steht im Katalog und ist am Emulator gemessen, nicht nach
dem Etikett angenommen: beim K6311 läuft `12128062` nur an V.24, `13325212` nur an IFSS.

## Die Grundgeräte

| Grundgerät | Interface-Kassetten | Speicherkassetten im Katalog | Stand |
|------------|---------------------|------------------------------|-------|
| SD 1157/264 | IFSS oder V.24 (Schalterblock) | *repariert* (Vorgabe), *Original-Abzug* | druckt; Selbsttest, Text und ESC-Folgen Punkt für Punkt gegen den Zeichengenerator belegt |
| K6316 | IFSS oder V.24 (Schnittstellenmodul) | je Modul ein Satz (5 EPROMs) | druckt; Schnitt, Vorsteckbeleg, Einschalttests |
| K6313 | V.24 oder IFSS (Stromschleife) | 7 Sätze an V.24, 5 an IFSS; darunter zwei 16-KiB-Fassungen | druckt; Hardware aus der Firmware erschlossen; IFSS-Kassette ohne Plan |
| K6314 | V.24 oder IFSS (Stromschleife) | 10 Sätze (Vorgabe 4.35-3-80/09, EPSON), darunter ein 16-KiB-Satz | Breitversion des K6313: 136 Zeichen je Zeile; Selbsttest und Text gegen den Zeichengenerator belegt |
| K6311 | V.24 oder IFSS | 2 Sätze an V.24, 1 an IFSS (nur 8 KiB) | druckt; Hardware nur aus dem ROM erschlossen [?] |

Der **K6314** ist ein eigenes Grundgerät (die Breitversion des K6313), kein Zusatz zum K6313. Ein
K6312 (Breitversion des K6311) fehlt: dazu gibt es keinen Abzug.

**Nicht wählbar:** SD 1157/267 (die zweite Papierbahn wird nicht nachgebildet) und SD 1152/257
Typenrad (in Vorbereitung). **Nicht umgesetzt:** die Interface-Kassetten **Centronics**, **IFSP**
(Parallelweg), Commodore und Atari; Abzüge, die nur Centronics sprechen, stehen deshalb nicht im
Katalog.

## Die Speicherkassette (EPROM-Wahl)

Die Firmware ist der eigentliche Drucker. Alle EPROM-Sätze stehen in **einer Datei**, dem Katalog
`drucker_roms.yaml`. Sie trägt je Satz Metadaten und die Bytes als **Intel-HEX**; die
Originalabzüge liegen im Quellbaum unter `doc/EPROMS/`, zur Laufzeit wird nur der Katalog
gebraucht. Je Eintrag nennt der Katalog das **Grundgerät**, die **Interface-Kassetten**, an
denen der Abzug läuft, und die **Speicherkassette** (Bezeichnung, Platine, Zusatz-RAM).

Im Auswahlfeld steht je Eintrag der **Titel** (bei K6313/K6314/K6311 die Etikettenkennung des Abzugs, z. B.
`3.35-3-80/13`), mit dem Zusatz *(Vorgabe)* beim vorgeschlagenen Satz. Hinweis, Güte, Programmstand und
Zeichensatz stehen im Katalog und zusammengefasst in der Tabelle unten.

### Die Speicherkassetten im Überblick

V.24 und IFSS: an welcher Interface-Kassette der Satz angeboten wird. Alle Sätze drucken Selbsttest und Text
Punkt für Punkt wie der Zeichengenerator im ROM, soweit nicht anders vermerkt.

| Grundgerät | Satz | Schnittstelle | Zeichensatz, Besonderes |
|---|---|---|---|
| SD 1157 | *repariert* (Vorgabe) | V.24, IFSS | ein Byte (0D34H) gegenüber dem Abzug geändert; damit läuft die Schnittstelle |
| SD 1157 | *Original-Abzug* | V.24, IFSS | unverändert; Selbsttest läuft, über die Schnittstelle bleibt der Puffer nach dem ersten Zeichen voll |
| K6316 | IFSS-Satz (I1–I5) | IFSS | fünf EPROMs zu 2 KiB im Schnittstellenmodul |
| K6316 | V.24-Satz (V1–V5) | V.24 | fünf EPROMs zu 2 KiB im Schnittstellenmodul |
| K6313 | 3.35-3-80/13 | V.24, IFSS | EPSON, international |
| K6313 | 3.35-3-85/13 | V.24, IFSS | EPSON, international, Zusatz 1715 |
| K6313 | 3.35-3-80/28 | V.24 | HCD 80, anderer Programmzweig, nicht einzeln geprüft |
| K6313 | 3.38-3-08/03 | V.24, IFSS | US ASCII/Kyrillisch; IFSP fehlt |
| K6313 | 5.35-3-85/00 | V.24 | neue Platine, EPSON/1715; erste Zeile nach Netz-Ein mit Fremdpunkten |
| K6313 | 3.08-3-50/07 (16 KiB) | V.24, IFSS | ISO-Befehlssatz, Latein/Kyrillisch, mit Prüfprogrammen (nicht gefahren) |
| K6313 | 3.08-3-52/07 (16 KiB) | V.24, IFSS | ISO, deutsch und US ASCII |
| K6314 | 4.35-3-80/09 | V.24, IFSS | Breitversion, EPSON, international |
| K6314 | 4.35-3-80/08, /07, /06 | V.24, IFSS | Breitversion (HCD 132), international; untereinander wenige Byte verschieden |
| K6314 | 4.35-3-85/08 | V.24, IFSS | EPSON, international, Zusatz 1715 |
| K6314 | 4.35-3-08/06 | V.24, IFSS | US ASCII/Kyrillisch |
| K6314 | 6.35-3-85/00 | V.24, IFSS | neue Platine, EPSON/1715; erste Zeile nach Netz-Ein mit Fremdpunkten |
| K6314 | 4.08-3-50/08 (16 KiB) | V.24, IFSS | ISO, mit Prüfprogrammen (nicht gefahren); IFSP fehlt |
| K6314 | 4.B8-3-40/00, /01 | V.24, IFSS | ISO, US ASCII; IFSP fehlt |
| K6311 | 1.21-2-80/62 (Etikett GERMAN) | V.24 | druckt US ASCII |
| K6311 | 1.21-2-80/62 (Etikett UK ASCII) | V.24 | druckt den deutschen Satz mit Pfund (siehe unten) |
| K6311 | 1.33-2-52/12 (8 KiB) | IFSS | HCD 132, deutsch; 7 Bit, ungerade Parität, 9600 Bd fest |

Die Sätze der K6313/K6314 stecken auf einer Speicherkassette mit Zusatz-RAM (1 KiB ab 3000H und 1 KiB ab
3800H; bei den 16-KiB-Sätzen ein 27128 und 2 KiB ab F000H). Centronics und IFSP sind in keinem Satz nachgebildet.

**Vorgabe** ist je Kombination aus Grundgerät und Interface-Kassette genau ein Satz. Beim SD 1157
ist das *repariert*: im Original-Abzug ist vermutlich ein Bit gekippt (Byte 0D34H), der
Eingabepuffer leert sich nie, und über die Schnittstelle bleibt der Drucker nach dem ersten
Zeichen stehen. Die reparierte Fassung ändert nur dieses eine Byte. *Original-Abzug* ist der
unveränderte Abzug (der Selbsttest läuft damit).

**Etikett und Druckbild.** Beim K6311 widersprechen sich Etikettenliste und Druckbild: der Abzug
`12128062` (Etikett GERMAN) druckt US-ASCII, `12128062_1` (Etikett UK ASCII) den deutschen
Satz mit Pfundzeichen (`#` = £, `@` = §, `[ \ ]` = Ä Ö Ü, `{ | } ~` = ä ö ü ß). Der Katalog
nennt das Druckbild.

**Den Katalog ändern.** Die Datei ist Text und darf mit einem Texteditor geändert werden. Wer
Daten ändert, muss die **Zeilenprüfsumme** der Intel-HEX-Zeile mitführen: sie ist die Prüfung.
Dazu kommen das Feld `groesse` und die Längenregel je Grundgerät. Findet das Programm einen
Fehler, meldet es *Datei:Zeile: Eintrag 'Schlüssel': …*; der **ganze Katalog** gilt dann als
unbrauchbar, es gibt keinen Rückfall auf eine eingebaute Fassung. Alte Namen (Aliase) gibt es
nicht mehr; eine ältere Konfiguration mit unbekannten Namen startet mit den Vorgaben.

**Wo das Programm den Katalog sucht**, in dieser Reihenfolge:

1. die Umgebungsvariable `K1520_PRINTER_ROMS` (Datei oder Ordner; ist sie gesetzt, gilt
   **nur** sie),
2. neben der Installation unter `share/k1520emu/`,
3. im Quellbaum `data/`.

`--paths` zeigt den Suchweg. Fehlt der Katalog, **startet der Drucker nicht** und nennt die
gesuchten Orte.

## Bedienfeld und Einschalttests

Das Bedienfeld folgt dem Grundgerät (und beim K6311 der Interface-Kassette). Gemeinsam: **Netz** ist der Netzschalter (*Aus*: der Drucker
steht, alle Lampen sind dunkel, das Blatt bleibt; *Ein*: Neustart, `/RESET`), *Neustart*
schaltet aus und ein. Was die Firmware nur **beim Einschalten** liest, wirkt erst nach einem
Neustart; das ist das Verhalten der Original-Firmware, kein Fehler des Emulators.

### SD 1157/264

| Element | Wirkung |
|---------|---------|
| **ONLINE** | Online/Offline (rastend). Offline druckt der Drucker nicht und nimmt PV1, PV2 und TEST an. |
| **PV1** | Papiervorschub: kurz = eine Zeile, gehalten (ab etwa 0,85 s) = Formularvorschub. Nur offline. |
| **PV2** | Papiervorschub der zweiten Bahn. Ohne Wirkung: der SD 1157/264 hat nur eine Bahn. |
| **TEST** | Selbsttest: Titelzeile und zwei Zeilen Zeichensatz (siehe unten). |
| **Kopf an** | Druckkopf dauernd angeschwenkt (sonst nur während des Drucks). |
| **6 lpi** | Zeilenabstand 6 oder 8 Zeilen je Zoll; wirkt nach dem nächsten Neustart. |
| **Papier da** | aus = Papierende. |

**Lampen:** *Netz* (grün), *ONLINE* (grün: bereit), *FEHLER* (rot: Havarie, z. B.
Farbbandhavarie, oder Zeitüberschreitung beim Papiervorschub).

**TEST wirkt nur nach einem Neustart im Offline-Zustand.** Die Firmware wertet TEST nur aus,
wenn sie **offline eingeschaltet** wurde. Also:

1. **ONLINE** ausschalten,
2. **Neustart** (`Strg+Umschalt+R`),
3. **TEST** drücken.

Schaltet man ONLINE nur im Betrieb aus, bleibt die ONLINE-Lampe an, PV1/PV2 wirken, TEST nicht.
Unter dem Bedienfeld erscheint dann ein Hinweis mit dem Knopf *Neustart jetzt*. Ebenso liest
die Firmware *6 lpi* und *ONLINE* für die Lampe nur beim Einschalten.

**Drucker ▸ Selbsttest** löst den Selbsttest bei jedem Typ so aus, wie es am Gerät geht — auch
dort, wo man dafür eine Taste beim Einschalten halten muss, was mit der Maus nicht geht:

| Typ | Was *Selbsttest* tut |
|-----|----------------------|
| SD 1157 | ONLINE aus, Neustart, nach der Grundstellung TEST tippen (der Drucker bleibt danach offline) |
| K6316 | S5 halten, Neustart, S5 loslassen, sobald der Ausdruck beginnt |
| K6313, K6314 | LF ▲ halten, Neustart, loslassen, sobald der Ausdruck beginnt (Selbsttest mit Kennungszeile) |
| K6311 | OFF LINE schalten (falls online), dann TEST tippen |

Alle übrigen Tasten bedient man im Bedienfeld; ob der Drucker online ist, zeigt dessen Lampe.

### K6316

Die Firmware wertet die Tasten beim Einschalten erst **nach der Synchronisation** aus (etwa
8 Sekunden); die Taste also so lange halten, bis der Test beginnt.

| Beim Netz-Ein gehalten | Wirkung |
|------------------------|---------|
| **S5** | Selbsttest mit Druck |
| **S5 + S4** | Selbsttest ohne Druck |
| **S1** | Lichtschrankentest (FEHLER leuchtet bei freier oberer, ONLINE bei freier unterer Lichtschranke; S1 erneut beendet ihn) |
| **S2** | Hexdump: jedes empfangene Byte als zwei Hexziffern, 32 je Zeile (die Schnittstelle überträgt nur 7 Bit) |
| **S3** | Test der Vorsteckeinrichtung |

Im Betrieb: **S1** schaltet zwischen ON-LINE und OFF-LINE um, **S2** und **S3** schieben das
Papier vor und zurück (nur offline), **S4** wirft den Beleg aus. Dazu kommen der Drehschalter
*Betriebsart* (Aufwickeln, Schneiden, Endlosverarbeitung), der Kopfhebel, die Haube und
*Papier da*; die **DIL-Schalter S11–S26** stehen unter *Einstellungen ▸ DIL-Schalter* (die Baudrate
S24–S26 als Auswahlfeld; Tooltips nennen, was belegt ist; nicht belegte Schalter sind mit [?]
gekennzeichnet). Ist die Haube offen oder der Kopf abgeschwenkt, unterbleibt die
Synchronisation, und die Lampe FEHLER blinkt.

Der Kasten **Vorsteckbeleg** (nur K6316) steckt einen Beleg der gewählten Größe vor die
Lichtschranke bzw. nimmt ihn wieder heraus. Einziehen, Positionieren und Auswerfen macht die
Firmware: auf Befehl des Rechners oder offline mit **S4**. Was gedruckt wird, solange der Beleg
unter der Druckzeile liegt, erscheint auf dem Belegblatt im Kasten, nicht auf dem
Endlospapier. Die Lage der Lichtschranken zur Druckzeile ist aus der Firmware erschlossen, nicht
am Gerät gemessen.

### K6313

Tasten: **ON/OFF LINE**, **LF ▲** (Zeilenvorschub vor), **LF ▼** (zurück), **FF** (Formularvorschub),
*Papier da*; Lampen *POW*, *ON LINE*, *ERR*, *PE*.

| Beim Netz-Ein gehalten | Wirkung |
|------------------------|---------|
| **LF ▲** | Selbsttest mit Kennungszeile, danach der Zeichenumlauf (läuft, solange die Taste gehalten wird) |
| **LF ▼** | derselbe Selbsttest ohne Kennungszeile |
| **FF + LF ▲** | Hexdump: jedes empfangene Byte als Hexzahl |

Die **DIL-Schalter 5-1 bis 18-2** stehen unter *Einstellungen ▸ DIL-Schalter*: je Schalter eine
Zeile mit Haken (= ON) und der Bedeutung von OFF und ON nach dem Handbuch; Zeichensatz (8-1…9-2),
Schriftart (10-1/10-2), Formatlänge (12-1/12-2) und Baudrate (14-2…15-2) sind Auswahlfelder. Eine
Stellung, die in der Tabelle des Handbuchs nicht vorkommt, zeigt das Auswahlfeld als „nicht in der
Tabelle“ an. Die Tooltips nennen den Beleg.  DIL-Schalter lassen sich auch bei ausgeschaltetem
Netz umstellen. **Der Schalter 5-2 muss EIN sein**, sonst verlässt die Firmware beim Einschalten den
Normalweg und startet nicht (Vorgabe: 5-2 EIN, 13-2 EIN = EPSON-Steuercodes).

Der Hexdump arbeitet im EPSON-Satz erst bei vollem Druckpuffer (32 Byte je Zeile); beim ISO-Satz
druckt der Rest beim Wechsel nach OFF LINE.

### K6314

Das K6314 ist die **Breitversion des K6313**: dieselbe Steuerplatine, dieselben Tasten, Lampen und
DIL-Schalter (siehe K6313), aber **136 statt 80 Zeichen je Zeile** in Pica (Elite 163, komprimiert
233; K6313: 80, 96, 132) und Papier bis 410 mm. Der Selbsttest druckt entsprechend 136 Zeichen je
Zeile. Eine längere Zeile bricht die Firmware nach 136 Zeichen um. **Ausnahme Hexdump** (FF + LF ▲
beim Netz-Ein): wie am K6313 acht Zoll Zeilenbreite, 32 Byte je Zeile.

Wagenweg und Blattbreite (16,25 Zoll) sind **Annahmen** — keine Quelle nennt sie; die verringerte
Papieraustrittsgeschwindigkeit (ON/OFF LINE beim Netz-Ein) ist nicht nachgebildet. Mehrere Abzüge der
Sammlung laufen nicht oder noch nicht (siehe `doc/EPROMS/K6314/README.md`), sie stehen deshalb nicht im
Katalog.

### K6311

Tasten: **ON/OFF LINE**, **TEST**, **PAPIER ▲**, **PAPIER ▼**, *Papier da*; Lampen *POW*,
*ON LINE*, *ERR*.

**DIL-Schalter (nur V.24).** Die V.24-Kassette hat zwei Schalterblöcke, beschrieben im Manual K6311/K6312
(Abschnitt 7.3); sie stehen unter *Einstellungen ▸ DIL-Schalter*:

| Schalter | AUS | EIN |
|---|---|---|
| S1.2–S1.4 | Baudrate nach Tabelle 1 (alle AUS = 9600 Bd) | |
| S2.1 | 7 Datenbits | 8 Datenbits |
| S2.2 | mit Paritätsprüfung | ohne Paritätsprüfung |
| S2.3 | ungerade Parität | gerade Parität |
| S2.4/S2.5 | Stoppbits nach Tabelle 2 (S2.5 AUS = 1 Stoppbit) | |
| S2.6 | Duplex (RTS EIN) | Halbduplex |
| S2.7 | Protokoll nach S2.8 | **DTR-Protokoll** |
| S2.8 | ETX/ACK-Protokoll | XON/XOFF-Protokoll |

Vorgabe ist die Werkseinstellung **DTR** (S2.7 EIN), dazu 9600 Bd 8N1 (S2.1, S2.2 EIN). Der Puffer fasst 160 Zeichen; DTR
geht bzw. DC3 kommt, wenn nur noch 10 Zeichen hineinpassen, DTR bzw. DC1 wieder bei leerem Puffer. Die IFSS-Kassette hat
keine Schalter: fest 9600 Bd, 7 Bit, ungerade Parität, ein Stoppbit, XON/XOFF.

| Bedienung | Wirkung |
|-----------|---------|
| **ON/OFF LINE** | schaltet zwischen ON LINE und OFF LINE um |
| **TEST** (offline) | Selbsttest: Kennungszeile aus dem ROM, danach der Zeichenumlauf |
| **PAPIER ▲** (offline) | Papier rückwärts, solange gehalten |
| **PAPIER ▼** (offline) | Wagen nach rechts, Papier vorwärts (Zeilen zu 1/6 Zoll), solange gehalten |
| **TEST + PAPIER ▼** beim Netz-Ein | Hexdump-Modus |

Die Beschriftung der Tasten ist aus dem ROM erschlossen [?]. Eine PE-Lampe schreibt das ROM
nicht; sie wird deshalb nicht gezeigt. Ohne Papier (*Papier da* aus) geht die Firmware OFF
LINE; mit Papier und *ON/OFF LINE* druckt sie weiter.

## Schriftarten und Steuerfolgen

Was die Steuerfolgen am Blatt bewirken, ist **gegen unabhängige Prüfbilder** belegt (jedes Zeichen
an seinem Punkt). Die Folgen schickt der Rechner als Text; der Emulator wertet sie nicht selbst
aus, es ist die Firmware, die sie ausführt.

**K6313** (EPSON-Satz, DIL 13-2 EIN, und ISO-Satz mit den 16-KiB-Abzügen):

| Wirkung | EPSON | ISO |
|---------|-------|-----|
| Fettdruck | `ESC E` | |
| Breitdruck | `ESC W 1` (`ESC SO` bis Zeilenende) | `ESC [ 1 m` (bis Zeilenende) |
| Elite (12 Zeichen/Zoll) | `ESC M` | `ESC [ 1 SP K` bzw. `2 SP K` |
| komprimiert | `ESC SI` (`DC2` oder `ESC P` zurück auf Pica) | `ESC [ 4 SP K` bzw. `3 SP K` (`ESC [ 0 SP K` zurück) |
| Unterstreichen | `ESC - 1` | `ESC [ 4 m` (bis Zeilenende) |
| Zeilenabstand | `ESC 0`, `ESC 1`, `ESC 2`, `ESC 3 n`, `ESC A n`, `ESC J n` | `LF`, `ESC [ n e`, `ESC [ n d` |
| Formularvorschub | `FF` (Länge nach DIL 12-1/12-2: 12, 11, 6 oder 5,5 Zoll) | `FF` (12 Zoll) |

**K6311:** Breitdruck (`ESC [ 1 m`, bis Zeilenende) und Unterstreichen (`ESC [ 4 m`, bis Zeilenende).
Hat ein Zeichen eine eigene Nadel 9 (g, j, p, q, y, Komma, Semikolon, Unterstrich), entfallen die
Unterstreichungsstriche. `ESC [ n K` ohne Leerzeichen kennt das ROM nicht; `ESC [ n SP K` ist
bekannt, ändert den Zeichenabstand aber nicht.

**SD 1157/264:** Normal-, Breit- und Schrägschrift, Tabulator (Vielfache von 8), Formularvorschub und
Zeilenabstand 6/8 lpi sind belegt.

**Nicht belegt** (die Firmware löst etwas aus, das Druckbild ist aber nicht gegen ein Prüfbild
bestätigt): am K6313 **Schrägschrift** (`ESC [ 3 m`), **Hoch- und Tiefschrift** (`ESC S 0/1`),
**Doppeldruck** (`ESC G`), **`ESC C`/`ESC N`** (Formularlänge in Zeilen, Perforationssprung),
Papier zurück für Traktoren (`ESC [ n u`) und die Umschaltung auf den 8-Bit-Zeichensatz; am K6311
**Schrägschrift** und der **Hexdump** (er druckt, aber seine Teilung ist nicht belegt).

## Schnittstellen und Verbindung

Ein Drucker hat **eine** serielle Schnittstelle: **IFSS** oder **V.24**, je nach gewählter
Interface-Kassette (Reiter *Drucker*). Der Reiter *Schnittstellen* zeigt nur diese, mit
Betriebsart *Telnet* oder *RFC 2217*, Rolle *Server* oder *Client*, Host und Port wie bei den
Rechner-Emulatoren. Wechselt man Grundgerät oder Interface-Kassette, behält die Leitung ihre Einstellung
(Port, Rolle, eingeschaltet).

Ausgeliefert: **Telnet-Server auf Port 5000, eingeschaltet.** Im Rechner-Emulator verbindet man dessen Druckerschnittstelle als Client mit
`127.0.0.1` und dem Port. Betriebsart, Rolle, Host und Port sind gesperrt, solange die
Schnittstelle läuft (erst *Beenden*).

**Flusssteuerung (Gastverhalten).** Die Firmware des SD 1157 und des K6316 steuert den Fluss selbst
mit **DC1/DC3** (XON/XOFF): DC1 nach dem Einschalten, DC3 bei Druckbeginn einer Zeile und bei
vollem Puffer (nach etwa 1 000 Zeichen), DC1 wieder bei leerem Puffer und fertigem Druck. Eine
Gegenstelle, die DC3 nicht beachtet, verliert Daten hinter etwa 1 KiB. Am V.24 kommt das erste DC1
erst, wenn eine Verbindung besteht (beim K6316 zusätzlich nur mit gesetztem DIL-Schalter S17,
sonst arbeitet er mit DTR). Offline im Betrieb druckt der SD 1157 den Auftrag zu Ende, gibt aber
kein DC1 mehr aus, bis er wieder online ist. Beim K6313 ist das Protokoll Sache der DIL-Schalter
17-1 und 17-2 (DTR oder XON/XOFF): sein Puffer fasst etwa 570 Zeichen; kurz vor voll sendet er DC3
bzw. nimmt DTR zurück, leer wieder DC1 bzw. DTR. Ein Rechner, der das nicht beachtet, verliert
ganze Zeilen.

Welche Einstellung zu welchem Rechner passt, steht im folgenden Abschnitt.

**DTR braucht RFC 2217.** *Telnet* überträgt nur Zeichen, keine Leitungen: über Telnet sieht der
Rechner-Emulator das DTR des Druckers nie. Mit *Telnet* daher XON/XOFF einstellen (K6313: 17-1
ON, K6316: S17 **und S18**), für das DTR-Protokoll beide Seiten auf *RFC 2217* stellen (Drucker
Server, Rechner Client).

**K6316 am V.24 mit XON/XOFF braucht S18 (Vollduplex).** Ohne S18 arbeitet die Firmware im
Halbduplex: vor jedem DC1/DC3 setzt sie RTS und wartet, bis die Gegenstelle mit CTS antwortet.
Ein Rechner am Nullmodem tut das nicht, und der Drucker bleibt nach dem ersten vollen Puffer
stehen.

**Zeilen über 80 Zeichen** (K6314: über 136) bricht der K6313 um; der K6316 meldet sie als Fehler (DC4) und hält
an — das ist Verhalten der Original-Firmware.

**Prüfen ohne Rechner-Emulator:** `tools/drucker/druckprobe.py` schickt eine bekannte Datei (40
nummerierte Zeilen) wie ein Rechner, mit XON/XOFF oder DTR, über Telnet oder RFC 2217, und prüft
danach das Blatt (alle Zeilen da, keine Zeichen verloren). `--geraet k6313 --interface v24 --fluss dtr` lässt einen
Drucker im Werkzeug selbst laufen; `--ziel 127.0.0.1:5000 --fluss xon --transport telnet` schickt
an einen laufenden K1520 Printer (dort ist das Blatt anzusehen). `--help` zeigt alles.

### Den K6313 an die Rechner-Emulatoren anschließen

Erprobt am 19./20.11.2026: ein Rechner-Emulator druckt `LIESMICH.TXT` seiner Systemdiskette mit `PIP LST:=LIESMICH.TXT` (am PC 1715
mit SCP mit Strg+P und `TYPE`, mit CP/A auch aus TP) auf einen K6313-Emulator. Geprüft wurde, dass jedes gesendete Zeichen
ankommt, dass jede Zeile gedruckt wird und dass der Rechner bei vollem Puffer anhält.

| Rechner, System | Anschluss am Rechner (Reiter *Schnittstellen*) | Drucker-Variante | Protokoll (DIL 17-1) | Betriebsart beider Seiten | Ergebnis |
|---|---|---|---|---|---|
| A5120, CP/A | **DFÜ/V.24 (X6)** | K6313 (V.24) | **DTR** (OFF) | **RFC 2217** | druckt vollständig |
| A5120, CP/A | DFÜ/V.24 (X6) | K6313 (V.24) | XON/XOFF (ON) | Telnet | **bricht ab**: CP/A beachtet DC3 nicht |
| A5120, SCPX 1.7, `SEPR` **I** (Vorgabe) oder **K** | **Drucker (X3)** | K6313 (IFSS) | **XON/XOFF** (ON) | Telnet | druckt vollständig; Drucker **nach** dem Verbinden einschalten (siehe *Reihenfolge*) |
| A5120, SCPX 1.7, `SEPR` **1** | **DFÜ/V.24 (X6)** | K6313 (V.24), **RTS/CTS-Brücke** am Drucker | **DTR** (OFF) | **RFC 2217** | druckt vollständig (siehe *Druckerkabel*) |
| A5120, SCPX 1.7, `SEPR` 1 | DFÜ/V.24 (X6) | K6313 (V.24) | XON/XOFF (ON) | Telnet | **verliert Zeilen**: dieser Treiber beachtet DC3 nicht |
| PC 1715, CP/A 1715 (auch aus TP) und SCP 1715 | **Drucker (X4)** | K6313 (V.24), **RTS/CTS-Brücke** am Drucker | **DTR** (OFF) | **RFC 2217** | druckt vollständig (die Brücke ist hier nicht zwingend, aber richtig, siehe *Druckerkabel*) |
| PC 1715W, SCP 3.0 | **Drucker (X4)** | K6313 (V.24), **RTS/CTS-Brücke** am Drucker | **DTR** (OFF) | **RFC 2217** | druckt vollständig; **ohne Brücke nimmt der Drucker nichts an** |
| PC 1715 | Drucker (X4) | – | XON/XOFF | – | **geht nicht**: an X4 kommt nichts zurück (der Empfänger gehört der Tastatur) |
| K8915, SCPX 8915 „V24 (XON/XOFF)“ | **Drucker/IFSS1 (X3)** | K6313 (IFSS) | **XON/XOFF** (ON) | Telnet | druckt vollständig |
| P8000, OS/M 3.0 (8-Bit-Teil) | **tty3 PRINTER** | K6313 (V.24) | DTR (OFF) | RFC 2217 | druckt vollständig |
| P8000, OS/M 3.0 | tty3 PRINTER | K6313 (V.24) | XON/XOFF (ON) | Telnet | druckt vollständig |
| PRG 710, SCPX 1.5 | **V.24 (X4)** | K6313 (V.24) | DTR (OFF) | RFC 2217 | druckt vollständig |
| PRG 710, SCPX 1.5 | V.24 (X4) | K6313 (V.24) | XON/XOFF (ON) | Telnet | druckt vollständig |
| PRG 710-1, SCPX 1.7 | **V.24 (X4)** | K6313 (V.24) | DTR (OFF) oder XON/XOFF (ON) | RFC 2217 bzw. Telnet | druckt vollständig |

**DTR braucht RFC 2217 auf beiden Seiten.** Telnet überträgt keine Leitungen; das Belegt-Signal des Druckers käme nie an,
und der Rechner schreibt in den vollen Puffer. XON/XOFF geht über Telnet und über RFC 2217.

**Die DIL-Schalter am K6313** (Reiter *Einstellungen ▸ DIL-Schalter*; ab Werk 9600 Bd, 7 Datenbits, ungerade Parität, DTR):

* **Protokoll 17-1**: OFF = DTR, ON = XON/XOFF, nach der Tabelle oben. 17-2 bleibt OFF.
* **Baudrate 14-2/15-1/15-2**: 9600 Baud, wie ab Werk; alle oben genannten Systeme senden mit 9600 Bd.
* **Format**: Die Systeme der Tabelle senden 8 Datenbits ohne Parität (CP/A, SCP 1715, SCP 3.0, SCPX 8915: 8N1; SCPX am PRG und OS/M: 8N2; Ausnahme SCPX am A5120 mit `SEPR` I: 7O1).
  Am Drucker deshalb **18-1 ON** (8 Datenbits) und **16-1 ON** (ohne Parität); 18-2 kann OFF bleiben („mindestens 1“
  Stoppbit nimmt auch 2 an). Der Emulator reicht die Zeichen zwar auch bei falschem Format weiter (die Parität ist nicht
  nachgebildet), am Gerät aber nicht. Was beide Seiten eingestellt haben, zeigt der **Monitor** („Format 9600 Bd 8N1“).
* Der Rest bleibt wie ab Werk: 5-2 ON (sonst startet der K6313 nicht), 13-2 ON (Steuercodes EPSON), 7-1/7-2 OFF (die
  Dateien enden ihre Zeilen mit CR LF).

**So wird verbunden:** Der Drucker ist *Server* (ab Werk Port 5000). Im Rechner-Emulator wird der Anschluss aus der Tabelle
im Reiter *Schnittstellen* auf dieselbe Betriebsart, Rolle *Client*, Host `127.0.0.1` und diesen Port gestellt und mit
*Verbinden* gestartet. Beim K8915 vorher den Rx/Tx-Loop (Prüfstecker) abschalten. Ohne Prüfstecker meldet sein Selbsttest beim
Einschalten „DIAGNOSTIC … SIO“; nach Return läuft er normal weiter.

**Reihenfolge.** Der K6313 sendet DC1 („bereit“) nur einmal, beim Einschalten. Am **V.24** wartet er damit, bis die
Gegenstelle CTS gibt, also bis zur Verbindung. Am **IFSS** geht es sofort hinaus; ist der Rechner dann noch nicht verbunden,
geht das DC1 ins Leere (im Monitor: `✗ verfallen <DC3><DC1>`). Die meisten Systeme der Tabelle stört das nicht. **SCPX am
A5120** (`SEPR` I und K) wartet aber vor dem ersten Zeichen auf genau dieses DC1: Es sendet ein DEL und bleibt sonst stehen.
Dann gilt: erst im Rechner verbinden, danach den Drucker einschalten bzw. aus- und wieder einschalten.

**SCPX am A5120 und `SEPR`.** Das Programm `SEPR` auf der SCPX-Diskette stellt die Druckerschnittstelle des BIOS ein (`X` =
nur für das laufende System, `A`–`D` = auf die Systemdiskette):

* **I** (Vorgabe): „SD 1152/57 K6311/12/13/14/16, ISO/IFSS/7 Bit/9600 Baud“, über *Drucker X3*. Am K6313 die Werksvorgabe
  (7 Datenbits, ungerade Parität) und **17-1 ON** (XON/XOFF). 13-2 darf ON (EPSON) oder OFF (ISO-Befehlssatz) stehen.
* **K**: „K6313/14 EPSON/IFSS/8 Bit/9600 Baud“, über *Drucker X3*. Am K6313 zusätzlich **16-1 ON** und **18-1 ON** (8N1).
* **1**: „9600 Baud V24-Drucker (8 Bit/2 Stopbit)“, über *DFÜ/V.24 X6*. Am K6313 **16-1 ON**, **18-1 ON**, **17-1 OFF**
  (DTR). Dazu die Brücke im Druckerkabel, siehe unten.

### Das Druckerkabel und die Brücke

Am Gerät verbindet ein **Nullmodemkabel** Rechner und K6313 (V.24). Die Kabelbeschreibung „K8924 auf K6313“, beide 26-polig,
Steckerbelegung am K6313:

| Rechner | | K6313 |
|---|---|---|
| 102 Masse | — | A1 (und B1) 102 |
| 103 Sendedaten | → | B4 104 Empfangsdaten |
| 104 Empfangsdaten | ← | A3 103 Sendedaten |
| 105 RTS | → | B6 106 CTS |
| 106 CTS | ← | A5 105 RTS |
| 108 DTR | → | A7 107 DSR |
| 107 DSR | ← | B8 108 DTR (Belegt-Signal des Druckers) |

Genau diese Kreuzung macht der Emulator, wenn **beide Seiten RFC 2217** benutzen: Die DTR des Druckers kommt beim Rechner als
DSR (und DCD) an, seine RTS als CTS. Am **PC 1715 und PC 1715W** hat der Drucker-Stecker X4 nur 102, 103 und 106: Der Rechner
liefert dem Drucker weder RTS noch DTR. Das Kabel „PC1715 auf K6313“ überbrückt deshalb am K6313-Stecker A5–B6 und A7–B8 (wie
unten). Die DTR des Druckers (B8) gehört dazu auf 106 des Rechners; den letzten Schritt macht der Emulator selbst. Im Emulator
also auch hier am Drucker die **RTS/CTS-Brücke** einschalten. SCP 3.0 am PC 1715W setzt die (nicht herausgeführten) Leitungen
nie und braucht sie zwingend. CP/A 1715 setzt sie, dort geht es auch ohne. **Telnet** überträgt gar keine Leitungen. Das entspricht einem Kabel
nur mit Daten und Brücken an beiden Enden: Jede Seite sieht die andere immer „bereit“, deshalb geht dort nur XON/XOFF.

**Brücke am Drucker (PC 1715/1715W, SCPX `SEPR` 1).** Hier kommen RTS und DTR des Rechners nie an (PC 1715: nicht herausgeführt, SCPX `SEPR` 1: nie gesetzt). Mit dem Kabel oben sähe der K6313
dann weder CTS noch DSR und nähme nichts an. Am Gerät wird deshalb **am K6313-Stecker überbrückt**: A5 (105 RTS) mit B6
(106 CTS) und B8 (108 DTR) mit A7 (107 DSR). Die DTR des Druckers (B8) geht weiter zum Rechner (107 DSR), damit der Rechner
beim vollen Puffer anhält. Im Emulator entspricht das dem Haken **RTS/CTS-Brücke** im Reiter *Schnittstellen* **des
Druckers**: RTS → CTS und DTR → DSR/DCD am eigenen Stecker. Über RFC 2217 geht die DTR trotzdem zum Rechner. Die
Einstellungen also:

* Drucker: K6313 (V.24), DIL 16-1 ON, 18-1 ON, 17-1 OFF; Reiter *Schnittstellen*: **RFC 2217**, Server, **RTS/CTS-Brücke an**.
* A5120: `SEPR` → `X` (oder Laufwerk) → `1`; Reiter *Schnittstellen*: **DFÜ/V.24**, **RFC 2217**, Client, `127.0.0.1`, Port
  des Druckers.
* PC 1715/1715W: Reiter *Schnittstellen*: **Drucker**, **RFC 2217**, Client, `127.0.0.1`, Port des Druckers.

Für alle anderen Zeilen der Tabelle (A5120 mit CP/A, K8915, P8000, PRG 710/710-1) bleibt die Brücke **aus**.

### Den K6316 und den SD 1157 anschließen

Erprobt am 20.11.2026 wie beim K6313 (`LIESMICH.TXT` der Systemdiskette, `PIP LST:=…` bzw. am PC 1715 mit SCP Strg+P und
`TYPE`), beide Programme bei **Echtzeit**, K6313/K6316/SD 1157 zusätzlich bei 2 ×, 5 × und 10 × (siehe *Tempo*). Anschlüsse am Rechner, Betriebsart und Brücke wie in der Tabelle des K6313; was
abweicht, steht hier.

**K6316 (V.24).** Druckt an allen Rechnern vollständig: A5120 mit CP/A und mit SCPX `SEPR` 1 (DFÜ/V.24 X6), PC 1715
(CP/A 1715, SCP 1715) und PC 1715W (Drucker X4, mit RTS/CTS-Brücke), P8000 OS/M (tty3 PRINTER), PRG 710 und 710-1 (V.24 X4).
DIL-Schalter:

* **S18 EIN (Vollduplex) immer.** Ohne S18 setzt der K6316 sein RTS nie. Der PRG 710, der PC 1715 und der PC 1715W sehen dann
  kein CTS und senden **gar nichts**; mit XON/XOFF bliebe der Drucker zudem nach dem ersten vollen Puffer stehen.
* **Protokoll S17:** AUS = DTR (mit **RFC 2217**), EIN = XON/XOFF (mit Telnet). XON/XOFF geht am P8000 und am PRG 710/710-1;
  am A5120 mit CP/A **nicht** (CP/A beachtet DC3 nicht, der Drucker verliert fast alles), am PC 1715 nicht (X4 empfängt nicht).
* Baudrate S24–S26 alle AUS = 9600 Bd. Die V.24-Firmware programmiert 8N1; Rechner mit 8N2 (SCPX am PRG, OS/M) passen dazu.
* Zeilen über 80 Zeichen druckt die V.24-Firmware nur bis Spalte 80, der Rest der Zeile entfällt (Gastverhalten).

**K6316 (IFSS).** An *Drucker X3* des A5120 (SCPX, `SEPR` I) und *Drucker/IFSS1 X3* des K8915, Protokoll ist hier immer
XON/XOFF, Telnet. Er druckt, **bis eine Zeile länger als 80 Zeichen ist**: Dann meldet die Firmware einen Fehler (DC4) und
hält an (Gastverhalten). Die `LIESMICH.TXT` beider Disketten hat eine solche Zeile (KERMIT, 83 bzw. 84 Zeichen); bis dorthin
kommt alles richtig. Die IFSS-Firmware programmiert fest **7O1**: passend zu SCPX `SEPR` I am A5120. Der K8915 sendet 8N1 —
der Emulator reicht das durch, am Gerät gäbe es Paritätsfehler. Der Puffer fasst nur 160 Zeichen, das DC3 kommt bei 12 freien:
Das ist der knappste der vier Drucker, siehe *Tempo*.

**SD 1157/264.** Über **IFSS** (Schalterblock IFSS) am A5120 mit SCPX (`SEPR` I, Drucker X3, Drucker **nach** dem Verbinden
einschalten) und am K8915 (Drucker/IFSS1 X3): vollständig und fehlerfrei. Über **V.24** kommen an allen Rechnern alle
Zeichen und alle Zeilen an (DTR mit RFC 2217 wie XON/XOFF mit Telnet, am PC 1715/1715W mit Brücke), aber **etwa alle vier
Zeilen fehlt ein einzelnes Zeichen** im Druck. Das ist Verhalten der Original-Firmware, am Gerät ebenso: Am V.24 sendet
der SD 1157 sein DC3 („voll“) nur ein einziges Mal und gibt danach mit jedem verarbeiteten Zeichen DC1. Ein Rechner, der
sich daran hält, füllt den Puffer bis zum Überlauf, und das nächste Zeichen geht verloren (am IFSS tritt das nicht auf).
Für fehlerfreie Ausdrucke deshalb **IFSS** wählen. Die Firmware programmiert am V.24 7N1, am IFSS 8N1; DIL-Schalter hat der SD 1157 im
Emulator nicht.

### Den K6311 anschließen

Erprobt am 22.11.2026 wie oben, bei Echtzeit. Schalter siehe *K6311* unter *Bedienfeld und Einschalttests*.

**K6311 (V.24)** druckt an allen Rechnern vollständig: A5120 mit CP/A und mit SCPX `SEPR` 1 (DFÜ/V.24 X6), PC 1715
(CP/A 1715, SCP 1715) und PC 1715W (Drucker X4, jeweils mit **RTS/CTS-Brücke**), P8000 OS/M (tty3 PRINTER), PRG 710 und 710-1
(V.24 X4). Werkseinstellung **DTR** (S2.7 EIN) mit **RFC 2217**; XON/XOFF (S2.7 AUS, S2.8 EIN) mit Telnet geht am P8000 und am
PRG 710/710-1. Zeilen über 80 Zeichen bricht er um. Der vorgegebene Abzug druckt nationale Zeichen: `[` und `]` erscheinen als
Ä und Ö.

**K6311 (IFSS)** an *Drucker X3* des A5120 (SCPX `SEPR` I, Drucker **nach** dem Verbinden einschalten) und *Drucker/IFSS1 X3*
des K8915: druckt richtig, bis eine Zeile **länger als 80 Zeichen** ist. Die IFSS-Firmware bricht sie zwar um, meldet aber einen
*Operationsfehler* und sendet beim nächsten Mal DC4 statt DC1 (Manual Abschn. 7.5). Wie es weitergeht, entscheidet der Rechner:

* **SCPX am A5120** fragt mit `ESC [ 5 n` nach dem Status; der Drucker antwortet mit `ESC [ 4 n` und löscht den Fehler. SCPX
  wartet danach auf einen **Tastendruck**, dann druckt es weiter.
* **SCPX am K8915** fragt nicht nach; der Drucker bleibt stehen. Abhilfe: Zeilen auf 80 Zeichen begrenzen.

Die `LIESMICH.TXT` beider Disketten hat eine solche Zeile (KERMIT, 83 bzw. 84 Zeichen).

**Fazit für die Wahl:** Für die Rechner mit IFSS-Drucker (A5120 SCPX, K8915) den **SD 1157 (IFSS)** oder den **K6313 (IFSS)** (K6311 und K6316 am IFSS nur mit Zeilen bis 80 Zeichen);
für alle Rechner mit V.24 den **K6313**, den **K6316 (V.24)** mit S18 EIN oder den **K6311 (V.24)**.

## Ausgabe: PDF und Drucken

* **Papier.** PDF und Ausdruck haben das eingelegte Papierformat (Reiter *Drucker*), eine Seite je
  Papierlänge, die Schrift in Originalgröße. Leselinien kommen mit, das Lochband des
  Endlospapiers nicht.
* **Blatt als PDF speichern** (`Strg+Umschalt+D`) schreibt eine Datei mit einer Seite je
  Papierlänge; die Seite ist genau das Papier. Die Punkte sind ein Rasterbild mit 300 dpi in Schwarz-Weiß: eine dicht beschriebene Seite kostet einige hundert Kilobyte, und das PDF lässt sich auch mit vielen Seiten zügig ansehen. Leere
  Seiten am Ende entfallen.
  **Der Text steht mit im PDF**: unsichtbar über dem Bild, an der Stelle der gedruckten Zeichen. Man kann ihn markieren,
  kopieren und durchsuchen, und ein Vorleseprogramm liest ihn zeilenweise vor (das PDF ist getaggt; Bild und Leselinien
  sind als Schmuck markiert). Er wird nicht aus dem Bild erkannt, sondern beim Drucken mitgeschrieben: die Firmware holt
  jedes Zeichen aus ihrem Zeichengenerator, und der Emulator merkt sich, welches. Deshalb stimmt er Zeichen für Zeichen,
  auch bei Breit- oder Fettdruck, und nationale Zeichen kommen richtig heraus (z. B. Ä Ö Ü ß beim K6313 mit deutschem
  Zeichensatz). Grafik und noch nicht zugeordnete Zeichen (Kyrillisch außer den Versalien des K6316, Grafikzeichen)
  erscheinen als „�“. Text, der vor dem letzten *Blatt leeren* gedruckt wurde, ist mit dem Blatt weg.
  Tabellen und Einzüge bleiben beim Kopieren aus dem PDF erhalten in Betrachtern, die den hinterlegten Zeilentext
  auswerten (z. B. Evince, Okular, Acrobat). Betrachter auf Grundlage von pdfium (Chrome, Edge) fassen mehrere
  Leerzeichen zu einem zusammen; dafür gibt es *Text kopieren* (unten).
* **Text kopieren** (*Datei ▸ Text kopieren* oder Rechtsklick auf das Blatt) legt denselben Text als Klartext in
  die Zwischenablage: Zeile für Zeile, mit Einzug, größere Zeilenabstände als Leerzeilen (höchstens zwei, ein
  Seitenvorschub ergibt also keine Seite voller Leerzeilen). Ohne Tastenkürzel.
  Der Speicherdialog öffnet beim ersten Mal den Arbeitsordner (`Dokumente/K1520emu`, wie die
  Disketten), danach den Ordner, in dem zuletzt ein PDF gespeichert wurde.
* **Blatt drucken** (`Strg+Umschalt+P`) schickt je Seite ein verlustfreies Rasterbild mit 300 dpi. Es öffnet den Druckdialog des Betriebssystems, mit dem
  Papierformat und der Ausrichtung des Geräts vorgewählt (sonst nähme das System seine Vorgabe,
  oft US Letter). Das Papier wird gleichmäßig in den bedruckbaren Bereich eingepasst (ein
  Drucker kann nicht bis an die Kante drucken), also ein wenig verkleinert; wird im Dialog ein
  anderes Papier gewählt, wird darauf eingepasst.
* **Blatt leeren** (`Strg+Umschalt+L`) löscht das Blatt; die Papierlage bleibt. Speichern Sie es
  vorher als PDF: das Blatt wird nicht mit der Konfiguration gesichert.

## Was nachgebildet ist und was nicht

Ehrlich gesagt, wie genau:

* **Druckbild.** Selbsttest und Text stimmen bei allen vier Typen **Punkt für Punkt** mit dem
  Zeichengenerator im jeweiligen ROM überein, vor- und rückwärts gedruckte Zeilen eingeschlossen.
  Das ist gegen unabhängig aus dem ROM berechnete Bilder geprüft, nicht gegen ein Foto eines
  echten Geräts.
* **Hardware.** Beim **SD 1157** und **K6316** liegen Quelle bzw. Schaltplan vor. Beim **K6313**
  ist die Hardware aus der Firmware und Teilen des Plans erschlossen, beim **K6311**
  **ausschließlich aus dem ROM erschlossen [?]**: es gibt weder Schaltplan noch Handbuch. Was
  dort mit [?] steht (Tastenbeschriftung, Lampenrollen, Abmessung Pica, Abgleich zwischen Vor- und
  Rückwärtszeile), ist Annahme.
* **Zeilenversatz vor/zurück.** Die absolute Flugzeit des Kopfes ist unbekannt; der Abgleich
  zwischen vor- und rückwärts gedruckten Zeilen ist gewählt, damit beide deckungsgleich liegen.
  Beim K6313 haben Rückwärtszeilen je nach Schrift einen kleinen Ursprungsversatz (einige Pixel,
  Ursache offen).
* **K6313, Abzug 53538500** (neue Platine): die Nadelfreigabe `/PC` ist **nicht nachgebildet**
  (ihre Polarität ist je Platine verschieden und nicht aus einem Plan lesbar). Folge: die erste
  Zeile nach dem Netz-Ein trägt Fremdpunkte; ab der zweiten Zeile stimmt das Bild.
* **IFSS-Kassette** des K6313/K6311: es gibt keinen Plan; ihre Wirkungsweise (Pegelwandlung,
  fest aktive Steuerleitungen) ist aus dem ROM erschlossen [?].
* **Summer** (BEL 0,3 s, Papierende 3 s; leise und schnarrend wie ein kleiner Piezo-Summer: 600 Hz mit Resonanz bei etwa 3 kHz): beim **K6313/K6314** über die Tonausgabe des
  Rechners zu hören (*Drucker ▸ Summer hörbar*, ohne Tastenkürzel; abschaltbar am Gerät mit DIL 6-2). Zu hören
  nur bei einem Tempo von 1x bis 10x; schneller als Echtzeit klingt er entsprechend höher, bei *unbegrenzt* ist er
  stumm. SD 1157, K6316 und K6311: kein Summer nachgebildet.
* **Nicht nachgebildet:** Centronics und IFSP, die zweite Bahn des SD 1157/267, Farbband und
  Typenrad. Abzüge, die nur Centronics sprechen, oder deren Zeichenerzeugung anders aufgebaut ist
  (`37239503`, `36539211`, `5c53a001`), stehen nicht im Katalog.

## Fehlersuche

* **Das Programm startet nicht und nennt `drucker_roms.yaml`.** Der Katalog fehlt oder ist
  unbrauchbar. `k1520printer --paths` zeigt, wo gesucht wird; mit `K1520_PRINTER_ROMS` kann man
  Datei oder Ordner vorgeben. Bei einem Schemafehler steht Datei, Zeile und Eintrag in der
  Meldung (zum Beispiel eine falsche Prüfsumme nach einer Handänderung).
* **Es wird nichts gedruckt.** Lampe ONLINE aus? Dann im Bedienfeld ONLINE einschalten (SD 1157)
  bzw. ON/OFF LINE drücken. *Papier da* gesetzt? Ist der Drucker noch nicht in der Grundstellung (Wagen
  synchronisiert, ONLINE leuchtet)? Das dauert nach dem Einschalten Sekunden (K6316 etwa 8 s).
* **Der Rechner-Emulator verbindet nicht.** Läuft die Schnittstelle des Druckers (Knopf *Beenden*
  statt *Starten* im Reiter)? Stimmt der Port (ab Werk 5000)? Ist im Rechner-Emulator die
  Druckerschnittstelle als Client auf diesen Port eingestellt?
* **Nach dem ersten Zeichen bleibt der SD 1157 stehen.** Dann läuft vermutlich der *Original-Abzug*
  (siehe *Die Speicherkassette (EPROM-Wahl)*); den Satz *repariert* wählen.
* **Daten gehen verloren.** Die Gegenstelle beachtet DC3 nicht (siehe *Flusssteuerung*) oder die
  Baudrate stimmt nicht; beim K6313 prüfen Sie die DIL-Schalter für Baudrate und Protokoll.
* **TEST oder ein Einschalttest tut nichts.** *Drucker ▸ Selbsttest* benutzen; von Hand siehe
  *Bedienfeld und Einschalttests* (SD 1157: offline einschalten; K6316/K6313: Taste ab dem Netz-Ein
  halten).
* **K6313 startet nicht.** Der DIL-Schalter 5-2 muss EIN sein.
* **Zeichen sehen falsch aus (Umlaute, Sonderzeichen).** Der Zeichensatz kommt aus dem EPROM-Satz
  und beim K6313 zusätzlich aus den DIL-Schaltern 8-1 bis 9-2; K6311: siehe *Die Speicherkassette (EPROM-Wahl)*.

## Tastenkürzel

Alle Kürzel tragen Strg+Umschalt.

| Kürzel | Wirkung |
|---|---|
| Strg+Umschalt+D | Blatt als PDF speichern |
| Strg+Umschalt+P | Blatt drucken |
| Strg+Umschalt+Q | Beenden |
| Strg+Umschalt+N | Netzschalter |
| Strg+Umschalt+R | Neustart (Netz aus und ein) |
| Strg+Umschalt+L | Blatt leeren |
| Strg+Umschalt+B | Blatt einpassen |
| Strg+Umschalt+F | Blatt folgen |
| Strg+Umschalt+H | Handbuch |

## Aufruf

`bash run_k1520printer.sh` startet das Programm. Zusätzlich:

* `--instance NAME` öffnet eine zweite, eigene Konfiguration (`k1520printer-NAME.yaml`) neben der
  ersten, so lassen sich mehrere Drucker nebeneinander betreiben,
* `--config DATEI` legt die Konfigurationsdatei fest,
* `--paths` zeigt die aufgelösten Pfade (Bibliothek, Vorgaben, Suchweg des EPROM-Katalogs).

Gespeichert werden Grundgerät, Interface-Kassette, Speicherkassette, Schnittstellen, Tempo, Ansicht und Fenster.

## Die anderen Werkzeuge

K1520 Printer gehört zur selben Familie wie die übrigen Programme:

* die **Rechner-Emulatoren** (`a5120emu`, `k8915emu`, `prg710emu`, `pc1715emu`, `p8000emu`,
  `mc80emu`): sie schicken ihre Druckerausgabe über Telnet oder RFC 2217 an diesen Drucker,
* **k1520DiskTool**: Dateien auf Disketten und Plattenabbildern,
* **K1520 Kermit**: Dateiaustausch mit der WEGA des P8000.

Jedes Programm hat sein eigenes Handbuch.

*Datei ▸ DiskKatalog starten* öffnet die Verwaltung der Diskettenarchive als eigenes Programm.
