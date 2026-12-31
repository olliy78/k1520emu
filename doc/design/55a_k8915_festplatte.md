# 55a: K8915 mit Festplatte (HDC 045-8767)

Stand: 2026-12-31, **K12 umgesetzt** (Befund §2, Umsetzung §3, Gast §4, Diskette §5).  Paket **K12** zu Entwurf 55, vor dem Abschluss K11.
Kennzeichen wie dort: **[Schluss]** = aus dem Treibercode gefolgert, **[?]** = offen.

## 1. Quellen

| Quelle | Inhalt |
|---|---|
| `~/projects/robotron/tu-dresden_de_kc-club/…/DOWNLOAD/DISK951/K8915HD.zip` → `K8915HD.TD0` | Systemdiskette „K 8915 mit 40 MB MFM HD", SCPX 8915, BIOS 8.3 (5 × 1024, 80 Spuren, DS); Treiber in den Systemspuren |
| `~/projects/robotron/Robotron_Technik/www.robotrontechnik.de/html/computer/k8915.html` | Kartenliste der Harddisk-Version, Platte K5504.20, Aufteilung 3 × 8 MB, Start von Diskette |
| ebenda `bilder/PCs/K8915/K8915_HDD/` | Fotos |
| Entwurf 16 §2, Entwurf 24 | Bestückung: 045-8767, K5122, 045-8762, 045-8732, 045-8778 |

Kein Schaltplan und keine Beschreibung der 045-8767 gefunden (Suche nur nach Dateinamen und Textebene; Scans sind noch zu sichten).

## 2. Befund aus Treiber und INTE12 (umgesetzt 2026-12-31)

Fundstellen: Versatz im Bootabbild `data/bootsektoren/boot_scpx8915_83hd.bin` (Laufadresse = Versatz + B3F0H); INTE12 ist
beim Lauf verschoben (Laufadresse = Dateiadresse + 3EF2H).  Belegt = steht im Code und laeuft am Emulator, [Schluss] =
gefolgert, [?] = offen.  Schaltplan, Beschreibung und Foto der Karte 045-8767 fehlen (tiffe.de-K8915-Schaltplaene enthalten
sie nicht).

### 2.1 Tore

| Tor | Baustein | Befund |
|---|---|---|
| 70H | Sektorpuffer, CPU-Zugriff mit Zaehler | INTE12 liest dort den Sektor 0 (Defektliste) [Schluss] |
| 71H | Latch: Bits 0-2 = 2 [?], Bits 3-5 Abgleich des Oszillators, Bit 6 "fertig" | BIOS D8C5 (24D5H) [Schluss] |
| 72H | Latch: Bits 0-2 Kopf, 3-4 Laufwerk (externes SDH), Bit 7 DMA-Richtung (1 = Puffer -> RAM) | belegt; Bit 5 steigend = BRDY [Schluss, INTE12] |
| 73H | Z80-DMA | OTIR 17 Byte D9ACH (WR0 = 7EH "Search", Byte-Betrieb, RDY aktiv high), je Auftrag DB2AH: `83 7E addr 00 04 CF 87` |
| 74H-77H | Z80-CTC | K0: INTRQ des WD1010 (Vektor E0H, `E0 D7 01`); K2 Zeitgeber, K3 Zaehler: Anlaufmessung |
| 79H-7FH | WD1010, Register 1..7 | 79H = FFH (keine Vorkompensation) |

Die DMA fliegt "flyby": sie liest nur eine Speicheradresse, Bit 7 von 72H macht daraus einen Schreibzyklus.

### 2.2 Ablauf

- Kommandos des BIOS: nur 2CH (mehrfach lesen) und 34H (mehrfach schreiben), Implied Seek; kein Restore.  ISR DB0DH (CTC K0)
  liest 7FH.  Fehler: 52H Zeitueberschreitung, 53H Fehlerbit, 5 Versuche.
- Anlaufmessung: K2 = 256 x 206 Takte, K3 zaehlt; erwartet 26 Schritte, Abgleich ueber 71H Bits 3-5.  [Schluss] K3 sieht den
  5-MHz-Schreibtakt / 4096; damit ergeben sich 26,19 (Test `AnlaufmessungDerCtcErgibt26`).  Scheitern bleibt ohne Meldung.
- Deblocking: 1024-Byte-Hostsektor = 2 x 512; der Hostsektor 8 reicht ueber die Kopfgrenze und wird geteilt (DAB9H).
- INTE12: 10H, 70H, 40H, 50H (17 Sektoren, Gap 30), 20H, 2CH, 30H/28H, 34H; alle vom Baustein bedient.

### 2.3 Aufteilung der Platte

Laufwerke F: bis M:, je DPB SPT 68 (17 x 512), BSH 7 (16-K-Bloecke), EXM 7, DSM 339, DRM 511, OFF 0; DPBs CC80H..CD1AH.
Spurversatz 0, 280H, 500H, ... : je Laufwerk 640 Spuren = 128 Zylinder x 5 Koepfe.  Zusammen **1024 Zylinder x 5 Koepfe x
17 x 512 = 44 564 480 Byte**: die Geometrie einer **K5504.50** ("40 MB"), nicht der in der Kartenliste genannten
K5504.20.  Am Gast bestaetigt (INTE12 ueber 5120 Spuren, Abbild danach vollstaendig E5H).  Ein kleineres Abbild (128
Zylinder je Laufwerk) bedient entsprechend weniger Laufwerke.

## 3. Umsetzung

