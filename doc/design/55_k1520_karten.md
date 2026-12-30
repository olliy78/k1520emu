# 55 — Weitere K1520-Karten: Farb-BWS, NANOS, OSS, MKD256, DSY5, K5120, K5126, XT-Festplatte

Stand: 2026-12-30, **Entwurf; nichts umgesetzt** (Zweig `karten`).  Recherche abgeschlossen, Fragen an den Anwender in §9 offen.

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
Gastprogramme (`ZG6480.BIN`, Lade-ROM des BC25, `HDFORMAT.COM`) eingecheckt werden dürfen, entscheidet der Anwender (§9 F4).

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

## 4. Konflikte

| Bereich | Beteiligte | Folge |
|---|---|---|
| 88H | MKD256, RAF, Netz der GUN | schließen sich aus |
| 40H–43H | XT-Adapter, AUP 062-8531 | schließen sich aus |
| 10H–18H | K5120, K5126, K5122 | Auswahl des Floppy-Controllers |
| F800H–FFFFH | Farb-BWS, DSY5, K7024, K7023 | Auswahl der Bildschirmkarte |
| Laufwerk M: | alle RAM-Floppys | ein CP/A-System kennt nur eine Art |

F1H/F2H, EEH/EFH, C0H–C7H und 60H–6FH hält die Portkarte in Entwurf 50 §7.1a am A5120 für frei bzw. nennt sie nicht; K0 prüft das
am Code.

## 5. Aufbau im Emulator

### 5.1 Bus: Zyklusart für /MEMDI

`MemdiDriver::drivesMemdi(addr)` kennt nur die Adresse.  Das reicht nicht:

| Karte | braucht zusätzlich |
|---|---|
| MKD256 | Richtung **und** Befehlsholen gegen Datenlesen |
| NANOS | Richtung (READDI) |
| Farb-BWS | Richtung (/MEMDI nur beim Lesen) |

Vorschlag: `drivesMemdi(addr, Zyklus)` mit `Zyklus {Befehl, Lesen, Schreiben}`.  Die Z80-Klasse holt Befehle und Operanden über
dieselbe Funktion `readByte`; sie muss dem Bus das Befehlsholen melden (auch das zweite Byte nach CB/ED/DD/FD, nicht das letzte
Byte von DD CB d op).  Das berührt den heißen Speicherpfad.  Bedingung: ohne Vorrangspeicher bleibt es bei dem einen Vergleich, und
der Durchsatz sinkt nicht messbar (Messung vorher und nachher, gleiche Last).

**Falle Bildspeicher:** `memWrite` verteilt jeden Schreibzyklus weiter an alle Karten; wer /MEMDI folgt, muss ihn über
`memdiActive()` selbst verwerfen.  Die MKD256 beschreibt volle 64-KB-Seiten, also auch F800H–FFFFH.  Folgt die Bildschirmkarte
/MEMDI nicht, zerstört jeder solche Zugriff das Bild.  Im Modell folgen K7024 und K7023 dem Signal heute nicht (nur die
Speicherkarten K3521, K3525 und K3526 fragen `memdiActive()` ab); K0 klärt anhand der Schaltpläne, was die Karten wirklich tun.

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
| **K0** | Bestandsaufnahme: Portkarte am Code, /MEMDI bei K7024/K7023, Tempo-Ausgangswert, Testsysteme mit der WB bauen | – | Tabelle hier in §7a, Testsysteme eingecheckt |
| **K1** | Bus: Zyklusart (§5.1) | K0 | alle Bestandstests grün, EM bitgleich, Tempo gehalten |
| **K2** | NANOS-RAF | K1 | §6 |
| **K3** | OSS | K1 | §6 |
| **K4** | MKD256 | K1 | §6, 256 und 512 KB, Bild bleibt heil |
| **K5** | DSY5 | K0 | §6 |
| **K6** | K5120 | K0 | §6 |
| **K7** | Farb-BWS: Karte und Farbweg (§5.3) | K1 | §6; einfarbige Karten bitgleich |
| **K8** | entfällt (PIO-Drucker, §3.6) | – | – |
| **K9** | XT-Adapter | K0 | §6 |
| **K10** | K5126: 8257, Karte, Lade-ROM, 5,25″-Weg; danach 8″-Profil doppelseitig | K0 | §6 |
| **K11** | Abschluss: Merkposten `k1520_karten.md`, Handbuch, `CLAUDE.md`-Absatz, `tools/test_auswahl.py`, Paket | alle | `tools/dev.sh test-merge` |

Reihenfolge: K0 → K1 → K2 → K3 → K4 → K5 → K6 → K7 → K9 → K10 → K11.  K5, K6 und K9 hängen nicht an K1 und können in
eigenen Arbeitsbäumen parallel laufen.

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
| F4 | `ZG6480.BIN`, BC25-Lade-ROM, `HDFORMAT.COM` ins Repository und ins Paket? | für die Tests ja; Weitergabe entscheidet der Anwender |
| F5 | Schaltpläne, Fotos oder Karten zu MKD256, DSY5, NANOS, XT-Adapter vorhanden? | würden die Schlüsse in §3 ersetzen |
