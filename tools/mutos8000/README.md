# MUTOS 8000: Auswertung von M8KROOT und Nachbau der Wurzeldiskette

> Dieses Verzeichnis enthaelt NUR den Diskettenbau aus den Originalen (`disks/a5120_mutos8000/`).  Forschung, Kernel-/`mutos_io`-Rekonstruktion
> und das Bausystem aus rekonstruierten Quellen liegen im Projekt `~/projects/mutos8k`.

Werkzeuge zu `doc/design/39_mutos8000.md` (§4.6.3 Blockabbildung, §4.7.6 Befund M8KROOT, §4.8 rekonstruierte Wurzel).
Nur Python-Standardbibliothek, lauffähig mit `python3 -I`; das DiskTool wird nur über `tools/dev.sh tool k1520disktool` gerufen.

| Datei | Zweck |
|-------|-------|
| `m8k.py` | gemeinsame Bausteine: TD0-/IMD-Leser, `Mutos8kDev` (Verschränkung 2, Spurversatz 6), Rückschieben um 1 Bit, Inode-/Verzeichnisleser |
| `m8kroot_lesen.py` | Befund der beschädigten `M8KROOT` (Superblock, Inodes, Baum, lesbare Bytes; `--inodes`, `--vergleich ORDNER`) |
| `wurzel_quellbaum.py` | Quellbaum (Dateien, `.fileinfo`, `wega-dateiangaben.txt`) aus `M8KROOT` + Auszug von DISK-ROOT; Handangaben (Namen, `.profile`, Geräte) stehen als Daten im Skript |
| `wurzel_pruefen.py` | unabhängiger Leser: Baum einer Wurzel (`.td0`/`.imd`) byteweise gegen einen Quellbaum |
| `bau_alle.py` | **alle fertigen Disketten** (6 UDOS-Ladedisketten, 1 CP/A-Bootdiskette, 2 Wurzeln, 12 Datendisketten, 2 Disketten des DISK-Satzes) aus den Archiven bzw. TD0-Originalen nach `disks/a5120_16_MUTOS/` (s. u.) |
| `bau_8x512.py` | baut für den DISK-Satz (8 × 512, Ladediskette `k5601_8x512`) `…_root_8x512.hfe` (DISK-ROOT mit der lauffähigen `pwd` von 1986 — die von 1987 hängt, und mit ihr `tar`) und `…_cmd_8x512.hfe` (DISK-CMD auf sauberem 77-Zylinder-Medium; die TD0 hat 83 Spuren, ein K5601 erreicht 80) aus den TD0-Originalen (Entwurf 39 A5c) |
| `bau_wurzel.py` | ganzer Nachbau: DISK-ROOT holen, Quellbaum, `create --fs mutos8k_26x128_fm --inodes 104 --blocks 250` (Swap-Bereich ab Block 250, §4.8), Zylinder 0 per `boot-get` von M8KCMD + `boot-put`, `put`, `check --full`, Prüfung |
| `bau_aus_archiv.py` | baut die Wurzeldiskette aus einem **Archiv** (`.zip` oder ausgepackter Ordner): `bauangaben.yaml`, `zylinder0.bin`, `dateien/`; `check --full` und unabhängige Prüfung (Fehler bei Block >= `s_fsize`) |
| `archiv_erzeugen.py` | erzeugt die eingecheckten Quell-Archive aus den Disketten (`archive --ohne-abbild`): `--art wurzel` (Vorgabe) → `…_m8k_root.zip`, `--art ladediskette` → `…_boot_udos.zip` aus der Original-Ladediskette `…_boot_udos.dmk` |
| `bauangaben.yaml` | Vorlage der Bauangaben (fs, `fs_mfm`, Inodes, Blöcke = Swap-Grenze, Ladecode-Datei) |
| `bau_cpa.py` | baut die **CP/A-Bootdiskette** (`…_boot_cpa_k5601.hfe`) aus dem Archiv `a5120_mutos8000_boot_cpa.zip` (aus mutos8k, Plan 48: `@OS.COM` 4-Floppy, `M8KBOOT.COM`, `MUTOSIO.IMG`, `bauangaben.yaml`, `herkunft.txt`) auf einer Kopie der CP/A-GIDE-Systemdiskette; `MUTOS.SYS` = `mutos_1216` aus `boot_udos.zip` (`--kernel-quelle`); s. u. |
| `bau_ladediskette.py` | baut die **UDOS-Ladediskette** aus dem Archiv `a5120_mutos8000_boot_udos.zip` (oder einem ausgepackten Ordner) je Laufwerksvariante; s. u. |
| `best_of.py` | stellt die **Best-of-Datendisketten** `cmd`/`usr`/`bin` aus den Originalabbildern beider Sätze zusammen (Tabelle `AUSWAHL` mit Herkunft und Grund je Datei, Gesundheitsprüfung) und liefert den FM-Zwischenstand für `archiv_erzeugen.py --art cmd\|usr\|bin` |
| `bauangaben_{cmd,usr,bin}.yaml` | Vorlagen der Bauangaben der Datendisketten (Inodes, `bloecke: 494`) |
| `bauangaben_ladediskette.yaml` | Vorlage der Bauangaben der Ladediskette (Profile, Muster der Laufwerkstyp-Konstante, Varianten); `archiv_erzeugen.py --art ladediskette` legt sie ins Archiv |
| `mutos_patch.py` | (auch als Bibliothek: `anwenden(art, daten, optionen)`, vom Bau der Ladedisketten benutzt) Patchliste fuer `mutos_io` (8 x 512, Entwurf 39 §11.2), `ZDOS` (UDOS meldet nur Laufwerk A: an, §11.6) und `mutos_1216` (Wurzel-/Swap-/Pipe-Geraet, Swap-Lage, Grenzen, §11.4/§11.5); prueft jedes Altbyte, schreibt nur nach `-o` |

