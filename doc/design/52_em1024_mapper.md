# Entwurf 52: Mapper der EM1024 — Seitenabbildung mit Schutz (Stufe M0)

Stand 2026-12-24 (der ganze Systembetrieb außer dem Tabellenfenster wird abgebildet; vom 2026-12-23 an nur das Befehlsholen in Segment 0).  Baut auf `42_em1024.md` und `17_a5120_16.md` §7 auf.  Code: `core/cards/em/em.{h,cpp}`
(`Config::mapper`), Tests `tests/unit/cards/test_em_mapper.cpp`, `tests/cli/cases/mutos8000_boot_em1024_mapper.cli`.

> **Neuentwicklung, nicht historisch.**  Der Mapper ist eine Option der ebenfalls neu entworfenen EM1024.
> Das Modell **legt die Registerschnittstelle fest**, auf die der Kernel (Projekt mutos8k-plus, Stufen M1 ff.)
> und später die Platine aufbauen.  Alles unten ist **Entwurf** (nicht am Gerät gemessen).

**Quelle der Anforderungen:** Machbarkeitsstudie `mutos8k-plus: doc/plus/mmu_studie.md` (§0 Entscheidungen, §4.7 Schaltung und
Verträglichkeit, §4.8 Zeitrechnung, §4.5.1 Status `INSTR`/`LDR`) **mit einer Änderung des Projektinhabers vom 2026-12-18**:
der Programmiermodus `MAPPRG` entfällt, die Tabelle ist als eigene Segmente 64..127 ansprechbar (§5, §9).

## 1. Aufbau in Kürze

```
 U8001 --SN0..3, A15..A12, Status, N/S--> Segmentweiche A42 (Modus 0/1/2, unveraendert)
                                             | Segment (4 Bit)
        Index = Kontext(4) | I/D | Segment(4) | A15..A12   (13 Bit)
                    |                                  |
              Abbildungs-SRAM                    Schutz-SRAM (optional bestueckt, wirkt bei PROTEN)
              8192 x 8: Seite (8 Bit)            8192 x 8: V, W, X
                    |                                  |
   Zelle = Seite << 12 | A11..A0  (1 MB)          Verstoss -> /WE sperren, SEGT, Fehlerlatch
```

* **Abbildung nur für U8001-Speicherzyklen** (Status 1000..1101) bei **MAPEN = 1**: im **Normalbetrieb** (N/S = Normal) alle,
  im **Systembetrieb ebenso, außer dem Tabellenfenster** (§4).  Refresh, E/A,
  Quittungen, EPU-Transfer und das ganze **U880-Fenster** laufen nie durch die Abbildung.
* **Tabellenfenster** (§5): Systembetrieb + SN6 = 1 geht in die SRAMs statt in den Speicher — **unabhängig von MAPEN**.
* **Option aus (Vorgabe) = bitgleich die EM1024 ohne Mapper** (jede Mapperstelle prüft `map_present_`; Segmente ≥ 16 spiegeln wie bisher auf `SN & 15`).
  **Option an, MAPEN = 0** = alles identisch zur EM1024, außer Systembetrieb-Zugriffen auf Segmente 64..127 (Fenster).
* Hauptspeicher dahinter = der vorhandene 1-MB-Speicher der EM1024 (`dram_`); 8 Bit Seitennummer × 4 KB = genau 1 MB.

## 2. Konfiguration und Anschluss

| Ebene | Schreibweise |
|---|---|
| C++ | `EM::Config::mapper = true` (nur `Variante::EM1024`, sonst ignoriert), `A5120Machine::Config::em_mapper` (nur mit `em = em1024`) |
| Konfigurationstext | `em=em1024+mapper` oder `em=em1024` mit `em_mapper=1` |
| C-ABI | `k1520_create_with_em(..., "em1024+mapper")`; `k1520_em_variant` liefert weiter `"em1024"`, `k1520_em_mapper(h)` fragt die Option |
| Python | `K1520Emulator(em="em1024+mapper")`, `em_mapper()` |
| `k1520dbg`, `boot_trace` | `--em em1024+mapper` |
| Oberfläche | Optionsfeld *Erweiterungsmodul*: *EM1024 + Mapper (Neuentwicklung, Seitenabbildung)* (`app/profil.py`) |

## 3. Schnittstelle für den U8001 (Spezial-E/A)

