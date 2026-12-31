<!-- Angelegt 2026-12-31 (Abschluss Entwurf 55, AP K11).  Diese Datei gilt WIE CLAUDE.md, sobald an einer der
     Karten gearbeitet wird -- sie ist nur nicht in jeder Anfrage geladen.  Begruendung: doc/merkposten/README.md -->

# Die weiteren K1520-Karten — Merkposten

NANOS-RAF, OSS 062-8471, MKD256, DSY5, K5120, Farb-BWS (Poppe), XT-Festplattenadapter, K5126 (BC25) am
A5120/A5130/K8924 und der Festplattencontroller 045-8767 am K8915 V3.  Alle ab Werk **aus**; ohne die Karte bleibt die
Maschine bitgleich.  Entwürfe und Befunde: `doc/design/55_k1520_karten.md`, `55a_k8915_festplatte.md`.
Kennzeichen: **[Schluss]** = aus Treibercode gefolgert, **[?]** = offen.

## Gemeinsames

| # | Festlegung | Wächter |
|---|------------|---------|
| 1 | **/MEMDI je Zugriff mit Zyklusart** (`MemdiDriver::drivesMemdi(addr, {Befehl,Lesen,Schreiben})`).  Die Z80 meldet M1 (`Z80::m1`, auch das zweite Byte nach CB/ED/DD/FD, nicht das letzte von DD CB d op); `fetchOpcode` muss eingebettet bleiben (sonst ~7 % langsamer). | `Zyklus.*` |
| 2 | **Vorrang = Anmeldereihenfolge**, `addMemdiDriver(dev, nachrangig=true)` stellt hinter alle anderen.  Nur die Farb-BWS ist nachrangig (Abweichung vom Gerät [?]), damit EM-Fenster und RAM-Floppys das Bild nicht beschreiben. | `Zyklus.MehrereTreiberDerErsteGewinnt`, `BwsPoppe.RamFloppysHabenVorrangVorDemBild`, `BwsMaschine.EmFensterUeberDemBildHatVorrang` |
| 3 | **K7024/K7023 folgen /MEMDI auch beim Schreiben** (`memdiActive()`); `memWrite` verteilt jeden Zyklus an alle. | `Zyklus.K7024VerwirftSchreibenBeiMemdi`, `…K7023…`, `…EmFensterUeberDemBildSperrtDieK7024` |
| 4 | **Debuggerblick = Befehlsholen:** `A5120Machine::memReadDebug` liest mit M1 (Disassembler, `mem`, `k1520_mem_read`, die RAM-Beobachter der Maschine).  Sonst zeigte er bei eingeschaltetem MKD-Lesen die Karte statt des Programms.  Karteninhalt: `ramfloppy_peek` / Befehl `ramfloppy`. | `MkdMaschine.ZwischenstandUndDebuggerSicht` |
| 5 | **Save-State:** Fassung **10** nur mit RAM-Floppy (ohne Farb-BWS), **11** nur mit Farb-BWS (enthält dann auch den RAM-Floppy-Teil), sonst 9.  Der **K5126-Block (Kennbyte 26H)** steht am Ende des Geräteteils, ohne neue Fassung; fehlt er, beginnt die Karte im Grundzustand.  Beim Laden wird vom Bildschirmtyp **nur die Farb-BWS** geprüft (mit/ohne wird abgelehnt); DSY5/K7023/K7024 nicht.  **XT-Adapter und HDC stehen nicht im Stand.** | `NanosMaschine.SaveState*`, `OssMaschine.SaveStateMitUndOhneKarte`, `BwsZwischenstand.NurMitDerselbenKarte`, `K5126Maschine.PortkonflikteUndSavestate`, `A5120Bildschirm.ZwischenstandDsy5` |
| 6 | **Portkonflikt = Meldung, nichts angemeldet** (erst alle Tore prüfen).  Netz-Vorauswahl **C0H** kollidiert mit NANOS; GIDE auf D0H ab der **dritten** NANOS-Karte; MKD256 (88H) mit RAF und Netz auf 88H; XT (40H–43H) mit AUP.  **Ausnahme: die RAF-Meldung nennt kein Tor** (`K1520Bus: I/O port conflict`, aus `registerIO`). | `NanosMaschine.Portkonflikte*`/`BisZweiKartenNebenGide`, `MkdMaschine.Konflikt*`, `XtMaschine.Portkonflikt` |
| 7 | **XT und HDC: ein Abbild aus lauter 00H gilt als unformatiert, jedes andere als formatiert**; der Formatzustand je Spur liegt nur im Speicher. | `XtAdapter.UnformatiertMeldetFehlerBisFormatiert`, `Hdc8767Karte.LeeresAbbildIstUnformatiertBisWriteFormat` |

