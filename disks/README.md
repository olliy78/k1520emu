# Disketten-Images — Arbeitsverzeichnis

Dieses Verzeichnis ist für **manuelle Läufe**: GUI, `k1520dbg`, `boot_trace`, `floppy_diag`,
Formatier-Experimente. Der Inhalt darf sich jederzeit ändern.

> **Die Tests benutzen dieses Verzeichnis nicht.** Ihre unveränderlichen Kopien liegen unter
> `tests/fixtures/disks/` — dort steht auch das Namensschema und wer welche Diskette braucht
> (`tests/fixtures/README.md`). Wer hier eine Diskette ändert, beeinflusst keinen Test.

## Ordnerschema

Jede Diskette liegt in einem Ordner **`<maschine>_<system>`** (wie `p8000_wega30/`); der Dateiname
bleibt unverändert. Die Systemspuren zum Wiedereinspielen liegen seit Ticket #25 **nicht mehr hier**, sondern in
**`data/bootsektoren/`** neben ihrem Katalog `data/bootsektor.yaml` (s. u.) — von dort bietet sie das DiskTool an.
Die Zuordnung Datei → Ordner steht für die Bauskripte in `tools/disketten_beigaben.py` (`ORDNER`,
`diskpfad()`); `--out` der `build.py` ist die Wurzel `disks/`. Im Paket liegen die Abbilder weiter flach.

## Dateiformate

| Endung | Inhalt |
|--------|--------|
| `.hfe` | HFE-Rohbild mit Spuren/Sektoren (formatagnostisch, enthält die Bitzellen) |
| `.img` | reine Nutzdaten der Diskette (Geometrie steckt im Formatnamen) |

## Namensschema

`<system>_<diskformat>_<laufwerkskonfiguration>_<merkmale>.<ext>` — identisch zu den Fixtures,
Erklärung der Segmente in `tests/fixtures/README.md`.

## BS620 (`prg710-1_bs620/`) und BS610-Rekonstruktion

`prg710-1_bs620/prg710-1_bs620_system.hfe` = Original BS620 (PRG 710-1, am echten Gerät getestet; im Paket). `prg710_bs610_rekonstruktion/` ist ein
Eigenbau für das PRG 710, **experimentell** (im Emulator geprüft, am echten Gerät ungetestet; im Paket). Die Gerätetest-Paare (low/high) baut `tools/bs600/bau_disketten.py --geraetetest <Ordner>`.

## UDOS 3.0 / 3.1 am P8000 (`p8000_udos30/`, `p8000_udos31/`)

Gebaut mit `tools/udos_p8000/build.py` aus den vier Abzügen der pofo.de-Sammlung (`tools/udos_p8000/original/`; Wächter `cli_udos_p8000`).
Datei für Datei gleich dem Abzug, mit den Systemspuren, die `FORMAT … S` schreibt (Bootabbild `data/bootsektoren/boot_p8000_udos3{0,1}.bin`).
Im Paket.  **8-Bit-Teil des P8000** (U880); Start: Return, Return (= BOOT).

| Datei | Inhalt |
|-------|--------|
| `p8000_udos31_system.hfe` | UDOS 3.1 (29.05.1989) Systemdiskette: Systemkommandos, EDIT, Assembler/Binder (U880, U881/U882, U8000), `FORMAT`, `UPROG` (**EPROM-Programmierer** des P8000), EPROM-Inhalte `MON8_*`, `P8T*`, `EIGENTEST` |
| `p8000_udos31_sprachen.hfe` | UDOS 3.1 Programmiersprachen: PLZ, BASIC, FORTRAN, PASCAL |
| `p8000_udos30_system.hfe` | UDOS 3.0 Systemdiskette (zusätzlich `MON16_*` und `WDC_*` EPROM-Inhalte, `GETDAY`/`SAVEDAY`) |
| `p8000_udos30_sprachen.hfe` | UDOS 3.0 Programmiersprachen |

Die Versionsnummer ist **3.0/3.1**, nicht 2.2 (die README nennt 2.2 nur als Schnittstellenkompatibilität).  Zum Arbeiten eine Kopie benutzen (der Emulator öffnet r/w).

## SIOS 1526 (`a5120_sios1526/`)

Gebaut mit `tools/sios_a5120/build.py` aus den Originalen in `tools/sios_a5120/original/` (Wächter `cli_sios_a5120`, Bedienung
`tools/sios_a5120/README.md`).  Namensschema der Systemdisketten: `a5120_sios<version>_<anzahl>x<laufwerk>_<tastatur>.hfe` — die Bestückung, für die
sie belegt booten (Matrix mit den nicht laufenden Fällen: `doc/sios/bedienung.md` §7).  **Vorgabe des Emulators: 3 × K5601 + serielle Tastatur K7637**,
Sicherheitsstecker 01.

