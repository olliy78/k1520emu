# 55 — Weitere K1520-Karten: Farb-BWS, NANOS, OSS, MKD256, DSY5, K5120, K5126, XT-Festplatte

Stand: 2026-12-31, **umgesetzt** (K0–K7, K9–K12, K8 entfällt; Zweig `karten`); Stand je Paket in §7.  Offen: Fragen in §9 und §7b K11.
Merkposten: `doc/merkposten/k1520_karten.md`.

Kennzeichen: ohne Zeichen = durch Unterlage oder Quelltext belegt; **[Schluss]** = aus Treibercode gefolgert; **[?]** = offen.
„WB" = CPA_Workbench (`~/projects/CPA_Workbench`).

## 1. Ziel

Alle Karten, die CP/A am A5120 kennt und der Emulator noch nicht hat, als Option steckbar machen.  Vorgabe überall **aus**, ohne
neue Karte bleibt die Maschine bitgleich.

| Karte | Funktion | Schalter in CP/A | Ports / Speicher | Quellenlage | Form im Emulator |
|---|---|---|---|---|---|
| **Farb-BWS** (H. Poppe) | Textbild 80×24 und 64×32 in Farbe | `crt=bwshp` | F1H/F2H; F800H–FFFFH | **vollständig** | neue Karte |
| **NANOS-RAF 256K** | RAM-Floppy, 1–4 Karten | `rna=1` | Basis+0…+7 (C0H); Fenster F700H | **gut** | neue Karte |
| **MKD256** | RAM-Floppy 256/512 KB | `mkd256=1` | 88H; volle 64-KB-Seiten | nur Treiber | neue Karte |
| **OSS 062-8471** | RAM-Floppy 48 KB | `oss=1` | EEH/EFH; 4000H–FFFFH | **gut** | neue Karte, nur CP/A-Umfang |
| **DSY5** | Bildschirm, Bit 7 = invers | `crt=dsy5` | F800H | nur Treiber | Variante der K7024 |
| **K5120** | Floppy 250 kbit/s | `fdc=k5120` | 10H–18H | **vollständig** | Variante der K5122 |
| **K5126** | Floppy mit U8272 und DMA 8257 | `fdc=k5126`, Treiber fehlt | 10H–15H, 60H–6FH | **vollständig**, Gast: CP/M des BC25 | neue Karte statt K5122 |
| **XT-Festplattenadapter** | PC/XT-Controller, Laufwerk H: | `hdsk=1` | 40H–43H | **gut** | neue Karte |

**Entfällt (Anwenderentscheid 2026-12-30): PIO-Drucker.**  Drucker werden dafür nicht nachgebildet; die Karte K6022 gibt es schon (§3.6).

## 2. Quellen

Die Unterlagen liegen je Karte in einem Ordner unter `~/projects/robotron/K1520/`, jeweils mit einer `README.md`, die
Programmierung, Lücken und Herkunft zusammenfasst.  Die Links gelten, solange `robotron` neben dem Arbeitsbaum liegt.

| Karte | Ablage | Wichtigstes darin |
|---|---|---|
| Farb-BWS | [Farb-BWS_Heiko_Poppe](../../../robotron/K1520/Farb-BWS_Heiko_Poppe/README.md) | VHDL-Quelle des CPLD, Zeichengenerator `ZG6480.BIN`, Schaltplan, Beschreibung |
| NANOS | [RAM-Floppy_NANOS_256K](../../../robotron/K1520/RAM-Floppy_NANOS_256K/README.md) | CP/A-Treiber, vier EPOS-Treiber, Registertabelle aus dem hc-ddr-Wiki, Fotos |
| MKD256 | [RAM-Floppy_MKD256](../../../robotron/K1520/RAM-Floppy_MKD256/README.md) | nur CP/A-Treiber |
| OSS | [OSS_062-8471](../../../robotron/K1520/OSS_062-8471/README.md) | CP/A-Treiber; Verweis auf Betriebsdokumentation und Serviceschaltpläne |
| DSY5 | [Bildschirm_DSY5](../../../robotron/K1520/Bildschirm_DSY5/README.md) | nur CP/A-Treiber |
| PIO-Drucker | [PIO-Drucker_CPA](../../../robotron/K1520/PIO-Drucker_CPA/README.md) | CP/A-Treiber für 1152/1157, 1154, 1156 (nur Ablage, §3.6) |
| K5120 | [AFS_K5120](../../../robotron/K1520/AFS_K5120/README.md) | Verweise; Auswertung in `doc/a5120_alt/k5120.md`, ROMs in `doc/EPROMS/K5120/` |
| K5126 | [FDC_K5126](../../../robotron/K1520/FDC_K5126/README.md) | **Lade-ROM und BIOS des BC25 im Quelltext**, Diskettenabbilder; Verweis auf Handbuch und Schaltplan |
| XT-Platte | [XT-Festplattenadapter](../../../robotron/K1520/XT-Festplattenadapter/README.md) | CP/A-Treiber (fehlt in der WB), `HDFORMAT` mit Quelle, Handbuch WD1002S-WX2 |

**Nicht gefunden:** Handbuch oder Schaltplan zu MKD256, DSY5 und XT-Adapter, Schaltplan der NANOS-Karte.

**Lizenz:** Alle Unterlagen gehören ihren Autoren.  Handbücher und Fremdquellen kommen nicht ins Repository.  Ob ROM-Inhalte und
Gastprogramme eingecheckt werden dürfen, entscheidet der Anwender; freigegeben (2026-12-31) sind `ZG6480.BIN`
(`doc/EPROMS/BWS_Poppe/`), das Lade-ROM des BC25 und `HDFORMAT.COM` samt `HDPARAM.DAT` (§9 F4).  Die Archivabbilder
der BC25-Disketten kommen nicht ins Repository (Restdaten möglich), gebaut wird nach (§7b K10).

## 3. Befunde je Karte

### 3.1 Farb-BWS

- 2 KB Zeichen-RAM und 2 KB Farb-RAM liegen übereinander auf F800H (JP1).
- 4-Bit-Register: `OUT F1H` schreibt Bits 1–3, `OUT F2H` schreibt Bit 0, `IN F2H` liest alle vier (nur D0–D3 getrieben).

| Bit | 0 | 1 |
|---|---|---|
| 0 | Zeichen-RAM | Farb-RAM |
| 1 | 64×32 | 80×24 |
| 2 | Zwischenzeilen dunkel | Pseudografik in den Zwischenzeilen |
| 3 | Zeichensatz 1 | Zeichensatz 2 (nur 64×32) |

- Reset setzt 0000 oder 0010 (JP4); CP/A liest Bit 1 beim Kaltstart und wählt danach das Format.
- Farbbyte: untere vier Bits Zeichen, obere vier Hintergrund, je Rot, Grün, Blau, intensiv.
- Zeichengenerator 8 KB: 0000H 64×32 Satz 1, 0800H Satz 2, 1000H 80×24 Punktzeilen 1–8, 1800H Punktzeilen 9–10.
- Beim Lesen muss die Karte am A5120 den Hauptspeicher per /MEMDI ausblenden (JP6).

### 3.2 NANOS-RAF

Drei unabhängige Quellen stimmen überein (CP/A, EPOS, Wiki):

| Tor | Name | Wirkung |
|---|---|---|
| Basis+0 | LDAH | Kartenadresse Bits 8–15 |
| Basis+2 | LDBB | Bank: Bits 7/6 = Kartenadresse Bits 17/16 |
| Basis+4 / +5 | RAMDI / RAMEN | Speicher aus / ein (Datenbyte ohne Bedeutung) |
| Basis+6 / +7 | READDI / READEN | Lesen sperren / freigeben |

- Fenster 256 Byte auf F700H; Lesen **und** Schreiben gehen auf die Karte, nicht in den Hauptspeicher (CP/A prüft beides).
- CP/A setzt in LDBB die Bits 0–5 auf 1, EPOS auf 0.  Das Modell wertet sie nicht aus [?].
- Inhalt überlebt `/RESET`.  Betriebsart „192 KB + 64 KB Hauptspeicher" (EPOS 192K) entfällt.

### 3.3 MKD256 [Schluss]

