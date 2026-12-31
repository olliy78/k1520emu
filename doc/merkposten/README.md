# Merkposten — ausgelagerte CLAUDE.md-Abschnitte

Die Dateien in diesem Verzeichnis waren Abschnitte von `CLAUDE.md`. Sie **gelten
unverändert weiter**, sobald an dem betreffenden Teilsystem gearbeitet wird — sie
sind nur nicht mehr in jeder einzelnen Anfrage geladen.

| Datei | Teilsystem |
|-------|------------|
| `paketierung.md` | `packaging/` — Anwenderpaket, `install.sh`, Inno-Setup |
| `boot_debugging.md` | `boot_trace` / `k1520dbg`, die acht Boot-Invarianten im Volltext |
| `disktool.md` | `core/filesystem/` + `app/disktool/` — Dateisysteme, Oberfläche |
| `physische_diskette.md` | `TrackSync` + `app/gw/` — echtes Laufwerk am Greaseweazle |
| `k8915.md` | `core/machines/k8915/` + Karten `zre8762`/`k7028`, Peripherie `k7672` — zweite Maschine (nicht ausgelagert, sondern direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz „Zweite Maschine: K8915“) |
| `k8915_varianten.md` | `K8915Machine::Config::generation` + Karten `k3528`/`k2521` (`k8915g2()`), `--machine k8915-g2`, `app/ui/keyboard_k7634.py` — K8915 Generation 2 (Gen 1 gesperrt) (direkt hier angelegt; `CLAUDE.md` trägt nur den Absatz „Varianten“ im Abschnitt K8915) |
| `serielle_schnittstellen.md` | `core/serial/` + Anschlüsse in `k8025`/`k7028` + Dock „Schnittstellen" — Telnet/RFC 2217/Datei nach außen (direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz) |
| `prg710.md` | `core/machines/prg710/` + Karten `k2521`/`prg710_speicher`/`atp590068`, `i8279`/`k7609` — dritte Maschine PRG 710 / 710-1 (direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz „Dritte Maschine: PRG 710 / PRG 710-1“) |
| `pc1715.md` | `core/machines/pc1715/` + `pc1715_zre`, `i8275`, `tastatur1715`, K5122-`Portlage::Pc1715`, Primitive `z80_dma`/`upd765` — vierte Maschine PC 1715 / PC 1715W (direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz „Vierte Maschine: PC 1715 / PC 1715W“) |
| `raf.md` | `core/cards/raf/` + `installRaf` in allen Maschinen, `k1520_raf_*`, `app/raf.py` — RAM-Floppy RAF 128/512/2M (direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz „RAM-Floppy RAF“) |
| `p8000.md` | `core/machines/p8000/` + `core/cards/p8000/`, `p8000_terminal`, `Z80PIO::setModus3Flanke` — fünfte Maschine P8000 (direkt hier angelegt, AP P7d) |
| `a5120_alt.md` | `A5120Machine::Config::ausfuehrung` (Alt/Kmbg) + Karten `k7023`/`k3525`, `peripherals/k7636`, BCU 880, Kernfehler EI-Schatten/PIO-RETI — frühe A5120 (direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz „Frühe A5120“) |
| `a5130_k8924.md` | Einzeloptionen des A5120 (`Config::ram/bildschirm/tastatur/kassette`), `Bildschirm::Beide` mit Umschalter, `K2526::setBrueckenQuelle`, Zwischenstand v9 — A5130/K8924 (Entwurf 33, direkt hier angelegt) |
| `kassette.md` | `core/cards/k5020/` + `core/peripherals/kassette/` + `installK5020` in allen Maschinen, `k1520_tape_*`, `--tape`, Debugger-Befehl `tape` — Kassette K5020/K5200 |
| `lochstreifen.md` | `core/cards/k6022/` + `core/peripherals/lochstreifen/` + `installK6022` in allen Maschinen, `k1520_ptape_*`, Kasten „Lochstreifen“ — Lochstreifen K6022/SIF1000 (direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz) |
| `mc80.md` | `core/machines/mc80/` + `core/cards/mc80/`, `peripherals/mc80_tastatur`, `Z80CTC::setIntAusVerwirftAnforderung`, Programm `mc80emu` — sechste Maschine MC80.3x (direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz „Sechste Maschine: MC80“) |
| `formatnamen.md` | `data/formats.yaml` — Namensschema der Formate/Dateisystemprofile, Aliase, `title`/`capacity`/`machines`, `app/katalog_anzeige.py` (Entwurf 47) |
| `kermit.md` | `kermit/` (Bibliothek `libk1520kermit`, C-ABI `k1520k_*`), `tools/k1520kermit.cpp`, `app/kermittool/`, WEGA-Gegenstelle C-Kermit 4.2 auf `disks/p8000_wega31` — Protokollregeln gegen C-Kermit 4.2, adaptive Fristen, Platteneinrichtung (direkt hier angelegt, AP K7) |
| `td0_imd.md` | `core/peripherals/floppy_drive/{td0,imd}_codec` + `sector_track_io`, Container `.td0`/`.imd` — TeleDisk/ImageDisk (Clean-Room aus HxC, MIT; direkt hier angelegt) |
| `sios.md` | SIOS 1526 (A5120/A5130/K8924): Q240/CTC/F8-Kernkorrekturen, Sicherheitsstecker, Tasten ET1/ET2/M, DiskTool-Dateisystem `sios`, Befunde CAN/INIT (Entwurf 43; direkt hier angelegt; `CLAUDE.md` traegt nur den Kurzabsatz „SIOS 1526“) |
| `microdos.md` | MicroDOS 1526 (Rostock) am A5120: Abbild -> Tastatur/Laufwerk, FORMAT20, MSYSG20-Menuefolge, `tools/microdos/ablauf.py`, Waechter `py_microdos_ablauf` (direkt hier angelegt) |
| `microdos1715.md` | MicroDOS 1715 (Rostock) am PC 1715: FORMAT15/MSYSG15A-Ablauf, Motorregister-Stolperstein nach FORMAT15 (RESET statt Strg+C), `create --boot` = Kopf + MICRODOS.SYS, `tools/microdos/ablauf1715.py` + `build1715.py`, Waechter `py_microdos1715_ablauf`/`cli_microdos1715`/`DisktoolMicrodos.*` (direkt hier angelegt) |
| `drucker.md` | `core/peripherals/druckwerk/` + `core/cards/printer/` + `core/machines/printer/`, `k1520_printer_*`, Debugger-Befehl `blatt` — Druckeremulator `k1520printer` (SD 1157, K6316, K6313, K6311 drucken, Entwurf 49 §11/§12; Flugzeit, PIO-Ereignisse, /VK, Orakel, K6313/K6311 aus ROM erschlossen [?] Nr. 32-37, ROM-Katalog als eine YAML Nr. 38; direkt hier angelegt) |
| `k1520_karten.md` | NANOS-RAF, OSS, MKD256, DSY5, K5120, Farb-BWS, XT-Adapter, K5126/BC25 (A5120) und Festplatte 045-8767 (K8915): `core/cards/{nanos_raf,oss,mkd256,ramfloppy,bws_poppe,xt_adapter,k5126,hdc8767}/`, /MEMDI mit Zyklusart, Startdisketten (Entwurf 55/55a; direkt hier angelegt) |
| `gide_cpa.md` | GIDE-CP/A (Wilfling) mit Treiber im BIOS, Urlader-EPROM K2526UL4 = Lade-ROM `ul4` (Boot von der GIDE-Platte), Poppe-Plattenlayout 256 MB, Workbench-Variante `gide_a5120`, `disks/a5120_cpa_gide/` |
| `diskkatalog.md` | `app/diskkatalog/` + `app/disktool/archiv_aendern.py` — Index, Suche und Pflege der Diskettenarchive (Entwurf 54) |
| `gun.md` | `core/cards/gide/` + `core/peripherals/ata/` + `installGide` in allen Maschinen, `k1520_gide_*`, `--gide`, RTC 72421 am Port Basis+5 — GIDE (IDE-Platte + RTC) **und USB** (`core/cards/gun_usb/` + `core/peripherals/vdip/`, `installGunUsb`, `k1520_usb_*`, Stick-Pfad-Sandbox; Entwurf 50, direkt hier angelegt; `CLAUDE.md` traegt nur den Kurzabsatz „GIDE / GUN“; Netz: `core/cards/gun_net/` + `installGunNet`, `k1520_net_*`, KCNet nach 50a, Abschnitt "KCNet-Netzkarte"; GUI offen) |