```sh
python3 -I tools/mutos8000/m8kroot_lesen.py                  # Befund nach §4.7.6
python3 -I tools/mutos8000/bau_wurzel.py --vergleich         # Nachbau nach out/mutos8000/, Vergleich mit der eingecheckten .hfe
```

`bau_wurzel.py` arbeitet an Kopien in einem Temp-Ordner und überschreibt die eingecheckte Diskette nie ohne `--ueberschreiben`.
Die Programme aus DISK-ROOT werden nicht eingecheckt; sie entstehen beim Bau aus `disks/a5120_mutos8000/…_root.td0`.

**Gemessen** (aus `M8KROOT`, rückgeschoben): Baum, Modi, uid/gid, Gerätenummern, voll lesbare Dateien, Zeiten der Inodes am Sektoranfang.
**Abgeleitet**: Namen, die letzten 28 Byte von `.profile`, Bit 0200 der Modi, Zeiten der Inodes am Sektorende (Zeit des Nachbarn), `etc/mount`/`umount` (Ersatz aus DISK-ROOT).
Einzelheiten: Entwurf 39 §4.7.6 und §4.8.

## Alle fertigen Disketten bauen

Quellen (Originale, Archive) liegen in `disks/a5120_mutos8000/`, die **fertigen Disketten in `disks/a5120_16_MUTOS/`**:

```sh
python3 -I tools/mutos8000/bau_alle.py --ueberschreiben            # baut alle neu nach disks/a5120_16_MUTOS/
python3 -I tools/mutos8000/bau_alle.py --nur-daten --ueberschreiben  # nur die zehn Datendisketten
python3 -I tools/mutos8000/bau_alle.py --ziel-ordner aus/ --wurzel-quelle meine_wurzel --lade-quelle meine_lade
```

| Laufwerke A: / B: / C: | Ladediskette (A:) | Wurzel (C:) |
|---|---|---|
| 3 × MF3200 (8″ FM) | `…_boot_udos_mf3200.hfe` (FM, `2AH`) | `…_root_fm.hfe` (FM) |
| **3–4 × K5601** (5¼″ MFM) | `…_boot_udos_k5601.hfe` (MFM, `FFH`) | `…_root_mfm.hfe` (MFM) |
| MF3200 + 2–3 × K5601 | `…_boot_udos_mf3200_k5601.hfe` (FM, `FEH`) | `…_root_mfm.hfe` (MFM) |