- `OUT 88H`: Bit 0 Schreiben, Bit 1 Lesen, Bits 2–5 Seite (1 aus 4), Bits 6/7 256-KB-Block (1 aus 2); 0 = aus.
- Lesen: Datenlesezyklen kommen von der Karte, Schreibzyklen gehen in den Hauptspeicher.  Schreiben: umgekehrt.
- Befehlsholzyklen (/M1) bleiben im Hauptspeicher, sonst liefe das `LDIR` nicht weiter.
- 256 KB und 512 KB; der Treiber erkennt beide Größen selbst.  Er führt Prüfzeichen in Seite 0.

### 3.4 OSS 062-8471

- Für CP/A genügt: `OUT EEH,3CH` legt 4000H–FFFFH auf die Karte, `OUT EEH,00H` schaltet sie ab.  CP/A nutzt 4000H–F7FFH (46 KB).
- Inhalt nach `/RESET` undefiniert.
- Seitensteuerung, Interruptzähler, Speicher- und E/A-Schutz braucht nur SIOS 2.x, das nicht vorliegt
  (`doc/a5130_k8924/aup_analyse.md` §3).  Andere Steuerwörter (3AH, 78H) meldet das Modell im Log und wertet sie nicht aus.

### 3.5 DSY5

- Wie K7024 (F800H, 80×24), aber Bit 7 eines Zeichens stellt genau dieses Zeichen invers dar.  Kein Attribut für Folgezeichen.
- Der CP/A-Treiber führt den Kursor selbst über Bit 7.

### 3.6 PIO-Drucker und K6022: nichts zu bauen

- Die ADA K6022 ist umgesetzt (`core/cards/k6022/`, `installK6022`, Entwurf 23): zwei PIOs auf E0H–E7H für Lochbandstanzer und -leser.
- Ihr Handbuch (Heft 4, Adressierung) bestätigt die Portfolge des Modells: AB0 wählt Tor A/B, AB1 Daten/Steuerwort, AB2 die PIO, AB3–AB7
  die Basis.
- Kein CP/A-Druckertreiber passt auf die unveränderte K6022.  Typ 5 (1152/1157) und Typ 6/9 (1154) erwarten das Steuerwort auf
  Daten+1.  Typ 7/8 (1156) hat die Portfolge der K6022, verlangt aber eine umgelötete Karte (`bioscp56.mac`, Umbauvorschrift).
- Deshalb kein Arbeitspaket.  Gedruckt wird unter CP/A weiter seriell über die K8025.

### 3.7 K5120

`doc/a5120_alt/k5120.md` gilt: keine eigene Karte, sondern Bauart der K5122.  Unterschiede: 250 kbit/s fest, Tor B Bit 2 ist
Eingang /SYN statt Ausgang /HF, kein 8″-MFM.

### 3.8 K5126

| Port | Baustein |
|---|---|
| 10H–13H | PIO: Daten A, Steuer A, Daten B, Steuer B |
| 14H, 15H | U8272: Hauptstatus, Daten (gespiegelt auf 16H/17H) |
| 60H–6FH | DMA 8257 (60H Adresse, 61H Zähler Kanal 0, 68H Betriebsart/Status) |

- PIO A: Bits 0–3 Motor, 4 TC, 5 Präkompensation aus, 6 Mini, ASTB = Index.  PIO B: 0 INT, 1 Diskettenwechsel, 2 Indexsperre,
  3–5 Laufwerkskodierung, 6/7 Laufwerksauswahl.
- Übertragung byteweise über /BUSRQ.  FDC-Takt 8 MHz, bei Mini 4 MHz.
- **Gastsoftware ist vorhanden:** Lade-ROM (1 KB, für die K2526) und CP/M 2.2 des BC25.  Das ROM kopiert `DISKIO 2` nach F500H, das
  BIOS ruft es dort auf.  ROM, BIOS und Karte gehören also zusammen.
- `LR114` = 2 × 8″, `LR314` = 2 × 5,25″ doppelseitig.  Variante 3 lädt von Zylinder 0 im Format 5 × 1024, passt also zur K5601.
- Die Abbilder `DISK_1021` und `DISK_999` haben den Zylinder 0 der 8″-Variante (Seite 0 FM 26 × 128, Seite 1 MFM 26 × 256; gemessen
  mit `k1520disktool measure`).  Sie sind doppelseitig mit 81 Zylindern; ein passendes 8″-Laufwerksprofil fehlt
  (MF3200/MF6400: einseitig, 77 Spuren).
- `core/primitives/upd765.*` ist da und deckt die Befehle des Laders ab [Schluss].  Neu ist der 8257.

### 3.9 XT-Festplattenadapter

Tore 320H–323H des WD1002S-WX2, am K1520 auf 40H–43H:

| Tor | Lesen | Schreiben |
|---|---|---|
| 40H | Daten, Ergebnis | Daten, Kommando |
| 41H | Status: 0 REQ, 1 I/O, 2 C/D, 3 BUSY | Reset |
| 42H | Konfiguration | Auswahl (setzt BUSY) |
| 43H | – | DMA-/Interruptmaske |

- Kommandos zu 6 Byte: 00H, 01H, 03H, 04H, 08H, 0AH, 0BH, 0CH.  Abfragebetrieb, 512 Byte je Sektor, genau 4 Köpfe, bis 32 MB.
- **Widerspruch:** Das WD-Handbuch nennt C/D = 1 „Daten", beide Treiber werten C/D = 1 als Kommando oder Status.  Es gelten die Treiber.
- `HDFORMAT` legt Partition F5H und Laufwerksdaten ab 1ADH an; `HDPARAM.DAT` steht schon auf Port 40H.

### 3.10 Nachträge aus K0 (Treiberquellen, alle [Schluss] aus dem laufenden Code)

- **NANOS:** Das Fenster F700H liegt auf CP/As IM2-Vektortabelle; der Treiber sperrt die Interrupts.  LDAH bekommt die Seite als
  **Datenbyte**, A8–A15 sind beliebig.  READDI (+6) schreibt CP/A nie.  Der Test zählt je Karte bis zu 4 Bänke zu 64 KB und verlangt,
  dass der Hauptspeicher im Fenster unverändert bleibt.
- **MKD256:** Bei „Lesen" kommen auch **Operanden** (nicht /M1) von der Karte, nur /M1 bleibt im Hauptspeicher; darauf verlässt sich
  der Treiber.  Seite und Block sind 1 aus N kodiert, nicht binär.  Antwortet nur der zweite Block, gilt die Karte als 256 KB.
- **OSS:** Umschaltroutine auf 0020H, Puffer auf 0080H; das Verzeichnis wird bei jedem Kaltstart mit E5H gefüllt.
- **DSY5:** 84H–87H schreibt der Treiber als Leerzeichen mit Invers-Merker, nicht als Steuerzeichen in den Bildspeicher.
- **Farb-BWS:** CP/A schreibt F1H nie; es liest F2H und schreibt es mit geändertem Bit 0 zurück.  `FARBON` erkennt die Karte nur, wenn
  Lesen auf F800H das Farb-RAM liefert.
- **K5120:** einziger Unterschied im BIOS ist Tor B Bit 2 = 0 in den Tabellen MFM 5" und FM 8".  Startdiskette: gleicher Lader und
  gleiche Systemspuren wie beim K5122.
- **XT-Adapter:** Nach je 512 Byte müssen die Statusbits 4 und 5 null sein (Maske 3AH: 08H beim Schreiben, 0AH beim Lesen).  Jedes
  Schreiben auf 42H wählt aus, gleich welcher Wert.  04H formatiert das ganze Laufwerk (Interleave in Byte 4), dazu braucht
  `HDFORMAT` **0FH** (Sektorpuffer schreiben, 512 Byte).  03H liefert 4 Byte plus Ergebnisbyte.  MBR: 55AAH; steht FFH auf 1BDH, gelten
  8 Byte Laufwerksdaten ab 1ADH.

Testsysteme, Bauweg und erwartete Meldungen: `tests/fixtures/karten/README.md`.

## 4. Konflikte

