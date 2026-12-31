# CP/A-Testsysteme fuer die neuen K1520-Karten (Entwurf 55, AP K0)

**Nutzungsrechte ungeklärt.** Die `OS*.COM` sind Testeingaben und liegen seit Entwurf 55 K11 zugleich auf der
Kartendiskette, die seit der Freigabe durch den Anwender (2026-12-31) im Paket ist (`disks/a5120_cpa/a5120_cpa_k5601_karten.hfe`, `tools/cpa_karten/`); `SETCOLOR`/`FARBON` sind nur Testeingaben
und nicht im Paket. Die Systeme enthalten CP/A (AdW/IIR), GIDE-CP/A (K. Wilfling,
Farb-BWS-Treiber H. Poppe) und Treiber weiterer Autoren; `HDFORMAT`, `SETCOLOR`, `FARBON` sind fremde Programme.
`HDFORMAT.COM` und `HDPARAM.DAT` hat der Anwender am 2026-12-31 zur Weitergabe im Paket freigegeben (sie liegen auf der
SCPX-Diskette des A5120).

## Dateien

Jede `.COM` ist ein vollständiges CP/A (`@OS.COM` der Variante). Aufruf am Prompt `A>` eines laufenden CP/A (z. B. von
`disks/a5120_cpa/a5120_cpa_k5601_system.hfe`, wie `OSRAF.COM`); das System startet neu. Als `@OS.COM` auf eine Systemdiskette
gelegt, bootet es direkt. Alle: A5120, K2526, 2,5 MHz, A:–C: K5601, ohne Uhr (keine Rückfrage), Autostart `DIR *.COM`.
Volle Einstellungen je Datei in `konfig/<Name>.config`.

| Datei | Karte | Basis, abweichende Optionen | sha256 |
|---|---|---|---|
| `OSNAN1.COM` | NANOS-RAF, 1 Karte | `bc_a5120`, `rna=1`, `rna_nb=1`, Basis C0H | `f74b96bcec2d073f334e00998168f876f2100debdaa56060479ed7b201be2920` |
| `OSNAN4.COM` | NANOS-RAF, 4 Karten | `bc_a5120`, `rna_nb=4`, C0H/C8H/D0H/D8H | `249beecc63fd10e4f6fc67551bc15af2e739f4ad00cff733f7e60dfd3cc04d9f` |
| `OSMKD.COM` | MKD256 | `bc_a5120`, `mkd256=1` | `e8651262e77593ef59cfacb2e4bda6a0b1be4546bbb206a462fa6548c2106d1d` |
| `OSOSS.COM` | OSS 062-8471 | `bc_a5120`, `oss=1` | `55c324cea127fdabfb38c29739a81fae4b9b4bb62cef70fac47d9254c0eb175f` |
| `OSDSY5.COM` | DSY5 | `bc_a5120`, `crt=dsy5` | `3760583a848ac268347c8238801dc8a69842dee4b05a73cda9c5db3bb5fb6b30` |
| `OSBWS.COM` | Farb-BWS | `gide_a5120`, `crt=bwshp`, `anzgide=0`, ohne RTC, Grün/Schwarz | `f6de6037984ba6d090c73d666a7e4e90ab941a3cb855a141814cfe78c0eae329` |
| `OSK5120.COM` | K5120 | `bc_a5120`, `fdc=k5120` | `9e146d1be1b7e65f3a8662bedd0884febcb7f8edad1a1d202728effa3fc4a1e9` |
| `OSHDXT.COM` | XT-Festplattenadapter | `bc_a5120`, `hdsk=1` | `8c6be79e67fb4c128709883fb09ca459cefd3f92beeb63bf2609509f1ceaa855` |

| Beigabe | Herkunft | sha256 |
|---|---|---|
| `SETCOLOR.COM` | WB `additions/gide_a5120/` | `08d9457ad7a85bb748fa57b7d682e25b56d919a654de2f9bfc52103b273834bd` |
| `FARBON.COM` | WB `additions/gide_a5120/` | `2f5922b0616ac6bcd86203c338a3df473aa9afa2df9eb18d3260ea2c5750a33c` |
| `HDFORMAT.COM`, `HDPARAM.DAT` (Port 40H, 612/4/17) | `robotron/K1520/XT-Festplattenadapter/HD-Tools` | `cf02d090…bfa`, `bf4dc736…116` |
| `bootsec.bin` (A5120-Lader für die K5120-Startdiskette) | WB `prebuilt/bc_a5120/` | `15267d50…3d3` |

## Bauweg

CPA_Workbench, Zweig `karten`, Stand `e41994a` = `8befc8c` plus: `src/bc_a5120/bioshd.mac` und `bioshdc.mac` (bytegleich aus `robotron/K1520/XT-Festplattenadapter/Treiber_CPA`),
in `config/bc_a5120/Kconfig.system` die Sperre `gesperrt "Treiber fehlt"` der Option Festplatte entfernt, zwei Tests in
`tests/test_oberflaeche.py` angepasst. Die übrigen Treiber lagen schon bytegleich in der Workbench.