**Entscheidung des Projektinhabers (2026-12-18):** das Mapper-Register liegt im **Spezial-E/A** (Z8001-Status `0011`: `SOUT`/`SOUTB`/`SIN`/`SINB`), nicht im Standard-E/A.
Die Steuerkarte dekodiert Spezial-E/A heute nicht; die Dekodierung von **A33/A35 bleibt daher EXAKT wie bisher** (Standard-E/A, Status 2, nur AD7 = 1 — auch
bei AD6 = 1 wird A33/A35 geschrieben, der Mapper wird nie berührt).  Die frühere Fassung dieses Entwurfs (AD6-Dekodierung im Standard-E/A) ist damit hinfällig.

| Zyklus | Wirkung |
|---|---|
| Standard-E/A (Status 2), AD7 = 1 | A33/A35 schreiben bzw. Status-8 lesen, **wie bisher** (jede Adresse mit AD7 = 1) |
| **Spezial-E/A schreiben (Status 3, `/DS`, Schreiben), jede Portadresse** | **Mapper-Register** = AD0–7; die Portadresse wird für das Schreiben nicht dekodiert |
| Spezial-E/A lesen (`SIN`, Status 3) | das Fehlerwort, jede Portadresse (§3.2) |
| ohne Mapper-Option | Spezial-E/A wie bisher nicht dekodiert (Lesen: die Adresse bleibt auf AD) |

* **Byte-Zugriff:** `SOUTB` legt das Byte auf **beide** Hälften (AD0–7 und AD8–15, `Z8kConfig::ioByteOnBothHalves`); gespeichert wird AD0–7, also dasselbe Byte.  Wort-`SOUT`: die untere Hälfte ist das Register, die obere wird ignoriert.
* **Privilegiert:** `SIN`, `SINB`, `SOUT`, `SOUTB` (und die Blockbefehle `SINI…`/`SOUTI…`) sind im Z8001 privilegierte Befehle (`core/primitives/z8000/z8k_table.h`: `Z8K_PRIV`); im Normalbetrieb löst jeder einen Privileged-Instruction-Trap aus,
  ein Benutzerprogramm kann den Mapper also nicht umschalten.  Der Kern gibt für sie Status 3 aus (`Z8000::ioWrite/ioRead`: `Z8kStatus::SpecialIo`).
* Empfohlene Adresse für Software: `%0000` (beliebig), z. B. `SOUT %0000,R0`.

**Prüfung der vorhandenen Software (2026-12-18):** die Firmware/Prüfprogramme im Repo (`tools/em256/src/fw16abl.s`, `fw_march.s`, `em16abl`/`em256ful`/`em256adr`) und die Unit-Tests schreiben ausschließlich Standard-E/A (`%0080`/`%0081`);
Spezial-E/A kommt nur in Primitivtests des Z8000-Kerns vor (`test_z8000.cpp`, kein EM).  Das originale MUTOS 8000 nutzt nur `%0080` (Studie §4.7).
**Segmente ≥ 64:** die U8001-Programme im Repo benutzen nur Segmente 0..5 (Unit-Tests der EM1024 ohne Mapper bis 17, ohne Option unverändert);
der Original-MUTOS-Kernel prüft den Speicher nur bis 0x400 Klicks = Segmente 0..3 (`42_em1024.md` §3).  Wächter: CLI-Fall `mutos8000_boot_em1024_mapper` (bootet bis `mem = 196608` und Anmeldung mit Option an).

### 3.1 Mapper-Register (Spezial-E/A schreiben)

| Bit | Name | Bedeutung |
|---|---|---|
| 0..3 | `CTX` | Kontext 0..15 (Index-Bits 12..9; gilt auch für das Tabellenfenster) |
| 4 | `MAPEN` (`0x10`) | 1 = Abbildung an (§4); **RESET16 löscht** |
| 5 | — | reserviert (früher `MAPPRG`), wird nicht gespeichert, liest 0 |
| 6 | `PROTEN` (`0x40`) | 1 = Schutzprüfung bei abgebildeten Zugriffen (§6) |
| 7 | — | reserviert, liest 0 |

Das Register wird wie A33 von **RESET16** gelöscht (74HCT273 `/MR`); der SEGT-Latch ebenso.  Ein System-/RESET der Karte (PIO) ohne RESET16 ändert es nicht.
Es ist unabhängig von der Betriebsart der Segmentweiche (A33 Bit 5..7).