## Je Karte

| Karte | Nicht aufweichen | Wächter |
|---|---|---|
| **NANOS-RAF** (`cards/nanos_raf`, 1–4 Karten, C0H+8·k, Fenster F700H) | Alle Karten sind EIN Gerät (ein Flagvergleich im heißen Pfad).  LDAH = **Datenbyte**.  Schreiben geht nur auf die Karte; [?] ohne READEN zieht sie beim Lesen nicht.  Inhalt überlebt /RESET.  Das CP/A mit 4 Karten erkennt selbst 1–4. | `NanosRaf.*`, `NanosCpa.*`, `KartenDisketten.Nanos*` |
| **OSS 062-8471** (EEH/EFH, 4000H–FFFFH) | Nur 3CH schaltet ein, **jedes andere Wort aus** (3AH/78H nur SIOS, nicht gebaut).  Inhalt nach RESET undefiniert (A5H), **kein Stand-by** (`standbyFaehig`, `app/raf.py::OHNE_STANDBY`). | `Oss.*`, `OssCpa.*` |
| **MKD256** (88H, 256/512 KB) | Lesen wirkt auf Datenlesezyklen **samt Operanden**, nie auf /M1; Schreiben nur auf Schreibzyklen.  Seite/Block 1 aus N.  `mkd256` antwortet bei Block 2 nicht (daran misst der Treiber die Größe). | `Mkd256.*`, `MkdCpa.*` |
| **DSY5** (`K7024::Bauart`) | Bit 7 invertiert **alle 12 Zeilen** genau dieser Zelle, kein Folgeattribut. | `K7024Dsy5.*`, `Dsy5Cpa.*` |
| **K5120** (`Config::afs`, Bauart der K5122) | Tor B Bit 2 = /SYN (liest 1, /HF wirkungslos), 250 kbit/s; die K5122 bleibt bitgleich.  8″-MFM: Lesen ohne Adressmarken [?].  Kein eigenes Lade-ROM. | `K5122Test.K5120_*`, `K5120Cpa.*` |
| **Farb-BWS** (`cards/bws_poppe`, F1H/F2H, F800H) | /MEMDI beim Lesen **und** Schreiben.  `k1520_framebuffer` liefert Farbindizes, `k1520_fb_palette` die 16 Farben (einfarbig: 0).  **Die Farbstufen {0,60,200,255} sind aus dem Schaltplan geschätzt** [?]; Farb-RAM nach Netz-Ein 07H [?].  Zeichen-RAM FFH (das Lade-ROM holt seine Rücksprungadresse aus FFFFH). | `BwsPoppe.*`, `BwsCpa.*`, `py_farb_bws` |
| **XT-Adapter** (`cards/xt_adapter`, 40H–43H) | C/D = 1 = Kommando/Status (die Treiber, nicht das WD-Handbuch).  Nach jedem geschriebenen Sektor **genau eine** Statusabfrage „BUSY ohne REQ" (sonst `bioshd`-Fehler L).  **`HDFORMAT.COM` verlangt (0006H) ≥ CD42H**: kein geprüftes CP/A erfüllt das (BD06H–C406H), SCPX 1.7 (D006H) schon.  In `HDFORMAT` **mindestens einen MS-DOS-Zylinder** angeben, sonst überschreibt das CP/M-Verzeichnis den MasterBootRecord. | `XtAdapter*`, `XtCpa.*`, `KartenDisketten.XtPlatte` |
| **K5126** (`cards/k5126`, `primitives/i8257`; 10H–17H, 60H–6FH) | DMA **ohne Bus-/BUSRQ** (er startete die ZVE2): je Byte 4 Takte von der ZVE1 [Schluss].  Nur mit BC25-Lade-ROM.  **Tastatur unbekannt:** mit der K7636 endet eine Zeile **nur mit LF** (Bildschirmtaste `←`, A15); `FORM` verlangt CR beim Sektorversatz und ist am Bildschirm nicht bedienbar.  8″-`FORM` ungeprüft.  Laufwerksprofil **MF6400-DS** steht in der Laufwerkswahl **aller** Maschinen. | `K5126.*`, `I8257.*`, `K5126Cpm.*`, `py_k5126_gui` |
| **K2526-Berichtigung** (mit K10) | BS-PIO **B2 als Eingang** lässt /SPS-ESR high; maßgebend ist der Pin `pinsB(0xFF)` (die Richtungsmaske zählt nur in Betriebsart 3).  Sonst löst der erste `IN` des BC25-BIOS einen Q240-NMI aus. | `K2526Protection.B2AlsEingang_BleibtUnscharf`, `…B2ImAusgabemodus_Scharf` |
| **HDC 045-8767** (`cards/hdc8767`, `primitives/wd1010`; 70H–7FH, nur K8915 V3) | Kein Schaltplan: alles aus BIOS 8.3 und `INTE12`.  Platte = **K5504.50** (1024 × 5 × 17 × 512), bis acht Laufwerke **F:–M:**.  `INTE12` startet laut Programm mit CTRL-ENTER; an der nachgebildeten Tastatur **ESC, O, M**.  [?] Lage in der Interruptkette, Latch 71H, Sektorpuffer 70H.  `z80_dma` und `Z80CTC` wurden dafür nicht verändert. | `Wd1010Test.*`, `Hdc8767Karte.*`, `K8915Hdc.*` |