Jede Zeile hat einen Boot-Wächter bis `single user login: root` und `ls -l /` (`cli_mutos8000_boot_ladediskette_{mf3200,k5601,mf3200_k5601}`).
Die CP/A-Bootdiskette (unten) ist eine siebte Ladediskette mit eigener Bestückung.  Die Ladedisketten werden bitgleich, die Wurzeln bis auf die Anlagezeit (`s_time`).  Wächter `test_bau_alle_kennt_genau_die_fertigen_disketten`:
Ordner und Skript nennen dieselben Disketten.

**Datendisketten** (Entwurf 39 §10): je Rolle FM (`…_<rolle>_fm.hfe`, MF3200) und MFM (`…_<rolle>_mfm.hfe`, K5601), gebaut aus
`disks/a5120_mutos8000/a5120_mutos8000_best_<rolle>.zip` mit `bau_aus_archiv.py [--laufwerke k5601]`:

| Rolle | Mountpunkt | Inhalt |
|---|---|---|
| `cmd` | `/mnt` | `bin/` (30 Befehle: ar cat chmod chown cmp convert cp dd df echo ed hex kill ln ls mkdir mv nm od passwd pr ps pstat pwd rm rmdir size strip wc who) und `etc/` (clri dcheck icheck mkfs mknod ncheck) |
| `usr` | `/usr` | C-Übersetzer: `bin/` as cc ld, `include/` (+ `sys/stat.h`, `types.h`), `lib/` c0 c1 c2 cpp crt0.o libc.a mcrt0.o |
| `bin` | `/tmp` | Zusatzbefehle im Wurzelverzeichnis: adb mt tar (`/tmp` steht im PATH der Wurzel) |

Wer eine Datei ändern will: `unzip …best_cmd.zip -d meine_cmd`, Datei unter `dateien/` tauschen, `bau_aus_archiv.py meine_cmd neu.hfe --laufwerke k5601`.
Das Archiv entsteht aus den Originalen mit `archiv_erzeugen.py --art cmd|usr|bin --force`; die Herkunft jeder Datei steht als `entscheidungen.txt` darin.

Nachbau gegen `…_root_fm.hfe`: Dateibaum, Inhalte und `ls -l` (Modus, uid/gid, Größe, Zeit) sind gleich; Prüfer: 43 Einträge, 0 Abweichungen.
Wächter: `tests/python/test_mutos8000_werkzeuge.py` (Befund-Leser, Archiv → Bau → Vergleich, getauschte Datei).

## Ablauf: Datei ändern → neue Wurzel (Ticket #22)

Die Wurzel wird aus dem eingecheckten Archiv `disks/a5120_mutos8000/a5120_mutos8000_m8k_root.zip` gebaut.
Es trägt **kein Abbild** (`--ohne-abbild`): ein angepasstes Archiv soll nie neben einer veralteten Diskette stehen; die Diskette entsteht stets neu.

1. Auspacken: `unzip disks/a5120_mutos8000/a5120_mutos8000_m8k_root.zip -d meine_wurzel`
   (`bauangaben.yaml`, `zylinder0.bin`, `dateien/` samt `.fileinfo` je Datei und `dateien/wega-dateiangaben.txt` für Geräteknoten, FIFOs und die Wurzel).
2. Datei unter `meine_wurzel/dateien/` tauschen (z. B. `etc/passwd`, `etc/ttys`, `.profile`). Rechte, Eigentümer und Zeit stehen im danebenliegenden `.fileinfo`; eine neue Datei braucht ein eigenes `.fileinfo` (sonst Modus 0644/0755, Besitzer 0/0, Zeit jetzt).
3. Bauen: `python3 -I tools/mutos8000/bau_aus_archiv.py meine_wurzel meine_wurzel.hfe` (statt des Ordners geht auch ein `.zip`). Die eingecheckte Diskette ist nur mit `--ueberschreiben` als Ziel erlaubt, ebenso ein vorhandenes Ziel.
4. Ausprobieren: `meine_wurzel.hfe` im Emulator als Laufwerk C: mit dem Format `udos_ss77` einlegen (Entwurf 39 §2/§3a).
5. Optional wieder als Archiv ablegen: `python3 -m app.disktool.archive meine_wurzel.hfe neu.zip --ohne-abbild --bezeichnung m8k_root --beilage meine_wurzel/bauangaben.yaml --beilage-binaer meine_wurzel/zylinder0.bin`.

