# Unit-Tests: isolierte Klassen, keine Diskette, kein Boot.
# Struktur spiegelt core/ — primitives/ bus/ cards/ peripherals/ util/.

set(_lbl "unit;fast")

# ── core/primitives/ ─────────────────────────────────────────────────────────
k1520_add_test(z80   SRC primitives/test_z80.cpp   LIBS k1520_z80 LABELS "${_lbl}")
# U8001/U8002 (S3): Testprogramme mit z8kasm (tools/z8000/, header-only)
k1520_add_test(z8000 SRC primitives/test_z8000.cpp LIBS k1520_z8000 LABELS "${_lbl}")
# UB8010/Z8010-MMU (P8000 AP P9a)
k1520_add_test(z8010 SRC primitives/test_z8010.cpp LIBS k1520_z8010 LABELS "${_lbl}")
# Z8/UB8840 (P8000 AP P19c, doc/p8000/z8_abdeckung.md): Befehle, Peripherie, Firmwareproben
k1520_add_test(z8    SRC primitives/test_z8.cpp primitives/test_z8_peripherie.cpp primitives/test_z8_firmware.cpp
                     LIBS k1520_z8 LABELS "${_lbl}"
                     DEFS "K1520_EPROM_DIR=\"${CMAKE_SOURCE_DIR}/doc/p8000/eproms\"")
k1520_add_test(pio   SRC primitives/test_pio.cpp   LIBS k1520_pio LABELS "${_lbl}")
k1520_add_test(ctc   SRC primitives/test_ctc.cpp   LIBS k1520_ctc LABELS "${_lbl}")
# AY-3-8910/8912 (Entwurf 51, S1)
k1520_add_test(ay38910 SRC primitives/test_ay38910.cpp LIBS k1520_ay38910 LABELS "${_lbl}")
# P8000 P5c/P5d: Handshake-/Pinpegel-Erweiterung PIO, Bruchtakt-Zaehleingang CTC
k1520_add_test(pio_handshake  SRC primitives/test_pio_handshake.cpp  LIBS k1520_pio LABELS "${_lbl}")
k1520_add_test(ctc_bruchtakt  SRC primitives/test_ctc_bruchtakt.cpp  LIBS k1520_ctc k1520_sio k1520_serial LABELS "${_lbl}")
k1520_add_test(ctc_sprung     SRC primitives/test_ctc_sprung.cpp     LIBS k1520_ctc k1520_sio k1520_serial LABELS "${_lbl}")
k1520_add_test(sio   SRC primitives/test_sio.cpp   LIBS k1520_sio LABELS "${_lbl}")
# 8279-Tastaturteil (PRG 710, doc/design/20_prg710.md AP-P2a)
k1520_add_test(i8279 SRC primitives/test_i8279.cpp LIBS k1520_i8279 LABELS "${_lbl}")
# 8275-CRT-Controller (PC 1715, doc/design/21_pc1715.md AP-1a)
k1520_add_test(i8275 SRC primitives/test_i8275.cpp LIBS k1520_i8275 LABELS "${_lbl}")
# U8272/µPD765-Floppy-Controller (PC 1715W, doc/design/21_pc1715.md AP-W2)
k1520_add_test(upd765 SRC primitives/test_upd765.cpp LIBS k1520_upd765 k1520_testsupport LABELS "${_lbl}")
# DMA 8257 und Floppy-Controller K5126 (Entwurf 55 K10)
k1520_add_test(i8257 SRC primitives/test_i8257.cpp LIBS k1520_i8257 LABELS "${_lbl}")
k1520_add_test(k5126 SRC cards/test_k5126.cpp LIBS k1520_k5126 k1520_testsupport LABELS "${_lbl}")
# Z80-DMA UA858 (PC 1715W, doc/design/21_pc1715.md AP-W2a)
# Winchester-Controller WD1010 je Kommando und Fehlerfall (Entwurf 55a, AP K12)
k1520_add_test(wd1010 SRC primitives/test_wd1010.cpp LIBS k1520_wd1010 LABELS "${_lbl};fach_k8915")
k1520_add_test(z80_dma SRC primitives/test_z80_dma.cpp LIBS k1520_z80dma LABELS "${_lbl}")
# Z80-DMA vollstaendig gegen das Datenblatt (P8000 AP P9c, doc/p8000/z80_dma.md)
k1520_add_test(z80_dma_voll SRC primitives/test_z80_dma_voll.cpp LIBS k1520_z80dma LABELS "${_lbl}")
# RETI/IUS-Verhalten ueber alle drei Bausteine hinweg (braucht daher den Bus).
k1520_add_test(reti  SRC primitives/test_reti.cpp
                     LIBS k1520_ctc k1520_pio k1520_sio k1520_bus LABELS "${_lbl}")

# ── core/bus/ ────────────────────────────────────────────────────────────────
k1520_add_test(bus   SRC bus/test_bus.cpp          LIBS k1520_bus LABELS "${_lbl}")
# Zyklusart /M1-/RD-/WR am Bus und /MEMDI an K7024/K7023 (Entwurf 55 K1)
k1520_add_test(zyklus SRC bus/test_zyklus.cpp LIBS k1520_z80 k1520_bus k1520_k2526 k1520_k7023 k1520_k7024 k1520_em
                      LABELS "${_lbl}")

# ── core/cards/ ──────────────────────────────────────────────────────────────
k1520_add_test(k2526 SRC cards/test_k2526.cpp
                     LIBS k1520_k2526 k1520_k3526 k1520_k5122 k1520_floppy LABELS "${_lbl}")