## Warum ausgelagert

`CLAUDE.md` wird bei **jeder** Anfrage mitgelesen, und in einer langen Sitzung wird
diese Anfrage sehr oft gestellt: gemessen am 2026-08-18 liest dieses Projekt im
Schnitt rund 530 000 Token Kontext je Werkzeugaufruf wieder ein. Die Datei war auf
92 KB gewachsen (~23 000 Token), davon rund 60 KB Fachwissen zu vier Teilsystemen,
das nur beim Arbeiten an genau diesem Teilsystem gebraucht wird. Nach dem Umzug sind
es ~41 KB. Jeder Subagent erbt diese Ersparnis mit.

## Regel beim Ergänzen

Die Trennlinie ist **Stolperdraht gegen Archäologie**:

- **In `CLAUDE.md` bleibt**, was jemand wissen muss, der das Teilsystem *nicht*
  kennt und trotzdem gerade dabei ist, es kaputtzumachen — Invarianten, Verbote,
  „nicht wieder aufweichen"-Sätze. Kurz, ohne Begründung, mit Verweis hierher.
- **Hierher gehört** die Begründung, die Fehlersuche, die Messung, der Wächtername,
  die Vorgeschichte — alles, was man liest, *nachdem* man weiß, dass es einen angeht.

Neue Erkenntnisse zu einem dieser vier Teilsysteme kommen also **hierher**, nicht in
`CLAUDE.md`. Wächst ein Abschnitt in `CLAUDE.md` erneut über etwa eine Bildschirmseite,
gehört auch er hierher.
| `sound.md` | `core/cards/sound_k1520/` + `core/primitives/ay38910.*` + `core/audio/`, `installSound`, `k1520_sound_*`/`k1520_audio_*`, `--sound`/`--wav`, Befehl `ay`, `app/sound.py` — SOUND-Karte K1520 (AY-3-8910 + CTC) und Tonausgabe (Entwurf 51, direkt hier angelegt; `CLAUDE.md` trägt nur den Kurzabsatz) |
