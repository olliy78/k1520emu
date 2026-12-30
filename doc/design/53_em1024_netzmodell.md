# Entwurf 53: Netzmodell der EM1024/MMU — die Platine Baustein für Baustein im Emulator

Stand 2026-12-26, **N0 bis N6 umgesetzt** (Ergebnisse in 8.1 bis 8.9).  Reihenfolge der Schritte nach einer Änderung, alle Werkzeuge und Aufrufe: mutos8k `em1024mmu/doc/werkzeuge.md`.  **N6 fand einen Schaltungsfehler: SN ohne Latch (8.6), in der Schaltung behoben.**  Baut auf `42_em1024.md` (EM1024) und `52_em1024_mapper.md` (Mapper) auf.
Schaltung: Projekt mutos8k, `em1024mmu/` (Netzliste `schaltung/em1024mmu.net`, GAL-Quellen `gal/*.pld`).

## 1. Ziel

Vor dem Bau der Platine soll **echte Software** (Prüfprogramme, dann MUTOS) auf der **echten Verdrahtung** laufen.  Gefunden werden sollen
Verdrahtungsfehler, falsche GAL-Gleichungen, falsche Polaritäten, Treiberkonflikte und Unterschiede zwischen Platine und Verhaltensmodell `EM`.

Entscheidungen des Projektinhabers (2026-12-22): Bausteinmodell im Emulator in C++; Verdrahtung und GAL-Logik werden **von Python als C++ erzeugt**
und mitkompiliert, der Emulator liest keine Netzliste.

**Nicht Ziel:** Analogverhalten (Reflexionen, Masseversatz, Treiberlast), Ersatz der Laufzeitrechnung, Ersatz von `EM` im Alltag.

## 2. Grundidee: das Netzmodell läuft als Schatten mit

`EM` bleibt die Karte der Maschine und führt.  Das Netzmodell bekommt **dieselben Buszyklen**, und nach jedem Zyklus wird verglichen.

```
 U880 --Zugriff--> K1520Bus --> EM (Verhaltensmodell, führt) --Daten--> U880
                                 |  U8001-Kern sitzt in EM
                                 | jeder Zyklus: Art, Adresse, Daten, Status
                                 v
                              Adapter --Pegelfolgen an X1, X2 und U401--> Netzmodell
                                 ^                                           |
                                 +------ Vergleich: Daten, /MEMDI, /VI ... --+
```

Warum so und nicht als austauschbare Karte: Debugger, Save-State und Oberfläche greifen tief in `EM` hinein; als Schatten muss davon nichts
geändert werden.  Die Maschine läuft auch bei einem Fehler im Netzmodell richtig weiter, und die erste Abweichung ist sofort sichtbar statt erst
als Absturz des Gastes.  Stimmt jeder Lesezugriff überein, wäre der Lauf mit dem Netzmodell als führender Karte derselbe gewesen.  Ausgenommen ist
nur, was der Schatten nicht zurückmeldet: Wartezyklen (§6).

## 3. Teile

| Teil | Ort | Herkunft |
|---|---|---|
| Generator `cpp.py` | mutos8k, `tools/em1024/` | von Hand; benutzt die vorhandenen Leser `netzliste.py` und `gal.py` |
| `em1024_netz.gen.{h,cpp}` | a5120emu, `core/cards/em_netz/` | **erzeugt**, eingecheckt |
| Bausteinmodelle und Simulationskern | a5120emu, `core/cards/em_netz/` | von Hand |
| Adapter und Vergleich | a5120emu, `core/cards/em_netz/` | von Hand |

* **Eingecheckt**, weil der Emulator ohne das Projekt mutos8k bauen muss (CI, Windows).  Kopf der Datei: Prüfsumme von `.net` und `.pld`.
  Ein Wächter in mutos8k erzeugt neu und vergleicht; ohne Emulator wird er übersprungen.
* Eigene Bibliothek, CMake-Schalter `K1520_EM_NETZ` (Vorgabe an für Tests, **nicht** in `libk1520core.so`).  Der normale Emulator wird weder größer noch langsamer.

### 3.1 Was erzeugt wird

* Netze als Nummern mit den Namen aus der Netzliste (`N_NIORD`), dazu eine Namenstabelle für Meldungen.
* Je Schaltkreis eine Instanz mit der Pinzuordnung als Konstanten, z. B. `Hct74 U207{{N_NA29R, N_VCC, N_A29CLK, ...}}`.
* Je GAL eine Funktion aus den **zurückgelesenen Sicherungen des `.jed`** (`gal.Jedec`), nicht aus den Gleichungen: simuliert wird, was gebrannt wird.
* Pull-up/Pull-down je Netz; 33-Ohm-Widerstände und Brücken in Vorgabestellung werden zu einem Netz zusammengefasst.
* Je Netz die Liste der Bausteine, die es lesen.

Unbekannte Bauteiltypen sind ein **Fehler des Generators**, keine stille Auslassung.  Kondensatoren, LEDs und Messstifte stehen in einer ausdrücklichen Ausnahmeliste.

### 3.2 Bausteinmodelle

74x74, 74x240, 74x244, 74x245, 74x273, 74x573, 74x574, 74HCT646, SRAM 8K/32K x 8, SRAM 512K x 8, RTC 72421, Oszillator, GAL22V10 (Register und Ausgangsstufe),
U855.  Der U855 nutzt innen das vorhandene `Z80PIO`; neu ist nur die Hülle mit den Pins.  Damit entfällt die größte Vereinfachung der Python-Simulation
(PIO ohne Betriebsarten und Interrupt).  Z8001, K1520-Stecker und IDE-Stecker sind keine Bausteine, sondern Anschlüsse des Adapters.

### 3.3 Simulationskern

* Pegel je Netz: L, H, **unbestimmt**, dazu Treiberstärke stark / Pull / keiner.  Zwei starke Treiber mit verschiedenem Pegel = Konflikt, gemeldet mit Bausteinen und Pins.
* Ein nicht getriebenes Netz ohne Pull ist **unbestimmt**, es hält nicht den alten Pegel.  Die Python-Simulation hält ihn und hat dadurch schon einen Fehler
  verdeckt (`/RDY` ohne Pull-up blieb L, gefunden 2026-12-22).
* Ereignisgesteuert: nur Bausteine neu rechnen, an deren Eingängen sich etwas geändert hat, bis Ruhe herrscht.  Rückkopplungen (`NIORD`, `LH`) verlangen das;
  ein fester Durchlauf in einer Reihenfolge reicht nicht.  Obergrenze der Durchläufe, danach Fehler „schwingt“.