**AUP** wird in der Oberfläche nicht angeboten (`aup_wahl=False`), die Konflikttexte nennen sie trotzdem.

## Disketten und Testsysteme

| Diskette / Datei | Quelle | Wächter |
|---|---|---|
| `disks/a5120_cpa/a5120_cpa_k5601_karten.hfe` | `tools/cpa_karten/` (Systeme aus `tests/fixtures/karten/`, Bau `bauen.py` mit der CPA_Workbench) | `cli_cpa_karten`, `KartenDisketten.*` |
| `disks/a5120_scpx17/…` (mit `HDFORMAT.COM`, `HDPARAM.DAT`) | `tools/scpx_a5120/` | `cli_scpx_a5120`, `KartenDisketten.XtPlatte` |
| `disks/a5120_bc25/` (5,25″ und 8″) | `tools/bc25/` | `cli_bc25`, `K5126Cpm.*` |
| `disks/k8915_scpx8915/…_83_hd_system.hfe` | `tools/scpx_k8915/` | `cli_scpx_k8915`, `K8915Hdc.*` |

- Die Kartendiskette `a5120_cpa_k5601_karten.hfe` ist **im Paket** (Weitergabe der Treibersysteme `OS*.COM` vom Anwender
  am 2026-12-31 freigegeben; `packaging/build_payload.sh`, Wächter `py_packaging`).
- `SETCOLOR.COM`/`FARBON.COM` sind **nur Testeingaben**, nicht ausliefern (keine Freigabe).
- Die BC25-Archivabbilder und `K8915HD.TD0` enthalten private Daten Dritter: **nie ins Repo**.
