# tools/cpa_karten — CP/A-Startdiskette der neuen K1520-Karten (Entwurf 55 K11)

`python3 tools/cpa_karten/build.py --tool build/k1520disktool` baut `disks/a5120_cpa/a5120_cpa_k5601_karten.hfe`
(`--check` = Wächter `cli_cpa_karten`; Kaltstart je Karte: `KartenDisketten.*`).

| Quelle | Inhalt |
|--------|--------|
| `tools/cpa_a5120/varianten/OSNOCLK.COM` | `@OS.COM` (bootet auch mit Farb-BWS, DSY5 und K5120) |
| `tests/fixtures/karten/OS*.COM` | je Karte ein CP/A mit Treiber; Bauweg und Konfigurationen dort (`bauen.py`) |
| `tools/cpa_a5120/inhalt/` | `PIP`, `STAT`, `FORMAT`, `POWER` |
| `inhalt/LIESMICH.TXT` | Anwenderbeschreibung |

Eine Diskette genügt, weil jedes System eine eigene Datei ist (wie `OSRAF`/`OSEM256` auf der Systemdiskette); ein einzelnes
CP/A kann nicht alle Treiber tragen (eine RAM-Floppy-Art, eine Bildschirmkarte, ein Floppy-Controller).  Nicht dabei:
`SETCOLOR.COM`/`FARBON.COM` (fremd, keine Freigabe).  `HDFORMAT` liegt auf der SCPX-Diskette (`tools/scpx_a5120/`), ihm reicht
unter CP/A der Arbeitsspeicher nicht.