* **Zwei Betriebsarten desselben Kerns:** *Einheitsverzögerung* (für lange Läufe) und *mit Laufzeiten* (§7).

## 4. Adapter

Der Emulator arbeitet mit Zugriffen, nicht mit Flanken.  Der Adapter macht aus jedem Zugriff eine Pegelfolge nach Datenblatt.

| Zugriff im Emulator | Pegelfolge |
|---|---|
| `EM::memRead/memWrite`, `drivesMemdi` | U880-Speicherzyklus an X1: Adresse, `/MREQ`, `/RD` bzw. Daten und `/WR` |
| `EM::ioRead/ioWrite` | U880-E/A-Zyklus; AB8..15 aus `K1520Bus::ioAddress()` |
| `EM::onU880M1` | M1-Zyklus mit Refresh |
| `getVector`, `onRETI` | Quittungszyklus; RETI als Befehlsbytes `ED 4D` in M1-Zyklen |
| `Z8000::read/write` (`Z8kBusCycle`) | U8001-Zyklus an U401: `/AS`, Status, `/MREQ`, `/DS`, mit CLK aus dem Oszillator |
| `Z8000::onMO`, `onBusAck` | Pegel an U401 |
| `EM::reset`, `powerOn` | `/RESET` an X1 |

* `drivesMemdi` und das folgende `memRead` gehören zu **einem** Zyklus und dürfen nur einmal gefahren werden.
* In `EM` ist dafür eine einzige Schnittstelle nötig (`setSpiegel(EmSpiegel*)`), im Normalfall ein Zeigervergleich je Zugriff.
  Die vorhandenen Debugger-Rückrufe reichen nicht: sie melden weder Quittungen noch alle E/A-Zyklen.
* **Schweigen prüfen:** Zugriffe auf fremde Tore und fremden Speicher gehen wahlweise auch an das Netzmodell.  Es darf dabei weder Datenbus noch `/MEMDI` treiben.
* **Anfangszustand:** Der Schatten startet nur mit Netz-Ein, nicht mitten im Lauf.  Hauptspeicher, Attributspeicher und Tabellen werden einmal aus `EM` in die SRAM-Modelle
  kopiert, weil ihr Inhalt auf der Platine unbestimmt ist.  Laden eines Save-States beendet den Schattenlauf mit Meldung.

## 5. Vergleich

Nach jedem Zyklus:

* **Daten** jedes Lesezugriffs beider Prozessoren, einschließlich Vektor, Status und Fehlerwort;
* **Pegel** `/MEMDI`, `/RDY`, `/INT` und `IEO` an X1; `/VI`, `/NVI`, `/SEGT`, `/RESET`, `/STOP`, `/BUSREQ`, `/MI` an U401;
* **kein Treiberkonflikt**, kein unbestimmter Pegel an einem gelesenen Datenbit oder an einem Takt-/Freigabeeingang.

Nach jeweils N Zyklen und am Ende: Hauptspeicher, Attributspeicher und Tabellen vollständig.  Eine Schreibabweichung, die niemand liest, fiele sonst nicht auf.

Bei Abweichung: Halt mit Zyklus, Soll/Ist, PC beider Prozessoren, den Treibern des Netzes und den letzten 64 Zyklen.  Wahlweise VCD-Datei für GTKWave.

**Bekannte Unterschiede** stehen in einer Tabelle im Code mit Begründung; alles andere ist ein Fehler.  Bisher bekannt:

| Stelle | `EM` | Platine |
|---|---|---|
| Lesen B0H, Bit 3 | 1 | `/SEGT` |
| Lesen B0H, Bit 2 | 1 | Diagnosefassung `mode_diag`: `/WAIT` des Schrittbetriebs |
| Lesen ACH, ADH | FFH | Pull-ups an KD, zu prüfen |
| U8001-E/A-Lesen, nicht getriebene Hälfte | Portadresse | zu messen: Pull-ups an BD, nicht an AD |
| gesperrtes Lesen (Schutz) | FFFFH | Pull-ups, vermutlich FFFFH |
| Fehlerwort vor dem ersten Verstoß | 0000 | unbestimmt |
| Paritätsfehler | Testhaken | nicht vorhanden, `/PE` fest H |

Jede weitere Abweichung wird **einzeln entschieden**: Schaltung falsch, `EM` falsch oder zulässiger Unterschied.  Maßstab sind Originalschaltplan, Handbuch und
Messung am Gerät, nicht das jeweils andere Modell.

## 6. Grenzen

* **Beide Prozessoren laufen befehlsweise nacheinander**, auch im Schatten.  Gleichzeitige Zugriffe an der Grenze zwischen 8- und 16-Bit-Mode brauchen eigene Tests,
  die den Adapter von Hand fahren (verschränkte Zyklen).
* **`/WAIT` und `/RDY` wirken nicht zurück.**  Das Netzmodell darf im Betrieb keinen Wartezyklus verlangen; der Vergleich meldet einen verlangten als Abweichung.
  Der Schrittbetrieb (`mode_diag`) wird nur in Einzeltests geprüft.
* **GIDE und RTC** sind im Emulator eine eigene Karte.  Seit Stufe N5 laufen sie mit; `core/cards/gide` führt und liefert die Daten am IDE-Stecker (8.4).
* Schaltung, Generator und Adapter stammen aus **einer Hand**.  Ein falsch gelesenes Datenblatt bleibt möglich; dagegen stehen die fremden Quellen: `EM` (am Gerät
  gemessen, soweit dort vermerkt), Originalsoftware und die Durchsicht des Schaltplans.

## 7. Laufzeiten

Zwei Werkzeuge, eine Datenquelle `em1024mmu/schaltung/laufzeiten.json` (mutos8k): je Bauteiltyp und Weg kleinster und größter Wert, Setz- und Haltezeit, mit **Datenblatt und Seite**.

1. **Laufzeitrechnung** (Python, statisch): kritische Wege aus der Netzliste, schlechtester Fall gegen den Buszyklus.  **Zuerst**, weil sie die Schaltung noch ändern kann.
2. **Simulation mit Laufzeiten:** Ausgänge ändern sich nach der größten oder der kleinsten Zeit, dazwischen ist der Pegel unbestimmt.  Prüft Setz-/Haltezeiten und findet Spitzen auf Schreib- und Taktleitungen.
   Dafür braucht der Adapter Zykluszeiten in Nanosekunden (U880 2,45 MHz, U8001 4 MHz) statt bloßer Reihenfolge.

Die Simulation findet nur, was in einem Lauf vorkommt.  Der Nachweis bleibt die Rechnung.

### 7.1 Umsetzung N6 (Festlegungen, 2026-12-24)