### 3.2 Lesen (Fehlerwort)

*(Angepasst an mutos8k-plus `doc/plus/em1024_schaltung.md`, 2026-12-18.)*  `SIN`/`SINB` (Status 3) mit **beliebiger Portadresse** liefert **ein Wort: das Fehlerlatch** (auf der Platine 2 x 74HCT574).
Es gibt kein Register-Rücklesen (der Kernel hält eine Schattenkopie), keine Lesewahl über AD2..AD1 und keinen Fehleroffset.

| Bits | Inhalt |
|---|---|
| 0..3 | A15..A12 des verletzenden Zugriffs (Seite im Segment) |
| 4..7 | Segment (SG3..SG0, wie für den Index benutzt) |
| 8 | konstant 1 |
| 9 | R/W (1 = Lesen, 0 = Schreiben) |
| 10 | I/D-Indexbit (1 = I, Programmraum) |
| 11, 12, 13 | PV, PW, PX: die **rohen** Schutzbits des Eintrags |
| 14, 15 | 0 |

Kein Kontext, keine dekodierten Ursachen (NOV/NOW/WARN), kein „SEGT steht an“-Bit (der Kernel kennt Kontext und Schutzbits und dekodiert selbst).
Vor dem ersten Verstoß nach Netz-Ein ist der Inhalt auf der Platine **undefiniert**; das Modell liefert 0000 (Software darf sich nicht darauf verlassen).
Zugriff im Emulator: `EM::mapperFaultWord()`.

## 4. Abbildung

Hardwaregleichung (GAL SEGSEL, mutos8k-plus `em1024mmu/gal/segsel.pld`):

```
MAPACT = MEMC*NS*MAPEN + MEMC*/NS*MAPEN*/SN6        (SN6 zwischengespeichert, siehe Quelle)
```

* **Normalbetrieb:** Status 1000 `MemData`, 1001 `MemStack`, 1010/1011 EPU-Daten/-Stapel, 1100 `MemInstr`, 1101 `MemInstrFirst`.
* **Systembetrieb:** dieselben Status, alle Segmente; ausgenommen ist nur SN6 = 1 (Tabellenfenster, §5).  SN4/SN5 gehen nicht ein, der Index benutzt das Ergebnis der Segmentweiche.
  Zweck: der Kernel greift über denselben Weg auf Benutzerdaten zu wie der Prozess, mit Schutz (mutos8k `em1024mmu/doc/segsel_systemdaten.md`, Plan 68).
* **Mit Programmraumstatus laufen auch `LDR`/`LDAR`-Zugriffe (lesend UND schreibend) und das Lesen der PSA** (Trap-/Interrupt- und Resetvektor).

> **Wer `MAPEN` setzt, braucht in JEDEM benutzten Kontext gültige I- und D-Einträge für Segment 0** (Systemcode samt PSA-Seite, Daten, Stapel) und für jedes Segment,
> das er im Systembetrieb anspricht.  Sonst holt der Kernel nach `SOUT` bzw. nach dem nächsten Kontextwechsel falsche Befehle oder verliert seinen Stapel: Anfangsmuster Seite `FFH`,
> mit `PROTEN` Segmenttrap, dessen Rahmen wieder auf den ungültigen Stapel ginge.  Das gilt auch für
> Kontexte, die nur für Benutzerprogramme gedacht sind, denn Traps und Interrupts laufen im Kontext des unterbrochenen Programms.
> Die I-Einträge für Segment 0 liegen im Tabellenfenster unter `<<64>>%0800 + Seite*%1000`.


```
Index (13 Bit) = CTX (4) << 9 | I (1) << 8 | Segment (4) << 4 | A15..A12
Zelle          = SRAM_Seite[Index] << 12 | A11..A0          (Seite 8 Bit -> 1 MB)
```

* **I** = Befehlsholen (Status 1100/1101).  Auch `LDR`/`LDAR`-Datenzugriffe laufen mit Programmraumstatus und zählen als **I** (der CPU-Test belegt es).
* **Segment** (Index) = die Nummer, die die **Segmentweiche A42** liefert: Modus 2 → SN0..SN3 (`seg & 15`), Modus 0/1 → 0..3.  Der Mapper sitzt *hinter* der Weiche.  **SN6 hat im Normalbetrieb keine besondere Bedeutung** (SN & 15 wie bisher); im Systembetrieb schließt SN6 = 1 die Abbildung aus (Tabellenfenster).
* `cellFor16()` (Debugger, `boot_trace`) liefert für jeden abgebildeten Zyklus die abgebildete Zelle ohne Schutz und ohne Nebenwirkung; `cellForSeg16()` ist die reine Segmentweiche.