k1520_add_test(k3526 SRC cards/test_k3526.cpp      LIBS k1520_k3526 k1520_bus LABELS "${_lbl}")
k1520_add_test(k3525 SRC cards/test_k3525.cpp      LIBS k1520_k3525 k1520_bus LABELS "${_lbl}")
k1520_add_test(k3521 SRC cards/test_k3521.cpp      LIBS k1520_k3521 k1520_bus LABELS "${_lbl}")
k1520_add_test(aup SRC cards/test_aup.cpp          LIBS k1520_aup k1520_bus LABELS "${_lbl}")
k1520_add_test(k5122 SRC cards/test_k5122.cpp      LIBS k1520_k5122 LABELS "${_lbl}")
# K5122 im /WAIT-Betrieb (K8915, doc/design/16_k8915.md AP-E3a)
k1520_add_test(k5122_wait SRC cards/test_k5122_wait.cpp LIBS k1520_k5122 LABELS "${_lbl}")
# K5122 in der Konfiguration „1715“ (PC 1715, doc/design/21_pc1715.md AP-2)
k1520_add_test(k5122_pc1715 SRC cards/test_k5122_pc1715.cpp LIBS k1520_k5122 LABELS "${_lbl}")
k1520_add_test(k7024 SRC cards/test_k7024.cpp      LIBS k1520_k7024 k1520_bus LABELS "${_lbl}")
# K7023/K7023.01 (BAB1, fruehe A5120; doc/a5120_alt/k7023.md, AP A1)
k1520_add_test(k7023 SRC cards/test_k7023.cpp      LIBS k1520_k7023 k1520_bus LABELS "${_lbl}"
               DEFS "K7023_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K7023\"")
k1520_add_test(k8025 SRC cards/test_k8025.cpp      LIBS k1520_k8025 LABELS "${_lbl}")
# ZRE 045-8762 des K8915: Speicherbild je A8H-Wert (doc/design/16_k8915.md §4.2a)
k1520_add_test(zre8762 SRC cards/test_zre8762.cpp  LIBS k1520_zre8762 LABELS "${_lbl}")
# ZRE K2521 des PRG 710/710-1: Speicherfenster, CTC/PIO, Kaskade, 16-Bit-E/A (doc/design/20_prg710.md AP-P1a)
k1520_add_test(k2521 SRC cards/test_k2521.cpp      LIBS k1520_k2521 LABELS "${_lbl}")
# MC80.3x (Entwurf 31, AP M2): ZVE (ROM/RAM, Segmentregister 85H, 8CH-Senke, Schreibschutz)
# und SPE 2 (ROM 2000H, Leerbereich 00H, Segmentfenster, 1-KB-Sperren B0H-B3H)
k1520_add_test(mc80_zve SRC cards/test_mc80_zve.cpp LIBS k1520_mc80_karten LABELS "${_lbl}")
k1520_add_test(mc80_spe SRC cards/test_mc80_spe.cpp LIBS k1520_mc80_karten LABELS "${_lbl}")
# MC80.3x (AP M3): VIS 2a (Bildpunkte, IN-Register, Bildkommandos, Rollen) und ASP (SIO D0H,
# CTC D4H, PIO D8H, Kette SIO > CTC > PIO, Tastaturkanal)
k1520_add_test(mc80_vis2a SRC cards/test_mc80_vis2a.cpp LIBS k1520_mc80_karten LABELS "${_lbl}")
k1520_add_test(mc80_asp SRC cards/test_mc80_asp.cpp LIBS k1520_mc80_karten LABELS "${_lbl}")
# MC80.21/.22 (AP M11): Displaylogik DPL (Zeilenautomat, Bild aus den PIO-Ausgaengen, Matrix) und
# Magnetbandinterface MBI (EFH, Schreib-/Leseweg ueber das Schieberegister) samt E/A-Senke
k1520_add_test(mc80_dpl SRC cards/test_mc80_dpl.cpp LIBS k1520_mc80_2x_karten LABELS "${_lbl}")
k1520_add_test(mc80_mbi SRC cards/test_mc80_mbi.cpp LIBS k1520_mc80_2x_karten LABELS "${_lbl}")
# SD 1157 (Entwurf 49, WP1): Steuerung des Seriendruckers — Speicherkarte, ROM-MD5, E/A-Tore, Wagen-Platzhalter, Kette
k1520_add_test(sd1157_steuerung SRC cards/test_sd1157_steuerung.cpp LIBS k1520_printer_karten k1520_printer_roms
               LABELS "${_lbl};fach_drucker"
               DEFS "SD1157_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/SD1157\"")
# K6313 (Entwurf 49, WP8c): CCB — Speicherplan kurz, E/A eine Leitung tief, Tastenmatrix/DIL (Waehlcode x Zeile), Sensoren
k1520_add_test(k6313_ccb SRC cards/test_k6313_ccb.cpp LIBS k1520_printer_karten k1520_printer_roms
               LABELS "${_lbl};fach_drucker"
               DEFS "K6313_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6313\"")
# Drucker-ROM-Katalog (Entwurf 49 §12, WP9): data/drucker_roms.yaml (Metadaten + Intel-HEX), Leser, Schema, Pruefsummen, Negativtests
k1520_add_test(drucker_rom_katalog SRC cards/test_drucker_rom_katalog.cpp LIBS k1520_printer_roms
               LABELS "${_lbl};fach_drucker"
               DEFS "DRUCKER_ROMS_YAML=\"${CMAKE_SOURCE_DIR}/data/drucker_roms.yaml\"")