| Teil | Ort |
|---|---|
| Baustein WD1010 | `core/primitives/wd1010.{h,cpp}`, Test `Wd1010Test.*` |
| Karte (WD1010, `z80_dma`, `Z80CTC`, Latches) | `core/cards/hdc8767/`, Test `Hdc8767Karte.*`; `z80_dma` und `Z80CTC` unveraendert |
| Steckweg | `K1520Machine::installHdc` (nur K8915 V3, vor dem ersten Lauf, Portkonflikt als Text), CTC und DMA hinten in der Interruptkette [?] |
| Platte | Rohabbild `.img`/`.img.gz` ueber den Abbildteil der ATA-Platte (wie der XT-Adapter), Zylinder aus der Groesse.  Nicht `peripherals/winchester` (MFM-Strom, PAR-Ueberlagerung passt nicht) |
| C-ABI, Python, Werkzeuge | `k1520_hdc_*`, `K1520Emulator(hdc=...)`, `--hdc`/`--hdc-image`, Befehl `hdc` |
| Oberflaeche | `app/hdc.py`, `app/ui/hdc_gruppe.py`, `general.hdc`, Vorgabe aus |

Vereinfachungen des Bausteins stehen im Kopf von `wd1010.h` (keine Wiederholungsrunde, ECC nur zeitlich).  Ein Abbild aus
lauter 00H gilt als unformatiert, jedes andere als formatiert (Sektoren 0..16); Sektorfolge und Bad-Block-Marken aus
"Write Format" stehen nur im Speicher.  Kein Save-State (der K8915 hat keinen).

## 4. Gast

- **Formatieren:** `INTE12.COM` ("Initialisierungs- und Testprogramm K5504 V1.2") formatiert und prueft.  "Neue Platte" legt
  darum beides an: formatiert (Vorgabe, E5H) oder leer (00H, fuer INTE12).
- **CTRL-ENTER:** INTE12 startet auf 90H; diesen Code liefern weder die nachgebildete K7672 noch die Tabellen des BIOS 8.3.
  Die Folge ESC O M wirkt (INTE12 setzt ESC-Folgen um).  Was die echte Tastatur sendet: [?].
- Ohne Karte: `SCPX ERR ON F: BAD SECTOR`.
- Autostart der Diskette: `prinst` (Druckereinrichtung).
- [Schluss, nicht nachgestellt] Sequentielles Schreiben ohne Vorablesen koennte beim geteilten Hostsektor 8 einen alten halben
  Puffer in Sektor 0 der Folgespur schreiben (schaedlich nur am Blockende = Spurende).  Die Abnahme (bytegleich ueber
  Kopf- und Zylindergrenzen) zeigt nichts davon.

Waechter: `Wd1010Test.*`, `Hdc8767Karte.*`, `K8915Hdc.*`, `py_hdc_api`, `py_hdc_gui`, `cli_scpx_k8915`.

## 5. Auslieferungsdiskette (Entscheidung des Anwenders, 2026-12-31)

`K8915HD.TD0` geht **nicht als Abbild** ins Paket und **nicht ins Repo**: darauf liegen private Adress- und Telefondaten des
Vorbesitzers (`ADR*`, `AMT*`, `PRIVAT.PRG`, `TELEFON.DBD`, `TEST.DBD` und die dBase-Programme dazu).  Stattdessen wird wie bei den
uebrigen Disketten nachgebaut, die Systemteile sind zur Weitergabe freigegeben.

- **Eigene Diskette**, nicht Zugabe zu `k8915_scpx8915_v24_system.hfe`: dort SCPX 8915 V 5.3 (1988), hier BIOS 8.3 (1990).
  Bootabbild (8141 von 20 480 Byte), `DISGEN` (3.0 statt 1.9), `RADE` (4.0 statt 1.5), `POWER` und `FORMAT` (1 Byte) weichen ab;
  `DISGEN`, `RADE` und `FORMAT` pruefen die BIOS-Fassung.
- Vom Archivabbild: Bootabbild, `DISGEN`, `FORMAT`, `POWER`, `RADE`; `EINIT1`, `MODF`, `BU17.*`, `CASCO`, `INTE12`, `PRINST.*` nach
  Sichtung in K12.  Keine Datenbankdateien, keine `.PRG`.  Auch das Bootabbild vorher auf Restdaten pruefen.
- Uebriges aus dem vorhandenen Bestand (`tools/scpx_k8915/inhalt/` PIP, STAT, SUBM, DUMP, `tools/scp_gemeinsam/`, Beigaben), soweit es
  unter BIOS 8.3 laeuft.  Bau ueber `tools/scpx_k8915/` (zweite Diskette), Test wie `cli_scpx_k8915`.
- Tests benutzen die nachgebaute Diskette, nicht das Archivabbild.

**Ergebnis K12:** `disks/k8915_scpx8915/k8915_scpx8915_83_hd_system.hfe`.  Vom Archiv: Bootabbild, `DISGEN`, `FORMAT`, `POWER`, `RADE`,
`INTE12`, `PRINST.COM`/`.DAT` (Autostart), `EINIT1` (Disketten-INIT, bis zur Abfrage geprueft), `BU17.*` (Sicherung, bis zur Abfrage
geprueft).  Weggelassen: `MODF` ("Falsche Betriebssystem-Version!") und `CASCO` ("wrong version of SCPX 8915").  Bootabbild und
Programme auf Restdaten gesichtet: nichts Privates, nichts ersetzt (im Bootabbild steht eine Autorenzeile des Treibers).