| Bereich | Beteiligte | Folge |
|---|---|---|
| 88H–8BH | MKD256, RAF (88H/89H), Netz (nur Basis 88H) | schließen sich aus |
| C0H–C7H | NANOS (Basis C0H), Netz | **Vorauswahl der Oberfläche für das Netz am A5120 ist C0H** (§7a.1); eine Karte muss umziehen |
| 40H–43H | XT-Adapter, AUP 062-8531 | schließen sich aus |
| 10H–18H | K5120, K5126, K5122 | Auswahl des Floppy-Controllers |
| F800H–FFFFH | Farb-BWS, DSY5, K7024, K7023 | Auswahl der Bildschirmkarte |
| Laufwerk M: | alle RAM-Floppys | ein CP/A-System kennt nur eine Art |

F1H/F2H, EEH/EFH und 60H–6FH sind am Code geprüft frei, C0H–C7H nur ohne Netzkarte (§7a.1).

## 5. Aufbau im Emulator

### 5.1 Bus: Zyklusart für /MEMDI

`MemdiDriver::drivesMemdi(addr)` kennt nur die Adresse.  Das reicht nicht:

| Karte | braucht zusätzlich |
|---|---|
| MKD256 | Richtung **und** Befehlsholen gegen Datenlesen |
| NANOS | Richtung (READDI) |
| Farb-BWS | Richtung (/MEMDI nur beim Lesen) |

Umgesetzt in K1 (§7b): `drivesMemdi(addr, Zyklus)` mit `Zyklus {Befehl, Lesen, Schreiben}`.  Die Z80-Klasse holt Befehle und Operanden über
dieselbe Funktion `readByte`; sie muss dem Bus das Befehlsholen melden (auch das zweite Byte nach CB/ED/DD/FD, nicht das letzte
Byte von DD CB d op).  Das berührt den heißen Speicherpfad.  Bedingung: ohne Vorrangspeicher bleibt es bei dem einen Vergleich, und
der Durchsatz sinkt nicht messbar (Messung vorher und nachher, gleiche Last).

**Falle Bildspeicher:** `memWrite` verteilt jeden Schreibzyklus weiter an alle Karten; wer /MEMDI folgt, muss ihn über
`memdiActive()` selbst verwerfen.  Die MKD256 beschreibt volle 64-KB-Seiten, also auch F800H–FFFFH.  Die echten K7024 und
K7023 folgen /MEMDI beim Lesen und beim Schreiben (§7a.2), im Modell tun sie es heute nicht (nur K3521, K3525 und K3526 fragen
`memdiActive()` ab).  **K1 zieht das für beide Bildschirmkarten nach**; Lesen ist schon richtig, weil der Bus bei /MEMDI nur den
Vorrangspeicher fragt.

### 5.2 Karten und Auswahl

```
core/cards/nanos_raf/      NANOS-RAF (BusDevice + MemdiDriver), 1–4 Karten
core/cards/mkd256/         MKD256
core/cards/oss/            OSS 062-8471, CP/A-Umfang
core/cards/bws_poppe/      Farb-BWS, Zeichengenerator eingebettet
core/cards/k5126/          FDC K5126 (Upd765 + I8257 + Z80PIO)
core/primitives/i8257.*    DMA-Baustein
core/cards/xt_adapter/     Adapter + Controllermodell WD1002/OMTI
K7024::Config              Bauart DSY5
K5122::Config              Bauart K5120
```

- RAM-Floppys und XT-Adapter: gesteckt wie RAF und GIDE (`installXxx` nach dem Anlegen, vor dem ersten Lauf, Grund in `xxxFehler()`).
- Bildschirm und Floppy-Controller: Grundbestückung in `A5120Machine::Config` und im Konfigurationstext
  (`bildschirm = … | dsy5 | bws`, `afs = k5122 | k5120 | k5126`, `laderom = … | bc25_lr1 | bc25_lr3`).
- Alle zunächst nur am A5120/A5130/K8924.  Zwischenstände: Zusatzblock nur bei gesteckter Karte, alte Stände bleiben lesbar.
- RAM-Floppys mit Standby-Datei wie die RAF, außer der OSS (sie verliert den Inhalt).

### 5.3 Farbbild

Heute liefert `k1520_framebuffer` einen Wert je Bildpunkt für einfarbige Bilder.  Die BWS braucht 16 Farben.  Vorschlag, additiv:
derselbe Puffer mit Farbindex 0–15 und eine neue Abfrage `k1520_fb_palette`, die bei einfarbigen Karten „keine" meldet.  Die
Oberfläche wählt danach den Zeichenweg.  Bildgröße 640×240 (80×24) und 384×256 (64×32), Zeilen in der Anzeige verdoppelt.

### 5.4 Plattenabbild XT

Rohabbild (Zylinder × 4 × 17 × 512) über die Bausteine von GIDE/P8000 (`core/peripherals/winchester`, `gzip_datei`).  Eine leere
Platte beginnt unformatiert, damit `HDFORMAT` geprüft wird.

## 6. Testsysteme

Grundsatz: Die echten CP/A-Treiber prüfen die Karten.  Je Karte ein System aus der WB, das Ergebnis wird eingecheckt (die CI hat
keine WB); der Bauweg steht im Repository.

| Karte | System | Nachweis |
|---|---|---|
| NANOS, MKD256, OSS | WB `gide_a5120` mit dem jeweiligen Schalter | M: erscheint mit richtiger Größe; Datei hin und zurück bytegleich; ohne Karte meldet CP/A `??` |
| DSY5 | WB `bc_a5120`, `crt=dsy5` | Bildvergleich invers, Kursor |
| Farb-BWS | WB `gide_a5120`, `crt=bwshp` | Bild gegen Zeichengenerator, `SETCOLOR.COM`, `FARBON.COM`, beide Formate |
| K5120 | WB, `fdc=k5120` | Boot, Formatieren, Lesen, Schreiben |
| XT-Platte | WB, `hdsk=1`; `BIOSHD*.MAC` dafür in die WB übernehmen | `HDFORMAT`, dann H: beschreiben und lesen |
| K5126 | CP/M des BC25 mit `LR314` bzw. `LR114` | Boot, `FORM`, `TST5126.BAS` |

`HDFORMAT.COM` ist zu prüfen: `hdformat.com` aus der GIDE-Beigabe der WB gehört zu anderer Hardware.

## 7. Arbeitspakete

Regeln wie in Entwurf 50 §8 (Bau und Test nur über `tools/dev.sh`, Code ohne Umlaute, keine neuen langsamen Tests ohne
`fach_*`-Label).  Jedes Paket umfasst Kern, C-ABI, Python, Werkzeuge, Oberfläche, Tests und Doku seiner Karte.

| AP | Inhalt | hängt ab von | Abnahme |
|---|---|---|---|
| **K0** ✔ | Bestandsaufnahme: Portkarte am Code, /MEMDI bei K7024/K7023, Tempo-Ausgangswert, Testsysteme mit der WB bauen | – | Tabelle hier in §7a, Testsysteme eingecheckt |
| **K1** ✔ | Bus: Zyklusart (§5.1) | K0 | alle Bestandstests grün, EM bitgleich, Tempo gehalten |
| **K2** ✔ | NANOS-RAF | K1 | §6 |
| **K3** ✔ | OSS | K1 | §6 |
| **K4** ✔ | MKD256 | K1 | §6, 256 und 512 KB, Bild bleibt heil |
| **K5** ✔ | DSY5 | K0 | §6 |
| **K6** ✔ | K5120 | K0 | §6 |
| **K7** ✔ | Farb-BWS: Karte und Farbweg (§5.3) | K1 | §6; einfarbige Karten bitgleich |
| **K8** | entfällt (PIO-Drucker, §3.6) | – | – |
| **K9** ✔ | XT-Adapter | K0 | §6 |
| **K10** ✔ | K5126: 8257, Karte, Lade-ROM, 5,25″-Weg; danach 8″-Profil doppelseitig | K0 | §6 |
| **K12** ✔ | K8915 mit Festplatte (HDC 045-8767), Entwurf `55a_k8915_festplatte.md`; vor K11 | K10 | dort §3 |
| **K11** ✔ | Abschluss: Merkposten `k1520_karten.md`, Handbuch, `CLAUDE.md`-Absatz, `tools/test_auswahl.py`, Paket | alle | `tools/dev.sh test-merge` |