# K3528 der K8915 Gen 2: Speicherbild je A8H-Wert, /MEMDI (doc/design/24_k8915_varianten.md R3, AP-V4)
k1520_add_test(k3528 SRC cards/test_k3528.cpp      LIBS k1520_k3528 LABELS "${_lbl}")
# PFS K3820 (16 × 2708), von keiner Maschine benutzt (doc/design/24_k8915_varianten.md AP-V11)
k1520_add_test(k3820 SRC cards/test_k3820.cpp      LIBS k1520_k3820 LABELS "${_lbl}"
               DEFS "K3820_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K8915G2\"")
# EPROMmer der ATP 590068 mit virtuellem Sockel (doc/design/20_prg710.md AP-P7b)
k1520_add_test(eprommer590068 SRC cards/test_eprommer590068.cpp LIBS k1520_atp590068 k1520_testsupport LABELS "${_lbl}")
# Speicherverwaltung E8H–EBH + OPS des PRG 710 (doc/design/20_prg710.md §4b, AP-P1b)
k1520_add_test(prg710_speicher SRC cards/test_prg710_speicher.cpp LIBS k1520_prg710_speicher LABELS "${_lbl}")
# P8000 8-Bit-Karte: ADP-Speicher, RFF, EPROM-Spiegelung (doc/design/25_p8000.md §10.11 AP P5a)
k1520_add_test(p8000_speicher8 SRC cards/test_p8000_speicher8.cpp LIBS k1520_p8000_speicher8 LABELS "${_lbl}")
# P8000: erzeugte ROM-Header gegen die Binaerabzuege (AP P5b)
k1520_add_test(p8000_rom SRC cards/test_p8000_rom.cpp LIBS k1520_p8000_speicher8 LABELS "${_lbl}"
               DEFS "P8000_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/p8000/eproms\"")
# P8000 8-Bit-Rechnerkarte: Dekoder, Kette, Reset/NMI, MON8-Rig (doc/design/25_p8000.md §10.11 AP P5e)
k1520_add_test(p8000_karte8 SRC cards/test_p8000_karte8.cpp LIBS k1520_p8000_karte8 LABELS "${_lbl}")
# P8000 Floppy-Seite der 8-Bit-Karte: U8272 + UA858 + PIO2-Glue, READ DATA per DMA (AP P5f)
k1520_add_test(p8000_floppy8 SRC cards/test_p8000_floppy8.cpp LIBS k1520_p8000_floppy8 k1520_testsupport LABELS "${_lbl}")
# P8000 16-Bit-Karte: MMU-Steuerlogik (Auswahl, NBR, On-Board, SUP, TRPL/IF1L; AP P9b)
k1520_add_test(p8000_mmu_logik SRC cards/test_p8000_mmu_logik.cpp LIBS k1520_p8000_mmu_logik16 LABELS "${_lbl}")
# P8000 16-Bit-Teil: DRAM-Karten — Moduladressen, Grenzen, Byte/Wort, Paritaet (AP P10a)
k1520_add_test(p8000_dram16 SRC cards/test_p8000_dram16.cpp LIBS k1520_p8000_dram16 LABELS "${_lbl}")
# P8000 16-Bit-Rechnerkarte: Dekoder, Reset/SCR, RETI, Trap-Register, NMI, MON16-Rig (AP P10b/c)
k1520_add_test(p8000_karte16 SRC cards/test_p8000_karte16.cpp LIBS k1520_p8000_karte16 LABELS "${_lbl}")
# P8000 Echtzeituhr-Karte RTC-72421 + echter Treibercode (Entwurf 38, AP R1)
k1520_add_test(p8000_rtc SRC cards/test_p8000_rtc.cpp LIBS k1520_p8000_karte16 LABELS "${_lbl}")
# P8000 Echtzeituhr-Karte U130X (Original) + echter Treibercode u130.c / Kern timer.c (Entwurf 38, AP R2)
k1520_add_test(p8000_rtc_u130 SRC cards/test_p8000_rtc_u130.cpp LIBS k1520_p8000_karte16 LABELS "${_lbl}")
k1520_add_test(p8000_rtc_zeit SRC cards/test_p8000_rtc_zeit.cpp LIBS k1520_p8000_karte16 LABELS "${_lbl}")
# P8000 RAM-Ausbauten (P23b): 16-MB-Karte ueber die MMU, MAXSEG je Ausbau; die langen
# Hardwaretests (4 × 1 MB, 16 MB) nur in der langsamen Runde.
k1520_add_test(p8000_ram_konfig SRC cards/test_p8000_ram_konfig.cpp LIBS k1520_p8000_karte16 LABELS "${_lbl}")
k1520_add_test(p8000_ram_konfig_lang SRC cards/test_p8000_ram_konfig.cpp LIBS k1520_p8000_karte16
               LABELS "unit;slow;format_integration;fach_p8000" DEFS RAM_LANG=1 TIMEOUT 300)
# P8000 WDC: Original-Firmware mit Stub-Host gegen eine TempPlatte (Entwurf 25 AP P13c)
k1520_add_test(p8000_wdc SRC cards/test_p8000_wdc.cpp LIBS k1520_p8000_wdc LABELS "${_lbl}"
               DEFS "P8000_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/p8000/eproms\"")
# P24: Firmware-Fassung → Laufwerkstyp, gegen die Bytes der EPROM-Abzuege
k1520_add_test(p8000_wdc_rom_laufwerk SRC cards/test_p8000_wdc_rom_laufwerk.cpp LIBS k1520_p8000_wdc LABELS "${_lbl}"
               DEFS "P8000_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/p8000/eproms\"")