**Betriebsarten.**  Statt „zwischen kleinster und größter Zeit unbestimmt“ rechnet der Kern mit **bestimmten** Zeiten und wählt sie verschieden:
`lang` (alle größten), `kurz` (alle kleinsten), `ecken` (je Ausgang und Weg gewürfelt: kleinste oder größte), `zufall` (gleichverteilt dazwischen).  Gewürfelt wird je
Netz-Ein und auf Wunsch alle N Zyklen neu, mit Startzahl.  Grund: ein unbestimmter Pegel zwischen min und max macht aus jeder Taktflanke eine unklare Flanke und aus jeder Verzweigung,
die sich wieder trifft, eine unbestimmte Summe; das gäbe Fehlalarme ohne Ende.  So ist jeder Befund ein Fall, den die Datenblätter zulassen.  Der Nachweis für den schlechtesten Fall bleibt `laufzeit.py`.
Unbestimmt wird nur, was das Datenblatt selbst offen lässt: SRAM-Daten zwischen Adresswechsel plus Haltezeit und Zugriffszeit.

**Kern.**
* Zeiteinheit 0,1 ns.  Ohne Zeittabelle bleibt alles wie bisher (Einheitsverzögerung, dieselben Ergebnisse, gleiche Geschwindigkeit).
* **Transportverzögerung mit mehreren ausstehenden Änderungen je Treiber:** eine neue Änderung zum Zeitpunkt T verdrängt nur ausstehende mit Zeit >= T.  Kurze Impulse bleiben sichtbar.
* **Fälligkeit eines Ausgangs** = größtes (letzte Änderung des Eingangs + Weg vom Eingang) über die Wege, die zur Art der Änderung gehören (Abschalten nur `er`/`ohz`, sonst Daten- und Freigabewege),
  mindestens jetzt + kleinster Schritt.  Beispiel SRAM: `/CE` fällt bei 0, `/OE` bei 10: fällig bei max(0+55, 10+30).  Die Wege beschreibt jeder Baustein als Liste (Eingang, Name in `laufzeiten.json`), nicht im Code verstreut.
* `laufe(bis)` rechnet bis zu einem Zeitpunkt, `beruhige()` bis zur Ruhe.  Äußere Treiber können auf einen Zeitpunkt vorgemerkt werden.
* **Prüfungen in den Bausteinen** (nur mit Zeiten): Setz- und Haltezeit an Takt- und Latchflanken, kleinste Impulsbreite an Takt, LE, `/MR`; SRAM `tAS`, `tWP`, `tDW`, `tDH`, Adresswechsel im Schreibimpuls; RTC und IDE ebenso.
  Ein Verstoß wird gemeldet (Zeit, Baustein, Pin, Netz, Soll, Ist), gerechnet wird mit dem Nennverhalten weiter.
* **Überlappung:** Dauer, in der zwei starke Treiber verschiedene Pegel treiben, je Netz mit größter Dauer und den Treibern.  Eigene Liste, kein Verstoß; wird einzeln beurteilt.
* **Schaltspitzen im GAL** (Term A geht aus, Term B an): Beim Eingangswechsel wird die Summe zusätzlich mit unbestimmten wechselnden Eingängen gerechnet; ist sie dann unbestimmt, obwohl sie vorher und nachher gleich ist,
  und speist der Ausgang einen Takt-, Latch- oder Schreibeingang, steht das in einer Hinweisliste.

**Adapter mit Buszeiten.**  Dieselbe Schnittstelle wie `Adapter`, aber Zyklen in Nanosekunden: Takt aus dem Oszillator läuft durch, U8001-Zyklen schließen ohne Pause aneinander an (T1 nach T3), U880-Zyklen nach TGL 37271/01.
CPU-Ausgänge kommen je nach Betriebsart so früh oder so spät, wie das Datenblatt erlaubt; gelesene Daten müssen von der Setzzeit bis zum Ende stehen.  Am Rand geprüft: Daten, `/WAIT`, `/SEGT`, `/RDY`, PIO-Setzzeiten, ATA.

**Gegenproben.**  (1) Die in `lang` beobachteten Ankunftszeiten dürfen die von `laufzeit.py` nie überschreiten; täten sie es, fehlte dort ein Weg.  (2) Verfälschte Zeiten (ein Baustein zu langsam) müssen auffallen.

## 8. Stufen

| Stufe | Projekt | Inhalt | Fertig, wenn |
|---|---|---|---|
| **N0** | mutos8k | `laufzeiten.json` und Laufzeitrechnung | jeder kritische Weg hat eine Reserve oder eine Änderung der Schaltung |
| **N1** | a5120emu | Simulationskern und Bausteinmodelle | je Baustein Einheitstest gegen die Wahrheitstabelle des Datenblatts; Konflikt, unbestimmter Pegel und Schwingen werden gemeldet |
| **N2** | beide | Generator, erzeugtes Netzmodell | dieselben Zyklen in Python- und C++-Simulation: **alle Netze** gleich, wo beide einen bestimmten Pegel haben; Geschwindigkeit gemessen |
| **N3** | a5120emu | Adapter, Schatten, Vergleich | `test_em*.cpp` mit Schatten ohne ungeklärte Abweichung; Fehlerprobe (§9) |
| **N4** | a5120emu | Prüfprogramme `em256adr`, `em256ful`, `em16abl`, dann MUTOS 8000 bis zur Anmeldung; den Mapper prüft ein eigenes Z8001-Programm (Vorlage in `test_em_mapper.cpp`), weil MUTOS 8000 ihn nicht einschaltet | keine ungeklärte Abweichung |
| **N5** | a5120emu | GIDE und RTC am IDE-Stecker | CP/A bootet von GIDE mit Schatten |
| **N6** | a5120emu | Betriebsart mit Laufzeiten | Einzelzyklen und ein Bootabschnitt ohne Verletzung |

**Haltepunkt nach N2:** Die Geschwindigkeit ist bisher **nicht gemessen**.  Reicht sie nicht für einen Boot, laufen lange Läufe nur mit Stichproben
(Schatten für die ersten M Zyklen).  Erst dann lohnt Optimieren.

**Nutzen auch ohne die späten Stufen:** N0 ist für das Layout nötig, N3 schon der wesentliche Gewinn gegenüber der Python-Simulation.

### 8.1 Ergebnisse N0 bis N2 (2026-12-22)

