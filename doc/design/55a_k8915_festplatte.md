# 55a: K8915 mit Festplatte (HDC 045-8767)

Stand: 2026-12-31, **eingeplant nach K10 (K5126)**, nichts umgesetzt.  Paket **K12** zu Entwurf 55, vor dem Abschluss K11.
Kennzeichen wie dort: **[Schluss]** = aus dem Treibercode gefolgert, **[?]** = offen.

## 1. Quellen

| Quelle | Inhalt |
|---|---|
| `~/projects/robotron/tu-dresden_de_kc-club/…/DOWNLOAD/DISK951/K8915HD.zip` → `K8915HD.TD0` | Systemdiskette „K 8915 mit 40 MB MFM HD", SCPX 8915, BIOS 8.3 (5 × 1024, 80 Spuren, DS); Treiber in den Systemspuren |
| `~/projects/robotron/Robotron_Technik/www.robotrontechnik.de/html/computer/k8915.html` | Kartenliste der Harddisk-Version, Platte K5504.20, Aufteilung 3 × 8 MB, Start von Diskette |
| ebenda `bilder/PCs/K8915/K8915_HDD/` | Fotos |
| Entwurf 16 §2, Entwurf 24 | Bestückung: 045-8767, K5122, 045-8762, 045-8732, 045-8778 |

Kein Schaltplan und keine Beschreibung der 045-8767 gefunden (Suche nur nach Dateinamen und Textebene; Scans sind noch zu sichten).

## 2. Befund aus dem Treiber [Schluss]

Fundstellen = Versatz im Bootabbild (`k1520disktool boot-get`, 20 480 Byte); Laufadresse = Versatz + B3F0H.

| Tor | Baustein | Beleg |
|---|---|---|
| 71H | Ausgabelatch: Bits 0–2 Laufwerk/Freigabe [?], Bit 6 [?], Bits 3–5 aus dem Laufregler | 24D8H, 254EH, 2576H |
| 72H | Ausgabelatch: SDH-Abbild (Bits 0–4) und Bit 7 = Schreib-/Leserichtung [?] | 24DCH, 262FH, 270BH |
| 73H | Z80-DMA (Reset 6 × C3H, danach Grundwerte; je Auftrag 8 Byte) | 24BDH, 261DH |
| 74H–77H | Z80-CTC (Vektor E0H; Kanäle 2 und 3 messen beim Anlauf, vermutlich die Drehzahl [?]) | 24B4H, 24EEH, 259EH |
| 79H–7FH | WD1010-artiger Controller: 79H Vorkompensation, 7AH Sektorzahl, 7BH Sektor, 7CH/7DH Zylinder, 7EH SDH, 7FH Kommando/Status | 24C8H, 268FH ff. |

- Kommandos: 2CH (Lesen, mehrere Sektoren), 34H (Schreiben, mehrere Sektoren); weitere Kommandos sind zu suchen.
- SDH-Grundwert 20H = **512 Byte je Sektor**; je Auftrag 2 Sektoren = 1024 Byte.
- Fertigmeldung über Interrupt (CTC-Vektor E0H), die ISR liest 7FH.
- Beim Anlauf prüft das BIOS die Platte über die CTC-Messung; der Gutwert muss vom Laufwerksmodell kommen, sonst gilt sie als fehlend.

## 3. Umfang

1. Vorarbeit: Treiber vollständig disassemblieren (`tools/z80_disasm2.py`), Latches 71H/72H, CTC-Messung, DPBs und Aufteilung klären;
   Scans der K8915-Unterlagen und Fotos nach der 045-8767 durchsehen.
2. Baustein `wd1010` in `core/primitives/`, vollständig nach Datenblatt mit systematischen Tests.
3. Karte `core/cards/hdc8767/` (WD1010, `z80_dma`, `Z80CTC`, Latches), nur am K8915 V3; Option in `k8915emu`, Vorgabe aus.
4. Plattenabbild K5504.20 über die Bausteine des P8000 (`core/peripherals/winchester`), `.img`/`.img.gz`.
5. Abnahme: `K8915HD.TD0` startet ohne und mit Karte; Laufwerke der Platte beschreiben, zurücklesen, Neustart; bytegleich.

## 4. Offen

- **Formatieren:** Auf der Diskette spricht kein `.COM` die Tore 70H–7FH mit festen Adressen an (geprüft: BU17, CASCO, DISGEN, EINIT1,
  FORMAT, MODF; INTE12, POWER, PRINST, RADE stehen aus).  Ohne Gastprogramm legt der Emulator die Platte formatiert an.
- `M:` ist an dieser Maschine Festplattenlaufwerk (Entwurf 22), Konflikt mit der RAF im Gast.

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