# ADA K6022 (Lochband, SIF1000) und ASS 590069 (Fernschreiber) des PRG 710 (AP-P8b/c)
k1520_add_test(k6022 SRC cards/test_k6022.cpp         LIBS k1520_k6022 LABELS "${_lbl}")
# K6022 an Dateien: Leser im Bandformat, Stanzer gebunden (doc/design/23_lochstreifen.md §5, AP-L2)
k1520_add_test(k6022_bindung SRC cards/test_k6022_bindung.cpp LIBS k1520_k6022 LABELS "${_lbl}")
# AKB K5020: Kassettenanschluss mit zwei PIOs und zwei Laufwerken (doc/design/29, AP K4)
k1520_add_test(k5020 SRC cards/test_k5020.cpp LIBS k1520_k5020 k1520_z80 LABELS "${_lbl}")
k1520_add_test(ass590069 SRC cards/test_ass590069.cpp LIBS k1520_ass590069 LABELS "${_lbl}")
# ATS K7028.30 des K8915: Spiegel, Rueckschleife, CTC-Kette (§3.2, AP-E2)
k1520_add_test(k7028 SRC cards/test_k7028.cpp      LIBS k1520_k7028 LABELS "${_lbl}")

# Erweiterungsmodul EM064/EM256 (A5120.16), 8-Bit-Seite — doc/design/17_a5120_16.md §3 S1
k1520_add_test(em    SRC cards/test_em.cpp         LIBS k1520_em k1520_k3526 k1520_z80 LABELS "${_lbl}")
k1520_add_test(em16  SRC cards/test_em16.cpp       LIBS k1520_em k1520_k3526 LABELS "${_lbl}")
# EM1024 mit Mapper (Seitenabbildung + Schutz) — doc/design/52_em1024_mapper.md
k1520_add_test(em_mapper SRC cards/test_em_mapper.cpp LIBS k1520_em k1520_k3526 LABELS "${_lbl}")
k1520_add_test(em_diag SRC cards/test_em_diag.cpp LIBS k1520_em k1520_k3526 LABELS "${_lbl}")

# Netzmodell der EM1024/MMU (Entwurf 53): Kern, Bausteine, erzeugte Platine, Gleichheit mit der Python-Simulation
if(K1520_EM_NETZ)
    k1520_add_test(em_netz_kern      SRC cards/test_em_netz_kern.cpp      LIBS k1520_em_netz LABELS "${_lbl}")
    k1520_add_test(em_netz_bausteine SRC cards/test_em_netz_bausteine.cpp LIBS k1520_em_netz LABELS "${_lbl}")
    k1520_add_test(em_netz_zeit      SRC cards/test_em_netz_zeit.cpp      LIBS k1520_em_netz LABELS "${_lbl}")
    k1520_add_test(em_netz_platine   SRC cards/test_em_netz_platine.cpp   LIBS k1520_em_netz LABELS "${_lbl}"
                   DEFS "EM_NETZ_REIZE=\"${CMAKE_SOURCE_DIR}/tests/fixtures/em_netz/reize.txt\"")
    # Schattenlauf: dieselben EM-Faelle mit dem Netzmodell daneben
    k1520_add_test(em_netz_schatten_em    SRC cards/test_em.cpp cards/em_netz_schattenlauf.cpp
                   LIBS k1520_em_netz_schatten k1520_k3526 k1520_z80 LABELS "${_lbl}")
    k1520_add_test(em_netz_schatten_em16  SRC cards/test_em16.cpp cards/em_netz_schattenlauf.cpp
                   LIBS k1520_em_netz_schatten k1520_k3526 LABELS "${_lbl}")
    k1520_add_test(em_netz_schatten_mapper SRC cards/test_em_mapper.cpp cards/em_netz_schattenlauf.cpp
                   LIBS k1520_em_netz_schatten k1520_k3526 LABELS "${_lbl}")
    # N4: ein Z8001-Programm fuellt beide Tabellen und laesst ein Normalprogramm ueber alle Seiten laufen
    k1520_add_test(em_netz_mapperprogramm SRC cards/test_em_netz_mapperprogramm.cpp
                   LIBS k1520_em_netz_schatten k1520_k3526 LABELS "${_lbl}" TIMEOUT 300)
    # N6: Adapter mit Buszeiten
    k1520_add_test(em_netz_zeitlauf SRC cards/test_em_netz_zeitlauf.cpp
                   LIBS k1520_em_netz_schatten k1520_k3526 LABELS "${_lbl}" TIMEOUT 300)
    # Bestueckung em256 (ohne Mapper, Draehte in U502/U504) mit Buszeiten
    k1520_add_test(em_netz_em256 SRC cards/test_em_netz_em256.cpp
                   LIBS k1520_em_netz_schatten k1520_k3526 LABELS "${_lbl}" TIMEOUT 600)
    # N5: GIDE und Uhr am Netzmodell
    k1520_add_test(em_netz_gide SRC cards/test_em_netz_gide.cpp
                   LIBS k1520_em_netz_schatten k1520_gide k1520_k3526 LABELS "${_lbl}")
    # N6: dieselben Schattenlaeufe mit Buszeiten (EM_NETZ_ZEIT).  Befunde der Platine prueft test_em_netz_zeitlauf.cpp
    # als genaue Mengen.  Alle Faelle hier muessen gruen sein.
    # mreq=1: Annahme, /MREQ faellt fruehestens 1 ns nach CLK (Adapter, FruehesMreqGibtFehlalarm)
    #   Programm | Zeitoption | gtest-Filter
    set(_zeitfaelle "gide|lang|*")
    # mhz=7 (7,3728) und mhz=8: U8001-Seite schneller, mit der Bestueckung dafuer (mutos8k em1024mmu/doc/takt8.md)
    list(APPEND _zeitfaelle "gide|lang,mhz=8|*")
    foreach(_z "lang" "kurz" "ecken,saat=1" "ecken,saat=7" "zufall,saat=1" "zufall,saat=5"
               "lang,mhz=7" "zufall,saat=5,mhz=7" "lang,mhz=8" "kurz,mhz=8" "ecken,saat=7,mhz=8" "zufall,saat=5,mhz=8")
        list(APPEND _zeitfaelle "schatten_em|${_z}|*" "schatten_em16|${_z}|*" "schatten_mapper|${_z}|*"
             # nur der erste Fall: beide zusammen dauern ueber eine Minute
             "mapperprogramm|${_z}|*TabellenSeitenSchutz")
    endforeach()
    foreach(_f IN LISTS _zeitfaelle)
        string(REPLACE "|" ";" _f "${_f}")
        list(GET _f 0 _prog)
        list(GET _f 1 _zeit)
        list(GET _f 2 _filter)
        set(_name "EmNetzZeit.${_prog}.${_zeit}")
        add_test(NAME "${_name}" COMMAND k1520_test_em_netz_${_prog} "--gtest_filter=${_filter}")
        set_tests_properties("${_name}" PROPERTIES ENVIRONMENT "EM_NETZ_ZEIT=${_zeit},mreq=1" LABELS "${_lbl}"
                             TIMEOUT 300)
    endforeach()
