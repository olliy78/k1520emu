# Integrationstests: die ganze Maschine (A5120Machine), echter Kaltboot von
# einer Fixture-Diskette.  Laufzeit je Fall 0,2–2 s — bleiben deshalb in der
# schnellen Runde.  LOG_LEVEL=2 (WARN) haelt den Millionen-Takte-Lauf lesbar.

set(_lbl "integration;fast")
set(_libs k1520_a5120 k1520_floppy k1520_logger k1520_testsupport)

k1520_add_test(boot_integration SRC test_boot_integration.cpp LIBS ${_libs}
                                LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 60)
k1520_add_test(machine_snapshot SRC test_machine_snapshot.cpp LIBS ${_libs} LABELS "${_lbl}")
k1520_add_test(a5120_disk_api   SRC test_a5120_disk_api.cpp   LIBS ${_libs} LABELS "${_lbl}")

# Physische Diskette (Greaseweazle): Kaltstart von einer SPURWEISE gelesenen Quelle.
# Braucht KEINE Hardware — ein Ersatz-Arbeitsfaden bedient die Auftraege aus einer
# .hfe-Fixture (doc/design/14_physische_diskette.md §14).
k1520_add_test(physical_boot    SRC test_physical_boot.cpp    LIBS ${_libs}
                                LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# k1520DiskTool ↔ echtes CP/A: geschrieben wird mit CpmFileSystem, gelesen vom
# laufenden Betriebssystem (doc/design/13_k1520disktool.md §15).
k1520_add_test(disktool_cpm_roundtrip SRC test_disktool_cpm_roundtrip.cpp
                                      LIBS ${_libs} k1520_fs
                                      LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# Dieselbe Kreuzprobe auf FRISCH ANGELEGTEN Disketten: 192 Verzeichnisplaetze (cpa_ds80_5x1024_daten,
# vom Werkzeug SELBST ausgerechnet) und die Doppelschritt-Abbildung (`step: 2`).
k1520_add_test(disktool_neue_disketten SRC test_disktool_neue_disketten.cpp
                                       LIBS ${_libs} k1520_fs
                                       LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# Bootfaehige Diskette: Systemspuren herausholen, neue Diskette damit anlegen,
# Systemdateien einfuegen — und davon kalt starten.
k1520_add_test(disktool_bootdiskette SRC test_disktool_bootdiskette.cpp
                                     LIBS ${_libs} k1520_fs
                                     LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# K8915 Etappe 1+2 (doc/design/16_k8915.md §8a AP-E1/AP-E2): ZRE 045-8762, ATS
# K7028.30 + K7672, K7024 — Selbsttest bis zur Coldstart-Meldung.  Keine Diskette
# (die K5122 ist bestueckt, die Laufwerke bleiben leer ⇒ „Drive A: not ready“).
k1520_add_test(k8915_boot SRC test_k8915_boot.cpp
                          LIBS k1520_k8915 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# K8915Machine ohne Boot (AP-T1a): DFÜ/Drucker-Kanal, Fehlerwege von `Laufwerke`,
# Durchreichungen, Konsolenmodus.  Kein CPU-Lauf, < 1 s.
# K8915 Generation 2 (doc/design/24_k8915_varianten.md AP-V6a): K2521 + K3528 statt der
# ZRE 045-8762 — Selbsttest (ROM-Fehler C des Abzugs, geflickte Summe im Test), Kaltstart-
# meldung, V3-Systemdiskette 901 bis zum Prompt.
k1520_add_test(k8915g2_boot SRC test_k8915g2_boot.cpp
                          LIBS k1520_k8915 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

k1520_add_test(k8915_maschine SRC test_k8915_maschine.cpp
                          LIBS k1520_k8915 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# K8915 Etappe 3 (doc/design/16_k8915.md §8a AP-E3): SCPX 8915 von der eigenen Diskette
# bis zum Prompt, dann dir/save/era/Warmstart/RAM-Disk.  Je Fall ≈ 2–3 s.
k1520_add_test(k8915_scpx SRC test_k8915_scpx.cpp
                          LIBS k1520_k8915 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# K8915 mit Festplatte (Entwurf 55a, AP K12): BIOS 8.3 und INTE12 von der ausgelieferten Diskette.
k1520_add_test(k8915_hdc SRC test_k8915_hdc.cpp
                         LIBS k1520_k8915 k1520_fs k1520_logger k1520_testsupport
                         LABELS "${_lbl};fach_k8915" TIMEOUT 300
                         DEFS LOG_LEVEL=2 K8915_HD_DISKETTE="${CMAKE_SOURCE_DIR}/disks/k8915_scpx8915/k8915_scpx8915_83_hd_system.hfe")

# K8915 Etappe 4 (doc/design/16_k8915.md §8a AP-E4k): Kaltstart von einer SPURWEISE
# gelesenen Diskette (Ersatzsitzung ohne Greaseweazle) — keine Maschinenzeit waehrend des
# Nachladens, Schreiben mit Zuruecklesen, Laufwerks- und Sitzungsschloss.
k1520_add_test(k8915_physical SRC test_k8915_physical.cpp
                          LIBS k1520_k8915 k1520_floppy k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# Serielle Schnittstellen (Entwurf 19 §11, AP-S8): zwei A5120 im selben Prozess ueber
# echtes Loopback-TCP, 1× gegen 10× Takt, Telnet+XON/XOFF und RFC 2217+RTS/CTS.
# Standardregression 4 KiB je Fall (~2 s); die volle Fassung mit 64 KiB laeuft mit den
# langsamen Faellen (`tools/dev.sh test-format`).
k1520_add_test(serielle_kopplung SRC test_serielle_kopplung.cpp
                                 LIBS k1520_a5120 k1520_logger
                                 LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)
k1520_add_test(serielle_kopplung_voll SRC test_serielle_kopplung.cpp
                                 LIBS k1520_a5120 k1520_logger
                                 LABELS "integration;slow;format_integration;fach_serial"
                                 DEFS LOG_LEVEL=2 KOPPLUNG_VOLL=1 TIMEOUT 600)

# A5120.16, Abnahme S1: Original-BIOS (em256 equ 1) erkennt das EM256, RAM-Floppy M:
# (doc/design/17_a5120_16.md §3 S1).
k1520_add_test(em256_ramfloppy SRC test_em256_ramfloppy.cpp LIBS ${_libs} k1520_fs
                               LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# A5120.16, G1: Pruefprogramm em256adr.com (CPA-Workbench) gegen das EM256 — Portbasis,
# Attributspeicher, Lesart der Leseadresse (doc/design/17_a5120_16.md §3 G1).
k1520_add_test(em256_adr SRC test_em256_adr.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl}" TIMEOUT 180
                         DEFS LOG_LEVEL=2
                              "EM256ADR_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em256adr.com\"")


# A5120.16, S4: U880 + U8001 auf gemeinsamer Maschinenzeit, Save-State v6 (ohne CP/A).
k1520_add_test(em16_maschine SRC test_em16_maschine.cpp LIBS ${_libs} k1520_z8000
                             LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 60)

# A5120.16, Abnahme S4: Pruefprogramm em16abl.com (CPA-Workbench, U8001-Teil mit z8kasm)
# unter CP/A — alle in §7 belegten Ablaeufe des 16-Bit-Mode Ende-zu-Ende; dazu em256ful.com
# v2.0 (G2b, nach §7 repariert), Gruppen A–E.
k1520_add_test(em16_abl SRC test_em16_abl.cpp LIBS ${_libs} k1520_fs
                        LABELS "${_lbl}" TIMEOUT 180
                        DEFS LOG_LEVEL=2
                             "EM16ABL_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em16abl.com\""
                             "EM256FUL_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em256ful.com\"")

# Netzmodell Entwurf 53 N4: dieselben Pruefprogramme mit dem Netzmodell der Platine im Schatten.
if(K1520_EM_NETZ)
    set(_lbl_netz "integration;slow;format_integration;fach_a5120")   # Minuten je Fall: tools/dev.sh test-format
    k1520_add_test(em_netz_schatten_adr SRC test_em256_adr.cpp ../unit/cards/em_netz_schattenlauf.cpp
                             LIBS ${_libs} k1520_fs k1520_em_netz_schatten LABELS "${_lbl_netz}" TIMEOUT 3600
                             DEFS LOG_LEVEL=2
                                  "EM256ADR_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em256adr.com\"")
    k1520_add_test(em_netz_schatten_abl SRC test_em16_abl.cpp ../unit/cards/em_netz_schattenlauf.cpp
                             LIBS ${_libs} k1520_fs k1520_em_netz_schatten LABELS "${_lbl_netz}" TIMEOUT 3600
                             DEFS LOG_LEVEL=2
                                  "EM16ABL_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em16abl.com\""
                                  "EM256FUL_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em256ful.com\"")
    # dieselben gegen die Bestueckung em256 (ohne Mapper, Segment 4..15 spiegelt: voller Vergleich), ohne und mit Zeiten
    foreach(_p adr abl)
        foreach(_z "ohne|bestueckung=em256" "zeit|bestueckung=em256,zufall,saat=3,fenster=2000/60000,neu=500")
            string(REPLACE "|" ";" _z "${_z}")
            list(GET _z 0 _n)
            list(GET _z 1 _e)
            add_test(NAME "em_netz_schatten_${_p}_em256_${_n}" COMMAND k1520_test_em_netz_schatten_${_p})
            set_tests_properties("em_netz_schatten_${_p}_em256_${_n}" PROPERTIES ENVIRONMENT "EM_NETZ_ZEIT=${_e}"
                                 LABELS "${_lbl_netz}" TIMEOUT 3600)
        endforeach()
    endforeach()
    # im Ausbau der Platine (1 MB, Mapper) reicht der Vergleich bis zum Ende; dauert bis 45 min (gemessen unter Last)
    k1520_add_test(em_netz_schatten_abl1024 SRC test_em16_abl.cpp ../unit/cards/em_netz_schattenlauf.cpp
                             LIBS ${_libs} k1520_fs k1520_em_netz_schatten LABELS "${_lbl_netz}" TIMEOUT 3600
                             DEFS LOG_LEVEL=2 EM_WIE_PLATINE=1
                                  "EM16ABL_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em16abl.com\""
                                  "EM256FUL_COM=\"${CMAKE_SOURCE_DIR}/tests/fixtures/cpm/em256ful.com\"")
endif()

# Erste Eingabe nach der Reset-Taste (Befund S1): Schattenram-Falle beim Warten auf
# den Prompt, Helfer k1520test::wipeVram().
k1520_add_test(kbd_nach_reset SRC test_kbd_nach_reset.cpp LIBS ${_libs}
                              LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# Sicherheitsstecker (Sicherheitsstecker) der K7637 (AP S3b): Maschine + CP/A bootet mit Element.
k1520_add_test(sicherheitsstecker SRC test_sicherheitsstecker.cpp LIBS ${_libs}
                               LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# PRG 710 / 710-1 (doc/design/20_prg710.md AP-P1c): beide Varianten bauen, Netz-Ein + Takte,
# Verdrahtung der Speicherverwaltung, Marken-FF-Polaritaet.  Kein Diskettenlauf.
k1520_add_test(prg710_maschine SRC test_prg710_maschine.cpp
                          LIBS k1520_prg710 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# PRG 710 / 710-1 Etappe 1 (AP-P1d): echte Boot-ROMs bis zur Tastaturabfrage, Starttaste
# ohne Diskette (DISKERROR C2) und ohne Laufwerke (LW0/LW1 DEF), Registerfolge der
# Speicherverwaltung, Marken-FF-Ruhepegel je Variante, Bootsektor von der UDOS-Diskette.
k1520_add_test(prg710_boot SRC test_prg710_boot.cpp
                          LIBS k1520_prg710 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# PRG 710-1 (Entwurf 48, AP-B1): ATP-Zusatz (SIO C0H-C3H mit Schleife, CTC-Takt, Anzeige F4H/F5H)
# und der BS620-Selbsttest (Fixture tests/fixtures/bs600/bs620_prg710-1.hfe).
k1520_add_test(prg710_atp SRC test_prg710_atp.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# BS600/BS620 am PRG 710 und 710-1 (AP-B2d): je Geraet zwei Disketten (low/high) gegen beide Leser-Modelle.
k1520_add_test(prg710_bs6xx SRC test_prg710_bs6xx.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 900)

# BS610-Rekonstruktion (AP-B8): BS620 mit dem K7609-Tastaturteil von BS600 V02 am PRG 710 (Eigenbau-Diskette).
k1520_add_test(prg710_bs610_rek SRC test_prg710_bs610_rek.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 900)

# PRG 710 / 710-1 Etappe 3 (AP-P3): UDOS 4.3 bis zum Prompt.
k1520_add_test(prg710_udos SRC test_prg710_udos.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# PRG 710 / 710-1 Etappe 4 (AP-P4): K8025-Kanaele ueber den SerialHub nach aussen,
# Namen nach Geraetebeschriftung; UDOS `SET PRI TO V24` in eine Datei.
k1520_add_test(prg710_seriell SRC test_prg710_seriell.cpp
                          LIBS k1520_prg710 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# PRG 710 / 710-1 Etappe 5 (AP-P5e): SCPX 1526 V1.7 am 710-1 bis `A>`, `DIR`/`STAT`/`PIP`
# nach B:, SCPX-Bootdiskette fuer den PRG 710.
k1520_add_test(prg710_scpx SRC test_prg710_scpx.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# PRG 710 / 710-1 (AP-P7b): EPROMmer — `PROG` (UDOS) kopiert ein eingelegtes Abbild
# bytegleich in einen leeren virtuellen Sockel (U2716 und U555), falscher Typ brennt nicht.
k1520_add_test(prg710_eprom SRC test_prg710_eprom.cpp
                          LIBS k1520_prg710 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# PRG 710 / 710-1 (AP-P5f): FORMAT unter UDOS und SCPX auf einer Leerdiskette.
k1520_add_test(prg710_format SRC test_prg710_format.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# DiskTool (AP-P6): bootfaehige PRG-Disketten (UDOS, SCPX aus Modulen) — gebaut mit dem
# Werkzeug, gebootet am PRG beider Varianten; Fassung des Bootabbilds erkannt/abgewiesen.
# AP-P5h: dieselbe Datei prueft auch die ins Paket gelegten Systemdisketten aus disks/.
k1520_add_test(disktool_prg710 SRC test_disktool_prg710.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2
                          "PRG710_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\"" TIMEOUT 150)

# PRG 710 / 710-1 (AP-P8b): ADA K6022 — Lochband stanzen und lesen unter UDOS
# (`TWRITE.1215`/`TREAD.1210` mit dem Treiber `PTAPE.6022`).
k1520_add_test(prg710_lochband SRC test_prg710_lochband.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# PRG 710-1 (AP-P8c): ASS 590069 — SCPX mit dem Fernschreiber-BIOS B17272FS druckt ueber
# den Anschluss „Fernschreiber“ in eine Datei (Systemdiskette aus den Modulen).
k1520_add_test(prg710_fernschreiber SRC test_prg710_fernschreiber.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)

# MC80.3x (Entwurf 31, AP M2): EGOS laeuft nach dem Einschalten durch RESET und die RESET-Kette
# bis zur Kommandoschleife, 5 Mio. Takte ohne Absturz (Bild/Tastatur: mc80_boot).
k1520_add_test(mc80_maschine SRC test_mc80_machine.cpp
                          LIBS k1520_mc80 k1520_logger
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# MC80.3x (AP M3): EGOS meldet sich auf der VIS 2a (Text per Mustervergleich gegen den
# EGOS-Zeichengenerator), INIT und CATA ueber die Tastatur an SIO A der ASP.
k1520_add_test(mc80_boot SRC test_mc80_boot.cpp
                          LIBS k1520_mc80 k1520_logger
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# MC80.31E (AP M4): EPROM-Segmente 10H/20H, Programme aus dem EPROM ueber die EGOS-Kette.
k1520_add_test(mc80_segmente SRC test_mc80_segmente.cpp
                          LIBS k1520_mc80 k1520_logger
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# SD 1157 (Entwurf 49, WP1): das Original-ROM laeuft an — Stapel 2C28H, CTC, Vektortabelle 2CE0H, Wagenfahrt
# bis zum linken Rand, Anfangs-PV, Online-Lampe, DC1, Leerlaufschleife; Maschinenkennung 7, K6316 abgewiesen.
k1520_add_test(sd1157_rom SRC test_sd1157_rom.cpp
                          LIBS k1520_printer k1520_logger
                          LABELS "${_lbl};fach_drucker" DEFS LOG_LEVEL=2)

# MC80.21/.22 (AP M11, doc/mc80/hardware_2x.md): BSYS meldet sich ueber die DPL, Tasten ueber die
# Matrix, Programm ueber die MBI auf die Kassette und zurueck.
k1520_add_test(mc80_2x SRC test_mc80_2x.cpp
                          LIBS k1520_mc80 k1520_logger
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# PC 1715 (doc/design/21_pc1715.md AP-1b): Maschine bauen, echter Urlader S502 (kopiert sich,
# blendet das ROM aus), Bildwechsel.  Ohne Floppy; das Verhalten danach ist AP-1c.
k1520_add_test(pc1715_maschine SRC test_pc1715_machine.cpp
                          LIBS k1520_pc1715 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# PC 1715 Etappe 2 (doc/design/21_pc1715.md AP-2): K5122 „1715" im /WAIT-Betrieb, S502 laedt
# Spur 0 Sektor 1, Betriebssysteme bis zum Prompt (ohne Tastatur).
k1520_add_test(pc1715_boot SRC test_pc1715_boot.cpp
                          LIBS k1520_pc1715 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# PC 1715 Etappe 3 (doc/design/21_pc1715.md AP-3): Tastatur1715 an SIO0-A, DIR/STAT/PIP unter
# SCP 1715, DIR unter CP/A 1715, ein Kommando unter UDOS 1715.
k1520_add_test(pc1715_tastatur SRC test_pc1715_tastatur.cpp
                          LIBS k1520_pc1715 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# PC 1715 Etappe 4 (AP-4a): Drucker X4 / V.24 X5 am SerialHub, Leitung 107, Drucken unter CP/A,
# V.24-Boot des Urladers S502 ueber Telnet.
k1520_add_test(pc1715_seriell SRC test_pc1715_seriell.cpp
                          LIBS k1520_pc1715 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# DiskTool (AP-D): CP/A-1715-Disketten ohne Systemspuren (Bootkopf im Verzeichnis), bootfaehige
# 1715-/SCP-3.0-Disketten aus Systemspuren, alle pc1715*-Abzuege gegen doc/pc1715/disketten.md.
k1520_add_test(disktool_pc1715 SRC test_disktool_pc1715.cpp
                          LIBS k1520_pc1715 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# DiskTool: MicroDOS 1526 / 1715 (Rostocker CP/M-Anpassung, Lader im Verzeichnis, MicroDOS.SYS an festem Ort).
k1520_add_test(disktool_microdos SRC test_disktool_microdos.cpp
                          LIBS k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# PC 1715W Etappe 6+7 (AP-W3): S550 → SCP-3.0-Lader → SCP3.SYS → A>, Zeichensatz aus dem
# ZG-RAM, DIR ueber die Tastatur, INIT.COM formatiert B:.
k1520_add_test(pc1715w_boot SRC test_pc1715w_boot.cpp
                          LIBS k1520_pc1715 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# PC 1715 AP-4d: Werkstest PCTEST.COM unter CP/A 1715 aus der Workbench.
k1520_add_test(pc1715_pctest SRC test_pc1715_pctest.cpp
                          LIBS k1520_pc1715 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# RAM-Floppy RAF in allen drei Maschinen (doc/design/22_raf512.md §5.2, AP-R2): Bestueckung,
# 88H/89H ueber den Systembus, Reset erhaelt / Netz-Ein verwirft, Save-State v8, A5120.16 + RAF.
k1520_add_test(raf_maschinen SRC test_raf_maschinen.cpp
                             LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_logger k1520_testsupport
                             LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# Lochstreifen-Karte K6022 als Option in allen Maschinen (doc/design/23_lochstreifen.md AP-L1):
# stecken, zu spaet, doppelt, Tor belegt; Z80-Gastcode stanzt ueber E0H und liest ueber E4H.
# Kassettenkarte K5020 als Option (doc/design/29_kassette.md AP K5): stecken, zu spaet, doppelt,
# Tor belegt; Z80-Gastcode schreibt einen Block aufs Band und liest das Echo (A5120/.16, K8915, PRG 710/-1).
k1520_add_test(k5020_maschinen SRC test_k5020_maschinen.cpp
                               LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_pc1715 k1520_logger k1520_testsupport
                               LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# GIDE (IDE + RTC 72421, Entwurf 50 AP G4) als Option: stecken (Basis 90H/A0H), zu spaet, doppelt, Tor belegt,
# ungueltige Basis; Z80-Gastcode schreibt/liest/vergleicht einen Sektor und liest die RTC (A5120/.16, K8915, PRG 710-1, PC 1715).
k1520_add_test(gide_maschinen SRC test_gide_maschinen.cpp
                              LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_pc1715 k1520_gide k1520_logger k1520_testsupport
                              LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# GIDE, AP G5c: ECHTE Fremdtreiber (Poppe GIDEHPxx, Kingstener gidn) gegen die Karte; die Software liegt nur lokal
# (~/Documents/K1520emu/GIDE_Software, K1520_GIDE_SW), fehlt sie, werden die Faelle uebersprungen.
k1520_add_test(gide_system SRC test_gide_system.cpp
                           LIBS k1520_a5120 k1520_k8915 k1520_gide k1520_floppy k1520_fs k1520_logger k1520_testsupport
                           LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 180)

# GUN-USB (Z80-PIO + VDIP1, Entwurf 50 AP U2) als Option: stecken je Maschine, doppelt, zu spaet, Tore belegt
# (K8915/PRG 710: 84H..87H gehoeren der ZRE); Z80-Gastcode in der Maschine fragt den VDIP1 per Sync ab.
k1520_add_test(gun_usb_maschinen SRC test_gun_usb_maschinen.cpp
                                 LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_pc1715 k1520_gun_usb k1520_logger k1520_testsupport
                                 LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# Vorauswahl der Karten-Basen je Maschinenvariante: GIDE + USB + Netz (+ RAF, K5020, K6022) zugleich, je Karte ein Z80-Gastprogramm.
k1520_add_test(karten_vorgaben SRC test_karten_vorgaben.cpp
                               LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_pc1715 k1520_gide k1520_gun_usb k1520_gun_net k1520_sound_k1520 k1520_logger k1520_testsupport
                               LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# GUN-USB, AP U2: die ECHTEN UTools 1.8 (USB/UDIR/UPUT/UGET, PIO D0H wie geliefert) gegen die Karte; die Software liegt
# im Repo (tools/gide/fremd/utools).
k1520_add_test(gun_usb_system SRC test_gun_usb_system.cpp
                              LIBS k1520_a5120 k1520_gun_usb k1520_floppy k1520_fs k1520_logger k1520_testsupport
                              LABELS "${_lbl}" DEFS LOG_LEVEL=2 "K1520_UTOOLS_DIR=\"${CMAKE_SOURCE_DIR}/tools/gide/fremd/utools\"" TIMEOUT 180)

# Hardwareoptionen auf den AUSGELIEFERTEN Systemdisketten (tools/gide/, doc/merkposten/gun.md): je Rechner die Lieferdiskette
# booten, GIDE (90H), USB (84H/8CH) und Netz (C0H/28H) auf der Vorauswahl-Basis stecken und die mitgelieferten Programme
# laufen lassen.  Alle Dateien kommen aus dem Repository - kein Ueberspringen.
k1520_add_test(karten_beigaben SRC test_karten_beigaben.cpp
                               LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_pc1715 k1520_gide k1520_gun_usb k1520_gun_net
                                    k1520_floppy k1520_fs k1520_logger k1520_testsupport
                               LABELS "${_lbl}" DEFS LOG_LEVEL=2
                               "A5120_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\"" TIMEOUT 300)

# A5120 bootet vom Band (doc/design/29_kassette.md AP K7): keine Diskette, K5020 gesteckt, das
# Lade-ROM faellt auf die Kassette (LW1, bzw. LW1 leer → LW2) und startet tools/kassette/bandtest.
k1520_add_test(kassette_boot SRC test_kassette_boot.cpp
                             LIBS k1520_a5120 k1520_logger k1520_testsupport
                             LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# A5120-Ausfuehrungen (doc/design/30_a5120_fruehe_varianten.md AP A5): neu (unveraendert),
# alt (4× K3525, K7023.01, K7636, Bruecke 0AH Bit 6), KMBG (+ K5020 fest), 8″ abgelehnt.
k1520_add_test(a5120_ausfuehrungen SRC test_a5120_ausfuehrungen.cpp
                                   LIBS k1520_a5120 k1520_logger
                                   LABELS "${_lbl}" DEFS LOG_LEVEL=2)
# Einzeloptionen des A5120 (doc/design/33_a5130_k8924.md §3a, AP N1): RAM 1×/2×/4× K3525 | K3526,
# Bildschirm K7024 | K7023 (Bruecke 0AH Bit 6), Tastatur frei, Kassette, EM nur mit K3526;
# dazu CP/A bis A> auf K7023 + 4× K3525 mit der K7637.
k1520_add_test(a5120_optionen SRC test_a5120_optionen.cpp LIBS ${_libs}
                              LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)
# K3521.30, akkugepuffertes 4-KB-RAM (Entwurf 33 N10b): Adresswahl, /MEMDI, Inhalt ueber RESET/Netz-Aus,
# Ablage ueber zwei Maschineninstanzen, Konfigurationstext.
k1520_add_test(k3521_maschine SRC test_k3521.cpp LIBS ${_libs} k1520_fs
                              LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 240)
# AUP 062-8531, Tastaturteil (Entwurf 33 N10c): Option aus = Tore frei, Stecken, Konfigurationstext,
# CP/A-Gastlauf mit dem eingecheckten AUPTEST.COM; Sonderschnittstelle (N10d): Hub, Kette, Loop/Datei,
# CP/A-Gastlauf mit AUPTSIO.COM.
k1520_add_test(aup_maschine SRC test_aup.cpp LIBS ${_libs} k1520_fs
                            LABELS "${_lbl}" TIMEOUT 240
                            DEFS LOG_LEVEL=2 K1520_AUPTEST_COM="${CMAKE_SOURCE_DIR}/tools/auptest/auptest.com"
                                 K1520_AUPTSIO_COM="${CMAKE_SOURCE_DIR}/tools/auptest/auptsio.com")
# K3521TST.COM (Entwurf 33 N10i): CP/A-Gastlauf mit dem eingecheckten Pruefprogramm — Hilfetext,
# Modus T (zerstoerungsfrei, FEHLER bei gesperrter Karte), Modus E (Editor, Cursor, Persistenz).
k1520_add_test(k3521tst SRC test_k3521tst.cpp LIBS ${_libs} k1520_fs
                        LABELS "${_lbl}" TIMEOUT 300
                        DEFS LOG_LEVEL=2 K1520_K3521TST_COM="${CMAKE_SOURCE_DIR}/tools/k3521tst/k3521tst.com")
# Bildschirm = Beide (Entwurf 33 N2): K7024 + K7023 am Bus, Umschalter fuer Bild und Bruecke
# 0AH Bit 6, Zwischenstand v9, CP/A bis A> in beiden Schalterstellungen.
k1520_add_test(a5120_bildschirm SRC test_a5120_bildschirm.cpp LIBS ${_libs}
                                LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 180)
# CP/A auf dem A5120 „5¼″ alt“ bis A> (AP A6): K7023 BAB1 FC00H, K7636, dir getippt.
k1520_add_test(boot_alt SRC test_boot_alt.cpp LIBS ${_libs}
                        LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 120)
# BCU 880 auf dem fruehen A5120 (AP A7): Lade-ROM V0.6, Disketten „SYL auf Spur 1“ bis A>.
# Dazu die ausgelieferten BCU-Disketten aus disks/a5120_bcu/ (tools/bcu_a5120/build.py), nur als Kopie.
k1520_add_test(boot_bcu SRC test_boot_bcu.cpp LIBS ${_libs}
                        LABELS "${_lbl}" DEFS LOG_LEVEL=2
                        "A5120_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\"" TIMEOUT 120)

# SIOS 1526 (Entwurf 43, AP S3): Kaltstart bis zur Systemzeile; Waechter vorerst DISABLED_.
k1520_add_test(sios_boot SRC test_sios_boot.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl}" DEFS LOG_LEVEL=2
                         "A5120_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\"" TIMEOUT 900)

k1520_add_test(sios_rest SRC test_sios_rest.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl}" DEFS LOG_LEVEL=2
                         "A5120_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\"" TIMEOUT 900)

k1520_add_test(sios_sgen SRC test_sios_sgen.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# DiskTool fuer BCU 880 (doc/a5120_alt/bcu.md §11): Startdiskette „SYL auf Spur 1“ erkennen/bauen,
# Arbeitsdiskette bauen und fuellen, beide im Geraet (Lade-ROM V0.6), SYSGEN im Emulator.
k1520_add_test(disktool_bcu SRC test_disktool_bcu.cpp
                            LIBS k1520_a5120 k1520_fs k1520_logger k1520_testsupport
                            LABELS "${_lbl}" DEFS LOG_LEVEL=2
                            "A5120_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\"" TIMEOUT 300)

k1520_add_test(k6022_maschinen SRC test_k6022_maschinen.cpp
                               LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_logger k1520_testsupport
                               LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# NANOS-RAF (Entwurf 55 K2): Stecken, Portkonflikte in beiden Reihenfolgen, Reset, Save-State, EM daneben.
k1520_add_test(nanos_maschinen SRC test_nanos_maschinen.cpp
                               LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_logger k1520_testsupport
                               LABELS "${_lbl};fach_a5120" DEFS LOG_LEVEL=2)

# NANOS-RAF mit den CP/A-Treibern aus tests/fixtures/karten (OSNAN1/OSNAN4).
k1520_add_test(nanos_cpa SRC test_nanos_cpa.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl};fach_a5120"
                         DEFS LOG_LEVEL=2 "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                         TIMEOUT 180)

# OSS 062-8471 mit dem CP/A-Treiber OSOSS.COM und Save-State (Entwurf 55 K3).
k1520_add_test(oss_cpa SRC test_oss_cpa.cpp LIBS ${_libs} k1520_fs
                       LABELS "${_lbl};fach_a5120"
                       DEFS LOG_LEVEL=2 "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                       TIMEOUT 180)

# XT-Festplattenadapter mit dem CP/A-Treiber OSHDXT.COM und HDFORMAT (Entwurf 55 K9).
k1520_add_test(xt_cpa SRC test_xt_cpa.cpp LIBS ${_libs} k1520_fs
                      LABELS "${_lbl};fach_a5120"
                      DEFS LOG_LEVEL=2 "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                      TIMEOUT 180)

# MKD256 mit dem CP/A-Treiber OSMKD.COM, Konflikte, Save-State, Debugger-Sicht (Entwurf 55 K4).
k1520_add_test(mkd_cpa SRC test_mkd_cpa.cpp LIBS ${_libs} k1520_fs
                       LABELS "${_lbl};fach_a5120"
                       DEFS LOG_LEVEL=2 "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                       TIMEOUT 300)

# RAM-Floppy RAF, Gastnachweis mit den Original-Treibern (doc/design/22_raf512.md §8 AP-R5):
# RAFCPM.COM (M:) / RAF512.COM (P:) unter CP/A, SCPX 8915 und SCPX 1526 am PRG 710-1 —
# Kapazitaetstest, Kennung RAFvalid.SYS, PIP/DIR, RESET erhaelt, Netz-Ein verwirft.
set(_raf_dir "RAF_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/raf\"")
k1520_add_test(raf_a5120 SRC test_raf_a5120.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl}" DEFS LOG_LEVEL=2 ${_raf_dir} TIMEOUT 180)
k1520_add_test(raf_k8915 SRC test_raf_k8915.cpp
                         LIBS k1520_k8915 k1520_fs k1520_logger k1520_testsupport
                         LABELS "${_lbl}" DEFS LOG_LEVEL=2 ${_raf_dir} TIMEOUT 180)
k1520_add_test(raf_prg710 SRC test_raf_prg710.cpp
                          LIBS k1520_prg710 k1520_fs k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 ${_raf_dir} TIMEOUT 180)

# CP/A-BIOS mit eingebautem RAF-Treiber (AP-R7, raf = 1, rafpar = 1): M: nach dem Kaltstart,
# RESET erhaelt, ohne Karte kein M:, DPB-Wahl fuer RAF128/RAF512/RAF-2M.
k1520_add_test(raf_cpa_bios SRC test_raf_cpa_bios.cpp LIBS ${_libs}
                            LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# Bildschirmkarte DSY5 (Entwurf 55 K5): CP/A-System OSDSY5.COM, Invers durch Bit 7, Kursor.
k1520_add_test(dsy5_cpa SRC test_dsy5_cpa.cpp LIBS ${_libs} k1520_fs
                        LABELS "${_lbl}" DEFS LOG_LEVEL=2
                        "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                        TIMEOUT 300)

# Farb-BWS von Heiko Poppe (Entwurf 55 K7): CP/A-System OSBWS.COM, FARBON/SETCOLOR, beide Formate.
k1520_add_test(bws_cpa SRC test_bws_cpa.cpp LIBS ${_libs} k1520_fs
                       LABELS "${_lbl};fach_a5120" DEFS LOG_LEVEL=2
                       "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                       TIMEOUT 300)

# AFS K5120 (Entwurf 55 K6): Start, FORMAT.COM (Spur 0-2), Datei hin und zurueck.
k1520_add_test(k5120_cpa SRC test_k5120_cpa.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl}" DEFS LOG_LEVEL=2
                         "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                         "CPA_INHALT_DIR=\"${CMAKE_SOURCE_DIR}/tools/cpa_a5120/inhalt\""
                         TIMEOUT 300)

# ZWG-Pruefprogramm RAFTEST.COM (AP-R6) gegen die RAF512 am A5120: Vollauf 512 KByte,
# Sperrmuster 90H/10H/00H.  Kartenadresse 88H/89H im Patchbereich der Testkopie.
k1520_add_test(raf_zwg SRC test_raf_zwg.cpp LIBS ${_libs} k1520_fs
                       LABELS "${_lbl}" DEFS LOG_LEVEL=2 ${_raf_dir} TIMEOUT 300)

# P8000 8-Bit-Seite (doc/design/25_p8000.md §10.11 AP P7a): Laufschleife, MON8 am Kern-Terminal,
# RESI, NMI-Weiche, DMA haelt die CPU, keine Zusatzkarten.
k1520_add_test(p8000_maschine SRC test_p8000_machine.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# P8000 ohne Terminal (Ticket #26): tty1 am SerialHub, Save-State, Konfigtext.
k1520_add_test(p8000_ohne_terminal SRC test_p8000_ohne_terminal.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport k1520_serial k1520core
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# OS/M 2.0/3.0 (8-Bit-Teil) booten bis `A:` am Kern- und am Originalterminal; der 2.0-Urlader prueft /DCD der Konsole.
k1520_add_test(p8000_osm SRC test_p8000_osm.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2
                          "K1520_OSM20_DISK=\"${CMAKE_SOURCE_DIR}/disks/p8000_osm20/p8000_osm20_system.hfe\""
                          "K1520_OSM30_DISK=\"${CMAKE_SOURCE_DIR}/disks/p8000_osm30/p8000_osm30_system.hfe\"" TIMEOUT 600)

# P8000 Meilenstein M1 (doc/design/25_p8000.md §10.11 AP P7d): UDOS von der WEGA-Startdiskette.
k1520_add_test(p8000_boot SRC test_p8000_boot.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# P8000 Save-State P8KS v1 (doc/design/25_p8000.md §10.2, AP P7e): Rundreise mitten im Laden von
# Diskette (FDC + DMA aktiv), Konfigurationsfingerabdruck, defekter Zustand laesst alles stehen.
k1520_add_test(p8000_stand SRC test_p8000_stand.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

# P8000 Echtzeituhr-Option in der Maschine (Entwurf 38, AP R1): Konfiguration, Save-State-Abschnitt
k1520_add_test(p8000_rtc_maschine SRC test_p8000_rtc_maschine.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# P8000 Meilenstein M2 (doc/design/25_p8000.md §10.11 AP P11): Kopplung 8 ↔ 16 in der Maschine,
# U8000-Monitor ueber tty1, Hardwaretest U8001, `O U` + `boot` von der WEGA-Startdiskette.
# P8000 Kopplung K1–K15 an den echten Karten + Save-State P8KS v2 (AP P11, Entwurf 25 §10.3).
k1520_add_test(p8000_kopplung SRC test_p8000_kopplung.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 300)

k1520_add_test(p8000_monitor16 SRC test_p8000_monitor16.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# P8000 mit WDC 4.2 an der 16-Bit-PIO2 (doc/design/25_p8000.md §10.11 AP P13d): Hardwaretest U8001
# ohne Fehler, Init-Fehler 39 ohne PAR, Save-State P8KS v3, Plattenschnittstelle.
k1520_add_test(p8000_wdc_maschine SRC test_p8000_wdc_maschine.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 600)

# Originalterminal P8000 Typ 2 + K7673.09 als Einheit (Entwurf 28, AP P20a/b): Tastatur → Leitung,
# Rechner → Bild ueber einen Kartenkanal, Austauschbarkeit mit dem Kern-Terminal, Telnet am Hub.
k1520_add_test(p8000_terminal_einheit SRC test_p8000_terminal_einheit.cpp
                          LIBS k1520_p8000_terminal_hw k1520_serial
                          LABELS "${_lbl}" TIMEOUT 120)

# Variante „P8000 + P8000 Terminal" (AP P20c): tty1 fest am Originalterminal, M2-Dialog ueber die
# K7673, Save-State P8KS v4; Mehrplatz Rechner + zwei Terminal-Maschinen ueber Loopback-Telnet.
k1520_add_test(p8000_terminal_original SRC test_p8000_terminal_original.cpp
                          LIBS k1520_p8000 k1520_logger k1520_testsupport
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 900)

# Zeitgrenzen der add_test()-Faelle × K1520_TEST_ZEIT_FAKTOR (tests/cmake/K1520AddTest.cmake)
k1520_test_zeiten_skalieren()

# MC80 (AP M7): Kassette an der K5020 (30H) ueber den EGOS-Bandtreiber — KINIT, WRITE eines
# RAM-Programms, READ ...,R haengt es wieder in die RAM-Kette (je Modell .30/.31).
k1520_add_test(mc80_kassette SRC test_mc80_kassette.cpp
                          LIBS k1520_mc80 k1520_logger
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# MC80 (Issue #24): EPROM mit PCMC-Erweiterung (2800H), Datenaustausch PC <-> MC80 ueber die IFSS.
k1520_add_test(mc80_pcmc SRC test_mc80_pcmc.cpp
                          LIBS k1520_mc80 k1520_logger
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# MC80 (AP M5): Spiele-Speicherabzuege doc/mc80/spiele/ laden und ueber die EGOS-Kette starten.
k1520_add_test(mc80_spiele SRC test_mc80_spiele.cpp
                          LIBS k1520_mc80 k1520_logger
                          LABELS "${_lbl}" DEFS LOG_LEVEL=2
                          "MC80_SPIELE_DIR=\"${CMAKE_SOURCE_DIR}/doc/mc80/spiele\"")

# Kermit-Netzleitungen (doc/design/36_kermit.md AP K3): Telnet/RFC 2217 x Client/Server ueber
# Loopback-Sockets (Port 0), voller Kermit-Austausch, Login-Skript, Gegenprobe gegen einen
# echten SerialHub-Kanal (Attrappe SerialAnschluss).  Keine Maschine.
k1520_add_test(kermit_netz SRC test_kermit_netz.cpp
                           LIBS k1520kermit_core k1520_serial
                           LABELS "${_lbl}" TIMEOUT 180)

# SOUND-Karte K1520 (Entwurf 51 AP S4): stecken/Fehlerfaelle je Maschine, P8000 lehnt ab, CTC 50 Hz + AY-Ton in der WAV am A5120/K8915
k1520_add_test(sound_maschinen SRC test_sound_maschinen.cpp
                               LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_pc1715 k1520_mc80 k1520_p8000 k1520_sound_k1520 k1520_logger k1520_testsupport
                               LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# SD 1157 (Entwurf 49, WP3): druckt seinen Selbsttest auf das Blatt im Kern — Druckbild gegen ein unabhaengiges
# Orakel aus 1157zg.rom, Vor-/Rueckwaertsdruck, Zeilenabstand, Formularvorschub, Anfangsvorschub, Tasten, Papierende.
k1520_add_test(sd1157_druck SRC test_sd1157_druck.cpp
                            LIBS k1520_printer k1520_logger
                            LABELS "${_lbl};fach_drucker" DEFS LOG_LEVEL=2
                            "SD1157_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/SD1157\"")

# SD 1157 (Entwurf 49, WP4/WP6b): Text ueber die SIO (SerialAnschluss/SerialHub) wird mit dem Original-ROM gedruckt —
# Orakel aus 1157zg.rom (tests/support/sd1157_orakel.h), Fluss DC1/DC3, Steuerfolgen, Geraetekennung, Papierende,
# Online/Offline zur Laufzeit, Rundlauf ueber Loopback-Telnet (Port 0).
k1520_add_test(sd1157_text SRC test_sd1157_text.cpp
                           LIBS k1520_printer k1520_serial k1520_logger
                           LABELS "${_lbl};fach_drucker" TIMEOUT 300 DEFS LOG_LEVEL=2
                           "SD1157_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/SD1157\"")

# K6316 (Entwurf 49, WP2a/WP6a): Original-ROM beider Module bis in die Grundstellung, Selbsttest und Text ueber die SIO gegen ein
# Orakel aus dem Zeichengenerator im ROM (tests/support/k6316_orakel.h), Betriebsarten/Schnitt, Papierende, Diodenmatrix.
k1520_add_test(k6316 SRC test_k6316.cpp
                     LIBS k1520_printer k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2
                     "K6316_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6316\"")

# K6313 (Entwurf 49, WP8c/WP8d): Original-ROM 33538013 bis in die Grundstellung (Wagen, Lampen, DTR ueber Kanal B), Selbsttest und Text
# ueber V.24 gegen ein Orakel aus dem Zeichengenerator im ROM (tests/support/k6313_orakel.h)
k1520_add_test(k6313 SRC test_k6313.cpp
                     LIBS k1520_printer k1520_serial k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2
                     "K6313_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6313\"")

# K6313 Fassung "lang" (WP8h, 16 KiB, ROM 0000H-3FFFH, RAM F000H): 30835007 (ISO, V.24/IFSS), Selbsttest, ESC-Folgen, Hexdump
k1520_add_test(k6313_lang SRC test_k6313_lang.cpp
                     LIBS k1520_printer k1520_serial k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2
                     "K6313_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6313\"")

# K6313 Schriftarten und Steuerfolgen (WP8h-a): EPSON (33538013) und ISO (30835007) gegen das Orakel k6313_orakel_esc.h, Zeilenabstand, FF, Formularlaenge
k1520_add_test(k6313_esc SRC test_k6313_esc.cpp
                     LIBS k1520_printer k1520_serial k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2
                     "K6313_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6313\"")

# K6314 (Entwurf 49, WP11): Breitversion des K6313 (136 Spalten), ROM 4.35-3-80/08 und Verwandte; Selbsttest und Text gegen das Orakel k6313_orakel.h
k1520_add_test(k6314 SRC test_k6314.cpp
                     LIBS k1520_printer k1520_serial k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2
                     "K6314_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6314\""
                     "K6313_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6313\"")

# K6311 (Entwurf 49, WP8e): Hardware nur aus dem ROM 12128062 erschlossen [?] (kein Plan); Grundlauf, BCH/BDH, Grenzen (Merkposten Nr. 34)
k1520_add_test(k6311 SRC test_k6311.cpp
                     LIBS k1520_printer k1520_serial k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2
                     "K6311_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6311\"")

# K6311 Schriftarten (WP8h-a): Breit und Unterstreichen am ROM 12128062 gegen das Orakel k6311_orakel_esc.h
k1520_add_test(k6311_esc SRC test_k6311_esc.cpp
                     LIBS k1520_printer k1520_serial k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2
                     "K6311_ABZUG_DIR=\"${CMAKE_SOURCE_DIR}/doc/EPROMS/K6311\"")
# KCNet (Entwurf 50 AP N2): stecken je Maschine, doppelt, zu spaet, Tore belegt (RAF 88H/89H, ZRE-Tore)
k1520_add_test(gun_net_maschinen SRC test_gun_net_maschinen.cpp
                                 LIBS k1520_a5120 k1520_k8915 k1520_prg710 k1520_pc1715 k1520_mc80 k1520_gun_net k1520_logger k1520_testsupport
                                 LABELS "${_lbl}" DEFS LOG_LEVEL=2)

# KCNet, AP N2: die ECHTEN Gastprogramme TFTP1287/CPMN1587 (Basis C0H) gegen die Karte; die Software liegt nur lokal
# (~/Documents/K1520emu/GIDE_Software/kcnet/sw, K1520_GIDE_SW), fehlt sie, werden die Faelle uebersprungen.
k1520_add_test(gun_net_system SRC test_gun_net_system.cpp
                              LIBS k1520_a5120 k1520_gun_net k1520_floppy k1520_fs k1520_logger k1520_testsupport
                              LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 180)

# GIDE-Platten im DiskTool (GidePlatte): AUSTAUSCH mit dem Emulator-Gast - Poppe (A5120/CP/A) und Kingstener (K8915/SCPX),
# Gast schreibt -> DiskTool liest bitgleich und umgekehrt.  Echte Treiber nur lokal (K1520_GIDE_SW), sonst uebersprungen.
k1520_add_test(gide_austausch SRC test_gide_austausch.cpp
                              LIBS k1520_a5120 k1520_k8915 k1520_gide k1520_floppy k1520_fs k1520_logger k1520_testsupport
                              LABELS "${_lbl}" DEFS LOG_LEVEL=2 TIMEOUT 240)

# Textprotokoll der Drucker (Entwurf 49 §16): Text aus den Zugriffen auf den Zeichengenerator, alle Familien
k1520_add_test(drucker_text SRC test_drucker_text.cpp
                     LIBS k1520_printer k1520_serial k1520_logger
                     LABELS "${_lbl};fach_drucker" TIMEOUT 600 DEFS LOG_LEVEL=2)

# Die ausgelieferten Startdisketten der K1520-Karten (Entwurf 55 K11): Kaltstart mit gesteckter Karte.
k1520_add_test(karten_disketten SRC test_karten_disketten.cpp LIBS ${_libs} k1520_fs
                                LABELS "${_lbl}" DEFS LOG_LEVEL=2
                                "KARTEN_FIXTURE_DIR=\"${CMAKE_SOURCE_DIR}/tests/fixtures/karten\""
                                "A5120_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\""
                                TIMEOUT 600)

# Floppy-Controller K5126 (Entwurf 55 K10): CP/M 2.2 des BC25 ueber Lade-ROM 3.
k1520_add_test(k5126_cpm SRC test_k5126_cpm.cpp LIBS ${_libs} k1520_fs
                         LABELS "${_lbl}" DEFS LOG_LEVEL=2
                         "A5120_LIEFERDISKETTEN=\"${CMAKE_SOURCE_DIR}/disks\""
                         "BC25_INHALT_DIR=\"${CMAKE_SOURCE_DIR}/tools/bc25/inhalt\""
                         TIMEOUT 300)
