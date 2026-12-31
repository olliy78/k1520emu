# tools/bc25 -- Startdisketten des BC25 (K5126), Eigenbau

`python3 tools/bc25/build.py --tool build/k1520disktool` baut
`disks/a5120_bc25/a5120_bc25cpm_k5601_system.hfe` (5,25", Lade-ROM 3) und
`a5120_bc25cpm_mf6400ds_system.hfe` (8", Lade-ROM 1); Waechter `cli_bc25`, Kaltstart `K5126Cpm.*`.  Keine 1:1-Kopie einer
Archivdiskette; uebernommen sind nur System und Dienstprogramme (auf Restdaten geprueft: keine
Anwenderdaten, nur Programmtexte und Urhebervermerke).

| Datei | Herkunft (Sammlung robotrontechnik) |
|-------|--------------------------------------|
| `bootabbild.bin` 0000H-15FFH (CCP C800H + BDOS) | Zylinder 0 der 8"-Diskette `K1520/FDC_K5126/BC25_Disketten/DISK_999.TD0`, erste 1600H Byte.  `DISK_1021` hat genau in diesem Bereich einen Lesefehler (Seite 0, Sektor 25), sonst gleich. |
| `bootabbild.bin` 1600H-27FFH (BIOS 3.14) | uebersetzt aus `quellen/BIOS314.MAC` (mit `D14.MAC`, `KVP14.MAC`, `VAR0300.MAC`, aus `K1520/FDC_K5126/BC25_BIOS/`): `M80 BIOS314=BIOS314`, `L80 /P:100,BIOS314,BIOS314/N/E`.  Tastatur parallel (K7636).  Dieselbe Werkzeugkette erzeugt aus den Quellen `Produktiv3` die vorhandene `BIOS3141s.COM` bytegleich. |
| `bootabbild8.bin` 0000H-15FFH | wie oben (CCP+BDOS aus `DISK_999`) |
| `bootabbild8.bin` 1600H-26FFH (BIOS 1.14) | uebersetzt aus `quellen/BIOS114.MAC` (mit `D14.MAC`, `KVP14.MAC`, `VAR0100.MAC`), gleiche Werkzeugkette.  Es weicht in 48 Byte vom BIOS der Diskette `DISK_999` ab (andere Uebersetzung); genommen ist die aus den Quellen. |
| `inhalt/LIESMICH.TXT` | eigener Text (Einstellungen und Grenzen) |
| `inhalt/FORM.COM` | `K1520/FDC_K5126/BC25_BIOS/` (Formatierprogramm, robotron BWK 1983) |
| `inhalt/PIP.COM`, `inhalt/STAT.COM` | `sonst/BC25/Quellen/BC25/DISK.905/` (CP/M 2.2) |

Aufbau: 80 Zylinder, 2 Seiten, 5 x 1024 MFM; Zylinder 0 System, ab Zylinder 1 Dateisystem
(Profil `bc25_ds80_5x1024_boot`: 2-KB-Bloecke, 128 Eintraege, je Zylinder erst Seite 0).
8": 81 Zylinder, 2 Seiten, Zylinder 0 Seite 0 FM 26 x 128, Seite 1 MFM 26 x 256, sonst 16 x 512
MFM (Profil `bc25_ds81_16x512_boot`, Laufwerk `MF6400-DS`).

Weitergabe der BC25-Disketten und des Lade-ROMs im Paket vom Anwender am 2026-12-31 freigegeben.
CP/M 2.2 (CCP, BDOS, PIP, STAT) stammt urspruenglich von Digital Research.