endif()

# RAM-Floppy RAF 128/512/2M mit echtem Z80 (doc/design/22_raf512.md AP-R1)
k1520_add_test(raf   SRC cards/test_raf.cpp        LIBS k1520_raf k1520_z80 LABELS "${_lbl}")

# NANOS-RAF 256K, 1-4 Karten, mit K3526/K7024 und echtem Z80 (Entwurf 55 K2)
k1520_add_test(nanos_raf SRC cards/test_nanos_raf.cpp
                         LIBS k1520_ramfloppy k1520_k3526 k1520_k7024 k1520_z80 LABELS "${_lbl}")

# OSS 062-8471 (CP/A-Umfang), mit K3526/K7024 und echtem Z80 (Entwurf 55 K3)
k1520_add_test(oss   SRC cards/test_oss.cpp
                     LIBS k1520_ramfloppy k1520_k3526 k1520_k7024 k1520_z80 LABELS "${_lbl}")

# MKD256 256/512 KB, mit K3526/K7024 und echtem Z80 (Entwurf 55 K4)
k1520_add_test(mkd256 SRC cards/test_mkd256.cpp
                      LIBS k1520_ramfloppy k1520_k3526 k1520_k7024 k1520_z80 LABELS "${_lbl}")

# Farb-BWS von Heiko Poppe (Entwurf 55 K7), mit K3526, MKD256 und OSS
k1520_add_test(bws_poppe SRC cards/test_bws_poppe.cpp
                         LIBS k1520_bws_poppe k1520_ramfloppy k1520_k3526 LABELS "${_lbl}"
                         DEFS "ZG_BELEG=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/BWS_Poppe/ZG6480.BIN\"")

# XT-Festplattenadapter WD1002/OMTI (Entwurf 55 K9)
k1520_add_test(xt_adapter SRC cards/test_xt_adapter.cpp LIBS k1520_xt_adapter LABELS "${_lbl}")

# Festplattencontroller 045-8767 des K8915 (Entwurf 55a, AP K12)
k1520_add_test(hdc8767 SRC cards/test_hdc8767.cpp LIBS k1520_hdc8767 LABELS "${_lbl};fach_k8915")

# GIDE-IDE-Karte mit echtem Z80 (Entwurf 50 AP G2)
k1520_add_test(gide  SRC cards/test_gide.cpp       LIBS k1520_gide k1520_z80 LABELS "${_lbl}")
k1520_add_test(gide_rtc SRC cards/test_gide_rtc.cpp LIBS k1520_gide k1520_z80 LABELS "${_lbl}")
# SOUND-Karte K1520: AY + CTC (Entwurf 51 AP S3)
k1520_add_test(sound_k1520 SRC cards/test_sound_k1520.cpp LIBS k1520_sound_k1520 LABELS "${_lbl}")
# GUN-USB (Z80-PIO + VDIP1) mit echtem Z80 (Entwurf 50 AP U2)
k1520_add_test(gun_usb SRC cards/test_gun_usb.cpp LIBS k1520_gun_usb k1520_z80 LABELS "${_lbl}")
# KCNet-Netzkarte (Z80-PIO + ATmega-Modell + W5100) mit echtem Z80 (Entwurf 50 AP N2, Protokoll 50a)
k1520_add_test(gun_net SRC cards/test_gun_net.cpp LIBS k1520_gun_net k1520_z80 LABELS "${_lbl}")

# ── core/peripherals/ ────────────────────────────────────────────────────────
# MC80.3x-Tastatur auf Zeichenebene (AP M3, doc/mc80/egos.md §3)
# Druckwerk (Entwurf 49, WP3): Blattmodell, Nadelkopf, Papierweg, geregelter Wagen, Zusammenspiel
foreach(_dw blattmodell blatt_raster nadelkopf papierweg geregelter_wagen nadeldruckwerk vorsteckbeleg)
    k1520_add_test(druckwerk_${_dw} SRC peripherals/druckwerk/test_${_dw}.cpp LIBS k1520_druckwerk
                   LABELS "${_lbl};fach_drucker")
endforeach()
k1520_add_test(mc80_tastatur SRC peripherals/test_mc80_tastatur.cpp LIBS k1520_mc80_karten LABELS "${_lbl}")
k1520_add_test(k7637          SRC peripherals/test_k7637.cpp
                              LIBS k1520_k7637 k1520_sio k1520_bus LABELS "${_lbl}")