| Datei | Inhalt | Bestückung |
|-------|--------|------------|
| `a5120_sios11_3xk5601_seriell.hfe` | SIOS 1.1 (`SYSARE11`, 12 Spuren), Original SYLs bytegleich | 3 × K5601 (auch K5600.20), K7637 |
| `a5120_sios11_3xk5601_seriell_sl1.hfe` | SIOS 1.1, kürzer generiert (10 Spuren), aus dem rohen `.img` `SL1_1` | 3 × K5601 (auch K5600.20), K7637 |
| `a5120_sios09_3xk5601_parallel.hfe` | SIOS 0.9, aus SYLp: 80 Zyl. einseitig, Zyl. 0–39 bitgleich, Rest leer formatiert | 3 × K5601 oder K5600.20, K7636 |
| `a5120_sios09_3xk5600_10_parallel.hfe` | SIOS 0.9, bereinigte 40-Spur-Fassung (`sylp_bereinigen.py`) | 3 × K5600.10, K7636 |
| `a5120_sios_programme1.hfe` | DP1: Programmbibliothek `PHASELB` (CATM … INIT, DIDI … CODP), 40 Spuren | Datendiskette, in B:/C: |
| `a5120_sios_programme2.hfe` | DP2: `PHASELB` (LINK … SYSD, SGEN …) | wie oben |
| `a5120_sios_generierung.hfe` | SG1: Generiermodule `SYSORG09` + SGEN | wie oben |

Die Disketten **nie direkt mounten** (der Emulator öffnet r/w); die Tests arbeiten mit Kopien.  Bedienung: Handbuch des Emulators, Abschnitt „SIOS 1526“.

## MicroDOS 1526 (`a5120_microdos1526/`)

**Selbst gebaut**, nicht die Sammlungsabzüge: `tools/microdos/build.py` startet die Originale (`tools/microdos/original/`, byteglich zu
`MicroDOS1526{s,p}[_5600].hfe`) im Emulator, formatiert eine Leerdiskette (FORMAT20), erzeugt mit MSYSG20 `MicroDOS.SYS` + SYL-Lader für die
gewünschte Tastatur/Laufwerke und kopiert die Beigaben per DiskTool nach.  Beigaben: FORMAT20, DIP, MSYSG20, SELDSK20/SELPRT20/SELAUX20,
MKINST20, KTL/KTP, POWER, MKEY20, HARDCOPY, MATH und die Handbuchtexte (`*.DOC`); **ohne** `PIP.COM` (in der Sammlung abgeschnitten, 4096 statt rund 7,9 KB; `DIP` ersetzt es) und `INITIAL.SUB` (das hielte beim Start in MKEY20 an,
bis man Return drückt), WordStar/MailMerge und Nutzerbereich 1 (DataStar, Wörterbücher; nur im Original).  Wächter `py_microdos_ablauf`
(Kaltstart bis `A>`, Beigaben vorhanden, `build.py --check`: bytegleich zum Bau, Erkennung `microdos800`/`microdos200`, fsck ohne Warnung).
Neu bauen: `LD_LIBRARY_PATH=build venv/bin/python3 -I tools/microdos/build.py --tool build/k1520disktool` (~30 s).

| Datei | Bestückung |
|-------|------------|
| `a5120_microdos26_k5601_seriell.hfe` | 4 × K5601 (80 Zyl. DS, 5 × 1024 B, 800K), Tastatur K7637 (Vorgabe) |
| `a5120_microdos26_k5601_parallel.hfe` | wie oben, Tastatur K7636 (`--tastatur k7636`) |
| `a5120_microdos26_k5600_10_seriell.hfe` | K5600.10 (40 Spuren einseitig, 200K), K7637 |
| `a5120_microdos26_k5600_10_parallel.hfe` | K5600.10, K7636 |

Falsche Tastatur oder falsches Laufwerk: Ladeschirm bleibt bei den Punkten stehen bzw. `A>`-Rauschen (`doc/merkposten/microdos.md`).

## Disketten