* **N0:** 54 Prüfungen, alle mit Reserve (knappste 5 ns, Interruptvektor); U880-Seite nach TGL 37271/01, Seitenlatch U202 dafür auf 74ACT573 umgestellt (mutos8k `em1024mmu/doc/konzept_v2.md` 6).
* **N1:** `core/cards/em_netz/` (`kern`, `bausteine`, `gal22v10`, `u855`), Bibliothek `k1520_em_netz`, Schalter `K1520_EM_NETZ`; 22 Fälle `EmNetz*`.  Ohne eigene Fälle: `IdeAttrappe`, Oszillator.
* **N2:** `em1024_netz.gen.{h,cpp}` erzeugt mutos8k `tools/em1024/cpp.py`; Gleichheit prüft `tools/em1024/gleich.py`: 9,58 Mio. Netzvergleiche ohne Abweichung,
  2,81 Mio. entfallen (Netz im C++-Modell unbestimmt).  Fehlereinbau: 57 von 60 bemerkt; U506 DQ6/A9 und U407 D4/Q4 nicht, Ursache nicht untersucht.  Gemessen vor der Ergänzung des Laufwerksanschlusses
  (nur Versorgung); danach lief der verkürzte Vergleich in `tests/test_em1024mmu_netzgleich.py`, ebenfalls ohne Abweichung.
* **Geschwindigkeit** (Release, Maschine mit Fremdlast): U880-Speicherzyklen 83 000 bis 143 000/s, U8001 56 000 bis 94 000/s.  Ein MUTOS-Boot hat 22 Mio. U8001-Buszyklen, davon 17,4 Mio. Refresh:
  *hochgerechnet* rund 50 s Zusatzzeit ohne Refresh, 4 min mit.  Das reicht für ganze Boots.
* **Abweichungen vom Plan:** GALs sind interpretierte Termtabellen statt erzeugter Funktionen; zusätzlich `platine.h`, `nachspiel`, `tempo`, `werkzeug`.
* **Für N3 zu beachten:** U880-M1-Zyklen immer mit `/RD` einspeisen (`/M1` allein setzt die PIO zurück); Einspeisen der Refresh-Zyklen entscheiden; für N6 brauchen SRAM und Flipflops Setup-/Hold-Zeiten.
* Nicht geprüft: Bau mit MSVC/MinGW.

### 8.2 Ergebnisse N3 (2026-12-23)

* `core/cards/em/em_spiegel.h` (Schnittstelle `EmSpiegel`, `EM::setSpiegel`), `em_netz/{adapter,schatten}.{h,cpp}`, Bibliothek `k1520_em_netz_schatten`.
  Die Tests `em_netz_schatten_{em,em16,mapper}` sind `test_em*.cpp` unverändert, dazu `tests/unit/cards/em_netz_schattenlauf.cpp`; `EM_NETZ_BERICHT=1` gibt je Karte den Bericht aus.
* **Verglichen** je Zyklus: gelesene Daten beider Prozessoren, `/MEMDI`, `/RDY`, `/INT`, `IEO`, `/VI`, `/NVI`, `/SEGT`, `/RESET`, `/STOP`, `/BUSREQ`, `/MI`, Konflikte und Schwingen; am Ende Haupt-, Attribut- und Tabellenspeicher.
  Refresh- und interne Zyklen des U8001 werden nicht eingespeist.  Keine VCD-Datei, kein Schalter für `boot_trace`/`k1520dbg` (N4).
* **Ergebnis:** 50 Fälle ohne Abweichung.  Gefundene Fehler: Schaltung (Zähler im GAL MODE nach Netz-Ein 15 statt 11, behoben), Netzmodell (GAL-Register durch die erste unbestimmte Flanke beim Einschalten, Power-up-Reset ergänzt).
* **Zulässige Unterschiede**, bei denen der Vergleich mit Meldung endet: Testhaken am Bus vorbei (`setInt16`, `injectParityError`, `memRead` ohne MEN, Save-State); Mapper-Zyklen an einer `EM` ohne Mapper (die Platine hat ihn immer);
  EM256 im Segmentmodus 2 mit SN2..3 (EM256 spiegelt, die Platine hat 1 MB).  Nicht angehängt wird an EM064, `modadr` ≠ A8H, `A22Lesart::LetzterSpeicherzugriff`, `a53_vorlast` ≠ 11.
* **Unbestimmt** (kein Fehler): A35 und Fehlerwort vor dem ersten Schreiben; Spezial-E/A-Lesen an einer Karte ohne Mapper.  Ein unbestimmtes Bit, das `EM` als 1 liest, gilt als unbetriebener Bus und wird nicht gemeldet.
* **Fehlerprobe** (mutos8k `tools/em1024/schattenprobe.py`, 60 Vertauschungen, Saat 1): 51 bemerkt.  Nicht bemerkt: 5 im IDE/RTC-Block (N5), 2 am High-Byte-Treiber U304 und 2 an Bits des Fehlerworts
  (die Fälle nutzen das U880-Fenster auf geraden Adressen und die Fehlerwort-Bits zu wenig; N4 mit `em256adr`/`em256ful` erneut zählen).

### 8.3 Ergebnisse N4 (2026-12-23)

* **Schalter** `--em-schatten` für `boot_trace` und `k1520dbg` (`tools/em_schatten.h`), Bericht beim Beenden auf stderr.
* **Prüfprogramme** unter CP/A, `test_em256_adr.cpp` und `test_em16_abl.cpp` mit Schatten: `em_netz_schatten_{adr,abl}` am EM256, `em_netz_schatten_abl1024` im Ausbau der Platine (EM1024 mit Mapper).
  Am EM256 endet der Vergleich in `em16abl` vorzeitig (es schreibt in ein gespiegeltes Segment 4..15); vollständig ist er dort nur im Ausbau der Platine.
  Gemessen: `em256adr` 17.757.250 Buszyklen (EM256); im Ausbau der Platine `em16abl` 17.014.729 und `em256ful` 61.658.354 (ebenso am EM256); jeweils keine Abweichung, kein Konflikt.
  Dort meldet `em16abl` in Zeile B, Modus 2, FEHLER: Das Programm erwartet die Spiegelung des EM256 (Segment 5 = Segment 1).  Das ist richtig so und im Test eingetragen.
* **MUTOS 8000** bis zur Shell mit `ls -l /`: mutos8k `tools/em1024/schattenboot.py [--em em256]`.
  Gemessen: im Ausbau der Platine und am EM256 je 94.380.739 Buszyklen über den ganzen Lauf, keine Abweichung, kein Konflikt (knapp eine Stunde je Lauf auf einem ausgelasteten Rechner).
  Am EM256 bleibt ein Lesezyklus ohne Datenvergleich (Anlauf mit leerem Resetvektor, siehe unten).