Reihenfolge: K0 → K1 → K2 → K3 → K4 → K5 → K6 → K7 → K9 → K10 → K11.  K5, K6 und K9 hängen nicht an K1 und können in
eigenen Arbeitsbäumen parallel laufen.

## 7a. Ergebnisse K0 (2026-12-30)

### 7a.0 Ausgangsstand der Tests

`tools/dev.sh build` und `tools/dev.sh test` auf `2d0291e0` (kein Code geändert): 5404 Fälle, **einer rot**, 19 übersprungen oder
abgeschaltet (fehlende Echtdaten).  Rot war `py_diskkatalog_abfrage::test_menge_jede_suchform_unter_einer_sekunde`
(`{'kurzer anfang': 1.1034557829999994}`, Grenze 1,0 s) bei Maschinenlast um 25; einzeln wiederholt ist er grün.

### 7a.1 Portkarte des A5120 am Code

Grundbestückung (Anmeldung am Bus: `registerIO` wirft bei doppelter Belegung, `core/bus/k1520_bus.cpp:6`):

| Tore | Karte | Fundstelle |
|---|---|---|
| 00H–0FH | ZRE K2526 (00H–07H U-Bus, 08H–0BH BS-PIO, 0CH–0FH CTC) | `core/cards/k2526/k2526.cpp:140`, Verteilung `:250` ff. |
| 10H–18H | K5122 (10H–13H, 14H–17H, 18H) | `core/machines/a5120/a5120.cpp:213` |
| 50H–5FH | ASS K8025 | `core/machines/a5120/a5120.cpp:210`, `core/cards/k8025/k8025.cpp:243` |

K7024, K7023, K3521, K3525, K3526 und K7636 (hängt am U-Bus der ZRE) melden keine eigenen Tore an.

| Option | Tore | Basis | Fundstelle |
|---|---|---|---|
| RAF | 88H–89H | fest | `raf.h:31`, `raf.cpp:26` |
| K6022 | E0H–E7H | fest | `machine.h` (`K6022_BASIS`), `k6022.cpp:62` |
| K5020 | 30H–37H | fest je Maschine | `k5020.h:67`, `k5020.cpp:26` |
| AUP | 40H–43H; Sonderschnittstelle B0H–B7H | fest | `aup.h:98-100`, `aup.cpp:70` |
| GIDE | Basis+4…+F (Oberfläche D4H–DFH) | wählbar, Vielfache von 10H | `gide.cpp:30`, `app/profil.py:155` |
| GUN-USB | Basis…+3 (Oberfläche 84H–87H) | wählbar, Vielfache von 4 | `gun_usb.cpp:43`, `app/profil.py:158` |
| Netz (KCNet) | Basis…+3 (**Oberfläche C0H–C3H**, Kern 88H) | wählbar, Vielfache von 4 | `gun_net.cpp:52`, `gun_net.h:53`, `app/profil.py:161` |
| Sound | Basis+0/+1, +4…+7 (38H–39H, 3CH–3FH); +2/+3 frei | wählbar, Vielfache von 8 | `sound_k1520.cpp:161` |
| EM | A8H–AFH; EM1024 zusätzlich B0H | fest | `em.cpp:90-92`, `em.h:92` |
| K3521 | keine | – | – |

EM1024 (B0H) und die AUP-Sonderschnittstelle (B0H–B7H) schließen sich schon heute aus.

| Gesuchter Bereich | Befund | mögliche Kollision |
|---|---|---|
| F1H/F2H (Farb-BWS) | frei | nur eine nach F0H gelegte Karte mit wählbarer Basis |
| EEH/EFH (OSS) | frei (K6022 endet bei E7H) | nur GIDE mit Basis E0H (dann ohnehin Konflikt mit K6022) |
| C0H–C7H (NANOS) | frei ohne Netzkarte | **Netz in der Vorauswahl der Oberfläche (C0H–C3H)** |
| 60H–6FH (8257) | frei | keine bei Vorauswahl |
| 40H–43H (XT) | frei ohne AUP | AUP |
| 88H (MKD256) | frei | RAF; Netz mit Basis 88H |
| 10H–18H | belegt durch K5122 | K5120 und K5126 **ersetzen** sie |

„Spiegelung" (unvollständige Dekodierung der echten Karten) bildet der Bus nicht nach: nicht angemeldete Tore lesen FFH.
Die K5122 meldet 19H–1FH nicht an; die für die K5126 genannte Spiegelung 16H/17H muss die neue Karte selbst anmelden.

### 7a.2 /MEMDI an K7024 und K7023: beide folgen, lesend und schreibend

| Karte | Beleg | Aussage |
|---|---|---|
| K7024.30 (012-6821) | Serviceschaltplan `ASS_K7024.30_K7024.40_Serviceschaltplaene.pdf`, PDF-S. 8 | X1:B09 /MEMDI geht unmittelbar auf Pin 01 des Adressdekoder-NAND A6 (T530), neben /RFSH (Pin 12) |
| K7024.40 (062-8640) | ebenda, PDF-S. 14 | gleiche Beschaltung |
| K7024.30/.40 | Betriebsdokumentation `K7024.XX-Betriebsdokumentation.pdf`, S. 11 (Abschn. 14) | „Der Adreßbus (AB0 … AB15) und das Steuersignal MREQ = 0 … bilden die gültige Speicheradresse für den Bildinhaltspeicher (MEMDI = 1; RFSH = 1)" (die Signalnamen sind dort überstrichen) |
| K7023 | Betriebsdokumentation `ASS_K7023_Betriebsdokumentation.pdf`, S. 12 (Abschn. 3.10) | „Die Sperrung wird vorgenommen bei anliegender Bildschirmgeräteadresse und aktivem Signal MREQ sowie nichtaktivem Signal MEMDI."; Durchschalten über A8 „bei eingeschaltetem MREQ und nichtaktivem MEMDI" |

Der Kartenselekt entsteht also nur bei inaktivem /MEMDI; damit entfallen bei aktivem /MEMDI Schreiben, Lesen und /RDY.
Fundort der PDFs: `~/projects/robotron/tiffe_de_Robotron/www.tiffe.de/Robotron/K1520/K7024|K7023/`.
K7023.01 ist nicht eigens geprüft; laut Ergänzungsblatt derselben Dokumentation unterscheidet sie sich nur in Darstellung und
Schaltern [Schluss].

Folge für K1: Ein EM-Fenster auf F000H–FFFFH darf den Bildspeicher nicht mehr beschreiben.  Heute tut es das; die Änderung ist
eine gewollte Abweichung von „EM bitgleich" und braucht einen eigenen Testfall.

### 7a.3 Tempo-Ausgangswert

Verfahren: CP/A-Kaltstart (200 Mio Takte), danach Interrupts aus, eine speicherlastige Schleife bei 4000H (LDIR über 4 KB,
dann 256 × PUSH/CALL/CB-, DD- und DD-CB-Befehle) und 1 000 000 000 Takte; gemessen wird nur die CPU-Zeit dieser Phase
(`CLOCK_PROCESS_CPUTIME_ID`).  Release-Bau (`-O3`, `LOG_LEVEL=3`), Ryzen 7 PRO 5850U, `taskset -c 4`, 9 Läufe je Variante
abwechselnd, Stand `2d0291e0`.

| Variante | Median | Kleinst … Größt | MTakte/s (Median) |
|---|---|---|---|
| ohne EM | **10,79 s** | 9,39 … 12,49 s | 92,7 |
| `em256` | **13,11 s** | 11,67 … 18,97 s | 76,3 |

Die Streuung ist groß (±15 %), weil fremde Prozesse liefen (Last 9 bis 16); `perf` fehlt, Zählerzugriff ist gesperrt.  Für K1
taugen die absoluten Werte deshalb nur grob: **alte und neue Bibliothek abwechselnd in derselben Reihe messen** und je den
Kleinstwert und den Median vergleichen.

Wiederholen (`k0tempo.cpp` = Quelltext unten; `R` = Arbeitsbaum, nach `tools/dev.sh build`):

```sh
g++ -O2 -std=c++17 -I$R -I$R/build k0tempo.cpp -L$R/build -lk1520core -Wl,-rpath,$R/build -o k0tempo
cp $R/disks/a5120_cpa/a5120_cpa_k5601_system.hfe d.hfe
for i in $(seq 9); do for v in "" em256; do taskset -c 4 ./k0tempo d.hfe $v 2>/dev/null | tail -1; done; done
```