| Datei | System | Laufwerke A: / B: / C: |
|-------|--------|------------------------|
| **`a5120_cpa/a5120_cpa_k5601_system.hfe`** | **DIE CP/A-Diskette der Auslieferung.** Bootet mit `@OS.COM` = mit Uhr, 3 × K5601; daneben die übrigen BIOS-Fassungen unter eigenem Namen, vom `A>` aus zu starten (voller BIOS-Neustart, ^C behält die Wahl): `OSNOCLK` (ohne Uhr), `OSCOMB5` (B: K5600.10, C: K5600.20), `OSCOMB8` (B: MF3200, C: MF6400), `OSRAF` (RAF als M:), `OSEM256` (A5120.16). Dazu Systemprogramme (FORMAT, CPABCGEN, PIP, STAT, POWER, DIENST …), Textverarbeitung (WordMaster mit deutscher Hilfe, TP 3.0 samt TPDRUCK und Installer TPINSCPA), Entwicklung (BASIC, Turbo Pascal, M80/LINKMT, Z1, ZSID), alle eigenen Prüfprogramme (SERTEST, ROMREAD, EM256*, RAF*, LBREAD/LBPUNCH) und `LIESMICH.TXT`; 68 Dateien, 82 KB frei (inkl. Hardwareoptions-Beigaben). Gebaut aus `tools/cpa_a5120/` (`build.py`, Wächter `cli_cpa_a5120`); `CPABCGEN B: OSCOMB5.COM` erzeugt eine Systemdiskette auf Basis einer Variante | A: K5601 · B:/C: je nach gestarteter Variante |
| **`a5120_cpa/a5120_cpa_k5601_karten.hfe`** | **CP/A-Startdiskette der neuen K1520-Karten** (Entwurf 55): `@OS.COM` = CP/A ohne Uhr, daneben je Karte ein CP/A mit Treiber: `OSNAN1`/`OSNAN4` (NANOS-RAF), `OSMKD` (MKD256), `OSOSS` (OSS), `OSDSY5` (DSY5), `OSBWS` (Farb-BWS), `OSK5120` (K5120), `OSHDXT` (XT-Festplatte, H:); dazu PIP, STAT, FORMAT, POWER und `LIESMICH.TXT`. Aus `tools/cpa_karten/` (`cli_cpa_karten`, `KartenDisketten.*`) | A5120/A5130/K8924, A:–C: K5601, je nach System die Karte |
| **`a5120_bc25/a5120_bc25cpm_k5601_system.hfe`** und **`…_mf6400ds_system.hfe`** | **CP/M 2.2 des BC25** (Floppy-Controller K5126), 5,25″ bzw. 8″; **Eigenbauten** aus `tools/bc25/` (`cli_bc25`, `K5126Cpm.*`). Zeilenende nur mit LF, `FORM` am Bildschirm nicht bedienbar (`LIESMICH.TXT`) | A5120 mit K5126, BC25-Lade-ROM, K7636; K5601 bzw. MF6400-DS |
| `pc1715_udos1715/udos1715_640k_pc1715_system.hfe` | **UDOS1715/NDOS** (PC 1715), Systemdiskette „SYSTEM", 80×32×256 — dieselbe Diskette liegt als `.img` unter `tests/fixtures/disks/` | MFS 1.6 |
| `prg710_udos43/prg710_udos43_k5601_system.hfe` | **UDOS 4.3 für den PRG 710**, beidseitig: Seite 0 Kommandos, Treiber, Assembler, Editor `SCREEN`, `PROG`; Seite 1 MRS-700-Umgebung (`MRS`, `MPSS`, `EDI`, `PROM`, E/A-Treiber) und Dokumente. Gebaut aus `tools/prg_disketten/`, `check --full` ohne Befund | PRG 710 (K5601) |
| `a5120_udos43/a5120_udos43_k5601_entwickler.hfe` | **UDOS 4.3 für den A5120** (UDOS BC.5120, 08/90), startfähig, **mit allen Entwicklerwerkzeugen** der Entwicklerdiskette (ASM/LINK, EDIT/EDI/SEDIT, SYD, BASIC, PL/Z, TRANSFER, REORG, LW, SG samt `POS_*`-Kernen). Bestand der Altdiskette `udos_boot_scp` ohne `UPRO`/`ESPRO`. Gebaut aus `tools/udos_a5120/`, `check --full` ohne Befund | A5120 (K5601) |
| `a5120_udos50/a5120_udos50_k5601_system.hfe` | **UDOS 5.0 für den A5120** (BIZ FmSZBw Schwerin, 03/1997), startfähig; Dateisystem **NDOS** wie PC 1715/P8000 (16×256, Zeigersektoren). Systemkern, `SCREEN 2.0`, P8000-Remoteprogramm `WEGA`/`P8`, `K6314`, `RD`, Fernschreibpaket `TELEX`/`FSM`, Spiele `MM`/`CH`; 67 Dateien, 412 KB frei. **Umgewandelt** aus dem Original in `tools/udos50_a5120/original/` (`build.py`, Wächter `cli_udos50_a5120`) — ein Neubau aus Einzeldateien bootet nicht (`doc/udos_programme.md` §8). Großschreibung nach dem Start vertauscht: Datumsfrage mit kleinem `y` bestätigen | A5120 (K5601) |
| `prg710-1_udos43/prg710-1_udos43_k5601_v43_189.hfe` | **UDOS 4.3 für den PRG 710-1**, **derselbe Inhalt** wie die 710-Diskette; verschieden nur Systemspuren und `OS`-Kennung (`UDOS PG710-1`). Gebaut aus `tools/prg_disketten/`, `check --full` ohne Befund | PRG 710-1 (K5601) |
| **`pc1715_cpa1715/pc1715_cpa1715_system.hfe`** | **DIE CP/A-1715-Diskette der Auslieferung.** Bootet mit `@OS.COM` = BIOS 24.05.88, 4 LW; daneben `OS2LWUHR` (24.05.88, 2 LW, Uhr, ohne Monitor) und `OS0189` (03.01.89, 3 LW), vom `A>` aus zu starten. Dazu FORMATPX, CPA1715G, STAT, POWER, DIENST, DISKCOPY, UNERA, DIMA, TLC, WM mit deutscher Hilfe, TP 3.0 mit TPDRUCK/TPINSCPA, BASIC, Turbo Pascal, M80/LINKMT/Z1/ZSID und `LIESMICH.TXT`. Gebaut aus `tools/cpa_pc1715/` (Wächter `cli_cpa_pc1715`); die BIOS-Quelltexte der früheren Bootdiskette liegen als Fixture `tests/fixtures/disks/pc1715_cpa1715_boot_4lw.hfe` | PC 1715 (K5601) |
| **`a5120_scpx17/a5120_scpx17_k5601_system.hfe`** | **SCPX 1526 V 1.7 (52K) für den A5120**, 5×1024 (K5601). `SYSP` erzeugt Systeme für andere Tastatur/Bildschirm/Laufwerke (alle BIOS-Module dabei), `INIT`, `MODF`, `SYSG`; dazu TP 3.0, WM (deutsche Hilfe), BASIC, Turbo Pascal, M80/LINKMT/Z1/ZSID, EM256-/RAF-/Lochband-/Serien-Prüfprogramme, `LIESMICH.TXT`. Gebaut aus `tools/scpx_a5120/` (`cli_scpx_a5120`). Seit 2026-12-31 auch `HDFORMAT` + `HDPARAM.DAT` (XT-Festplatte einrichten) | A5120 (K5601) |
| **`a5120_16_MUTOS/`** | **MUTOS 8000 V 1.0 für den A5120.16 (EM256)**, je Laufwerksbestückung eine Ladediskette (UDOS, `BOOT MUTOS`) und eine Wurzel: `a5120_mutos8000_boot_udos_k5601.hfe` + `…_root_mfm.hfe` (3 × K5601), `…_boot_udos_mf3200.hfe` + `…_root_fm.hfe` (3 × MF3200), `…_boot_udos_mf3200_k5601.hfe` + MFM-Wurzel (MF3200 + 2 × K5601). Wurzel nach der Aufforderung in C:, `r`, Anmeldung `root` ohne Kennwort. **Datendisketten** (Best-of aus beiden Originalsätzen, je FM `…_fm` und MFM `…_mfm`): `…_cmd` (Befehle, `mount /dev/rk1 /mnt`), `…_usr` (C-Übersetzer, `/usr`), `…_bin` (adb, mt, tar, `/tmp`), `…_cc1`/`…_cc2` (Inhalt der Originaldisketten DISK-CC1/-CC2, `/usr`), `…_nroff` (Textformatierer nroff mit Makros, `/usr`). **Im Anwenderpaket liegt nur der K5601-Satz**: `…_boot_udos_k5601_nur_a` + `root`, `cmd`, `usr`, `bin`, `cc1`, `cc2`, `nroff` (alle `_mfm`) — nach der Anmeldung in A:/B: legen, Handgriffe in Entwurf 39 §10. **CP/A-Bootdiskette** `a5120_mutos8000_boot_cpa_k5601.hfe` (MUTOS über CP/A statt UDOS; 4 × K5601, Lade-ROM UL4, GIDE D0H; am `A>` `M8KBOOT`, in der Maske `r`; Archiv `a5120_mutos8000_boot_cpa.zip` aus mutos8k, Kernel aus `boot_udos.zip`; `tools/mutos8000/bau_cpa.py`). Gebaut aus den Archiven in `a5120_mutos8000/` mit `tools/mutos8000/bau_alle.py` (Entwurf 39) | A5120.16 **Lieferweg:** `python3 -I tools/mutos8000/bau_alle.py` baut sie aus den Originalen in `a5120_mutos8000/` (kein mutos8k noetig). |
| **`k8915_scpx8915/k8915_scpx8915_v24_system.hfe`** | **SCPX 8915 V 5.3, Anpassung „V24 (XON/XOFF)“ für den K8915** (die frühere Diskette „901“), 5×1024. Mit **`RADE`** (RAM-Disk E: auf der zweiten Speicherbank, Autostart), `DISGEN`, `FORMAT`, `SOFTKEY`, `PIP`, `STAT`; dazu TP 3.0, WM, BASIC, Pascal, Entwicklungswerkzeuge, SERTEST/RAF/Lochband, `LIESMICH.TXT`. Aus `tools/scpx_k8915/` (`cli_scpx_k8915`) | K8915 |
| **`k8915_scpx8915/k8915_scpx8915_83_hd_system.hfe`** | **SCPX 8915 mit BIOS 8.3 (Festplattentreiber für den Controller 045-8767, Laufwerke F:–M:)**, 5×1024; Autostart `PRINST`. Nachbau: Bootspuren, `DISGEN` 3.0, `FORMAT`, `POWER`, `RADE` 4.0, `INTE12` (formatiert die Platte), `EINIT1`, `BU17`, `PRINST` von der Diskette „K 8915 mit 40 MB MFM HD“; übrige Programme aus dem Bestand. Aus `tools/scpx_k8915/` (`cli_scpx_k8915`) | K8915 V3 mit Festplatte |
| **`prg710_scpx15/prg710_scpx15_system.hfe`** | **SCPX V 1.5 „B. Daehmlow“ für den PRG 710**, 16×256, BIOS-Module `B151V24`/`B152V24`/`B152IFSS`, `SYSPRG`; PRG-Werkzeuge: **`PROG`** (PROM-Programmierer), `CONV1` (UDOS→SCP), `ASM`/`LINK`/`LIB`/`DU`/`EDIT`; Textprogramm, Sprachen, SERTEST/RAF/Lochband, `LIESMICH.TXT`. Aus `tools/scpx_prg/` (`cli_scpx_prg`) | PRG 710 (K5601) |
| **`prg710-1_scpx17/prg710-1_scpx17_system.hfe`** | **SCPX 1526 V 1.7 (52K) für den PRG 710-1**, 16×256, BIOS-Module `B17172xx`/`B17272xx`; sonst wie die 710-Diskette (ohne Anwenderdaten) | PRG 710-1 (K5601) |
| **`pc1715_scp1715_v0006/pc1715_scp1715_v0006_system.hfe`** | **SCP 1715 V0006** (03/08/87, 48 KB), 5×1024; `INIT`, `SGEN`, `INSTSCP`, `PCTEST`, Werkzeuge, TP 3.0, WM, BASIC, Pascal, Fortran-80, M80/L80, `TLC`, SERTEST. Aus `tools/scp_pc1715/` (`cli_scp_pc1715`) | PC 1715 (K5601) |
| **`pc1715_scp1715_v0007/pc1715_scp1715_v0007_system.hfe`** | **SCP 1715 V0007** (01/11/88, 50 KB, nachladbarer CCP), 16×256; sonst wie V0006 (ohne `PCTEST`) | PC 1715 (K5601) |
| **`pc1715_microdos/pc1715_microdos_k5601_system.hfe`** | **MicroDOS 2.6 (01.05.86, Rostock) für den PC 1715**, CP/M-2.2-kompatibel, 5×1024 (K5601). `FORMAT15` (Leerdiskette formatieren), `MSYSG15A` (Systemgenerierung für MFS 1.6), `POWER`, `SELDSK15`, `SELPRT`, `LIESMICH.TXT`. Vom `tools/microdos/build1715.py` gebaut; Bedienung: `LIESMICH.TXT`, `doc/merkposten/microdos1715.md` | PC 1715 (K5601) |
| **`pc1715_cpz22/pc1715_cpz22_system.hfe`** | **CP/Z 2.2** („52K CP/Z 2.2 ZOAZ MRL“ 06.12.88), 16×256, mit `CPZINIT`/`CPZGEN`/`CPZDUP`, Turbo Pascal, WordStar; dazu WM, BASIC, `TLC`, SERTEST | PC 1715 (K5601) |
| **`pc1715w_scp30/pc1715w_scp30_system.hfe`** | **SCP 3.0 (CP/M 3) V0003 28.03.89, Lader PC 1715W**, 5×1024; Zeichensätze `SC6xx.ZGF`, Textprogramm V1/3B + `TPINSTD`, WM, BASIC, Pascal, SERTEST V0.3. Aus `tools/scp_pc1715w/` (`cli_scp_pc1715w`) | PC 1715W (U8272) |
| **`p8000_osm20/p8000_osm20_system.hfe`** | **OS/M 2.0 (ZFT/KEAW, 15.04.1987) für den P8000, 8-Bit-Teil** (CP/M 2.2), Format 5 (80×2×16×256, 640K, Profil `osm_ds80_16x256_boot`) mit dem 2.0-Urlader, der vor dem Start die Leitungen der Konsole (tty1, `/DCD`) prüft; Systemdiskette `osm20` mit ihren 28 Dateien (SYSGEN, SETFD, FORMAT, COPYDISK, ASM, DDT, ED, TP, POWER, REDABAS …) plus `LIESMICH.TXT`; 29 Dateien, 212 KB frei. Startet im `p8000emu` wie die 3.0 (Kaltstart, am Monitor zweimal RETURN). Aus `tools/osm_p8000/` (`cli_osm_p8000`, `P8000Osm.*`) | P8000 (8-Bit-Teil) |
| **`p8000_osm30/p8000_osm30_system.hfe`** | **OS/M 3.0 (ZFT/KEAW, 15.01.1988) für den P8000, 8-Bit-Teil** (CP/M 2.2), Format 5 (80×2×16×256, 640K, Profil `osm640`) mit OS/M-Urlader; Systemdiskette der pofo-Sammlung (`osm30`) mit ihren 32 Dateien (SYSGEN, SETFD, FORMAT, COPYDISK, ASM, DDT, ED, TP, POWER, REDABAS, `BIOS.L` …) plus `LIESMICH.TXT` und `KERMIT.COM`; 34 Dateien, 104 KB frei. Startet im `p8000emu` (Diskette in A:, Kaltstart, am Monitor zweimal RETURN). Aus `tools/osm_p8000/` (`cli_osm_p8000`) | P8000 (8-Bit-Teil) |
| **`a5120_bcu/a5120_bcu12_k5600-10_start-syl.hfe`** | **BCU 880 V1.2** (FZW/BL), Startdiskette „SYL auf Spur 1“ (Satz 2, Bild 64×16) — startet im Modell **„A5120 BCU 880 (Lade-ROM V0.6)“**, Laufwerke **K5600.10**. Keine Dateidiskette. Mit dem DiskTool **gebaut** (`create --fs bcu880_syl --boot data/bootsektoren/boot_bcu12_syl_k7023.bin`), sektorgleich zum Beleg `doc/a5120_alt/bcu/satz2_SYL_auf_Spur1/disk.img` | A: K5600.10 |
| **`a5120_bcu/a5120_bcu12_k5600-10_arbeit-sys1.hfe`** | BCU 880 V1.2 „ohne SYL“ („SYS1“): Arbeitsdiskette mit PIP, STAT, INIT, `KMBG.REL`, MBASIC, DDT, EPROM u. a. (19 Dateien); in B:, nach dem Start auch in A: (Warmstart). Wandlung von `satz2_OhneSYL.1/disk.img` | B: K5600.10 |
| `a5120_bcu/a5120_bcu12_k5600-10_kombi40-eigenbau.hfe` | **EIGENBAU, kein Original** (`doc/a5120_alt/bcu.md` §12): Startdiskette **mit** Dateisystem — bootet wie die Startdiskette, Verzeichnis ab Zylinder 5 (nur in **A:** sichtbar), Warmstart funktioniert. Gebaut mit `create --fs bcu880_kombi --boot data/bootsektoren/boot_bcu12_kombi_k7023.bin`. Nicht im Paket | A: K5600.10 |
| `a5120_bcu/a5120_bcu12_k5600-10_arbeit40-eigenbau.hfe` | **EIGENBAU**: 40-Spur-Arbeitsdiskette für K5600.10 (B:), mit dem DiskTool gebaut (`create --fs bcu880 --boot data/bootsektoren/boot_bcu12_ohnesyl.bin`) und mit den 19 Dateien der Arbeitsdiskette gefüllt; Verzeichnis ab Zylinder 2, BCU-System auf Zylinder 0–1 (Warmstart-Quelle in A:). Nicht im Paket | B: K5600.10 |
| `a5120_bcu/a5120_bcu12_k5600-20_kombi80-eigenbau.hfe` | **EIGENBAU**: wie die Kombidiskette, aber **80 Spuren** für K5600.20 (A: Verzeichnis ab Zylinder 5, 243 KB). Nicht im Paket | A: K5600.20 |
| `a5120_bcu/a5120_bcu12_k5600-20_arbeit80-eigenbau.hfe` | **EIGENBAU**: 80-Spur-Arbeitsdiskette für B: neben der 80-Spur-Kombidiskette (Verzeichnis ab Zylinder 2, 248 KB nutzbar), die 19 Dateien der Arbeitsdiskette. Nicht im Paket | B: K5600.20 |
| `a5120_bcu/a5120_bcu21_k5600-10_eigenbau-syl-v21.hfe` | **EIGENBAU, kein Original** (`doc/a5120_alt/bcu.md` §9): BCU 880 **V2.1** im SYL-Aufbau (V1.2-Lader und -Plattentreiber), bootet im Modell BCU bis `A>`; Nur Startdiskette. Nicht im Paket | A: K5600.10 |
| `a5120_bcu/bcu_kassette_formatiert.k52` | Kassette, formatiert von BCU-INIT (eine Bandmarke); unter BCU Gerät 2 = F: | Kassette (K5020) |
| `a5120_bandtest/bandtest_boot.k52` | **Demo, Eigenbau**: Bootband für das Lade-ROM des A5120 (`tools/kassette/bandtest/`), schreibt `KASSETTE OK` — Kassette in Gerät 1, keine Diskette, Kaltstart | Kassette (K5020) |