`bloecke: 250` ist keine Platzfrage: ab Block 250 liegt der Auslagerungsbereich des Kernels (rk2, Entwurf 39 §4.8). Der Bau bricht ab, wenn ein Block >= `s_fsize` belegt wäre.
Das Archiv entsteht aus der eingecheckten Diskette mit `python3 -I tools/mutos8000/archiv_erzeugen.py --force` (nur nötig, wenn die Diskette selbst geändert wurde).

**Bitgleichheit:** zwei Bauten aus demselben Archiv sind bis auf die Anlagezeit (`s_time` im Superblock, Zeiten der Inode 1) gleich. Voraussetzung ist, dass `put` die Verzeichnisse sortiert anlegt; zuvor bestimmte die Reihenfolge des Dateisystems, welches Verzeichnis welchen Block bekam.

### Wurzel für MFM-Laufwerke (K5601)

`python3 -I tools/mutos8000/bau_aus_archiv.py --laufwerke k5601 <archiv> <ziel.hfe>` baut dieselbe Wurzel in **MFM** statt FM
(Profil `mutos8k_26x128_mfm` aus `fs_mfm` der Bauangaben; Vorgabe `--laufwerke mf3200` = FM, `mutos8k_26x128_fm`). Blockabbildung (Verschränkung 2,
Spurversatz 6) und Inhalt sind gleich, nur das Aufzeichnungsverfahren der 77 × 26 × 128 Sektoren ist ein anderes (Entwurf 39 §4.6.3).
Eingecheckt in `disks/a5120_16_MUTOS/`: `…_root_mfm.hfe`. Die Anlagezeit (`s_time`) ist das Einzige, was zwei Bauten unterscheidet.

## CP/A-Bootdiskette (Plan 48 in mutos8k)

MUTOS startet auch über **CP/A** statt UDOS: `disks/a5120_16_MUTOS/a5120_mutos8000_boot_cpa_k5601.hfe`.  Das Archiv `disks/a5120_mutos8000/a5120_mutos8000_boot_cpa.zip`
entsteht in mutos8k (`tools/plus/cpa_export.py`, Branch `mutos-plus`) und trägt `bauangaben.yaml`, `herkunft.txt` (mutos8k-Commit, Workbench-Stand, SHA-1 je Datei) und
`dateien/` (`@OS.COM`, `M8KBOOT.COM`, `MUTOSIO.IMG`).  Der Kernel liegt **nicht** darin: die Bauangaben verweisen auf `mutos_1216` (Original) im UDOS-Archiv `boot_udos.zip`.

```sh
python3 -I tools/mutos8000/bau_cpa.py [archiv.zip ziel.hfe] [--kernel-quelle boot_udos.zip] [--ueberschreiben]
```

Basis ist eine Kopie von `disks/a5120_cpa_gide/a5120_cpa_gide_k7024_2fdd_8gide_system.hfe`; die Systemspuren bleiben (das BIOS `@OS.COM` liegt im Dateisystem, mutos8k `c1_8`),
`@OS.COM` wird ersetzt (rm + put).  Ablauf wie bei den Ladedisketten: `check --full` ohne Befund, Gegenprobe (Systemspuren wie die Basis, jede Datei byteweise bis auf die
128-Byte-Auffüllung von CP/M).  Der Bau ist **bitgleich** zur Diskette, die mutos8k (`tools/plus/cpa_disk.py`) baut, wenn die Einlegereihenfolge gleich ist (gemessen 2026-11-18).

| Laufwerke | Lade-ROM / GIDE | A: | C: | Start |
|---|---|---|---|---|
| 4 × K5601 (A5120.16, EM256) | UL4, GIDE D0H (Platte nicht nötig) | `…_boot_cpa_k5601.hfe` (CP/A) | `…_root_mfm.hfe` | am `A>` `M8KBOOT`, in der Maske `r`, `root` |

Kein Autostart, kein Rückweg nach CP/A.  Wächter: `cli_mutos8000_boot_cpa_k5601` (bis `single user login: root` und `ls -l /`), `test_cpa_bootdiskette_aus_dem_archiv_ist_bitgleich_der_eingecheckten`.