## 5. Tabellenfenster (Segmente 64..127, nur Systembetrieb)

Ein **Speicherzyklus (Status 1000..1101) im Systembetrieb mit SN6 = 1** geht nicht in den Hauptspeicher, sondern in die Mapper-SRAMs.
Es gibt **keinen Programmiermodus**: das Fenster ist ein gewöhnlicher Speicherzugriff, Stapel (Push/Call/Trap-Rahmen im Segment 0), Unterbrechungen und Befehlsholen sind nicht betroffen.
Es gilt immer, wenn die Option bestückt ist — **auch bei MAPEN = 0** (der Kernel füllt die Tabelle vor dem Einschalten).

| Teil des Zugriffs | Bedeutung |
|---|---|
| Segment `64 + s` (SN6 = 1, SN4 = SN5 = 0, SN0..3 = s) | Tabelle des **Zielsegments s** im **aktuellen Kontext** (Register `CTX`) |
| SN4/SN5 ≠ 0 (Segmente 80..127) | **Entscheidung:** dasselbe Fenster, SN4/SN5 werden ignoriert (Segment 64 + 16k + s = 64 + s) — spart eine Dekodierung |
| A15..A12 | Seite im Zielsegment |
| A11 | I/D: **1 = Eintrag für Befehlsholen (I)**, 0 = Daten (D) (statt des Befehlsholen-Status) |
| A10..A1 | ohne Bedeutung (bitte 0) |
| A0 = 0 (gerades Byte, AD8–15) | **Abbildungseintrag** = physische 4-KB-Seite |
| A0 = 1 (ungerades Byte, AD0–7) | **Schutzbyte** |
| Wort (gerade Adresse) | beide Einträge: oberes Byte Seite, unteres Schutz — Lesen und Schreiben |

Das Fenster nutzt SN0..3 direkt, unabhängig von der Betriebsart der Segmentweiche.  Im Normalbetrieb wird SN6 ignoriert.

Beispiel (Kontext 1; Segment 1, Seite 0; Code → Seite `20H` mit V|W; I-Eintrag bei A11 = 1):

```
LD   R0,#%0001        ! Kontext 1, MAPEN noch aus
SOUT %0000,R0
LD   R1,#%2003        ! Seite 20H, Schutz V|W
LD   <<65>>%0800,R1   ! Segment 64+1, A11 = 1 (I), A15..A12 = 0
LD   R1,#%3003
LD   <<65>>%0000,R1   ! D-Eintrag Seite 0 -> 30H
LD   R0,#%0051        ! MAPEN | PROTEN | Kontext 1
SOUT %0000,R0
```

**Power-on:** die SRAMs der Platine sind undefiniert; das Modell setzt ein *definiertes* Muster: **Seite `FFH`, Schutz `00H`**
(letzte 4-KB-Seite, V = 0 — ein vergessener Eintrag fällt mit `PROTEN` als Verstoß auf).  Bei **MAPEN = 0** liest niemand die SRAMs.
RESET16 verändert die SRAMs nicht (nur Netz-Ein).  Software darf sich auf das Muster **nicht** verlassen.

**Takt des U8001:** `--em-mhz N` (`k1520dbg`, `boot_trace`), im Konfigurationstext `em_mhz=N`, in der Karte `EM::Config::takt_u8001_hz`; ganze MHz, 1 bis 20, Vorgabe 4.
Welche Karte das aushält, rechnet mutos8k `em1024mmu/doc/takt8.md`.

**Zufälliger Einschaltzustand:** `--em-zufall SAAT` (`k1520dbg`, `boot_trace`), im Konfigurationstext `em_zufall=SAAT`, in der Karte
`EM::Config::einschalt_saat`.  Netz-Ein füllt dann Hauptspeicher, A22, A35, beide SRAMs und den Fehlerlatch (feste Bits bleiben fest) mit
Zufallswerten; gleiche Zahl = gleiche Werte.  Vorgabe 0 = das feste Muster.  Wirkt an allen EM-Varianten; Reset und RESET16 ändern nichts
daran.  Damit fällt Software auf, die eine Tabelle nicht vollständig beschreibt, bevor sie MAPEN setzt.