Die BCU-Disketten (fünf davon Eigenbau: Kombi 40/80 Spuren, Arbeitsdiskette 40/80 Spuren, V2.1) und die beiden Bänder legt `tools/bcu_a5120/build.py` an (Wächter `cli_bcu_a5120`; die formatierte
Kassette entsteht im Test `BcuKassette.FormatiertSchreibtLiest` mit `K1520_BEISPIELBAND=<pfad>`, Herkunft und Bedienung
in `a5120_bcu/README.md` und `doc/a5120_alt/bcu.md` §10).
Alle Systemdisketten werden von Skripten gebaut (`tools/<…>/build.py`, Wächter `cli_*`) und tragen eine `LIESMICH.TXT`; Inventur und
Gründe: `doc/scp_inventur.md`, `doc/disketten_bestand.md`. Die früheren Einzeldisketten (CP/A clock, noclock, combo5zoll, combo8zoll, `-raf`;
SCPX/SCP-Bootdisketten) gibt es nur noch als Testdaten unter `tests/fixtures/disks/`; ihre BIOS-Fassungen liegen als `@OS.COM`/`OS*.COM` auf der Systemdiskette. Dort liegen auch die
`.prn`-Listings der Fassungen (`cpa_cpa780_*.prn`, für `k1520dbg -l`).