```sh
cd tests/fixtures/karten
python3 -I bauen.py                 # alle .COM neu (kopiert die Workbench je Variante in ein Wegwerfverzeichnis)
python3 -I bauen.py --check         # nur vergleichen; zweiter Bau war bytegleich
python3 -I bauen.py --workbench PFAD OSMKD
```

`bauen.py` spielt `konfig/<Name>.config` mit `tools/patch_mac.py` in die Quellen und ruft `CPABuilder.build('os', …)`
(M80/LINKMT unter `cparun`). Die Konfiguration ist der aus den Quellen gelesene Stand mit den oben genannten Änderungen.

## Startdiskette für die K5120

Die Workbench liefert dafür nichts Eigenes: Bootlader und Systemspuren sind dieselben wie beim K5122-System (Build-Ziel
„Diskettenimage“ mit `fdc=k5120`). Mit dem DiskTool:

```sh
cp OSK5120.COM /tmp/x/@OS.COM
k1520disktool create k5120.hfe --fs cpa_ds80_5x1024_boot --boot bootsec.bin
k1520disktool put k5120.hfe /tmp/x/@OS.COM PIP.COM FORMAT.COM     # PIP/FORMAT: tools/cpa_a5120/inhalt
```

Der K5120-Bau weicht vom K5122-Treiber nur im Steuerbyte der MFM-5"- und FM-8"-Tabellen ab (`biosdskt.mac`: Tor B Bit 2 = 0
statt 1, also kein /HF).

## Startdisketten des BC25 (K5126)

Sie liegen nicht hier, sondern unter `disks/a5120_bc25/` (Auslieferung und Testvorlage zugleich, Tests nur ueber `TempDisk`):
**Eigenbauten** aus `tools/bc25/` (Herkunft je Datei dort); neu bauen: `python3 tools/bc25/build.py --tool build/k1520disktool`,
Waechter `cli_bc25`.

## Bedienung und erwartete Meldungen

„Ohne Karte“ ist im Emulator beobachtet (30.12.2026, `k1520dbg` des Hauptbaums), „mit Karte“ folgt aus dem Quelltext.

| System | Kaltstart prüft | ohne Karte | mit Karte | Laufwerk |
|---|---|---|---|---|
| `OSNAN*` | je Karte Bank 0–3: Byte im Fenster F700H komplementieren, im Hauptspeicher muss es unverändert bleiben; danach Kennsatz `NanosRAF.SYS` (User 32) in Spur 0, Sektor 1 | `- NANOS-RAF ??`, `????? kByte (????? Spuren zu 256 Sektoren)`, TPA 0C305H; `DIR M:` → `Bdos Err On M: Select` | `- NANOS-RAF M:` mit `256 kByte (8 Spuren …)` bzw. `1024 kByte (32 …)`, dann `M: ist undefiniert, es folgt Formatierung ...` oder `M: ist noch wie bei letzter Benutzung geladen!` | M: |
| `OSMKD` | 128 Byte ab Adresse 0 der ersten Seite je 256-KB-Block (Steuerwort 46H bzw. 86H) gegen den Hauptspeicher; Kennung `RafValid`, sonst Formatieren | `- RAM-Floppy ?? mit 512 kByte` | `- RAM-Floppy M: mit 512 kByte` bzw. `… 256 kByte` | M: |
| `OSOSS` | Byte 4000H mit eingeschalteter Karte komplementieren; dann 1 KB Verzeichnis mit E5H füllen (bei jedem Kaltstart) | `- OSS als RAM-Floppy ??`, TPA 0C205H | `- OSS als RAM-Floppy M:` | M:, 46 KB |
| `OSDSY5` | nichts | wie K7024, Steuerzeichen 84H–87H belegen dort ein Leerzeichen | Bit 7 = invers, Kursor = invertiertes Zeichen | – |
| `OSBWS` | F2H Bit 1: 1 = 80×24, 0 = 64×32 (ein System für beide Formate); füllt das Farb-RAM mit `bwshz` | Banner `GIDE-CP/A (mod. KW), Version 31.07.25`; `FARBON` → `Keine BWS mit Farboption gefunden!` | `FARBON` → `Farbmodus: EIN`; `SETCOLOR` setzt Farben (ESC 58H/59H) | – |
| `OSK5120` | nichts Kartenspezifisches | bootet auch auf der emulierten K5122 (Kaltstart von eigener Diskette, `PIP` nach B:, `DIR B:`) | – | A:–C: |
| `OSHDXT` | Reset 41H, BUSY muss 0 sein, Auswahl 42H, BUSY muss 1 werden; dann 0CH, 00H, MBR lesen | `HardDisk oder Controller fehlerhaft!`; `DIR H:` → `Bdos Err On H: Select` | leere Platte: `Kein MasterBootRecord … Formatieren der HardDisk notwendig!`; sonst keine Meldung | H: |

`HDFORMAT` (mit `HDPARAM.DAT` auf dem Standardlaufwerk, Aufruf `HDFORMAT [skew]`): Parameter bestätigen, physisch formatieren
(J, J), MBR schreiben (DOS-Anteil in Zylindern, dann CP/M-Anteil; CP/M-Partition nur bei 4 Köpfen).