# Parallele Tastatur K7636 an der K2526 (fruehe A5120, AP A3; doc/a5120_alt/k7636.md)
k1520_add_test(k7636          SRC peripherals/test_k7636.cpp
                              LIBS k1520_k7636 k1520_k2526 LABELS "${_lbl}"
                              DEFS "K7636_CSV=\"${CMAKE_SOURCE_DIR}/doc/a5120_alt/k7636_01_codes.csv\"")
# Tastatur K7609 des PRG 710: Host-Taste → 8279-Code (doc/prg710/k7609_codes.csv, AP-P2a)
k1520_add_test(k7609          SRC peripherals/test_k7609.cpp
                              LIBS k1520_k7609 LABELS "${_lbl}")
# Tastatur K7672 des K8915: Protokollmodell (§3.5, AP-E2)
k1520_add_test(k7672          SRC peripherals/test_k7672.cpp
                              LIBS k1520_k7672 LABELS "${_lbl}")
# Tastatur des PC 1715: U880 + S600, Matrix, Bitstrom → Byte (doc/design/21_pc1715.md AP-3a)
k1520_add_test(tastatur1715   SRC peripherals/test_tastatur1715.cpp
                              LIBS k1520_tastatur1715 LABELS "${_lbl}")

# P8000-Terminal: ADM31/VT100, Tastatur, Anschluss (doc/p8000/hw_terminal.md, Entwurf 25 P6)
k1520_add_test(p8000_terminal SRC peripherals/test_p8000_terminal.cpp
                              LIBS k1520_p8000_terminal LABELS "${_lbl}")
# Original-P8000-Terminal Typ 2 (Firmware P8T 5.0 auf dem Z8) + Tastatur K7673.09 (Entwurf 28, P20a/b)
k1520_add_test(p8000_terminal_hw SRC peripherals/test_p8000_terminal_hw.cpp
                              LIBS k1520_p8000_terminal_hw LABELS "${_lbl}")
k1520_add_test(p8000_terminal_diff SRC peripherals/test_p8000_terminal_diff.cpp
                              LIBS k1520_p8000_terminal_hw LABELS "${_lbl}")
k1520_add_test(tastatur_k7673 SRC peripherals/test_tastatur_k7673.cpp
                              LIBS k1520_p8000_terminal_hw LABELS "${_lbl}")

# P8000-Winchesterplatte: Geometrie, PAR, Spursynthese/-zerlegung, Mechanik (Entwurf 25 AP P13b)
k1520_add_test(platte         SRC peripherals/test_platte.cpp
                              LIBS k1520_winchester LABELS "${_lbl}")

# ATA-/IDE-Festplatte (Entwurf 50 AP G1)
k1520_add_test(ata_geraet     SRC peripherals/test_ata_geraet.cpp
                              LIBS k1520_ata LABELS "${_lbl}")

# VDIP1/VDAP-Firmware ueber Wirtsverzeichnis (Entwurf 50 AP U1)
k1520_add_test(vdip_geraet    SRC peripherals/test_vdip_geraet.cpp
                              LIBS k1520_vdip LABELS "${_lbl}")

# WIZnet W5100 gegen Loopback (Entwurf 50 AP N1)
k1520_add_test(w5100          SRC peripherals/test_w5100.cpp
                              LIBS k1520_w5100 LABELS "${_lbl}")

# Lochstreifen-Bandformate Roh / Intel HEX / ASCII-Art (doc/design/23_lochstreifen.md §4, AP-L2)
k1520_add_test(band_format    SRC peripherals/test_band_format.cpp
                              LIBS k1520_lochstreifen LABELS "${_lbl}")