**Eigene Programme auf den Systemdisketten** (Quelle und eingecheckte `.com` unter `tools/`; die Bauskripte `tools/<…>/build.py`
spielen sie über `tools/disketten_beigaben.py` und `tools/diskbau.py` ein):

| Programm | Quelle | Disketten |
|----------|--------|-----------|
| `SERTEST.COM` V0.3 — serielle Schnittstellen | `tools/sertest/` | alle Systemdisketten außer UDOS |
| `KERMIT.COM` — Kermit-80 4.11 (nur Client), V.24 mit 9600 Bd; je Rechner eine Überlagerung | `tools/kermit80/` | A5120 (CP/A, SCPX), K8915, PC 1715 (SCP 1715, CP/A 1715), PC 1715W (SCP 3.0), PRG 710/710-1 (SCPX), P8000 (OS/M) |
| `ROMREAD.COM` — liest das Boot-EPROM der ZRE nach `ROM.BIN` | `tools/romread/` | A5120 (CP/A, SCPX) |
| `EM256ADR.COM`, `EM16ABL.COM`, `EM256FUL.COM`, `EM256TST.COM` — Prüfprogramme der A5120.16 (EM064/EM256, U8001) | `tools/em256/` | A5120 (CP/A, SCPX) |
| `RAFCPM.COM` (M:), `RAF512.COM` (P:), `RAFTEST.COM`, `RAFQUICK.COM` — RAM-Floppy RAF (ZWG der AdW, Fremdsoftware, freigegeben; Entwurf 22) | `doc/raf512/`, `tests/fixtures/raf/` | A5120, K8915, PRG 710/710-1 |
| `LBREAD.COM`, `LBPUNCH.COM` — Lochband lesen/stanzen (K6022/SIF1000) | `tools/lochband/` | A5120 (CP/A, SCPX), K8915, PRG 710/710-1 |
| Hardwareoptionen **GIDE / Uhr / USB / Netz** (2026-11-11, Anwenderentscheidung, **Weitergabe-Lage der Fremdsoftware ungeklärt**): `GIDEHPD0.COM`+`ERADIR.COM` (Poppe) oder `GIDND0.COM` (Kingstener); PRG 710/-1: Basis 90H (`GIDEHP90`/`GIDN90`), `UHR.COM` (eigen), `USB/UDIR/UGET/UPUT.COM` (UTools, 84H; K8915 zusätzlich `…8C.COM` für 8CH, PRG 8CH), `CPMNET.COM`+`TFTP.COM` (KCNet, C0H; PRG 28H), `GIDE.TXT`/`USB.TXT`/`NETZ.TXT` — passend zur Oberflächen-Vorauswahl | `tools/gide/` (`README.md` = Herkunft, `karten.py` = Zusammenstellung) | A5120 (CP/A, SCPX), K8915, PRG 710/710-1 (SCPX), PC 1715 (CP/A 1715, SCP 1715 V0006/V0007), PC 1715W (nur Uhr + USB) |
| `KMBGTEST.COM` — Kassette K5020 über die Robotron-Bibliothek; `KMBG.REL` — die Bibliothek selbst (zum Binden) | `tools/kassette/kmbgtest/`, `doc/kassette/fex/` | A5120 (SCPX) — CP/A und SCPX haben keinen Kassettentreiber im BIOS |