* **Mapper:** `em_netz_mapperprogramm`: ein Z8001-Programm schreibt und liest alle 8192 Einträge, danach vier Läufe eines Normalprogramms über die Segmente 1..14 (zwei Kontexte, ohne und mit Schutz, 364 Verstöße,
  Anzahl und Summe der Fehlerwörter unabhängig gerechnet).  Keine Abweichung.
* **Gefunden, kein Platinenfehler:**
  * PIO Tor A vor der Programmierung (Mode 1, `/ASTB` fest H): `EM` liefert die Pins, die U855 ein nie geladenes Register.  Wird nicht verglichen.
  * `/MO` und `/BUSACK` während RESET16: Das CPU-Modell behält den Merker bis zum Wiederanlauf, `EM` blendet ihn aus; der Spiegel bekam ihn ungefiltert (jetzt die Pinpegel, Handbuch U8001 Kap. Reset: beide High).
  * PIO A5 (`N/S`), solange der U8001 den Bus abgegeben hat: der Pin ist hochohmig (Handbuch U8001 Kap. 8.9), RN703 zieht ihn auf L, `EM` liefert den letzten Betriebszustand (13 Lesungen beim Start von MUTOS).
    `mutos_io` wertet nur die Bits 0..3 und 6 aus.  Bit 5 wird in diesem Zustand nicht verglichen.
  * Der MUTOS-Lader lässt den U8001 kurz mit leerem Resetvektor an; der holt einmal bei `7F:FFFF`.  Auf der Platine ist das ein Lesen im Tabellenfenster, ohne Folgen.
    Lesen im Fenster an einer `EM` ohne Mapper wird eingespeist und gezählt, aber nicht verglichen; Schreiben beendet den Vergleich.
* **Fehlerprobe** (60 Vertauschungen, Saat 1, `schattenprobe.py --parallel`): 54 bemerkt.  Die 6 übrigen liegen alle im GIDE/RTC-Block (U602, U603, U604; N5).  Die Lücken aus N3 schließen das Mapperprogramm (Fehlerwort)
  und ein Musterlauf durch das U880-Fenster (U304).

### 8.4 Ergebnisse N5 (2026-12-23)

* **Aufbau:** `core/cards/gide/gide_spiegel.h` (Schnittstelle `GideSpiegel`, `Gide::setSpiegel`), `Schatten::gide()`.  `--em-schatten` hängt eine GIDE auf Basis D0H mit Uhr selbst an; jede andere bleibt mit Meldung unverglichen.
* **Verglichen** je Torzugriff: das gelesene Byte; am IDE-Stecker genau der Zyklus der Karte `GIDE` (Anzahl, Richtung, `/CS0` oder `/CS1`, Register, 8 oder 16 Bit Daten); an der Uhr Registernummer, Daten und Zahl der Schreibzyklen;
  das Flipflop LH; `/RDY` und `/MEMDI` bleiben inaktiv; D4H treibt niemand.
* **`em_netz_gide`** (6 Fälle, rund 3 s): alle Register, Sektoren in beiden Richtungen, Uhr, 40.000 Durchläufe gemischter Zugriffe mit halb gelesenen Worten, alle 256 Tore, Speicher-, M1- und Quittungszyklen mit denselben Adressen, `/RESET`.
* **CP/A von GIDE** mit Schatten bis `C>`, danach `dir`: im Ausbau der Platine (mit `--em-zufall 7`) und am EM256 je 44.919.762 Buszyklen, 52.468 Torzugriffe, 26.608 IDE-Zyklen.  Keine Abweichung, kein Konflikt.
  Schirm und Zähler der GIDE sind dieselben wie ohne Schatten.  Ebenso `pip d:neu.com=c:hdinfo.com[v]` (Kopie auf der Platte mit Kontrolllesen): 73.443.161 Buszyklen, 84.862 IDE-Zyklen, keine Abweichung.
* **Zulässige Unterschiede**, im Vergleich berücksichtigt:
  * **Uhr, D4..D7:** der Baustein hat nur vier Datenleitungen, die oberen sind beim Lesen offen; die Karte `GIDE` liefert 0.  Software muss mit `0FH` maskieren; das CP/A-BIOS und `mutos_io` von MUTOS-plus tun das.
  * **LH bei `/RESET`:** die Karte `GIDE` löscht es, das GAL nicht.  Ohne Folgen, solange nach dem Reset zuerst ein Task-File-Register angesprochen wird, was jeder Befehl verlangt.
  * **Richtungswechsel mitten im Wort** (ein Byte lesen, dann schreiben): die Karte hat einen Zwischenspeicher, die Platine einen je Richtung.  Nicht verglichen; kein Treiber tut es.
* **Fehlerprobe** (dieselben 60 Vertauschungen): 60 bemerkt.  Die 6 aus dem GIDE/RTC-Block (U602, U603, U604, IDE-Datenleitungen) findet `em_netz_gide`.

### 8.5 Abbildung des Systembetriebs (2026-12-23)

Netzmodell aus der geänderten `segsel.pld` neu erzeugt (einziger Unterschied: zweiter Produktterm an `MAPACT`; Entwurf 52 §4).  Schattenvergleich
`em_netz_schatten_{em,em16,mapper}` und `em_netz_mapperprogramm` einschließlich des Umzugsprogramms ohne Abweichung; mit dem alten Netzmodell
und neuer `EM` werden die neuen Fälle rot.
Die Prüfprogramme `em_netz_schatten_{adr,abl,abl1024}` ebenfalls ohne Abweichung (am EM256 endet `abl` wie in N4 am gespiegelten Segment).
Der MUTOS-Boot mit Schatten (`schattenboot.py`) wurde mit dem neuen Netzmodell nicht wiederholt, ebenso die GIDE-Laeufe aus 8.4.

### 8.6 Ergebnisse N6 (2026-12-24)

**Die Platine vom Vormittag des 2026-12-24 bestand N6 nicht** (Befund 1).  Nach der Reparatur ist das Ziel "Einzelzyklen und ein Bootabschnitt ohne Verletzung" für Speicher, E/A und Mapper erreicht; von den Befunden der IDE sind 3 und 5 behoben, 4 blieb mit höchstens 0,2 ns und ist seit der Platine vom 2026-12-28 weg.

**Bedienung:** `--em-schatten=lang|kurz|ecken|zufall[,saat=N][,neu=N][,ab=N][,fenster=W/P][,osz][,gleichlauf=NS][,mhz=4|7|8[,taktfrei]]` (`boot_trace`, `k1520dbg`); dieselbe Syntax in `EM_NETZ_ZEIT` für die Tests.
`fenster=W/P`: von je P Zyklen laufen W mit Zeiten.  Buszyklen in `adapter_zeit.cpp`, Tests in `test_em_netz_zeitlauf.cpp`.