## 6. Schutz

Wirkt nur bei `PROTEN = 1` und **abgebildeten** Zugriffen (§4: Normal- und Systembetrieb; MAPEN = 1).
Ein Verstoß im Systembetrieb sperrt wie im Normalbetrieb (`FFFFH`, `SEGT`, Fehlerwort).  Schutzbyte: Bit 0 `V` (0 = ungültig: Zugriff unterdrückt, SEGT),
Bit 1 `W` (0 = Schreiben unterdrückt, SEGT; Lesen ok), Bit 2 `X` (1 = Warnzone: Zugriff ausgeführt, trotzdem SEGT), Bit 3..7 reserviert (werden gespeichert, ohne Wirkung).

* Unterdrücktes Schreiben: Zelle unverändert.  Unterdrücktes **Lesen liefert im Modell `FFFFH`**; auf der Platine ist der Wert **undefiniert** (Pull-up-Netze, vermutlich `FFFFH`) — Software darf sich nicht darauf verlassen.
* Reihenfolge `V = 0` vor `W = 0` vor `X`; `X` zählt nur, wenn der Zugriff sonst durchginge (Lesen wie Schreiben).
* **SEGT-Latch:** der Mapper hält `SEGT` an der CPU bis zur **Segmenttrap-Quittung (Status 0100)**; die Quittung (`Z8kStatus::SegTrapAck`, Kennwort `FFFFH`) nimmt ihn zurück.  Die CPU tastet `SEGT` am **Befehlsende** ab
  (`Z8000::checkInterrupts`, Rang NMI > SEGT > VI > NVI) und tritt über den PSA-Eintrag **SEGT** ein (Z8001: PSA-Basis + `0x22`: FCW, PC-Segment, PC-Offset).  `Z8000::setSEGT` ist der vorhandene Mechanismus der P8000-MMU, unverändert.
* **Fehlerlatch:** der **letzte gesperrte** Verstoß vor der Quittung steht im Latch (es wird bei jedem gesperrten Zugriff — V = 0 oder Schreiben bei W = 0 — neu geladen, auch während SEGT ansteht; eine **reine X-Warnung** lädt es nur, wenn noch keine SEGT ansteht: Auslöser = `MAPACT & PROTEN & (BAD | (PX & !SEGT_ansteht))`, mutos8k-plus `em1024_schaltung.md` G6; *angepasst an die Schaltung, 2026-12-18*).  Nach der Quittung bleibt der Inhalt lesbar, bis der nächste Verstoß ihn überschreibt.  RESET16 löscht ihn nicht.  Format: §3.2.
* Der verletzende Befehl **läuft zu Ende** (Abtastung am Befehlsende, kein Abbruch mitten im Befehl).  Mehrzugriffsbefehle (`LDM`, `LDIR`) können mehrere unterdrückte Zugriffe haben; gemerkt wird der erste.
* Die A5120.16 hatte `SEGT` fest H; mit Option treibt der Mapper den Pin.  Ohne Mapper wird er nicht angefasst.

**Offener Punkt (Auffrischung):** die Karte behält ihren Eigen-Auffrischgenerator und die Refresh-Einheit (RU), damit Original-DRAM-Karte und neue SRAM-Karte über Kreuz tauschbar bleiben.
Das Emulatormodell der SRAM-Karte hat **keine** RU-Quelle (der Hauptspeicher ist ein Byte-Array, Auffrischzyklen des U8001 — Status 0001 — werden nicht bewertet): offen, woher die neue Karte die Auffrischadresse/RU bezieht; im Modell ohne Wirkung.

## 7. Reset, Save-State, Ereignisse

* **RESET16:** Register und SEGT-Latch gelöscht (`EM::updateMode`, wie A33).  SRAMs und Fehlerlatch bleiben.  **Netz-Ein:** SRAMs = Muster, Fehlerlatch leer.
* **Save-State:** bei Mapper trägt das **Variantenbyte Bit 7**; danach (nach dem EM1024-Zusatzbyte): Register, SEGT-Latch, Fehlerwort (u16), Abbildungs-SRAM (8192), Schutz-SRAM (8192).
  Ohne Mapper **bitgleich** zu vorher (EM064/EM256/EM1024); Blöcke der anderen Bestückung werden abgewiesen.  Beim Laden wird der `SEGT`-Pegel der CPU aus dem Latch wiederhergestellt.