Nach einem Neubau einer dieser Dateien alle Systemdisketten nachbauen (`python3 tools/<ordner>/build.py --tool build/k1520disktool`;
die Wächter `cli_*` melden eine alte Fassung). `python3 tools/disketten_beigaben.py --tool build/k1520disktool --check`
(Wächter `cli_beigaben_auf_den_disketten`) prüft, dass die Prüflinge `tests/fixtures/cpm/em*.com` und
`tests/fixtures/raf/RAF{CPM,512}.COM` dieselbe Fassung tragen.

## P8000 / WEGA (Unterordner)

| Ordner | Inhalt |
|--------|--------|
| `p8000_wega30/` | WEGA 3.0: UDOS-Startdiskette, 15 Installationsdisketten (`p8000_wega30_root1…5`, `usr1…9`, `doc1`, als `.dmk`) und eine **fertig installierte Platte** `p8000_wega30_platte.k5504.img.gz` |
| `p8000_wega31/` | WEGA 3.1: fertig installierte Platte `p8000_wega31_platte.img.gz` (Abbild von pofo.de, Sektor 0 mit Parametersatz) + offizielle Startdiskette (`w31start`); keine Installationsdisketten vorhanden; mit C-Kermit 4.2 als Server hinter `login` (Benutzer/Kennwort `kermit`, Entwurf 36); für zwei Platten vorbereitet, dazu die fertige zweite Platte `p8000_wega31_usr2.img.gz` (Laufwerk 1, `/usr2`) |