## Ladedisketten aus dem Archiv bauen (Ticket #22)

Die UDOS-Ladediskette (Lade-Menü, `BOOT MUTOS`, `FORM.*`, `COPY.*`, Kernel `mutos_1216`, Treiber `mutos_io`) wird wie die Wurzel
**aus Dateien und Metaangaben** gebaut, nicht sektorweise kopiert. Quelle ist `disks/a5120_mutos8000/a5120_mutos8000_boot_udos.zip`
(`archive --ohne-abbild` der Original-Ladediskette `…_boot_udos.dmk`):

* `dateien/`: 18 UDOS-Dateien mit `.fileinfo` je Datei und dem Beiblatt `udos-dateiangaben.txt` (Typ, Eigenschaften, Einsprung, Satzlänge,
  Segmente, Speicheranforderung, Erstell-/Änderungsvermerk). Das 19. Objekt, `DIRECTORY`, entsteht mit der Diskette.
  Leere Datumsvermerke stehen als `______` (nicht `-`, das hieße bei `put` „heute“ und machte den Bau tagesabhängig).
* `systemspuren.bin`: Spur 0–2 mit dem SYL-Ladekopf und die Bootspur (`boot-get`, 104 Sektoren zu 132 B mit Sektorkontrollblock).
* `bauangaben.yaml`: Profile je Aufzeichnung (`fs_fm: udos_ss77_fm`, `fs_mfm: udos_ss77`), Muster der Laufwerkstyp-Konstante, Varianten.

**Die Laufwerkstyp-Konstante** (Entwurf 39 §9.13) steht in den Systemspuren: `LD A,2AH / AND D / LD (0FCAH),A`, Zylinder 2, Sektor-ID 1,
Offset 120 (`3EH`) / 121 (Wert). 2 Bit je Laufwerk: 2 = 77 Spuren FM, 3 = 77 Spuren MFM. Der Bau sucht `3E ?? A2 32 CA 0F` in `systemspuren.bin`
(**genau eine** Fundstelle, sonst Abbruch), prüft den Wert gegen `typ_erwartet` (`2A`) und ersetzt ihn erst dann.

| `--laufwerke` | Aufzeichnung | Profil | Konstante | Laufwerke A: / B: / C: |
|---|---|---|---|---|
| `mf3200` | FM | `udos_ss77_fm` | `2AH` | alle 8″ MF3200 (Auslieferung) |
| `k5601` | MFM | `udos_ss77` | `FFH` | A:–D: 5¼″ K5601 (D: fehlt ein Laufwerk, antwortet es nicht: Maske D, 0 = nicht vorhanden) |
| `mf3200_k5601` | FM | `udos_ss77_fm` | `FEH` | A: MF3200 (Diskette liegt in A:), B:–D: K5601 (Wurzel dort MFM) |

```sh
python3 -I tools/mutos8000/bau_ladediskette.py disks/a5120_mutos8000/a5120_mutos8000_boot_udos.zip meine_lade.hfe --laufwerke k5601
```

Ablauf: `create` im Profil, `boot-put` (gepatchte Systemspuren), `put dateien/`, `check --full` (ohne Befund), Gegenprobe (Aufzeichnung laut `info`,
Konstante zurückgelesen, jede Datei byteweise gleich dem Archiv). Ziel nur `.hfe` (der DMK-Schreiber macht bei FM falsche CRCs); ein vorhandenes
Ziel — auch eine eingecheckte Diskette — nur mit `--ueberschreiben`. Es gibt **keine festen Orte**: OS, ZDOS, OS.INIT usw. liegen auf den gebauten
Disketten an anderen Sektoren als auf dem Original (der Urlader findet sie über das Verzeichnis), und die Disketten booten trotzdem
(`cli_mutos8000_boot_ladediskette_*`). Zwei Bauten aus demselben Archiv sind **bitgleich** (kein Zeitstempel).