Vergleich alt/neu: die alte `libk1520core.so` aus einem Bau von `2d0291e0` in ein eigenes Verzeichnis legen und das Programm
mit `LD_LIBRARY_PATH` abwechselnd darauf zeigen lassen (dazu ohne `-Wl,-rpath` binden).

<details><summary>k0tempo.cpp</summary>

```cpp
// K0 Tempo-Messung: CP/A-Kaltstart, dann feste Taktzahl einer speicherlastigen Z80-Schleife.
#include "core/machines/a5120/a5120.h"
#include <cstdio>
#include <ctime>
#include <string>
static double cpu() { timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "k0tempo <disk.hfe> [em256]\n"); return 2; }
    A5120Machine::Config c;
    if (argc > 2) c.em = A5120Machine::Config::Em::em256;
    A5120Machine m(c);
    if (!m.mountDisk(0, argv[1], "cpa800", false)) return 3;
    m.powerOn();
    for (int i = 0; i < 2000; ++i) m.run(100000);          // 200 Mio Takte Kaltstart
    std::string s;
    for (int r = 0; r < 24; ++r) for (int k = 0; k < 80; ++k) { uint8_t ch = m.screenChar(k, r) & 0x7F; s += ch >= 32 ? char(ch) : ' '; }
    if (s.find("A>") == std::string::npos && s.find("Uhrzeit") == std::string::npos) { std::fprintf(stderr, "Boot: %s\n", s.c_str()); return 4; }
    // Last: LDIR 4 KB, PUSH/POP, CALL/RET, CB-, DD- und ED-Befehle.
    static const uint8_t p[] = {
        0x31,0x00,0xB0,              // 4000 LD SP,B000
        0xDD,0x21,0x00,0x90,         // 4003 LD IX,9000
        0x21,0x00,0x60,              // 4007 LD HL,6000
        0x11,0x00,0x70,              //      LD DE,7000
        0x01,0x00,0x10,              //      LD BC,1000
        0xED,0xB0,                   //      LDIR
        0x21,0x00,0x60,              //      LD HL,6000
        0x06,0x00,                   //      LD B,0
        0xE5,0xC5,                   // 4017 PUSH HL; PUSH BC
        0xCD,0x30,0x40,              //      CALL 4030
        0xC1,0xE1,                   //      POP BC; POP HL
        0x23,                        //      INC HL
        0x10,0xF6,                   //      DJNZ 4017
        0xC3,0x07,0x40};             //      JP 4007
    static const uint8_t u[] = {0x7E,0xCB,0x46,0xDD,0x34,0x05,0xDD,0xCB,0x05,0x46,0x77,0xC9};
    for (size_t i = 0; i < sizeof p; ++i) m.memWriteDebug(uint16_t(0x4000 + i), p[i]);
    for (size_t i = 0; i < sizeof u; ++i) m.memWriteDebug(uint16_t(0x4030 + i), u[i]);
    Z80& z = m.cpuDebug();
    z.PC = 0x4000; z.IFF1 = z.IFF2 = false; z.halted = false;
    const long long ziel = 1'000'000'000;
    long long n = 0;
    const double t0 = cpu();
    while (n < ziel) n += m.run(100000);
    const double t = cpu() - t0;
    if (z.PC < 0x4000 || z.PC >= 0x4040) { std::fprintf(stderr, "PC=%04X\n", z.PC); return 5; }
    std::printf("%lld %.3f %.1f\n", n, t, n / t / 1e6);     // Takte, CPU-s, MTakte/s
}
```

</details>

### 7a.4 Befehlsholzyklen (`core/primitives/z80.cpp`)

| Stelle | Zyklus am Gerät | Zugriff im Kern |
|---|---|---|
| erstes Opcode-Byte, `step()` (:865 ff.) | M1 | `fetchByte` |
| zweites Byte nach CB (`execCB` :1163) | M1 | `fetchByte` |
| nach DD (`execDD` :1216) und FD (`execFD` :1327) | M1 | `fetchByte`; unbekannte Opcodes gehen ohne neues Holen an `execMain` |
| nach ED (`execED` :1555) | M1 | `fetchByte` |
| DD CB d op, FD CB d op (:1431, :1486): d und op | **kein** M1 | `fetchByte` |
| Operanden und Adressen | Lesen | `fetchByte` / `fetchWord` → `readWord` |
| Wiederholbefehle (LDIR, CPIR, INIR, OTIR …) | M1 je Durchlauf | `PC -= 2`, also neues Holen über `step`/`execED` |
| HALT | M1-Zyklen ohne Wirkung | **kein Zugriff** (`step` :866) |
| NMI | ein M1, Byte verworfen | kein Zugriff (nur `push`) |
| Interruptquittung IM 0/1 | M1+IORQ, ohne /MREQ | kein Speicherzugriff; IM 0 nur als RST |
| IM 2 | Quittung, dann zwei Datenlesezyklen | `readWord` (:824) |

`readByte` setzen: `core/cards/k2526/k2526.cpp:71` (ZVE1, mit Q240) und `:107` (ZVE2) — nur diese beiden zählen für den A5120.
Außerdem `k2521.cpp:56`, `zre8762.cpp:18`, `pc1715_zre.cpp:189`, `machines/pc1715/pc1715.cpp:154`, `mc80/zve3x.cpp:21`,
`p8000/karte8.cpp:142`, `p8000/wdc.cpp:83`, `printer/{sd1157_steuerung.cpp:177,k6313_ccb.cpp:213,k6316_steuerung.cpp:171}`,
`peripherals/tastatur1715/tastatur1715.cpp:45`, die Tests (`test_z80`, `test_em`, `test_gide`, `test_gide_rtc`, `test_gun_net`,
`test_gun_usb`, `test_k5020`, `test_raf`) und `cparun/` (eigene Z80-Kopie, nicht betroffen).

`drivesMemdi` überschreiben `core/cards/em/em.cpp:253` und Testklassen in `test_bus`, `test_k3521`, `test_k3525`, `test_k3526`,
`test_k3820`.

**Empfehlung für K1:**

1. `Z80` bekommt `bool m1 = false;`.  Nur die fünf M1-Stellen (`step`, `execCB`, `execDD`, `execFD`, `execED`) setzen es um ihr
   `fetchByte` herum.  Kein neuer Callback, kein Zweig, die übrigen Nutzer von `readByte` bleiben unberührt.
2. Nur die zwei Lambdas der K2526 reichen es weiter: `bus_.memRead(a, cpu_.m1)` bzw. `zve2_.m1`; Vorgabe des Parameters `false`.
3. `K1520Bus` wertet es allein im vorhandenen Zweig `!memdi_drivers_.empty()` aus und bildet dort `Zyklus::Befehl` oder
   `Zyklus::Lesen`; `memWrite` bildet `Zyklus::Schreiben`.  Ohne Vorrangspeicher bleibt es beim einen Vergleich.
4. `drivesMemdi(addr, Zyklus)`; EM und die Testklassen ignorieren den Zyklus.

Die Alternative eigener Callback `readOpcode` müsste an jeder Stelle oben gesetzt oder je Holen geprüft werden.  Die
Debugger- und Trace-Zugriffe (`memReadDebug`) zählen als Datenlesen.

## 7b. Stand der Umsetzung

### K1: Zyklusart am Bus (2026-12-30)

**Umgesetzt** wie in §7a.4 empfohlen:

- `enum class Zyklus {Befehl, Lesen, Schreiben}`, `MemdiDriver::drivesMemdi(addr, Zyklus)`, `K1520Bus::memRead(addr, m1 = false)`;
  Debugger- und Trace-Zugriffe zaehlen als Lesen.  Bei mehreren Treibern gewinnt je Zugriff der zuerst angemeldete, der zieht,
  beim Lesen wie beim Schreiben.