* **Ereignisse:** `MapperReg` (U8001-OUT ins Register), `MapperFehler` (Verstoß bzw. Quittung).  Der Zugriffs-Rückruf meldet unterdrückte Zugriffe mit `wirksam = false`; Tabellenfenster-Zugriffe werden nicht als Speicherzugriff gemeldet.

## 8. Debugger

* `dev em` (k1520dbg): Zeile **Mapper** mit Register (Kontext, MAPEN, PROTEN), SEGT-Zustand und Fehlerwort (R/W, I/D, Segment, Seite, PV/PW/PX).
* `dev emmap [Kontext] [all]`: dumpt die Einträge eines Kontexts (Vorgabe: der aktuelle); ohne `all` nur Abweichungen vom Anfangsmuster (`FF`/`00`).
* Speicheransicht/Disassembler am U8001 nutzen `cellFor16` mit dem tatsächlichen N/S → die abgebildete Zelle, wo der Zyklus abgebildet würde.
  Das gilt bei MAPEN = 1 auch für den Systembetrieb: Disassembler, Trace, `psa`, Speicherdump und Watch zeigen den abgebildeten Speicher.  Das Tabellenfenster zeigen sie nicht (dafür `dev emmap`).

## 9. Abweichungen von der Studie und Entscheidungen

1. **Kein `MAPPRG`** (Vorgabe Projektinhaber): im Programmiermodus hätte jeder Systemschreibzugriff (Push, Call, Unterbrechungsrahmen) in die SRAMs gehen können.  Stattdessen Tabellenfenster Segmente 64..127 (§5); Register-Bit 5 reserviert.
2. **Fenster unabhängig von MAPEN**, damit die Tabelle vor dem Einschalten gefüllt werden kann.  Folge: mit Option an und MAPEN = 0 ist das Verhalten nur für Systemzugriffe auf Segmente 64..127 anders als ohne Option.
3. **SN4/SN5 ≠ 0 im Fenster** wie SN4 = SN5 = 0 behandelt (Spiegel); Segmente 16..63 im Systembetrieb ohne SN6 spiegeln unverändert auf `SN & 15`.
4. **Kontext des Fensters = das Register** (kein Zusatzregister): Kernel setzt `CTX` des Ziel-Kontexts, schreibt, stellt zurück.
5. **I/D im Fenster aus Offsetbit A11**, daher liegen I-Einträge im Fenster bei Seitenoffset ≥ 800H.  Der MUTOS-Kernel läuft nichtsegmentiert; für die Fensterzugriffe braucht er segmentierte Adressen (`<<64+s>>…`), also Assemblerhilfe im Kernel (M1).
6. **Register im Spezial-E/A statt Standard-E/A mit AD6** (Vorgabe Projektinhaber 2026-12-18; Studie §4.7 Punkt 3 sah AD6 vor): keine Änderung an der A33/A35-Dekodierung.  **Lesepfad** (Studie offen): `SIN` liefert das Fehlerwort (§3.2, Punkt 7).
7. **Angepasst an `mutos8k-plus doc/plus/em1024_schaltung.md` (2026-12-18), weil die Platine es sonst 3..4 Gehäuse mehr kostet:** (a) `SIN` liefert nur das Fehlerwort, keine Lesewahl/Register-Rücklesen/Offset; (b) Fehlerwort als Rohbits (§3.2); (c) der **letzte** Verstoß gewinnt statt des ersten.  Die Quittung löscht SEGT (Modellannahme); RESET16 löscht den Fehlerlatch nicht.
8. **Speicher hinter dem Mapper** = DRAM-Modell der EM1024; Timing der Studie §4.8 nicht nachgebildet (ohne Wartetakt).
9. **Befehlsholen des Systembetriebs in Segment 0 wird abgebildet** (2026-12-23, mutos8k-plus Plan 61 §2.2; vorher lief der Systembetrieb nie durch
   die Abbildung).  Ein Term mehr in SEGSEL, Platine unverändert.  Original-MUTOS setzt `MAPEN` nie und merkt nichts davon.  Programme, die
   `MAPEN` setzen, müssen ihren Systemtext in jedem Kontext eintragen (§4); zwei Testprogramme dieses Repos waren anzupassen.