# Kassettenband: Medium, .k52-Codec, Laufwerk (doc/design/29_kassette.md, AP K3)
k1520_add_test(kassette_medium      SRC peripherals/test_kassette_medium.cpp      LIBS k1520_kassette LABELS "${_lbl}")
k1520_add_test(k52_codec            SRC peripherals/test_k52_codec.cpp            LIBS k1520_kassette LABELS "${_lbl}")
k1520_add_test(kassetten_laufwerk   SRC peripherals/test_kassetten_laufwerk.cpp   LIBS k1520_kassette LABELS "${_lbl}")
k1520_add_test(programmdatei        SRC peripherals/test_programmdatei.cpp        LIBS k1520_kassette LABELS "${_lbl}")
k1520_add_test(track_codec    SRC peripherals/test_track_codec.cpp    LIBS k1520_floppy2 LABELS "${_lbl}")
k1520_add_test(bit_codec      SRC peripherals/test_bit_codec.cpp      LIBS k1520_floppy2 LABELS "${_lbl}")
# Zeichenbare Sicht auf eine Spur (Diskeditor, §19)
k1520_add_test(track_view     SRC peripherals/test_track_view.cpp     LIBS k1520_floppy2 LABELS "${_lbl}")
k1520_add_test(drive_profile  SRC peripherals/test_drive_profile.cpp  LIBS k1520_floppy2 LABELS "${_lbl}")
# Medium-Umbau (origin/main 7c7f312): DiskMedium + Container-Codecs .img/.hfe/.dmk
k1520_add_test(disk_medium    SRC peripherals/test_disk_medium.cpp    LIBS k1520_floppy2 LABELS "${_lbl}")
k1520_add_test(img_codec      SRC peripherals/test_img_codec.cpp      LIBS k1520_floppy2 LABELS "${_lbl}")
k1520_add_test(hfe_codec      SRC peripherals/test_hfe_codec.cpp      LIBS k1520_floppy2 LABELS "${_lbl}")
k1520_add_test(dmk_codec      SRC peripherals/test_dmk_codec.cpp      LIBS k1520_floppy2 LABELS "${_lbl}")
k1520_add_test(disk_image     SRC peripherals/test_disk_image.cpp     LIBS k1520_floppy2 LABELS "${_lbl}")
# CopyQM (.cqm, Lesen und Schreiben).  Echtdaten-Gegenprobe nur mit K1520_CQM_DIR (sonst uebersprungen).
k1520_add_test(cqm_codec      SRC peripherals/test_cqm_codec.cpp      LIBS k1520_floppy2 LABELS "${_lbl}")
# Zwischenschicht der Sektor-Container .td0/.imd (Entwurf 38, AP A0)
k1520_add_test(sector_track_io SRC peripherals/test_sector_track_io.cpp LIBS k1520_floppy2 LABELS "${_lbl}")
# ImageDisk (.imd, Lesen und Schreiben; Entwurf 38 AP I1)
k1520_add_test(imd_codec      SRC peripherals/test_imd_codec.cpp      LIBS k1520_floppy2 LABELS "${_lbl}")
# TeleDisk (.td0, Lesen; Entwurf 38 AP T1).  Echtdaten-Gegenprobe nur mit K1520_TD0_DIR (sonst uebersprungen).
k1520_add_test(td0_codec      SRC peripherals/test_td0_codec.cpp      LIBS k1520_floppy2 LABELS "${_lbl}")
# Physische Diskette am Greaseweazle: Spurzustaende + Auftragswarteschlange (§14).
# Braucht KEINE Hardware — ein Ersatz-Arbeitsfaden bedient die Auftraege aus dem RAM.
k1520_add_test(track_sync     SRC peripherals/test_track_sync.cpp     LIBS k1520_floppy2 LABELS "${_lbl}")
k1520_add_test(floppy_drive2  SRC peripherals/test_floppy_drive2.cpp  LIBS k1520_floppy2 LABELS "${_lbl}")
# Prueft den AUSGELIEFERTEN Katalog data/formats.yaml — Pfad muss der Test kennen.
k1520_add_test(format_catalog SRC peripherals/test_format_catalog.cpp LIBS k1520_floppy2 LABELS "${_lbl}"
                              DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")

# ── core/util/ ───────────────────────────────────────────────────────────────
k1520_add_test(yaml_lite SRC util/test_yaml_lite.cpp LIBS k1520_util LABELS "${_lbl}")
# Gepackte Abbilder: gzip-Huelle um miniz (core/util/gzip_datei.h, third_party/miniz)
k1520_add_test(gzip_datei SRC util/test_gzip_datei.cpp LIBS k1520_gzip LABELS "${_lbl}")
# Serielle Schnittstellen nach aussen, Netzschicht (Entwurf 19 §11) — nur Loopback, nie feste Ports.
k1520_add_test(serial_adresse SRC util/test_serial_adresse.cpp LIBS k1520_serial_net LABELS "${_lbl}")
k1520_add_test(serial_netz    SRC util/test_serial_netz.cpp    LIBS k1520_serial_net LABELS "${_lbl}")

# ── core/serial/ (serielle Schnittstellen nach aussen, Entwurf 19) ───────────
k1520_add_test(telnet_codec  SRC util/test_telnet_codec.cpp  LIBS k1520_serial_codec LABELS "${_lbl}")
k1520_add_test(rfc2217_codec SRC util/test_rfc2217_codec.cpp LIBS k1520_serial_codec LABELS "${_lbl}")
# AP-S4: Wandler (Attrappe statt Socket) und SerialHub ueber Loopback-TCP — nie feste Ports.
k1520_add_test(serial_wandler SRC util/test_serial_wandler.cpp LIBS k1520_serial k1520_sio LABELS "${_lbl}")
k1520_add_test(serial_hub     SRC util/test_serial_hub.cpp     LIBS k1520_serial LABELS "${_lbl}")

# ── core/filesystem/ (k1520DiskTool) ─────────────────────────────────────────
# Prueft gegen die AUSGELIEFERTE data/formats.yaml und die committeten Disketten.
k1520_add_test(sector_space SRC filesystem/test_sector_space.cpp
                            LIBS k1520_fs LABELS "${_lbl}")
k1520_add_test(fs_catalog    SRC filesystem/test_fs_catalog.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# Aliase in Format-/Profilkatalog (Entwurf 47, Waechter W3) + eingefrorene Altnamenliste
k1520_add_test(katalog_alias SRC filesystem/test_katalog_alias.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# Anzeigefelder title/capacity/machines (Entwurf 47, Waechter W5) + Vollstaendigkeit des ausgelieferten Katalogs
k1520_add_test(katalog_anzeige SRC filesystem/test_katalog_anzeige.cpp
                               LIBS k1520_fs LABELS "${_lbl}"
                               DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# Namensschema der Formate (Entwurf 47, Waechter W1/W2)
k1520_add_test(format_schema SRC filesystem/test_format_schema.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# Namensschema der Dateisystemprofile (Entwurf 47, Waechter W4)
k1520_add_test(fs_katalog_schema SRC filesystem/test_fs_katalog_schema.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(geometry_probe SRC filesystem/test_geometry_probe.cpp
                              LIBS k1520_fs LABELS "${_lbl}"
                              DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(cpm_fs        SRC filesystem/test_cpm_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(doppelschritt SRC filesystem/test_doppelschritt.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(cpa_dpb       SRC filesystem/test_cpa_dpb.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(udos_fs       SRC filesystem/test_udos_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(udos1715_fs   SRC filesystem/test_udos1715_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# SIOS 1526 (A5120/A5130/K8924), lesend - doc/sios_diskettenformat.md
k1520_add_test(sios_fs       SRC filesystem/test_sios_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# BS600 (PRG 710/710-1) - doc/bs600_diskettenformat.md
k1520_add_test(bs600_fs      SRC filesystem/test_bs600_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(bs600_check   SRC filesystem/test_bs600_check.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# MS-DOS FAT12 (PC, A7150/DCP) - doc/design/44_fat12.md
k1520_add_test(fat_fs        SRC filesystem/test_fat_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(scp1700_fs    SRC filesystem/test_scp1700_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# WEGA (UNIX System III des P8000) — doc/design/27_wega_dateisystem.md
k1520_add_test(wega_fs       SRC filesystem/test_wega_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(mutos_fs      SRC filesystem/test_mutos_fs.cpp
                             LIBS k1520_fs k1520_testsupport LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(wega_platte   SRC filesystem/test_wega_platte.cpp
                             LIBS k1520_fs LABELS "${_lbl}")
k1520_add_test(platten_volume SRC filesystem/test_platten_volume.cpp
                             LIBS k1520_fs LABELS "${_lbl}")
# GIDE-Platten (Poppe/Kingstener) im DiskTool - doc/merkposten/disktool.md (GIDE-Platten)
k1520_add_test(gide_platte    SRC filesystem/test_gide_platte.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures")
# Tar-Disketten (rohe tar-Stroeme ohne Dateisystem, nur lesbar) — Echtdaten mit K1520_CQM_DIR
k1520_add_test(tar_fs        SRC filesystem/test_tar_fs.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# tar-Disketten schreiben (Entwurf 37 T1): TarArchiv + schreibbares TarFileSystem, Gegenprobe System-tar
k1520_add_test(tar_write     SRC filesystem/test_tar_write.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# tar-Satz bearbeiten (Entwurf 37 T2): Verteilen auf N Abbilder, Nummern, Ueberlauf, System-tar-Gegenprobe
k1520_add_test(tar_satz      SRC filesystem/test_tar_satz.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# tar neu anlegen mit Format, .tar als Datei vs. Container (Entwurf 37 T3)
k1520_add_test(tar_neu       SRC filesystem/test_tar_neu.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# tar im MUTOS-8000-Layout (Rohgeraet /dev/rrkN, Entwurf 39): Lesen echter MUTOS-Disketten, Schreiben, Gegenprobe
k1520_add_test(tar_mutos     SRC filesystem/test_tar_mutos.cpp
                             LIBS k1520_fs k1520_testsupport LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
k1520_add_test(disk_volume   SRC filesystem/test_disk_volume.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# OS/M des P8000 (doc/design/34_osm.md): Profile osm_ds80_16x256_boot/osm_ds80_5x1024_boot, Urlader, osm.fdconf —
# Echtdaten-Gegenprobe ueber die ganze pofo-Sammlung nur mit K1520_CQM_DIR.
k1520_add_test(osm           SRC filesystem/test_osm.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# Dateisystempruefung (doc/design/15_dateisystempruefung.md) — Etappe 1: CP/M.
k1520_add_test(fs_check      SRC filesystem/test_fs_check.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# Wiederherstellung geloeschter Dateien (§13) — Etappe 5: CP/M.
k1520_add_test(fs_recover    SRC filesystem/test_fs_recover.cpp
                             LIBS k1520_fs LABELS "${_lbl}"
                             DEFS K1520_FORMATS_DEFAULT="${K1520_FORMATS_DEFAULT}")
# ZRE des PC 1715: ROM-Overlay, Portdekodierung, BWS-Register 34H, 8275-DMA + Rastern (doc/design/21_pc1715.md AP-1b)
k1520_add_test(pc1715_zre SRC cards/test_pc1715_zre.cpp LIBS k1520_pc1715_zre LABELS "${_lbl}")
# Speicher des PC 1715W: BR 24H, 74S287, Bank 0, Bildquelle (doc/design/21_pc1715.md AP-W1)
k1520_add_test(pc1715w_speicher SRC cards/test_pc1715w_speicher.cpp LIBS k1520_pc1715w_speicher LABELS "${_lbl}")

# ── kermit/ (doc/design/36_kermit.md, AP K2) ────────────────────────────────
# Protokollbibliothek k1520kermit_core: Paketschicht, Freigabe/ls, Sitzung
# Client<->Server ueber SpeicherLeitungPaar (virtuelle Uhr, kein Echtzeitwarten).
k1520_add_test(kermit_paket   SRC kermit/test_kermit_paket.cpp   LIBS k1520kermit_core LABELS "${_lbl}")
k1520_add_test(kermit_dateien SRC kermit/test_kermit_dateien.cpp LIBS k1520kermit_core LABELS "${_lbl}")
k1520_add_test(kermit_sitzung SRC kermit/test_kermit_sitzung.cpp LIBS k1520kermit_core LABELS "${_lbl}")
k1520_add_test(kermit_tempo   SRC kermit/test_kermit_tempo.cpp   LIBS k1520kermit_core LABELS "${_lbl}")
k1520_add_test(kermit_serverlogin SRC kermit/test_kermit_serverlogin.cpp LIBS k1520kermit_core LABELS "${_lbl}")

# Zeitgrenzen der add_test()-Faelle × K1520_TEST_ZEIT_FAKTOR (tests/cmake/K1520AddTest.cmake)
k1520_test_zeiten_skalieren()

# ── core/audio/ (Entwurf 51, S2: Tonstrecke) ─────────────────────────────────
# Setzen nie ein Audiogeraet voraus (CI hat keins): Backend "stumm" bzw. falscher Bibliotheksname.
k1520_add_test(audio SRC audio/test_audio.cpp LIBS k1520_audio LABELS "${_lbl}")