- `Z80::m1` an den fuenf M1-Stellen (`fetchOpcode`, eingebettet); beide CPUs der K2526 reichen ihn an den Bus.
- K7024 und K7023 verwerfen Schreibzyklen bei `memdiActive()` (§7a.2).  Ein EM-Fenster ueber F800H-FFFFH beschreibt das Bild
  nicht mehr; ohne Vorrangspeicher (K8915, PRG 710, A5120 ohne EM) aendert sich nichts.  `vramWrite` kommt weiter an.

**Tempo** (§7a.3, 200 Mio Takte, alte und neue Bibliothek abwechselnd, je 15 Laeufe, Fremdlast 17-23): paarweiser Median
neu/alt **1,006** ohne EM (Kleinstwert 2,68 -> 2,58 s, Median 3,78 -> 3,85 s) und **0,989** mit `em256` (Median 4,93 -> 4,80 s).
callgrind ueber denselben Lauf: 24,978 -> 24,922 Mrd. Befehle (-0,2 %).  Die absoluten Zeiten haengen an der Fremdlast.
Falle: ein nicht eingebettetes `fetchOpcode`, das `fetchByte` ruft, kostete rund 7 % Laufzeit.

**Waechter:** `Zyklus.*` (`tests/unit/bus/test_zyklus.cpp`): Zyklusfolge je Befehlsklasse (Praefixe, DD CB d op, LDIR, IM2,
PUSH/POP), LDIR mit einem nur beim Lesen ziehenden Treiber, Vorrang bei zwei Treibern, /M1 von ZVE1 und ZVE2, K7024/K7023
unter /MEMDI, EM-Fenster ueber dem Bild.

### K2: NANOS-RAF, 1 bis 4 Karten (2026-12-30)

**Umgesetzt:**

- Unterbau `core/cards/ramfloppy/`: `RamFloppyKarte` (BusDevice + MemdiDriver + linearer Inhalt: Ablage, Save-State, Stecken mit
  Torpruefung) und die Typtabelle (`ramFloppyTypen`, `ramFloppyErzeugen`).  Karte `core/cards/nanos_raf/`; alle 1-4 Karten sind
  EIN Geraet (ein Flagvergleich im heissen Pfad, gleichzeitig eingeschaltete Karten werden alle beschrieben, gelesen wird die erste).
- `K1520Machine::installRamFloppy(typ, basis)` (nur A5120Machine), C-ABI `k1520_ramfloppy_*`, Python `ramfloppy=`/`ramfloppy_basis=`,
  `--ramfloppy typ[@basis]` (`k1520dbg`, `boot_trace`), Debuggerbefehl `ramfloppy`.
- Oberflaeche: Eintraege im Feld *RAM-Disk* (`Programmprofil.ramfloppy_typen`), Konfiguration `machine.ramfloppy` nur mit Karte,
  Ablage je Typ `nanos<n>_<programm>.bin`.
- Zustandsdatei: Version 10 mit Kartenblock nur bei gesteckter Karte, sonst weiter 9.  Ein Stand ohne Block laedt in eine
  Maschine mit Karte (Inhalt bleibt, Latches aus).
- [?] Ohne READEN zieht die Karte beim Lesen nicht.  [?] /MEMDI gleichzeitig mit dem EM: das EM gewinnt (zuerst angemeldet).

**Waechter:** `NanosRaf.*`, `NanosMaschine.*`, `NanosCpa.*` (OSNAN1/OSNAN4: Banner, PIP hin und zurueck bytegleich, RESET,
ohne Karte `??`), `py_ramfloppy_api`, `py_ramfloppy_gui`.

**Offen:** Merkposten, Handbuch-Gesamtbild und `CLAUDE.md`-Absatz in K11.  Die Netz-Vorauswahl C0H kollidiert mit der NANOS-Basis;
die Netzkarte faellt dann mit Meldung weg.

### K3: OSS 062-8471, CP/A-Umfang (2026-12-31)

**Umgesetzt:** Typ `oss` im Unterbau aus K2 (`core/cards/oss/`), Auswahl/Konfiguration/C-ABI/Werkzeuge wie NANOS.

- Tore EEH/EFH fest (belegt: Handbuch Abb. 5, AB0 nicht dekodiert); 3CH legt 4000H–FFFFH auf die Karte (auch Befehlsholen,
  belegt Abschn. 15.5.1), 00H und /RESET schalten ab.  Jedes andere Steuerwort schaltet ab, eine Warnung je Wert.
  [?] Am Geraet schriebe 3AH in den Seitensteuerspeicher.
- Inhalt nach Netz-Ein und /RESET: A5H.  Neuer Schalter `RamFloppyKarte::standbyFaehig()` (Oberflaeche:
  `app/raf.py::OHNE_STANDBY`, Kaestchen ausgegraut, keine Datei).  Ein Zwischenstand ohne Kartenblock setzt die OSS
  wie ein RESET zurueck.
- [?] Handbuch 15.3.1 Nr. 5: die damalige Bildspeicherkarte stoert den Parallelbetrieb ab F800H; im Emulator folgt sie
  /MEMDI (K1).  Der CP/A-Treiber nutzt nur bis F7FFH.

**Waechter:** `Oss.*`, `OssCpa.*` (`OSOSS.COM`), `OssMaschine.*`, `py_ramfloppy_api`, `py_ramfloppy_gui`.
**Nicht gebaut (nur SIOS):** Seitensteuerung, Interruptzaehler, Speicher-/E/A-Schutz, NMI.

### K4: MKD256, 256 und 512 KB (2026-12-31)

**Umgesetzt:** Typen `mkd256`/`mkd512` (`core/cards/mkd256/`), Auswahl/Konfiguration/Stand-by/C-ABI/Werkzeuge wie NANOS.

- Tor 88H nur schreiben; Lesen wirkt allein auf Datenlesezyklen (auch Operanden), Schreiben allein auf Schreibzyklen,
  Befehlsholen nie.  `mkd256` antwortet bei Block 2 nicht: der Treiber liest den Hauptspeicher und meldet 256 KB.
- [?] Nicht genau ein Seiten- und ein Blockbit: keine Antwort.  [?] Beide Richtungsbits: beides wirkt.
  [?] /RESET: aus, Inhalt bleibt.
- **Debugger-Sicht:** `A5120Machine::memReadDebug` (Disassembler, `where`, `mem`, C-ABI `k1520_mem_read`) liest wie ein
  Befehlsholzyklus.  Sonst zeigte er bei eingeschaltetem Lesen die Karte statt des Programms.  Fuer NANOS, OSS und EM
  aendert das nichts.  Die beiden RAM-Beobachter der Maschine (`[03F8H]`, SCPX-Vektor) lesen ebenso.  Schreiben aus
  dem Debugger wirkt wie ein Schreibzyklus.  Karteninhalt: `ramfloppy_peek` / Befehl `ramfloppy`.
- **ZRE-Ladephase:** nach /RESET sind alle drei Kartenarten aus.  [?] Waere bei eingeblendetem Boot-ROM eine Karte
  an, gewoenne im Modell die Karte (/MEMDI); ob das ROM der ZRE /MEMDI beachtet, ist nicht belegt.
- ZVE2/DMA: die Sperre gilt fuer jeden Buszugriff; der Treiber sperrt die Interrupts und schaltet nach jedem `LDIR` ab.

**Waechter:** `Mkd256.*`, `MkdCpa.*` (`OSMKD.COM`), `MkdMaschine.*`, `py_ramfloppy_api`, `py_ramfloppy_gui`.

### K5: Bildschirm DSY5 (2026-12-30)

- Bauart der K7024 (`K7024::A5120Config::Bauart`, `forDsy5()`): Bit 7 invertiert alle 12 Zeilen der Zelle statt nur 10-11;
  Zeichengenerator, F800H, Lesesperre und /MEMDI unveraendert.  84H-87H sind normale inverse Zeichen (Code < 20H = Leerfeld).
- Auswahl `bildschirm=dsy5` (Konfigurationstext, `--bildschirm dsy5`, Python, Feld *Bildschirmkarte*); `k1520_a5120_bildschirm`
  meldet 3.  Nicht mit dem Umschalter kombinierbar, Bruecke wie K7024.
- Zwischenstand: Format unveraendert (nur Bildspeicher).  Wie bei K7023/K7024 wird die Bauart nicht geprueft; geladen wird,
  was die Maschine hat.