**Datei ändern → neue Diskette:** Archiv auspacken (`unzip … -d meine_lade`), Datei unter `meine_lade/dateien/` tauschen (z. B. `OS.INIT`, das Lade-Menü; Angaben
stehen im `.fileinfo` daneben), `bau_ladediskette.py meine_lade neu.hfe --laufwerke …`. Danach im Emulator in A: einlegen, Laufwerke passend
(`k1520dbg --em em256 --laufwerke K5601,K5601,K5601 neu.hfe`), `BOOT MUTOS`, Wurzel erst NACH der Aufforderung in C: einlegen (`eject A`, `mount C … udos_ss77`, `r`).
Das Archiv entsteht aus der Original-Ladediskette mit `python3 -I tools/mutos8000/archiv_erzeugen.py --art ladediskette --force`.
Eingecheckt in `disks/a5120_16_MUTOS/` sind die drei Varianten `…_boot_udos_mf3200.hfe`, `…_boot_udos_k5601.hfe`, `…_boot_udos_mf3200_k5601.hfe`.

### Ladedisketten-Varianten mit Patches (Ticket #22, Entwurf 39 §11.2/§11.5/§11.6)

Drei weitere Varianten, ebenfalls aus **demselben Archiv**.  Das Archiv enthält weiter nur die Originaldateien; die Patches stehen als
`patch_<variante>_<n>: <Datei> <Art> [opt=zahl ...]` in den Bauangaben (`bauangaben_ladediskette.yaml`, im Archiv als `bauangaben.yaml`) und werden **beim Bau**
auf eine Kopie von `dateien/` angewandt (Funktionen aus `mutos_patch.py`, jedes Altbyte geprüft; die Gegenprobe vergleicht die gepatchten Dateien byteweise).

| `--laufwerke` | Aufzeichnung / Konstante | Patches | Diskette in `disks/a5120_16_MUTOS/` |
|---|---|---|---|
| `k5601_nur_a` | MFM, `FFH` | `ZDOS` `zdos-einheit0` | `…_boot_udos_k5601_nur_a.hfe` |
| `mf3200_k5601_nur_a` | FM, `FEH` | `ZDOS` `zdos-einheit0` | `…_boot_udos_mf3200_k5601_nur_a.hfe` |
| `k5601_8x512` | MFM, `FFH` | `mutos_io` `io-8x512`, `ZDOS` `zdos-einheit0`, `mutos_1216` `kern swplo=352 nswap=256` | `…_boot_udos_k5601_8x512.hfe` |

* **`…_nur_a`:** UDOS meldet beim Start nur A: an, damit darf **schon beim Einschalten** eine MUTOS-Diskette (Wurzel, Daten) in B:–D: liegen; ohne den Patch endet das in
  `I/O ERROR C2 ON UNIT 00` bzw. `DISK INITIALIZATION ERROR C6`.  Nebenwirkung: UDOS kennt danach nur Laufwerk A:.  Wächter `cli_mutos8000_boot_ladediskette_k5601_nur_a`.
* **`k5601_8x512`:** für den DISK-Satz (`…_{root,cc1,cc2,cmd}.td0`: MFM 250 kbit/s, 8 × 512 B, daher nur K5601; die 26 × 128-Disketten gehen mit dieser Ladediskette **nicht**).
  Swap ab Block 352 = `s_fsize` von DISK-ROOT (352 + 256 = 608 = Blockgrenze 8 × 512); `wurzel_fsize_k5601_8x512: 352` steht in den Bauangaben, und der Bau bricht ab,
  wenn `swplo` < `wurzel_fsize` (ein Test prüft die 352 am TD0).  Beispiel: `tools/dev.sh tool k1520dbg --em em256 --laufwerke K5601,K5601,K5601,K5601 …_k5601_8x512.hfe
  -b …_cc1.td0 -c …_root.td0 -d …_cc2.td0`.  Wächter `cli_mutos8000_boot_ladediskette_k5601_8x512`.

Die ersten drei Ladedisketten (`mf3200`, `k5601`, `mf3200_k5601`) tragen keine Patchzeile und sind byteweise unverändert (Wächter: eingecheckt = frischer Bau).
Neue Variante: `variante_<name>` und `patch_<name>_<n>`-Zeilen in `bauangaben_ladediskette.yaml`, `VARIANTEN` in `bau_ladediskette.py`, `LADEDISKETTEN` in `bau_alle.py`,
dann `archiv_erzeugen.py --art ladediskette --force`.