**Befunde** (*gemessen* im Modell; Grenzen aus den Datenblättern):

| Nr. | Befund | Größe | Bewertung |
|---|---|---|---|
| 1 | SN0..SN3, SN6 gehen ohne Latch vom U8001 in U501 und bestimmten MA12..MA19 | SN gilt nur bis 20 ns nach der steigenden Flanke von **T2** (Nr. 7; Handbuch S. 80, 95, am Scan geprüft); `/DS` beim Schreiben fällt später | **Schaltungsfehler, behoben** |
| 2 | Tabellenfenster: `/NE245M`, `/NE245P` und `/NWEMAP`, `/NWEPRO` enden mit derselben Flanke von `/DS` | Daten vor dem Schreibende bis -7,0 ns | **behoben** (`mapctl.pld`) |
| 3 | IDE schreiben: `/NG1` endet eine GAL-Laufzeit nach `/IOWR`, die Daten verschwinden vor ATA t4 = 30 ns | bis -28,7 ns, nach der Reparatur von 5 bis -26,9 ns | **behoben** (`gide.pld`, 8.8) |
| 4 | U603, Haltezeit 5 ns beim oberen Byte | bis -3,2 ns; seit dem längeren `/IORD` bis -0,2 ns, nur noch in den Ecken (10 von 200); mit den Leitungen der Platine vom 2026-12-28 (X11) keine Verletzung mehr | nur, wenn die Ausgänge **eines** GAL unabhängig streuen |
| 5 | `SAB1` schaltet die IDE-Schreibdaten vor dem Ende von `/IOWR` um (ATA t3) | bis -57,5 ns | **behoben** (`gide.pld`) |
| 6 | U880 schreibt in den Speicher: `/NOEDH`, `/NOEDL` enden mit derselben Flanke wie `/NWEM` | Daten vor dem Schreibende bis -21,5 ns (`zufall,saat=5`) | **behoben** (`ramctl.pld`) |

Mit `gleichlauf=2` (*Annahme:* ein Tempo je Chip, 2 ns Streuung) verschwinden 4 und 5, 2 und 3 bleiben (gemessen vor den Reparaturen).  Das Datenblatt sichert den Gleichlauf nicht zu.
Kein Befund ist unterdrückt: Tests verlangen die genaue Menge der Verletzungen.  Als `erwartet` geführt wird nur Set-up/Hold des ungenutzten A-Registers von U602 beim Lesen.

**Reparatur ohne zusätzlichen IC** (mutos8k, 2026-12-24):

* **Befund 1:** SEGSEL speichert `WIN`, `MAPACT` und `SG0..3` über Rückführung, durchlässig bei `/AS` = L.  U501 Pin 13 bekommt dafür `NAS` statt `M8`; auf der Platine rund 2 mm neue Bahn.
* **Befunde 2 und 6:** Die Datentreiber halten sich selbst, bis `/WE` weg ist.  Nur GAL-Inhalt.
  Eine erste Fassung für die Tabellen (Treiber beim Schreiben im ganzen Zyklus offen) war falsch: sie ragte in den Nachbarzyklus und störte BD vor dem Schließen von U407/U408 (-2,9 ns).  Der Test `BefundTabelleSchreibenDannLesen` hält das fest.
* **Befund 5:** `SAB1 = ... + SAB1*/NG1`: der Umschalter des 646 hält sich, bis der Treiber abgeschaltet ist; vorher konnte er noch bei offenem Treiber vom gemerkten Low-Byte auf den laufenden Bus (High-Byte) wechseln.
  Nur GAL-Inhalt.  `GleichlaufImChip`: 0 von 800 Würfen.
* **Befund 3:** die Treiber halten sich nach einem Schreibzugriff, bis der U880 die Adresse wechselt (8.8).
* **Ende des IDE-Lesens** (aus dem Vergleich mit der GIDE-Karte, 8.7): `/IORD` endet jetzt erst, wenn `SAB1` dem Flipflop LH gefolgt ist und `/NG1` aus ist.  `/IORD` ist zugleich `DIR` von U602, der vorher kurz gegen die Platte trieb.  Nur `gide.pld`.
* **Zeitmodell berichtigt:** der U880 wechselte die Adresse manchmal früher als 130 ns nach `/RD`, `/WR` (`taRD`, TGL 37271/01 Tabelle 10, am Scan geprüft).
* Gegenprobe für Befund 1: hält man `/AS` an U501 im Test fest auf L, erscheinen die Verletzungen wieder.
* Nebenwirkung: MA12..MA19 schweben in E/A- und internen Zyklen des U8001.  Kein aktiver Baustein liest sie dann (*aus Netzliste und Gleichungen gelesen*, nicht gemessen).

**MUTOS auf EM1024 mit Mapper bis zur Shell und `ls -l /`** (endgültige GAL-Quellen), je einmal `lang,fenster=2000/60000` und `zufall,saat=3,fenster=2000/60000,neu=500`:
94,4 Mio. Zyklen, davon **3,1 Mio. (3,3 %) mit Zeiten**, 0 Verletzungen, 0 Abweichungen.  Die Fenster treffen nicht jede Zyklusfolge; dafür sind die gezielten Folgen in `test_em_netz_zeitlauf.cpp` da (je 200 Würfe).

**Gegenprobe zu `laufzeit.py`** (`mutos8k: tools/em1024/reserven.py`): 17 Prüfungen verglichen (`Z-WAIT` nicht abgetastet), gemessene Reserve nie kleiner als die statische, mit sechs erklärten Ausnahmen:
fünfmal 1,3 bis 3 ns (zwei Grenzen der Busnorm widersprechen sich um 3 ns), einmal `K-IO-RDY` 18,3 ns (OUT-Zyklus, den `laufzeit.py` nicht prüft).
**Fehlersonde** (`--sonde`): acht verlangsamte Bausteingruppen werden alle gemeldet, immer erst später als von der statischen Rechnung.  Der Zeitlauf ersetzt sie nicht.
Umgekehrt fehlte Befund 1 dort: `laufzeit.py` prüft nur, ob SN rechtzeitig kommt, nicht, wie lange es steht.

**Offen:**

* Überlappungen auf MA* (U306..U308 gegen U407/U408) bis 86,7 ns (`EmNetzEm256`; MUTOS-Boot 80,5 ns; rechnerisch rund 90 ns = U204 32 + 74HCT244 53 + Last), nur beim Prozessorwechsel und nur mit schnellstem gegen langsamsten Baustein.  *Abschätzung:* unkritisch; die Versorgung bei der Inbetriebnahme mit dem Oszilloskop ansehen.
* Die ATA-Haltezeit t6 (5 ns) steht als Konstante in `bausteine.cpp`, nicht in `laufzeiten.json`.