- Textabfragen: Python blendet Bit 7 schon immer aus; `k1520dbg`/`boot_trace` blenden es bei DSY5 aus, der Konsolenmodus
  zeigt die Zellen invers (ANSI) statt den Cursor dorthin zu setzen.  Das Testgeruest `vramText()` behandelt Bit 7 weiter als
  Nichtzeichen.
- Waechter: `K7024Dsy5.*`, `A5120Bildschirm.Dsy5*`/`ZwischenstandDsy5`, `Dsy5Cpa.*` (OSDSY5.COM), `py_a5120_konfig`,
  `py_a5120_modelle`, `py_bildschirm_schalter`.

### K6: AFS K5120 (2026-12-30)

- Bauart der K5122 (`K5122::Config`, `A5120Machine::Config::afs`): /HF wirkt nicht (Steuer-PIO B2 = /SYN, liest 1),
  Datenrate 250 kbit/s.  K5122 bitgleich (im heissen Weg ein zusaetzlicher Vergleich in `hfHoheFrequenz`).
- **8″-MFM** (500 kbit/s, nur an MF6400): Lesen liefert Fluss ohne Adressmarken (Index-Zeitablauf des Gastes meldet den
  Fehler), Vollspur-Schreiben hinterlaesst eine leere Spur [?].  Nicht nachgebildet: /SYN als Signal, MK/MKE-Unterschiede,
  Profil K5600.00, Einzelsektor-Schreiben in eine 8″-MFM-Spur (ohne Marke nicht erreichbar).
- **Lade-ROM:** kein eigenes; `doc/EPROMS/K5120/` enthaelt nur die Marken- und Schreib-PROMs der Karte.  Vorgabe
  `zre.rom` (v09_2) startet die K5120.
- Auswahl `afs=k5122|k5120` (Konfigurationstext, `--afs`, Python `konfig`/`.afs`, `k1520_a5120_afs`, Feld
  *Floppy-Controller*); nicht im Zwischenstand.  Die K5126 wird als eigene Karte ein dritter Wert.
- **Versuch K5122-CP/A auf der K5120:** startet unveraendert bis zum Prompt, `DIR` geht (es schreibt nur /HF = 1).
  `OSK5120.COM` auf eigener Startdiskette: Kaltstart, FORMAT B: (Spur 0-2 mit Vergleichslesen), Datei hin und bytegleich
  zurueck.  Befund am Rand (auch auf der K5122, also Gast): auf einer nur in Spur 0-2 bzw. 0-9 formatierten Diskette meldet
  CP/A `Bdos Err On B: Select`; der Test schreibt deshalb auf eine voll formatierte zweite Diskette.
- Waechter: `K5122Test.K5120_*`, `K5122Test.FormatWrite_K5120*`, `K5120Cpa.*`, `py_a5120_konfig`, `py_a5120_modelle`.

### K7: Farb-BWS von Heiko Poppe (2026-12-31)

- Karte `core/cards/bws_poppe/`, nach `BWS_64_80_COLOR.vhd`: Fenster F800H-FFFFH (Zeichen- bzw. Farb-RAM), Register an F1H
  (Bits 1-3) und F2H (Bit 0, lesbar D0-D3), 80x24 in der Zelle 8x10, 64x32 in 6x8.  Auswahl `bildschirm=bws` bzw. `bws64`
  (= JP4: Format nach Reset), `k1520_a5120_bildschirm` meldet 4; die K7024 entfaellt, nicht mit dem Umschalter kombinierbar.
- /MEMDI: die Karte zieht es bei jedem Zugriff auf F800H (Eingang fest H, JP6 = Ausgang), lesend und schreibend; der
  Hauptspeicher bleibt darunter unberuehrt.  **Abweichung vom Geraet [?]:** sie tritt hinter andere /MEMDI-Treiber zurueck
  (`addMemdiDriver(..., nachrangig)`), damit EM-Fenster und RAM-Floppys (MKD256, OSS) das Bild nicht beschreiben.
- Zeichengenerator fest eingebaut (`chargen_bws_poppe.h`, Beleg `doc/EPROMS/BWS_Poppe/`).
- Farbweg: `k1520_framebuffer` liefert Farbindizes 0-15, `k1520_fb_palette` die 16 Farben (0 bei einfarbigen Karten).  Bits
  Rot, Gruen, Blau, intensiv; Pegel aus dem Schaltplan (2k7, Intensitaet ueber Diode und 3k6) als {0, 60, 200, 255} [?].
  Die Oberflaeche hat dafuer eigene Textur und eigenen Shader; der einfarbige Weg ist unveraendert.
- Farb-RAM nach Netz-Ein 07H [?] (am Geraet unbestimmt).
- Zwischenstand: Version 11 nur mit dieser Karte; ein Stand mit/ohne Farb-BWS wird von der anderen Bestueckung abgelehnt.
- Waechter: `BwsPoppe.*`, `BwsCpa.*` (OSBWS/FARBON/SETCOLOR), `BwsZwischenstand.*`, `BwsMaschine.*`, `py_farb_bws`.

### K9: XT-Festplattenadapter (2026-12-31)

- Karte `core/cards/xt_adapter/`, Steckweg `installXtAdapter` (nur A5120/A5130/K8924), C-ABI `k1520_xt_*`, Python `xt=`,
  `--xt`/`--xt-image`, Debugger `xt`, Oberflaeche (`app/xt.py`, Zeile unter *Erweiterungskarten*, Kasten *XT-Festplatte*,
  Leuchte **HD**, `general.xt`).  Nicht im Save-State (wie die GIDE).  Keine Interrupts, kein DMA; 43H ohne Wirkung.
- Abbild ueber `AtaGeraet` (Sperrdatei, `.img.gz`, verzoegertes Zurueckschreiben); dafuer dort `sektorLesen`/
  `sektorSchreiben`/`leer`.  Geometrie: 4 Koepfe, Zylinder aus der Dateigroesse.
- **Zeit:** der Controller ist sofort bereit.  Eine Ausnahme: nach jedem geschriebenen Sektor steht er fuer genau eine
  Statusabfrage nur auf BUSY, weil `bioshd` dort genau das erwartet (sonst Fehler `L`).
- **Unformatiert** [?]: der Formatzustand je Spur liegt nur im Speicher (wie bei der P8000-Winchester).  Ein beim
  Einlegen vollstaendig aus 00H bestehendes Abbild gilt als unformatiert, jedes andere als formatiert.
- Sense (4 Byte) und Fehlercodes nach dem WD-Handbuch; Kommandos 00-08, 0A-0F; unbekannt = 20H.
- **HDFORMAT:** mindestens 1 Zylinder MS/DOS angeben, sonst beginnt CP/M auf Zylinder 0/Kopf 0 und das Verzeichnis
  ueberschreibt den MasterBootRecord.  Der Test nimmt 40 Zylinder (eigene `HDPARAM.DAT`).
- `HDFORMAT.COM`/`HDPARAM.DAT` sind seit 2026-12-31 zur Weitergabe im Paket freigegeben (Anwender; die fruehere
  Festlegung "reine Testeingaben" entfaellt).  Die Auslieferungsdiskette samt CP/A mit `hdsk=1` kommt in K11.
- **TPA:** `HDFORMAT.COM` verlangt `(0006H) >= CD42H`, sonst `Not enough memory`.  Die geprueften CP/A-Systeme liegen
  darunter (BD06H..C406H), SCPX 1.7 darueber (D006H).  Der Test formatiert unter SCPX 1.7 (HDFORMAT spricht den
  Controller selbst an) und nutzt H: danach unter `OSHDXT`.  Fuer die Auslieferungsdiskette in K11 beachten.
- Waechter: `XtAdapter*`, `XtMaschine.*`, `XtCpa.*`, `py_xt_api`, `py_xt_gui`.

### K10: K5126 (2026-12-31)

- Baustein `core/primitives/i8257.*` (Intel 8257, laut Betriebsdokumentation; alle vier Kanaele, Autoload, rotierende
  Prioritaet, TC/MARK), Karte `core/cards/k5126/` (PIO 10H-13H, U8272 14H/15H gespiegelt, 8257 60H-6FH), `Config::Afs::K5126`,
  `--afs k5126`, Lade-ROMs `bc25_lr3`/`bc25_lr1` (`doc/EPROMS/K5126/`), Oberflaeche mit Hinweis (keine Sperre), `dev fdc|dma|pio`.