Beide Platten starten im `p8000emu` bis `WEGA login:` — Bedienung und Herkunft in der README des Ordners.
Platten sind **gzip-gepackt** (`.img.gz`); der Emulator liest und schreibt sie so (Merkposten p8000 Nr. 56).

## Bootsektoren (`data/bootsektoren/`) — Systemspuren zum Wiedereinspielen

Bootfähig wird eine Diskette durch die **Systemspuren** vor dem Dateisystem; das
Lade-ROM liest Spur 0 blind ein, lange bevor es ein Dateisystem gibt. Diese Bytebänder
liegen als `.bin` in **`data/bootsektoren/`** (Installation: `share/k1520emu/bootsektoren/`),
verzeichnet in **`data/bootsektor.yaml`** — dort steht zu jedem Abbild Beschreibung und
Dateisystem, und von dort bietet das DiskTool sie unter *Neue Diskette ▸ Bootdiskette
erstellen* an (Ticket #25).  Es sind genau die Systemspuren, aus denen die Bauskripte
`tools/<…>/build.py` die Systemdisketten dieses Ordners bauen.  Auf der Kommandozeile:

```sh
tools/dev.sh tool k1520disktool create neu.hfe --fs cpa780 --boot data/bootsektoren/boot_cpa780.bin
tools/dev.sh tool k1520disktool put    neu.hfe auszug/          # @OS.COM und der Rest
```

Herkunft der ältesten Abbilder (die übrigen stammen aus den Systemdisketten, die sie bauen):

| Datei | Größe | System | Herkunft |
|-------|-------|--------|----------|
| `boot_cpa780.bin` | 15104 | CP/A (alle cpa780-Disketten des Projekts sind hier byte-gleich) | `tests/fixtures/disks/cpa_cpa780_k5601_noclock.hfe` |
| `boot_scpx640.bin` | 16384 | SCPX 1526 V1.7, 16×256-System | `tests/fixtures/disks/scpx17_cpa780_k5601.hfe` |
| `boot_scpx798.bin` | 18432 | SCPX 1526 V1.7, 5×1024-System | `tests/fixtures/disks/scpx17_5x1024_k5601_hardy_norm.hfe` |
| `boot_udos43.bin` | 13728 | UDOS 4.3 (Seite 0: Spuren 0–2 + Bootspur 21) | `a5120_udos43_k5601_entwickler.hfe` (Altbestand `udos_boot_scp`, jetzt unter `tests/fixtures/disks/`) |
| `boot_scpx8915_55k.bin` | 20480 | SCPX 8915 V5.3, Fassung „55 K“ (K8915; Zylinder 0–1 beidseitig 5×1024, **Ladekopf mit CRC**) | `k8915scpx_cpa800_k5601_bios55k-disk900.hfe` |
| `boot_scpx8915_v24.bin` | 20480 | SCPX 8915 V5.3, Fassung „V24 XON/XOFF“ | `tests/fixtures/disks/k8915scpx_boot1.hfe` (Diskette 901) |
| `boot_scpx8915_83hd.bin` | 20480 | SCPX 8915, BIOS 8.3 mit Festplattentreiber (045-8767) | Diskette „K 8915 mit 40 MB MFM HD“ (Archiv KC-Club, `K8915HD.TD0`; das Abbild selbst ist nicht im Repo) |

K8915: `create neu.hfe --fs scpx8915 --boot data/bootsektoren/boot_scpx8915_55k.bin` — der Name `scpx8915`
ist nötig (seine Systemspuren = Zylinder 0–1), und das Abbild muss einen gültigen
K8915-Ladekopf tragen (ein CP/A-Abbild des A5120 wird abgewiesen).

Ein eigenes Abbild holt man sich mit `k1520disktool boot-get <diskette> <datei.bin>`
(in der Oberfläche: „Bootabbild sichern…"). Die Systemspuren **allein** machen noch
kein laufendes System — die Betriebssystemdateien (`@OS.COM` …) müssen zusätzlich auf
die Diskette.

> **UDOS braucht die Dateien dazu.** Mit den Systemspuren allein meldet der Urlader
> `OS NOT FOUND` — er sucht die Systemdateien **über das Verzeichnis**. Der ganze
> Datenträger wandert so:
>
> ```sh
> k1520disktool get    a5120_udos43_k5601_entwickler.hfe --to auszug     # Dateien + Beiblatt
> k1520disktool create neu.hfe --fs udos_ds77 --label UDOS.SYS.4.3 --boot data/bootsektoren/boot_udos43.bin
> k1520disktool put    neu.hfe auszug
> ```
>
> Ergebnis: Selbststart (`OS.INIT` → Banner, `DATE`), `%`-Prompt und laufende Befehle
> (`CAT`, `STATUS`, `PRINT`). Das **Beiblatt** `udos-dateiangaben.txt` ist dabei nicht
> optional — eine UDOS-Datei trägt Typ, Eigenschaften, Satzlänge, Startadresse und
> Speicherangaben im Kopfsektor, nicht in ihren Bytes. Die kleinste bootfähige Diskette
> ist Systemspuren + `OS` + `ZDOS`. Hintergrund: `doc/udos_diskettenformat.md` §14.

Die beiden **Combo**-Fassungen (`OSCOMB5`/`OSCOMB8`, Fixtures `combo5zoll`/`combo8zoll`) konfigurieren im BIOS B:/C: als andere Laufwerkstypen
(DPB-Codes 10540/10580 bzw. 00877/10877). FORMAT.COM bietet dadurch je gewähltem Laufwerk
die zugehörigen Formate an (5¼″ einseitig, 8″ SD/DD). Details, live abgegriffene Formatmenüs
und die Test-Pipeline: `doc/format.md` §11 und §5/§3.5.
Menüs abgreifen: `python3 tools/capture_format_menus.py --all`.

## Leere Disketten

Hier liegen **keine** Leerdisketten mehr. Eine gültig formatierte Leerdiskette erzeugt der
Kern selbst — `DiskImage::create` schreibt echte IDAM/DATA/CRC-Strukturen (Daten 0xE5):

```sh
tools/dev.sh tool mk_disk_template …      # einseitige Vorlagen (8″-FM/MFM, 5¼″-SS)
```

In der GUI legt `k1520_create_disk` (Menü „Diskette anlegen") eine leere Diskette im
laufwerkstyp-spezifischen Standardformat an. Auch die Boot-Disk-Pipeline unter
`tests/system/drivers/` erzeugt ihre Vorlagen zur Laufzeit — es ist keine
Leerdiskette mehr eingecheckt.