10. **Der ganze Systembetrieb wird abgebildet** (2026-12-24, ersetzt Punkt 9; mutos8k Plan 68).  Nur der Inhalt von SEGSEL ändert sich.  Der EM1024-Kernel aus Plan 61 (`MUTOS1M.SYS`) läuft damit
   nicht, er braucht gültige Einträge (D, Segment 0) (Plan 68, Paket K0).  Zum Nachstellen des alten GAL: `emstoer mapsys 1` (Debugger).

## 10. Tests

`EMMapper.*` (`tests/unit/cards/test_em_mapper.cpp`): Option aus/an, Dekodierung (Spezial-E/A, Standard-E/A unverändert), Reset, MAPEN = 0, Abbildung mit I/D-Trennung (Kontexte, Segmentweiche Modus 0), Systembetrieb (alle Speicherstatus und Segmente, SN4/SN5, Fenster, Segmentweiche Modus 0, `LDR`-Schreiben, Schutz),
Umzug des Systemtexts nach Segment 15 mit anschliessendem Trap aus der Kopie (`Z8001_SystemTextUmzug_MapenNahtlos_TrapAusKopie`),
Tabellenfenster Schreiben/Lesen (Stapel/Normalbetrieb/Segmente ohne SN6 unberührt, SN4/SN5, Option aus = Spiegelung), Schutz V/W/X mit SEGT/Fehlerwort (letzter gewinnt)/Quittung, SOUT/SIN im Normalbetrieb = Privileged-Trap, U880-Fenster, Save-State, und ein Z8001-Programm
(`Z8001_Normalbetrieb_CodeUndDatenGetrennt_SegtBeiSchreibschutz`): der System-Teil füllt die Tabelle über Segment 65 und springt per `IRET` in ein nichtsegmentiertes Normalprogramm, das Code
von einer und Daten von einer anderen Seite holt, `LDR` auf die Code-Seite trifft und dann eine schreibgeschützte Seite beschreibt — der Segmenttrap kommt am Befehlsende, die Routine liest den Latch.
CLI: `mutos8000_boot_em1024_mapper` (Original-MUTOS 8000 bootet mit Option an, `mem = 196608`).

## 11. 4 MB Haupt-RAM (`em=em1024+mapper+4m`, 2026-12-27)

Die RAM-Platine mit 2 x 2M x 8 und dem GAL MAPCTL `voll4m` (Projekt mutos8k, `em1024mmu/doc/ram4m.md`).  Nur mit Mapper (die Platine gibt es nur dort);
`EM::Config::ram4m`, Maschinenschlüssel `em=em1024+mapper+4m` (`boot_trace --em`, `k1520dbg --em`, C-API, Python, Oberfläche).  `k1520_em_variant` meldet weiter `em1024`.

* **Abgebildete Zyklen:** Seitennummer 10 Bit = Schutzbyte Bit 4 und 3, dann das Rahmenbyte.  Auch mit `PROTEN` = 0.
* **Alle anderen Speicherzyklen** (U880-Fenster, U8001 ohne Abbildung): `MA20` = Port B0H Bit 3, `MA21` = Bit 4.  `/RESET` löscht beide; sie sind nicht rücklesbar.
* **Tabellenfenster:** unberührt (greift nicht auf den Hauptspeicher zu).
* **Mit 1 MB** haben beide Bitpaare keine Wirkung (Spiegelung), wie bisher.
* **Einschaltzustand** (`--em-zufall`): alle 4 MB.  **Save-State:** Variantenbyte Bit 6, dahinter (nach SG2P/SG3P) ein Byte `MA21:MA20`; Blöcke der anderen Größe werden abgewiesen.
* **Debugger:** `em:ZELLE` bis `3FFFFF`; `dev emmap` zeigt die 10-Bit-Seite; `dev em` zeigt `MA21:MA20`.
* **Netzschatten:** eine Karte mit 4 MB wird immer gegen die Bestückung `voll4m` verglichen, über den ganzen Speicher.
* **Tests:** `EMMapper4M.*` (auch als `em_netz_schatten_mapper` gegen das Netzmodell), CLI `mutos8000_boot_em1024_mapper_4m`.

Nicht nachgebildet: die RC-Zeit von R303/R304 (nur im Netzmodell mit Zeiten) und eine 4-MB-Platine mit Standard-GAL (Fehlbestückung).