**Geklärt danach (2026-12-24):**

* **Spitzen an `NCEH`, `NCEL` (U301) sind harmlos** (*aus den Gleichungen gelesen*): solange `/WE` aktiv ist, ändert sich keines der Signale, aus denen sie gebildet werden; außerhalb sind sie nur ein kurzer Lesezugriff.
* **PIO Modus 3, überwachte Ausgangsbits:** CP/A gibt den Interrupt von PIO B mit solchen Bits frei; `EM` und Netzmodell wichen dort ab Zyklus 5298963 dauerhaft bei `/INT` und `/IEO` ab (7,1 Mio. Abweichungen).
  Die U855 überwacht die Port-*Leitungen* (Zilog, Z80 PIO User's Manual, 5.3: "data on the port data lines"; U855 "Kanalleitungen"), also auch Ausgänge mit ihrem Ausgaberegister; MAME rechnet ebenso.
  `Z80PIO` (gemeinsam für alle Maschinen) ließ das Ausgaberegister weg, beide Seiten fragten einen Eingangswert ab.  Jetzt zählt es mit; Schreiben auf den Port fordert nur beim Wechsel falsch nach wahr an.
  CP/A bootet danach ohne Abweichung, ohne und mit Zeiten (8.850.373 Zyklen, davon 178.000 mit Zeiten).
* **Uhr:** der Adressvorlauf beim Lesen (50 ns) bleibt Annahme, im Datenblatt der RTC 72421 steht dort die Schreibtabelle.  Der verwandte Epson R6242 verlangt 20 ns, die Annahme ist also wohl vorsichtig.

**Tempo:** mit Zeiten etwa 13 000 bis 15 000 U880- und 9 000 bis 10 000 U8001-Zyklen je Sekunde, ohne etwa das Vier- bis Fünffache.

### 8.7 Vergleich mit der GIDE-Karte und Bestückung `em256` (2026-12-24)

**GIDE-Karte** (Tilmann Reh 1995, GAL-Gleichungen und Schaltplan öffentlich, nicht im Repo; eigene Simulation beider Schaltungen, je 2000 Folgen):

* Logik über alle 256 Tore und 3262 zufällige Zugriffe gleich, mit einer Ausnahme: nach einer ungeraden Zahl von Datenbytes schreibt das Original das gemerkte Byte statt des neuen Werts in ein Task-File-Register.  `SAB1` verhindert das bei uns.
* Schreiben: auch das Original garantiert ATA t4 = 30 ns nicht (dort im schlechtesten Fall 0, bei uns 3 ns; seit 8.8 mindestens 73).
* Lesen: dort war das Original besser.  Nach der Änderung an `gide.pld`: Kollision U602 gegen Platte mit Gleichlauf keine (vorher bis 16 ns), ohne Gleichlauf bis 24 ns und selten (158 statt 1707 von 2000); oberes Byte 8,5 statt 5,6 ns.
* *Angenommen:* Zeiten der Platte (Daten 5 bis 30 ns nach `/IORD` losgelassen) und Mindestzeiten der 74HCT646 (0, im Datenblatt nicht genannt).

**Bestückung `em256`** (mutos8k `em1024mmu/doc/em256.md`): `--em-schatten=bestueckung=em256[,ram=512][,lang|...]`, nur mit `--em em256`; ebenso `EM_NETZ_ZEIT`.
Eigene GAL-Programme, Drähte statt U502/U504, 128K-RAM, ohne Mapper und IDE.  Die Spiegelung der Segmente 4..15 wird hier verglichen.  Die Karte `EM256` ist das Soll.

| Lauf (128K, ohne und mit Zeiten `zufall,saat=3,fenster=2000/60000,neu=500`) | Zyklen | davon mit Zeiten |
|---|---|---|
| `em256adr` | 17.757.250 | 592.000 |
| `em16abl` | 17.019.568 | 568.000 |
| `em256ful` | 61.658.354 | 2.056.000 |
| MUTOS bis zur Shell | 94.429.002 | 3.148.000 |

Überall 0 Abweichungen, 0 Konflikte, 0 Verletzungen.  `EmNetzEm256.*`: `lang`, `kurz`, je 200 Würfe `ecken` und `zufall`, 128K und 512K; Gegenproben (SEGSEL ohne Speicherung, späte Freigabe) schlagen an.
Echte Software mit 512K-RAM in dieser Bestückung ist nicht gelaufen.  MA16..19 schweben in U8001-Zyklen ohne Speicherzugriff, die RAMs sind dann nicht gewählt.

### 8.8 Schreibdaten zur Platte

Die Treiber zur IDE halten sich nach einem Schreibzugriff, bis der U880 die Adresse wechselt: t4 mindestens 73 ns statt 3.  Term, Grund und Zahlen: mutos8k `em1024mmu/doc/gal_zeitterme.md` Z6.

### 8.9 U8001 mit 7,37 und 8 MHz (2026-12-25)

Die Entscheidung und die Bestückung stehen in mutos8k `em1024mmu/doc/takt8.md`; hier, was sich am Modell geändert hat.

* **Zeitoption `mhz=7` (7,3728 MHz) oder `mhz=8`:** andere Buszeiten des U8001 und schnellere Bausteine an sieben Plätzen.  Beides kommt aus `laufzeiten.json` (`tempo`) über `cpp.py`; je Takt eine Zeittabelle in `em1024_zeiten.gen.cpp`.
  Der Takt der Maschine ist davon getrennt: `--em-mhz`.
* **Bedingung an die H-Phase:** nicht mehr nötig, die Tabellen enthalten kein `u8001.twchMax`.  Der Mechanismus (unzulässige Würfe neu würfeln, `taktfrei` schaltet ab) ist noch da.
* **JP401 (`Optionen::takt8`):** bei 7 und 8 kommt der Takt aus der ersten Teilerstufe, der Oszillator bleibt 16 MHz (14,7456 bei 7).  Lasten und Leitungen der verbundenen Netze sind je Stellung eigene Tabellen (`NETZE_*_D4`, `_D2`).
  Passt die gebaute Stellung nicht zu `mhz=`, bricht der Adapter ab.
* **Bestückung `voll4m`:** `bestueckung=voll4m`, 2 x 2M x 8 mit `MA20`, `MA21` aus der Schutztabelle.  Die Karte `EM` mit 4 MB (`em1024+mapper+4m`, Entwurf 52 §11) wird immer gegen `voll4m` verglichen, über den ganzen Speicher; an der 1-MB-Karte zeigt `bestueckung=voll4m` 1-MB-Software auf der 4-MB-Platine.
* **`Ziehwiderstand` (R303, R304):** Port B0H Bit 3 und 4 bestimmen `MA20`, `MA21` über 680 Ohm, solange die Schutztabelle nicht treibt.  Nach einem Wechsel des Latches gilt das Netz erst nach 2,2 RC als bestimmt.
  Nicht nachgebildet: dieselbe Zeit nach dem Abschalten der Schutztabelle.  Test: `Takt/EmNetzZeitlauf.U880ErreichtJedesMegabyte` (Zugriff unmittelbar nach dem `OUT`, alle vier Megabytes, danach dieselben Zellen über den Mapper).
* **U509 am fallenden CLK** (mutos8k `gal_zeitterme.md` Z10) und **Zeitoption `mreq=NS`:** kleinster Abstand von CLK zu `/MREQ`, den das Datenbuch nicht nennt.  Voreinstellung 0; die Tests rechnen mit 1 ns, die Gegenprobe `FruehesMreqGibtFehlalarm` ohne.
  Erwartet und nicht gemeldet: Setzzeit von `VIOLM` an U509 bis 25 ns nach dem Ende von `/MREQ` (T3).  Welcher Wert übernommen wird, ist dort gleich.
* **Berichtigt, gilt auch für 4 MHz:** `/DS` beim Lesen und Schreiben hatte vertauschte Grenzen, und bei E/A fiel `/DS` einen halben Takt zu früh.  Jetzt nach den Kennwerten 34, 37, 39, 42 und 45 des Zilog-Datenbuchs (am Scan geprüft).
* **Neue Messwerte:** `Z-VIOL`, `Z-VIOL-E` = Abstand von `VIOLM` zur Setzzeit des Flipflops VT.
* **Neuer Vergleich:** das Fehlerwort (U510, U511), auch nach zwei Verstößen ohne Pause (`SystemdatenUeberDenMapper`).
* **Tests:** `Takt/EmNetzZeitlauf.*` und `Takt/EmNetzEm256Takt.*` je mit 4, 7 und 8; Schattenläufe `EmNetzZeit.*,mhz=7|8`.

Systemläufe mit der Karte `EM` als Vergleich, Laufzeiten gewürfelt, Fenster von 2000 je 60000 Zyklen:

| Lauf | Schaltung | Takt | verglichene Zyklen je Lauf | davon mit Laufzeiten | Abweichungen, Konflikte, verletzte Zeiten |
|---|---|---|---|---|---|
| MUTOS bis zur Shell: `em256`, 1 MB, 4 MB | endgültig (2026-12-26) | 8 MHz | 92,0 Mio. | 3,07 Mio. | 0 |
| MUTOS bis zur Shell: `em256`, 1 MB, 4 MB | vor JP401 | 4 und 8 MHz | 92 bis 94 Mio. | rund 3,1 Mio. | 0 |
| K0-Arbeitstests 4, 5: 1 MB, 4 MB | vor JP401 | 4 und 8 MHz | 379 bis 384 Mio. | 12,6 bis 12,8 Mio. | 0 |
| K0-Arbeitstest 8: 1 MB | mit JP401, vor R303/R304 | 4 und 8 MHz | 454 bis 462 Mio. | 15,1 bis 15,4 Mio. | 0 |
| K0-Arbeitstests 9, 11: 1 MB | mit JP401, vor R303/R304 | 4 und 8 MHz | 505 bis 522 Mio. | 16,8 bis 17,4 Mio. | 0 |
| K0-Arbeitstests 1-3, 6, 7, 10, 12-14: 1 MB, 4 MB | endgültig (2026-12-26) | 8 MHz | 308 bis 336 Mio. | 10,3 bis 11,2 Mio. | 0 |

*Nicht gelaufen:* MUTOS bei 4 MHz mit der endgültigen Schaltung (Entscheidung des Inhabers); dafür stehen die Läufe vor JP401 und die gezielten Folgen.  Die Software kennt nur 1 MB, die oberen 3 MB prüfen nur die gezielten Folgen.

## 9. Fehlerprobe

Ein Test, der nichts findet, sagt nur etwas, wenn er Fehler finden *kann*.  Der Generator bekommt dafür verfälschte Netzlisten (zwei Pins eines Bausteins oder zwei Netze vertauscht).
Gezählt wird, was Leser, statische Tests, Python-Simulation und Schatten bemerken; Unbemerktes wird einzeln beurteilt.  Harmlos sind vertauschte Adress- oder Datenleitungen am selben SRAM.

Stand der Python-Seite vor dem Netzmodell: Probe vom 2026-12-22 mit 300 frischen Vertauschungen: 286 bemerkt, 14 nicht.
Von diesen 14 waren 11 harmlos und 3 echte Lücken (CLK am Z8001, Doppel-FF des Fehlerlatches, Bit 0 von A33); die 3 sind seitdem durch Tests geschlossen, die Probe danach nicht mit neuen Zufallswerten wiederholt.

## 10. Aufwand und Reihenfolge der Dateien

* Neu a5120emu: `core/cards/em_netz/{kern.h,bausteine.h,adapter.cpp,vergleich.cpp}`, erzeugte Dateien, `tests/unit/cards/test_em_netz_*.cpp`; CLI-Schalter `--em-schatten` für `boot_trace` und `k1520dbg`.
* Geändert a5120emu: `EM` (nur `EmSpiegel`), `CMakeLists.txt`, Testauswahl (`tools/test_auswahl.py`: `core/cards/em_netz/**` auf `fach_a5120`).
* Neu mutos8k: `tools/em1024/cpp.py`, `tools/em1024/laufzeit.py`, `em1024mmu/schaltung/laufzeiten.json`, Wächtertest.

Der Kern kennt die EM1024 nicht.  Für eine andere K1520-Karte braucht es Netzliste, fehlende Bausteinmodelle und einen Adapter.

## 11. Offene Fragen

1. **Verilog statt eigenem Kern?**  Vorschlag: nein, ohne Erprobung.  Icarus/Verilator brächten Verzögerungen und unbestimmte Pegel mit, aber eine Fremdabhängigkeit und eine zweite Sprache
   für Bausteinmodelle; die Kopplung an den Emulator wäre dieselbe Arbeit.  Neu bewerten, falls N6 am eigenen Kern scheitert.
2. Soll das Netzmodell später auch **führen** können (Netzmodell liefert die Daten, `EM` prüft)?  Nötig wäre es nur für Wartezyklen.
3. Welche Haltezeit des Busses gilt für nicht getriebene AD-Leitungen?  An der Originalkarte blieb die Portadresse stehen (Messung G5 vom 2026-09-29); die neue Karte hat andere Treiber.
