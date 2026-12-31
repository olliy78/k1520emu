# tools/scpx_k8915 — SCPX-8915-Systemdiskette des K8915

`python3 tools/scpx_k8915/build.py --tool build/k1520disktool` baut `disks/k8915_scpx8915/k8915_scpx8915_v24_system.hfe` (Wächter `cli_scpx_k8915`).
Betriebssystem **SCPX 8915 V 5.3, Anpassung „V24 (XON/XOFF)“** (CCP/BDOS „SCPX V0/2“, REZ Zella-Mehlis 1988) — die frühere
Diskette „901“; deren Handschrift-Name steht nicht mehr im Dateinamen, die Datenträgerkennung `***901.VOL`/`-SICHERH.901` ist nicht dabei.

| Quelle | Inhalt |
|--------|--------|
| `bootabbild.bin` | Systemspuren (= `data/bootsektoren/boot_scpx8915_v24.bin`) |
| `inhalt/` | von 901: `DISGEN` (Systemgenerator 1.9), `FORMAT`, `POWER`, **`RADE`** (RAM-Disk E: v 1.5, nutzt die zweiten 64 KB; Autostart); von 900: `PIP`, `STAT`, `SUBM`, `DUMP`, `SOFTKEY` |
| `tools/scp_gemeinsam/` | TP 3.0, WM, DIENST, BASIC, PASCAL, M80/LINKMT/MLOAD/Z1/ZSID, RAMTEST, DIMA, UNERA, DISKCOPY |
| Beigaben | SERTEST, RAFCPM, RAF512, LBREAD, LBPUNCH, RAFTEST, RAFQUICK |

## Zweite Diskette: BIOS 8.3 mit Festplatte

`disks/k8915_scpx8915/k8915_scpx8915_83_hd_system.hfe` (dasselbe Bauskript, Entwurf 55a §5).

| Quelle | Inhalt |
|--------|--------|
| `data/bootsektoren/boot_scpx8915_83hd.bin` | Systemspuren, BIOS 8.3 (Autostart `prinst`) |
| `inhalt_hd/` | von `K8915HD.TD0`: `DISGEN` (3.0), `FORMAT`, `POWER`, `RADE` (4.0), `INTE12` (K5504 V1.2), `PRINST.COM`/`.DAT`, `EINIT1` (Disketten-INIT), `BU17.COM`/`.CFG`/`.HLP` (Sicherung); eigene `LIESMICH.TXT` |
| `inhalt/` | `PIP`, `STAT`, `SUBM`, `DUMP` |
| `tools/scp_gemeinsam/`, Beigaben | wie oben, ohne RAF (M: ist hier Festplatte) |

Weggelassen: `SOFTKEY` (gehoert zur 5.3), KERMIT und GIDE-Werkzeuge (unter 8.3 nicht geprueft), RAF-Programme;
vom Archiv `MODF` (meldet unter 8.3 "Falsche Betriebssystem-Version!"), `CASCO` ("wrong version of SCPX 8915") und alle Datenbankdateien und `.PRG` (private Daten des Vorbesitzers).
Das TD0 gehoert nicht ins Repo.

## Pruefung

Geprüft am K8915-Emulator: alle Programme gestartet; Autostart `rade` richtet E: ein; LB* mit `--ptape`, RAF* mit `--raf raf512`.
Nicht aufgenommen: `XSUB` (im System schon aktiv), `TLC` (kennt keinen K8915-Anschluss), EM-/ROM-Programme (A5120-Hardware).