- DMA ohne Bus-/BUSRQ (er startete die ZVE2): die Karte uebertraegt je Byte und zieht der ZVE1 4 Takte ab [Schluss].
- **Zwischenstand:** Karte steht im Geraeteblock (Kennung 26H); Staende ohne sie laden weiter, Versionsnummer unveraendert.
  Die parallele Tastatur K7636 steht wie bisher nicht darin.
- **K2526 berichtigt:** BS-PIO B2 als EINGANG laesst /SPS-ESR high.  Das Lade-ROM 3 programmiert nur B0 als Ausgang und
  schreibt 10H; ohne die Berichtigung loeste der erste `IN` des BIOS einen Q240-NMI aus.
  Massgebend ist der Pin (`Z80PIO::pinsB`), die Richtungsmaske gilt nur in Modus 3 (Waechter `K2526Protection.B2*`).
- Laufwerk `MF6400-DS` (8", 81 Zylinder, 2 Seiten), Format `ds81_1t26x128fm-1t26x256-16x512`; MF3200/MF6400 unveraendert.
- **Startdisketten sind Eigenbauten** (`tools/bc25/`, seit K11 unter `disks/a5120_bc25/`, Waechter `cli_bc25`); keine
  Archivabbilder im Repository.
- **Gast:** 5,25" `robotron Loader 3.14` / `57K CP/M 2.2 with BIOS 3.14`, `DIR`, `PIP` hin und zurueck bytegleich, `FORM` alle
  160 Spuren ohne defekte Spur.  8" `robotron Loader 1.14` / `... BIOS 1.14`, `DIR`, `PIP` bytegleich; 8"-`FORM` nicht geprueft.
- **Offen [?]: Tastatur.**  Das BC25-BIOS reicht den Code der parallelen Tastatur unveraendert durch.  Die K7636 liefert fuer
  ET1 FFH; Zeilenende geht nur mit der Taste LF.  `FORM` verlangt am Sektorversatz 0DH, den die K7636 nicht hat - am
  Bildschirm ist `FORM` damit nicht bedienbar (im Test ist in der Testkopie ein Vergleichsbyte 0DH -> 0AH).  Welche
  Tastatur das BC25 hatte, ist nicht belegt (robotrontechnik nennt K7637, dafuer liegt kein BIOS-Quelltext vor).

Die sechs Archivdisketten (alle 8"; Start mit `LR114` an Scratch-Kopien, Dateinamen ueber das Verzeichnis ab Zylinder 1):

| Diskette | Aufbau | Start mit LR114 | Lesefehler | Brauchbare Programme | Private Daten |
|---|---|---|---|---|---|
| `DISK_999` | 81 Zyl., 2 Seiten, 16x512 | `A>`, BIOS 1.14 | c75h1 Sektor 4 | 114 Dateien: BIOS-/Lade-ROM-Quellen, `FORM`, `PIP`, `STAT`, `DDT`, `M80`/`L80`, `MBASIC`, WordStar | ja: mindestens eine (Firmen-)Anschrift in einem Textdokument |
| `DISK_1016` | 81 Zyl., 2 Seiten, c0h1 16x128 | `Error S` (kein passendes BIOS) | keine; c22h0, c64h1 mit doppelten Sektoren | 69 Dateien: BIOS-Quellen, `BASCOM`, `M80`, WordStar, `FORM` | ja, wie oben |
| `DISK_1021` | wie 999 | `Error R` | c0h0 Sektor 25 (Systemspur) | 47 Dateien: BIOS-Quellen und -Listings, `FORM`, `MBASIC`, `DDT` | nicht gefunden |
| `DISK_1035` | 81 Zyl., 1 Seite | `Error S` | c7h0 S. 5, c34h0 S. 13-16 | 45 Dateien: BIOS-1.13-Quellen, `FORM`, `GENSYS`, `DDT` | nicht gefunden |
| `DISK_897` | 78 Zyl., 1 Seite | `Error S` | keine (c77 unformatiert) | Verzeichnis mit diesem Aufbau nicht lesbar [?] (`GENSYS`, CCP in der Systemspur) | nicht geprueft |
| `DISK_905` | 81 Zyl., 1 Seite, 26x128 FM | `Error R` (eigener Lader, anderes System) | keine | 31 Dateien: CP/M-2.2-Dienstprogramme (`ASM`, `ED`, `SYSGEN`, `MOVCPM`), `MBASIC`, BIOS-Quellen | nicht gefunden |

"Nicht gefunden" heisst: Suche nach Anrede, Strasse, Telefon und Postleitzahl-Mustern, keine Sichtung jeder Datei.

### K11: Abschluss (2026-12-31)

- Merkposten `doc/merkposten/k1520_karten.md`, Handbuchabschnitt *Die neuen K1520-Zusatzkarten*, Absatz in `CLAUDE.md`.
- **Startdisketten:** `disks/a5120_cpa/a5120_cpa_k5601_karten.hfe` (`tools/cpa_karten/`: EINE Diskette mit je einem CP/A je
  Karte als eigene Datei, weil ein CP/A nur eine RAM-Floppy-Art, Bildschirmkarte und Controller kennt); `HDFORMAT`/`HDPARAM.DAT`
  auf der vorhandenen SCPX-Diskette des A5120; BC25 nach `disks/a5120_bc25/` (jetzt `.hfe`, Auslieferung und Testvorlage zugleich);
  K8915-HD lag schon.  `OSNAN4` erkennt 1–4 Karten selbst (1–4 Karten: `KartenDisketten.Nanos*`).
- Paket: `DISKS_DEFAULT`.  Wächter: `KartenDisketten.*`, `cli_cpa_karten`, `cli_bc25`, `py_packaging`.
- Berichtigt: die LF-Taste des BC25 ist die Bildschirmtaste `←` (A15), nicht `↵`.
- **Offen:** `SETCOLOR`/`FARBON` nicht ausgeliefert (keine Freigabe).  Für die ausgelieferten CP/A-Treibersysteme (darunter das
  GIDE-CP/A `OSBWS` mit dem Farb-BWS-Treiber) liegt keine ausdrückliche Freigabe in §9 vor.

## 8. Risiken

- **Tempo:** Die Zyklusart sitzt im heißesten Weg.  Fällt die Messung schlecht aus, bekommt die MKD256 eine Sonderlösung nur für den
  Fall, dass sie gesteckt ist.
- **Modell gegen sich selbst geprüft:** Bei MKD256 und DSY5 gibt es nur den Treiber.  Was er nicht benutzt, bleibt unbelegt.
- **K5126-Boot unsicher:** Ob ein vorhandenes Abbild bootet, ist nicht geprüft; einige Abbilder haben CRC-Fehler.  Notfalls wird die
  Diskette aus BIOS-Quelle und Lade-ROM neu gebaut.
- **8″ an der K5126:** `Upd765` schaltet 250/500 kbit/s schon um (`setDatenrate`, P8000, `core/cards/p8000/floppy8.*` als Vorbild).
  Neu ist die gemischte Spur 0 (FM auf Seite 0, MFM auf Seite 1); ob das Modell sie trägt, ist zu prüfen [?].

## 9. Fragen an den Anwender

| Nr. | Frage | Vorschlag |
|---|---|---|
| F1 | OSS nur im CP/A-Umfang? | ja, voller Umfang erst mit SIOS 2.x |
| F2 | K5126 mit dem BC25-CP/M als Prüfstein bauen? | ja, als letzte Karte, zuerst 5,25″ |
| F3 | `BIOSHD*.MAC` in die WB übernehmen und die Sperre von `hdsk` aufheben? | ja, dort in eigenem Zweig |
| F4 | `ZG6480.BIN`, BC25-Lade-ROM, `HDFORMAT.COM` ins Repository und ins Paket? | **ja** (Anwender, 2026-12-31): alle drei; BC25-Disketten werden nachgebaut (keine Archivabbilder, wegen Anwenderdaten) |
| F5 | Schaltpläne, Fotos oder Karten zu MKD256, DSY5, NANOS, XT-Adapter vorhanden? | würden die Schlüsse in §3 ersetzen |
