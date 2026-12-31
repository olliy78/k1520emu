#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

#include "core/api/k1520_export.h"
#include "core/api/k1520_sync_api.h"   /* K1520_API - Ausfuhrkennzeichnung (Windows!) */

typedef void* K1520Handle;

typedef enum {
    K1520_MACHINE_A5120  = 0,
    K1520_MACHINE_PRG710 = 1,
    K1520_MACHINE_K8915  = 2,
    K1520_MACHINE_PC1715 = 3,
    K1520_MACHINE_P8000  = 4,
    K1520_MACHINE_P8000_TERMINAL = 5,   /* Originalterminal Typ 2 + K7673.09 ohne Rechner (P20d) */
    K1520_MACHINE_MC80   = 6,           /* MC80.3x (Entwurf 31, AP M2: Geruest ZVE + SPE 2) */
    K1520_MACHINE_PRINTER = 7,          /* Drucker (Entwurf 49, WP1: SD 1157; K6316 folgt) */
} K1520MachineType;

typedef struct {
    uint16_t pc, sp, af, bc, de, hl, ix, iy;
    uint8_t  i, r, im;
    bool     iff1, iff2, halted;
} K1520CpuState;

typedef enum {
    K1520_SERIAL_DFU     = 0,
    K1520_SERIAL_PRINTER = 1,
} K1520SerialPort;

typedef void (*K1520SerialCallback)(void* ctx, uint8_t byte);

/* ─── Lifecycle ──────────────────────────────────────────────────────────── */
K1520_API K1520Handle k1520_create(K1520MachineType type);

/**
 * Create a machine with an explicit drive-bay configuration.
 *
 * @param drive0..3  DriveProfile name per K5122 slot — the real drive names:
 *                   "K5601" (5.25" DS 80 tracks, 800K, default), "K5600.10"
 *                   (5.25" SS 40 tracks, 200K), "K5600.20" (5.25" SS 80 tracks,
 *                   400K), "MF3200" (8" SS 77 tracks, FM only, 300K), "MF6400"
 *                   (8" SS 77 tracks, FM+MFM, 600K).  The special name "none"
 *                   marks an EMPTY slot (no drive wired: mounting/creating a disk
 *                   there is refused).  NULL or "" keeps the default (K5601);
 *                   unknown names fall back to K5601.  Former technical names
 *                   (e.g. "mf3200_8_ss77") still resolve as aliases.
 * @return handle, or NULL on error.  Equivalent to k1520_create() when all four
 *         names are NULL/"".
 */
K1520_API K1520Handle k1520_create_configured(K1520MachineType type,
                                              const char* drive0, const char* drive1,
                                              const char* drive2, const char* drive3);

/**
 * @brief PRG 710 / PRG 710-1 (K1520_MACHINE_PRG710) mit gewaehlter Variante.
 *
 * @param variante   0 = PRG 710 (Marken-FF low-aktiv, 8279-Tastatur), 1 = PRG 710-1.
 *                   Anderes → NULL (Grund in k1520_last_init_error).
 * @param drive0..3  wie bei k1520_create_configured (Vorgabe K5601, K5601, none, none).
 * k1520_create(K1520_MACHINE_PRG710) und _configured bauen die Variante 0.
 * Tastatur: keyPress/keyRelease wie bei den anderen Maschinen (710: K7609 hinter dem 8279,
 * 710-1: K7672 an A32-B; Codes `0x03000000 | Position` = physische Taste).
 * k1520_machine_type() = 1; Variante: k1520_prg710_variant().
 */
K1520_API K1520Handle k1520_create_prg710(int variante,
                                          const char* drive0, const char* drive1,
                                          const char* drive2, const char* drive3);

/**
 * @brief K8915 mit gewaehlter Bauform (doc/design/24_k8915_varianten.md R5, AP-V7a).
 *
 * @param generation 0 = V3 (ZRE 045-8762, 128 KB; wie k1520_create(K1520_MACHINE_K8915)),
 *                   1 = Gen 2 (K2521 + K3528, 64 KB).  2 (Gen 1) und alles andere → NULL,
 *                   Grund in k1520_last_init_error (Gen 1: kein startfaehiger Urlader, F11).
 * @param drive0..3  wie bei k1520_create_configured (Vorgabe K5601, K5601, none, none).
 * k1520_machine_type() = 2; Bauform: k1520_k8915_generation().
 */
K1520_API K1520Handle k1520_create_k8915(int generation,
                                         const char* drive0, const char* drive1,
                                         const char* drive2, const char* drive3);

/**
 * @brief A5120 in einer Ausfuehrung (doc/design/30_a5120_fruehe_varianten.md, AP A5).
 *
 * @param ausfuehrung 0 = „5¼″ neu“ (K3526, K7024 24×80, K7637; wie k1520_create_configured),
 *                    1 = „5¼″ alt“ (4× K3525, K7023.01 16×64 ab FC00H — Framebuffer 512×256,
 *                    `k1520_screen_char` 64×16 —, Tastatur K7636 am U-Bus der K2526, Bruecke
 *                    Port 0AH Bit 6 = 1), 2 = KMBG (wie 1, dazu die K5020 fest auf 30H–37H),
 *                    3 = 8″ (K5602, noch nicht umgesetzt) und alles andere → NULL mit Grund in
 *                    k1520_last_init_error.
 * @param drive0..3   wie bei k1520_create_configured; NULL/"" = Vorgabe der Ausfuehrung
 *                    (neu: K5601; alt/KMBG: K5600.10, K5600.10, K5600.10, none).
 * k1520_machine_type() = 0; Ausfuehrung: k1520_a5120_ausfuehrung().  Tastaturanzeigen der
 * K7636 ueber k1520_keyboard_leds.
 */
K1520_API K1520Handle k1520_create_a5120_ausfuehrung(int ausfuehrung,
                                                     const char* drive0, const char* drive1,
                                                     const char* drive2, const char* drive3);
/** @brief Ausfuehrung eines A5120 (0 neu, 1 alt, 2 KMBG); -1 bei einer anderen Maschine. */
K1520_API int k1520_a5120_ausfuehrung(K1520Handle h);

/**
 * @brief A5120 mit Ausfuehrung, Lade-ROM und Tastatur (doc/a5120_alt/bcu.md, Modell „BCU 880“).
 *
 * Wie k1520_create_a5120_ausfuehrung, dazu die beiden Groessen, die bisher nur die Werkzeuge
 * waehlen konnten (`A5120Machine::Config::laderom`/`tastatur`):
 * @param laderom   0 = V0.9_2 (`zre.rom`, Vorgabe aller Ausfuehrungen), 1 = V0.9_1,
 *                  2 = V0.6 (liest Zylinder 1 — BCU 880 von den Disketten „SYL auf Spur 1“),
 *                  3 = UL4 (GIDE), 4/5 = BC25-Lade-ROM fuer die K5126 (5,25" bzw. 8").
 * @param tastatur  0 = Vorgabe der Ausfuehrung (neu: K7637, alt/KMBG: K7636), 1 = K7637
 *                  (seit Entwurf 33 N1 auch am alt/KMBG: K7023 + K7637 an der K8025),
 *                  2 = K7636 (am „neu“: K7024 80×24 + K7636).
 * Unbekannte Werte → NULL mit Grund in k1520_last_init_error.  Mit (a, 0, 0, …) bitgleich zu
 * k1520_create_a5120_ausfuehrung(a, …).
 */
K1520_API K1520Handle k1520_create_a5120_konfig(int ausfuehrung, int laderom, int tastatur,
                                                const char* drive0, const char* drive1,
                                                const char* drive2, const char* drive3);
/**
 * @brief A5120 aus einem Konfigurationstext (Entwurf 33 §8 N4, Einzeloptionen RAM/Bildschirm/…).
 *
 * @param konfig `schluessel=wert` getrennt durch `;` oder `,` (Gross-/Kleinschreibung egal);
 *               NULL/"" = Vorgabe (wie k1520_create).  Schluessel:
 *               - `ausfuehrung` neu|alt|kmbg — Huelle, wird zuerst ausgewertet, der Rest ueberschreibt
 *               - `afs`        k5122 (Vorgabe) | k5120 (Floppy-Controller, 250 kbit/s, kein 8"-MFM)
 *                              | k5126 (U8272 + DMA 8257 wie im BC25; Lade-ROM bc25_lr3/bc25_lr1)
 *               - `ram`        k3526 (Vorgabe) | k3525_1 | k3525_2 | k3525_4 (16/32/64 KB K3525)
 *               - `bildschirm` k7024 (Vorgabe) | k7023 | beide (zwei Karten + Umschalter,
 *                              k1520_screen_select) | dsy5 (K7024 mit Invers durch Bit 7)
 *                              | bws | bws64 (Farb-BWS 80x24 bzw. mit 64x32 nach Reset, k1520_fb_palette)
 *               - `schalter`   k7024 | k7023 — Anfangsstellung, nur mit bildschirm=beide
 *               - `tastatur`   k7637 | k7636
 *               - `laderom`    v09_2 | v09_1 | v06 | ul4 | bc25_lr3 | bc25_lr1
 *               - `kassette`   0 | 1 (K5020 fest gesteckt)
 *               - `em`         none | em064 | em256 | em1024 | em1024+mapper | em1024+mapper+4m (4 MB; Neuentwicklung;
 *                              nur mit ram=k3526)
 *               - `k3521`      aus (Vorgabe) | Hex-Adresse im 4-KB-Raster 0..f000 (akkugepuffertes
 *                              4-KB-RAM K3521.30; Ablagedatei: k1520_k3521_datei)
 *               - `k3521_memdi` bus (Vorgabe) | memdi1 | memdi2 (nur mit k3521)
 *               - `aup`        0 (Vorgabe) | 1 (AUP 062-8531 Tastaturteil auf 40H-43H, k1520_aup_*)
 *               - `aup_alpha`  led (Vorgabe) | ohne | mit (Annahme zur Alpha-Umschaltung, nur mit aup)
 *               - `aup_sonder` 0 (Vorgabe) | 1 (AUP-Sonderschnittstelle: CTC B0H-B3H, SIO B4H-B7H,
 *                              vierter serieller Anschluss; nur mit aup=1)
 * @param drive0..3 wie bei k1520_create_configured; NULL/"" = Vorgabe der Ausfuehrung.
 * Unbekannter Schluessel/Wert oder unzulaessige Kombination → NULL mit Grund in
 * k1520_last_init_error.  Die Zahlen-Fassung k1520_create_a5120_konfig bleibt daneben bestehen.
 */
K1520_API K1520Handle k1520_create_a5120_text(const char* konfig,
                                              const char* d0, const char* d1,
                                              const char* d2, const char* d3);
/** @brief Bildschirmbestueckung eines A5120: 0 = K7024, 1 = K7023, 2 = beide, 3 = DSY5, 4 = Farb-BWS;
 *         -1 bei einer anderen Maschine. */
K1520_API int k1520_a5120_bildschirm(K1520Handle h);
/** @brief Floppy-Controller eines A5120: 0 = K5122, 1 = K5120, 2 = K5126; -1 bei einer anderen Maschine. */
K1520_API int k1520_a5120_afs(K1520Handle h);
/**
 * @brief Umschalter K7024/K7023 (nur bei bildschirm=beide) umlegen: 0 = K7024, 1 = K7023.
 * @return 0 = umgelegt; -1 = keine A5120 mit zwei Bildschirmkarten oder ungueltige Karte.
 * Wirkt sofort auf Bild (k1520_framebuffer, k1520_fb_width/height, k1520_screen_char) und
 * Bruecke Port 0AH Bit 6.  Zeiger UND Groesse des Bildes unter EINER Kernsperre holen.
 */
K1520_API int k1520_screen_select(K1520Handle h, int karte);
/** @brief Angezeigte Karte: 0 = K7024, 1 = K7023; -1 bei einer anderen Maschine.  Nach einem
 *         Zwischenstand laden (k1520_state_load/loadState) neu lesen — er setzt den Schalter. */
K1520_API int k1520_screen_selected(K1520Handle h);
/** @brief Gestecktes Lade-ROM eines A5120 (0 V0.9_2, 1 V0.9_1, 2 V0.6, 3 UL4, 4/5 BC25); -1 bei einer anderen Maschine. */
K1520_API int k1520_a5120_laderom(K1520Handle h);
/** @brief Tastatur eines A5120, wie gebaut: 1 = K7637, 2 = K7636; -1 bei einer anderen Maschine. */
K1520_API int k1520_a5120_tastatur(K1520Handle h);

/**
 * @brief PC 1715 (K1520_MACHINE_PC1715), doc/design/21_pc1715.md AP-1b.
 *
 * @param variante    0 = PC 1715, 1 = PC 1715W (seit AP-W3; nur mit bildschirm 0, sonst NULL mit Grund)
 * @param bildschirm  0 = K7222 (80x24, Vorgabe), 1 = K7221 (64x16); Framebuffer 640x288 bzw. 512x240
 * @param zeichensatz Zeichengenerator bei BWS-Register DB6 = 0: 0 = S619 (Vorgabe), 1 = S602
 * @param drive0..3   Laufwerke der Floppy-Ansteuerung (Profilnamen wie "K5601"; NULL/"" = Vorgabe 2 × K5601)
 * k1520_machine_type() = 3.  Disketten seit AP-2 (K5122 „1715“); Tastatur folgt mit AP-3.
 */
K1520_API K1520Handle k1520_create_pc1715(int variante, int bildschirm, int zeichensatz,
                                          const char* drive0, const char* drive1,
                                          const char* drive2, const char* drive3);

/**
 * @brief PC 1715 mit waehlbaren ROM-Fassungen (AP-6) — Obermenge von k1520_create_pc1715, das
 *        mit zg_satz = 0, tastatur = 0 gleich bleibt (bitgleich).
 *
 * @param zg_satz   Bestueckung der Zeichengenerator-EPROMs (nur PC 1715; beim 1715W ohne Wirkung,
 *                  der Satz kommt von Diskette): 0 = deutsch (S619 + S602), 1 = polnisch
 *                  (S641 + S619), 2 = kyrillisch (S643 + S605)
 * @param zg_db6    Platz, der bei BWS-Register DB6 = 0 gilt: 0 = ZG1 (A25.2), 1 = ZG2 (A25.1)
 * @param tastatur  Tastatur-ROM (beide Varianten): 0 = S600 (QWERTY), 1 = TAST_618 (QWERTZ)
 * Uebrige Parameter wie k1520_create_pc1715.  Unbekannte Werte → NULL mit Grund.
 */
K1520_API K1520Handle k1520_create_pc1715_ex(int variante, int bildschirm, int zg_satz, int zg_db6,
                                             int tastatur,
                                             const char* drive0, const char* drive1,
                                             const char* drive2, const char* drive3);

/**
 * @brief P8000 (K1520_MACHINE_P8000), doc/design/25_p8000.md §10.9 — Stand AP P7b: nur die
 *        8-Bit-Seite (U880-Karte + Floppy + Kern-Terminal an tty1).
 *
 * @param konfig  Schluessel=Wert-Liste, durch Komma getrennt (NULL/"" = Vorgabe); Schluessel:
 *                `index8` (1|3), `mon8` (3.0|3.1|3.1n = nur 8 Bit|2.1n), `lw0`..`lw3`
 *                (Laufwerksprofil, "none" = leer), `terminals` (nur "1"), `karte16` (nur "0"),
 *                **`terminal`** (`kern` = vereinfachtes Kern-Terminal, Vorgabe | `original` =
 *                Originalterminal Typ 2 + K7673.09 fest an tty1, AP P20c) und fuer das Original
 *                `firmware` (nur 5.0), `zeichensatz` (ezs-dzs | dzs-ezs = Bestueckung ZG1-ZG2),
 *                `teiler` (7 | 8, Zeichentakt), `vorlauf` (ms, die das Terminal vor dem Rechner
 *                eingeschaltet wird; Vorgabe 1500).
 *                Echtzeituhr-Karte (Entwurf 38, nur mit `karte16=1`): `rtc` (aus | u130x = Originalkarte mit Armbanduhr-Chip,
 *                rtc72421 = Nachbau),
 *                `rtc_jahresversatz` (Jahre, nur Anzeige), `rtc_utc` (0 = Ortszeit | 1 = UTC),
 *                `rtc_zustand` (Pfad der Batteriedatei).
 *                Schluessel der noch nicht gebauten Teile (`index16`, `mon16`, `dram`, `wdc`,
 *                `platte`) und unbekannte Schluessel/Werte → NULL, Grund in k1520_last_init_error.
 * k1520_machine_type() = 4.  `k1520_create(K1520_MACHINE_P8000)` = Vorgabe-Konfiguration.
 */
K1520_API K1520Handle k1520_create_p8000(const char* konfig);

/**
 * @brief „P8000 Terminal" (K1520_MACHINE_P8000_TERMINAL): Originalterminal Typ 2 (Z8 + Firmware
 *        P8T 5.0 + 8275) + Tastatur K7673.09 OHNE Rechner — ein Arbeitsplatz (Entwurf 25 §11, AP P20d).
 *
 * Die serielle Leitung XB5 ist Schnittstelle 0 der `k1520_serial_*`-Funktionen (eigener Hub);
 * Vorgabe Telnet-Client auf 127.0.0.1:5000, verbunden wird mit `verbinden=1` oder
 * `k1520_serial_start`.  `k1520_run` zaehlt Z8-Takte (3 686 400 Hz).  Bild: `k1520_framebuffer`
 * bzw. `k1520_term_framebuffer` (640 × 312, 0 dunkel / 1 normal / 2 hell) und die `k1520_term_*`
 * mit i = 0; LEDs `k1520_keyboard_leds`/`k1520_term_leds`; Save-State „P8TM" ueber `k1520_state_*`.
 * Keine Laufwerke.
 * @param konfig  wie bei k1520_create_p8000: `firmware` (5.0; 6.0 gehoert zu anderer Hardware),
 *                `zeichensatz` (ezs-dzs | dzs-ezs), `teiler` (7 | 8), `art` (telnet | rfc2217 |
 *                datei | raw), `rolle` (client | server), `host`, `port`, `datei`, `verbinden` (0 | 1).
 *                Fehler → NULL, Grund in k1520_last_init_error.
 */
K1520_API K1520Handle k1520_create_p8000_terminal(const char* konfig);

/**
 * @brief MC80 (K1520_MACHINE_MC80), doc/design/31_mc80.md — Stand AP M2: ZVE (U880 2,4576 MHz,
 *        EGOS 0000H–1FFFH, RAM C000H–FFFFH, CTC 80H, PIO 84H, Segmentregister = PIO B 85H)
 *        und SPE 2 (ROM 2000H–27FFH, leer bis 3FFFH = 00H, RAM-Segment 4000H–BFFFH).
 *        Seit AP M3: VIS 2a (C0H) — **Bitmap-Bild ueber k1520_framebuffer** (512 × 256, ein
 *        Byte je Bildpunkt 00H/FFH, Zeile 0 = oben; es gibt kein eigenes Bitmap-ABI),
 *        `k1520_screen_char(col,row)` ueber Textrueckgewinnung (Mustervergleich gegen den
 *        EGOS-Zeichengenerator; 25 Zeilen, Spalte = Zeichenindex der Zeile, da
 *        Proportionalschrift), ASP (SIO D0H, CTC D4H, PIO D8H) und Tastatur an SIO A:
 *        `k1520_key_press` (Qt-Code oder ASCII; Return = ENTER 11H, Escape = OFF 13H,
 *        F1…F8 = Sondertaste 0…7), `k1520_bell_count` = Summer 07H, `k1520_keyboard_leds`
 *        Bit 0 = Anzeige (14H/12H) [?].
 *
 *        Seit AP M11: **MC80.21/.22** (variante 3/4, doc/mc80/hardware_2x.md) — K2521 +
 *        PFS K3820 + OPS K3525 + Displaylogik DPL + Magnetbandinterface MBI:
 *        `k1520_framebuffer` 528 × 256 (8 × 32 Zeichen in 16 × 32-Zellen, Analogkurven),
 *        `k1520_screen_char(col 0…31, row 0…7)` = Zeichen, wie die DPL sie gezeichnet hat,
 *        `k1520_key_press` (ASCII/Qt → Tastenmatrix; Escape = OFF, Return = ENTER, Pause = BK),
 *        Kassette = `k1520_tape_*` mit Laufwerk 0 (SK 1200 der MBI; `k1520_tape_installed` = 1
 *        ohne `k1520_tape_install`).
 *
 * @param variante  0 = MC80.30 (Kassette K5020 mit einem Laufwerk fest eingebaut), 3 = MC80.21,
 *                  4 = MC80.22; alles andere → NULL mit Grund.
 * @param konfig    Schluessel=Wert-Liste, durch Komma getrennt (NULL/"" = Vorgabe); Schluessel
 *                  (nur .30): `spe` (1 | 2: Zahl der SPE 2; die zweite = RAM-Segment 02H).
 *                  Der MC80.2x kennt keine Schluessel.
 *                  Unbekannte Schluessel/Werte → NULL, Grund in k1520_last_init_error.
 * k1520_machine_type() = 6.  Keine Laufwerke.  `k1520_create(K1520_MACHINE_MC80)` = MC80.30.
 */
K1520_API K1520Handle k1520_create_mc80(int variante, const char* konfig);

/**
 * @brief Drucker (K1520_MACHINE_PRINTER), doc/design/49_k1520printer.md — Stand WP2a.
 *        Der Original-U880-Code des SD 1157 (ROM 0000H–297FH, RAM 2C00H/3800H, ZG1 3000H,
 *        CTC DCH, PIO F4H/F8H/ECH, SIO 7CH, Takt 2,4576 MHz) bzw. des K6316 (ROM 0000H–27FFH je Modul,
 *        RAM 3800H, 2 CTC, 3 PIO, SIO am Modul) laeuft und druckt auf ein Blatt im
 *        Kern (`k1520_printer_*` unten).  Noch keine serielle Schnittstelle nach aussen, kein
 *        Bild: `k1520_fb_width/height` = 0, `k1520_screen_char` = 0, keine Laufwerke.  Zugriff auf Speicher/E/A ueber
 *        `k1520_mem_read`/`k1520_io_read` (CPU-Sicht des Druckers).
 *
 *        Ein Drucker besteht aus DREI Teilen (Entwurf 49 §14): Grundgeraet + Interface-Kassette + Speicherkassette.  Es gibt keine
 *        "Typnummer" mehr: die Anlage nimmt Grundgeraet und Interface als Text, die Speicherkassette (EPROM-Satz) ist `rom=` in der
 *        Konfiguration.  Was es gibt, steht im ROM-Katalog (`k1520_printer_rom_*`).
 * @param geraet  Grundgeraet: `sd1157` (SD 1157/264) | `k6316` | `k6313` | `k6314` (Breitversion des K6313: 136 statt 80 Zeichen je
 *                Zeile in Pica, dieselbe Platine) | `k6311` (**Hardware nur aus dem ROM erschlossen [?]**).  NULL/"" = `sd1157`.
 *                K6312 gibt es nicht (kein Abzug).  Alles andere → NULL mit Grund.
 * @param interface Interface-Kassette: `v24` | `ifss` (NULL/"" = `v24`).  Am SD 1157 ist das der Schalterblock (PIO 3 A.0), am K6316 das
 *                Schnittstellenmodul (und damit der Firmwaresatz), sonst die Kassette in der Steckbucht; bei IFSS ist nur der IFSS-Anschluss
 *                der SIO wirksam (ohne Steuerleitungen).  Centronics/Commodore/Atari sind nicht nachgebildet.
 *                K6313-Familie: Speicherplan "kurz" ROM 0000H-27FFH, RAM 3800H, E/A 7CH-FBH (16-KiB-Fassung "lang": RAM F000H).
 *                K6311: Tasten 21..24, Lampen ON LINE/ERR/POW, BCH/BDH = Schaltereingaenge.
 * @param konfig  Schluessel=Wert-Liste, durch Komma getrennt (NULL/"" = Vorgabe); Schluessel
 *                Alle Geraete: `rom` = Schluessel eines Eintrags des ROM-Katalogs `data/drucker_roms.yaml`, der in diesem Grundgeraet UND an diesem
 *                Interface laeuft (SD 1157: `sd1157-repariert`, Vorgabe, oder `sd1157-original`); ohne `rom` gilt die Vorgabe der Kombination.
 *                Das ROM kommt NUR aus dem Katalog (kein eingebettetes Abbild, kein `romdatei`, keine Aliase); fehlt er oder ist er fehlerhaft → NULL mit
 *                der Meldung des Lesers (Datei, Zeile, Eintrag).  Katalog abfragen: `k1520_printer_rom_*`.
 *                K6316: `betriebsart` (`aufwickeln` | `schneiden` | `endlos`), `dil` (Maske der geschlossenen
 *                DIL-Schalter, Bit 0 = S11 ... Bit 15 = S26).
 *                K6313/K6314: `dil` (Maske, Bit 0 = 5-1, Bit 1 = 5-2, ... Bit 27 = 18-2).
 *                K6311: `dil` (Maske der EIN-Schalter: Bit 0..3 = S1.1..S1.4, Bit 4..11 = S2.1..S2.8; Vorgabe = Werkseinstellung DTR,
 *                9600 Bd 8N1) oder roh `schalter_baud`, `schalter_format` (Bytes an BCH/BDH, 0..255, EIN = Bit 0).
 *                Unbekannte Schluessel/Werte → NULL, Grund in k1520_last_init_error.
 * k1520_machine_type() = 7.  `k1520_create(K1520_MACHINE_PRINTER)` = SD 1157/264 mit IFSS.
 */
K1520_API K1520Handle k1520_create_printer(const char* geraet, const char* interface, const char* konfig);

/* ─── Drucker: Blatt, Kopf, Bedienfeld (Entwurf 49, WP3; additiv) ─────────────────────────────
 * Nur an einer Maschine vom Typ K1520_MACHINE_PRINTER; sonst liefern die Funktionen 0 bzw. -1.
 * Blatt: Punkte in Mechanikaufloesung, Bit 7 des ersten Bytes einer Zeile = linkester Punkt,
 * 1 = Punkt, (breite+7)/8 Bytes je Zeile.  x zaehlt Blattpixel (k1520_printer_geometry: Pixel je
 * Zoll), y Rasterzeilen; das Blatt waechst nach unten.  @p bahn 0 (SD 1157/264: nur eine Bahn). */

/** Tasten (k1520_printer_key): gedrueckt = 1 / losgelassen = 0.  ONLINE ist ein Pegel: Schalter. */
#define K1520_PRINTER_KEY_PV1   1   /* Papiervorschub Bahn 1 (nur offline wirksam) */
#define K1520_PRINTER_KEY_PV2   2   /* Papiervorschub Bahn 2 */
#define K1520_PRINTER_KEY_TEST  3   /* Selbsttest (nur offline) */
/* K6316 (nur dort): S1 ON/OFF-LINE (Taster), S2 LINE FEED vor, S3 LINE FEED rueck, S4 Belegauswurf, S5 Schneiden;
 * beim Netz-Ein gehalten starten sie die Testfunktionen (Handbuch 5.6: S5 Selbsttest Druck, S5+S4 ohne Druck,
 * S1 Lichtschrankentest, S2 Hexadezimaldarstellung, S3 Test der Vorsteckeinrichtung). */
#define K1520_PRINTER_KEY_K6316_S1 11
#define K1520_PRINTER_KEY_K6316_S2 12
#define K1520_PRINTER_KEY_K6316_S3 13
#define K1520_PRINTER_KEY_K6316_S4 14
#define K1520_PRINTER_KEY_K6316_S5 15
/* K6313 (nur dort, WP8c): Tasten 1..4 = ON/OFF LINE, LINE FEED vor, LINE FEED zurueck, FORM FEED (Zuordnung zu den Matrixzeilen
 * aus der Firmware, hardware.md §5); beim Netz-Ein gehalten starten LF/LF/FF die Testfunktionen. */
#define K1520_PRINTER_KEY_K6313_T1 21
#define K1520_PRINTER_KEY_K6313_T2 22
#define K1520_PRINTER_KEY_K6313_T3 23
#define K1520_PRINTER_KEY_K6313_T4 24
/** Schalter (k1520_printer_switch / _get). */
#define K1520_PRINTER_SW_ONLINE 0   /* 1 = online (Taste ONLINE: Pegel) */
#define K1520_PRINTER_SW_KOPF   1   /* 1 = Kopf dauernd angeschwenkt */
#define K1520_PRINTER_SW_LPI6   2   /* 1 = 6 lpi (8 Papierschritte je Zeile), 0 = 8 lpi (6) */
#define K1520_PRINTER_SW_PAPIER 3   /* 1 = Papier da, 0 = Papierende */
/* nur K6316 (SW_KOPF = Einstellhebel: 1 = Kopf angeschwenkt; SW_PAPIER wie oben): */
#define K1520_PRINTER_SW_HAUBE        4   /* 1 = vordere Abdeckhaube geschlossen */
#define K1520_PRINTER_SW_BETRIEBSART  5   /* Drehschalter: 0 Aufwickeln, 1 Schneiden, 2 Endlos (wird beim Netz-Ein gelesen) */
#define K1520_PRINTER_SW_BELEG_OBEN   6   /* 1 = Papier vor der oberen Lichtschranke des Vorsteckschachts (FSO) */
#define K1520_PRINTER_SW_BELEG_UNTEN  7   /* 1 = Papier vor der unteren Lichtschranke (FSU) */
#define K1520_PRINTER_SW_DIL_BASIS    16  /* K6316: DIL-Schalter S11..S26 = 16..31, 1 = Ein (geschlossen) */
/* nur K6313: DIL-Schalter 5-1, 5-2, 6-1 ... 18-2 = 32..59 (Index (paar-5)*2 + (n-1)), 1 = ON; ausserdem SW_PAPIER */
/* nur K6311 (V.24-Kassette): S1.1..S1.4 = 32..35, S2.1..S2.8 = 36..43, 1 = EIN (Manual K6311/K6312 Abschn. 7.3) */
#define K1520_PRINTER_SW_K6313_DIL_BASIS 32
/* nur SD 1157 (Schalter am Geraet, die die Firmware liest): */
#define K1520_PRINTER_SW_FORMULAR1    8   /* Formularlaenge Bahn 1 (BCH.5..4): 0 = 4", 1 = 6", 2 = 8", 3 = 12" */
#define K1520_PRINTER_SW_FORMULAR2    9   /* Formularlaenge Bahn 2 (BCH.7..6) */
#define K1520_PRINTER_SW_BLOCK_6F     10  /* Schalterblock 6FH (Byte; D1 OPR, D3 HDUPL, D4 EXT/ETX, D5 8-Bit) */
#define K1520_PRINTER_SW_BLOCK_3A     11  /* PIO 3 A (Byte, Bit 1..7: Stoppbits, Paritaet, Baud; Bit 0 folgt der Schnittstelle) */
/** Lampen (k1520_printer_lamp): 1 = leuchtet. */
#define K1520_PRINTER_LAMP_ONLINE 0
#define K1520_PRINTER_LAMP_FEHLER 1
/* K6316: ONLINE = H5, FEHLER = H2, dazu TEST = H1, PAPIER = H3 (Papierende), H4 */
#define K1520_PRINTER_LAMP_TEST   2
#define K1520_PRINTER_LAMP_PAPIER 3
#define K1520_PRINTER_LAMP_H4     4
/* K6313: ONLINE = ON LINE, FEHLER = ERR, PAPIER = PE, dazu POW (Netz) */
#define K1520_PRINTER_LAMP_POW    5

/** Blattgroesse in Pixeln: *breite fest, *hoehe waechst.  1 = ok, 0 = kein Drucker/keine Bahn.
 *  Bahn 0 = Endlospapier; K6316: Bahn 1 = der Vorsteckbeleg (erst nach dem ersten k1520_printer_beleg_insert, bleibt nach dem
 *  Entnehmen zum Ansehen stehen; sheet_clear fasst ihn nicht an; sheet_version waechst auch ueber ein neues Einlegen hinweg). */
K1520_API int      k1520_printer_sheet_size(K1520Handle h, int bahn, int* breite, int* hoehe);
/** Versionszaehler des Blatts: aendert sich bei jedem neuen Punkt, bei Wachstum und beim Leeren. */
K1520_API uint64_t k1520_printer_sheet_version(K1520Handle h, int bahn);
/** @p n Zeilen ab @p y0 nach @p buf (@p cap Bytes); Rueckgabe = gelieferte Zeilen (0 = keine/kein Drucker). */
K1520_API int      k1520_printer_sheet_rows(K1520Handle h, int bahn, int y0, int n, uint8_t* buf, int cap);
/** Schnitte (K6316: Schneideinrichtung): Zeilen, in denen das Papier durchgeschnitten wurde, aufsteigend, bis @p cap
 *  Eintraege nach @p y; Rueckgabe = Zahl aller Schnitte (0 = keine/kein Drucker). */
K1520_API int      k1520_printer_sheet_cuts(K1520Handle h, int bahn, int* y, int cap);
/** Blatt leeren (Bahn bleibt, Papierlage bleibt). */
K1520_API int      k1520_printer_sheet_clear(K1520Handle h);
/** Gedruckter Text (Entwurf 49 §16): je Stueck eine Zeile `x0 TAB y0 TAB x1 TAB y1 TAB text LF` (Blattpixel, x1/y1 ausschliesslich,
 *  text UTF-8 in Leserichtung; aus den Zugriffen der Firmware auf den Zeichengenerator, nicht aus dem Raster).  Schreibt hoechstens
 *  @p cap Bytes nach @p buf (darf NULL sein) und liefert die noetige Laenge ohne abschliessende Null (0 = kein Text/kein Drucker).
 *  Bahn 0; andere Bahnen liefern 0. */
K1520_API int      k1520_printer_text(K1520Handle h, int bahn, char* buf, int cap);
/** Kopf: x in Blattpixeln (Wagenposition), y = Zeile der Nadel 1 bei der Papierlage von Bahn 0,
 *  *lauf = 1 solange der Wagen laeuft.  Zeiger duerfen NULL sein. */
K1520_API int      k1520_printer_head(K1520Handle h, int* x_pixel, int* y_zeile, int* lauf);
/** Raster: Pixel je Zoll in x und y, Zahl der Bahnen.  Zeiger duerfen NULL sein. */
K1520_API int      k1520_printer_geometry(K1520Handle h, int* x_je_zoll, int* y_je_zoll, int* bahnen);
/** Nadelanschlag: ein Anschlag setzt ein Rechteck von @p breite Pixeln x @p hoehe Zeilen (links oben = Anschlag),
 *  die Nadeln stehen @p teilung Zeilen auseinander.  Fuer die Darstellung (ein runder Punkt je Anschlag).
 *  Zeiger duerfen NULL sein; 0 = kein Drucker. */
K1520_API int      k1520_printer_dot(K1520Handle h, int* breite, int* hoehe, int* teilung);
/** Rasterer (ohne Handle, ohne Kernsperre; arbeitet auf einer KOPIE der Blattbits, Format wie k1520_printer_sheet_rows mit
 *  @p stride Bytes je Zeile): je Nadelanschlag ein runder, geglaetteter Punkt als Deckung 0..255 (255 = schwarz) in @p aus
 *  (@p aus_breite x @p aus_hoehe, @p aus_stride Bytes je Zeile; dunklere vorhandene Werte bleiben).  Lage: Blattkoordinate
 *  (@p ox, @p oy) = linke obere Rasterecke, @p sx/@p sy Rasterpixel je Blattpixel/-zeile, @p durchmesser in Rasterpixeln,
 *  Stempel @p punkt_breite x @p punkt_hoehe wie k1520_printer_dot.  Rueckgabe = Zahl der Punkte. */
K1520_API uint64_t k1520_printer_raster(const uint8_t* bits, int stride, int breite, int hoehe, int punkt_breite,
                                        int punkt_hoehe, double ox, double oy, double sx, double sy, double durchmesser,
                                        uint8_t* aus, int aus_stride, int aus_breite, int aus_hoehe);
/** Deckung (wie k1520_printer_raster) -> 1 Bit je Pixel: Bit 7 = linkes Pixel, 1 = Deckung >= @p schwelle; @p bit_stride
 *  Bytes je Zeile in @p bits.  Ohne Handle, ohne Kernsperre. */
K1520_API void     k1520_printer_raster_bits(const uint8_t* deckung, int stride, int breite, int hoehe, int schwelle,
                                             uint8_t* bits, int bit_stride);
K1520_API int      k1520_printer_key(K1520Handle h, int taste, int gedrueckt);
K1520_API int      k1520_printer_switch(K1520Handle h, int schalter, int wert);
/** Schalterstand: 0/1, -1 = kein Drucker/unbekannt. */
K1520_API int      k1520_printer_switch_get(K1520Handle h, int schalter);
/** Lampenstand: 0/1, -1 = kein Drucker/unbekannt. */
K1520_API int      k1520_printer_lamp(K1520Handle h, int lampe);

/** K6316, Vorsteckbeleg (hardware.md §11): Beleg von Hand in den Schacht stecken (Spitze hinter der oberen Lichtschranke).
 *  Masse in mm; 1 = ok, 0 = kein K6316 / es liegt schon einer im Schacht / unsinniges Mass.  Danach folgen FSO/FSU der Lage
 *  des Vorsteckmotors (BEZ/BAU/ZBV/ZBR der Firmware), Nadelanschlaege unter der Druckzeile gehen auf das Blatt der Bahn 1. */
K1520_API int      k1520_printer_beleg_insert(K1520Handle h, int laenge_mm, int breite_mm);
/** Beleg aus dem Schacht nehmen (FSO/FSU frei, das Blatt bleibt).  1 = K6316, 0 = sonst. */
K1520_API int      k1520_printer_beleg_remove(K1520Handle h);
/** Zustand des Belegs: eingelegt 0/1, u = Weg der Spitze hinter FSO in Vorsteckschritten (1/108 Zoll), laenge in Schritten,
 *  Breite in Blattpixeln (300 dpi), x_links = Linkskante in Pixeln des Endlospapier-Blatts, druck_y = Blattzeile der Nadel 1 auf dem
 *  Beleg-Blatt, solange der Beleg unter der Druckzeile liegt, sonst -1.  Zeiger duerfen NULL sein.  1 = K6316, 0 = sonst. */
K1520_API int      k1520_printer_beleg_state(K1520Handle h, int* eingelegt, int* u, int* laenge, int* breite_px, int* x_links, int* druck_y);

/**
 * @brief Reason the last k1520_create*() returned NULL ("" if none).
 *
 * A startup abort (e.g. missing/broken disk format catalog `formats.yaml`) yields
 * no handle, so the message cannot be fetched via k1520_last_error(). The returned
 * pointer stays valid until the next k1520_create*() call.
 */
K1520_API const char* k1520_last_init_error(void);

/**
 * @name ROM-Katalog der Drucker (WP9, Entwurf 49 §12; additiv)
 * Der Kern liest `data/drucker_roms.yaml` (Suchpfad: Umgebung K1520_PRINTER_ROMS -> share/k1520emu -> data/); die Oberflaeche liest
 * nichts selbst.  Reihenfolge = Reihenfolge der Datei.
 * @{
 */
/** Anzahl der Katalogeintraege; **-1**, wenn der Katalog fehlt oder fehlerhaft ist (Text: k1520_printer_rom_error). */
K1520_API int k1520_printer_rom_count(void);
/** Fehlertext des Katalogs (mit Datei, Zeile, Eintrag); "" wenn in Ordnung.  Zeiger gilt bis zum naechsten Aufruf dieser Funktion im selben Faden. */
K1520_API const char* k1520_printer_rom_error(void);
/** Felder fuer k1520_printer_rom_info. */
enum {
    K1520_PROM_SCHLUESSEL = 0,    /**< technischer Name, eindeutig */
    K1520_PROM_GRUNDGERAET = 1,   /**< sd1157 | k6316 | k6313 | k6314 | k6311 */
    K1520_PROM_TITEL = 2,
    K1520_PROM_PGM = 3,           /**< Etikett/Programmstand */
    K1520_PROM_INTERFACES = 4,    /**< Interface-Kassetten, an denen der Abzug laeuft: "v24,ifss" (kommagetrennt) */
    K1520_PROM_ZEICHENSATZ = 5,
    K1520_PROM_GUETE = 6,         /**< ok | unvollstaendig | defekt | unbekannt */
    K1520_PROM_HINWEIS = 7,
    K1520_PROM_VORGABE = 8,       /**< Interfaces, fuer die der Eintrag die Vorgabe des Grundgeraets ist ("v24,ifss", "" = keine) */
    K1520_PROM_SPEICHERKASSETTE = 9,  /**< Bezeichnung der Speicherkassette (EPROM-Satz + Zusatz-RAM) */
    K1520_PROM_HERKUNFT = 10,     /**< Beleg (Abzug unter doc/EPROMS), nur Anzeige */
    K1520_PROM_GROESSE = 11,      /**< Bytes der Daten als Dezimaltext */
    K1520_PROM_PLATINE = 12,      /**< Platine der Speicherkassette ("" = nicht belegt) */
    K1520_PROM_RAM = 13           /**< Zusatz-RAM der Speicherkassette ("" = nicht belegt) */
};
/** Feld @p feld des Eintrags @p index als Text; "" bei ungueltigem Index/Feld.  Zeiger gilt bis zum naechsten Aufruf im selben Faden. */
K1520_API const char* k1520_printer_rom_info(int index, int feld);
/** @} */

K1520_API void        k1520_destroy(K1520Handle h);
K1520_API void        k1520_reset(K1520Handle h);
K1520_API void        k1520_power_on(K1520Handle h);

/* ─── Execution ──────────────────────────────────────────────────────────── */
K1520_API int  k1520_run(K1520Handle h, int max_cycles);
K1520_API void k1520_stop(K1520Handle h);

/* ─── Framebuffer ────────────────────────────────────────────────────────── */
K1520_API const uint8_t* k1520_framebuffer(K1520Handle h);
K1520_API int            k1520_fb_width(K1520Handle h);
K1520_API int            k1520_fb_height(K1520Handle h);
K1520_API bool           k1520_fb_dirty(K1520Handle h);
/**
 * @brief Palette eines Farbbildes (Entwurf 55 K7).  0 = das Bild ist einfarbig (alle bisherigen
 *        Bestueckungen, Bytes wie gehabt); sonst die Zahl der Farben, und jedes Byte von
 *        k1520_framebuffer ist ein Index in die Palette.  @p rgb (0x00RRGGBB) wird nur bei
 *        @p cap >= Zahl gefuellt; NULL/0 fragt nur die Zahl ab.
 */
K1520_API int k1520_fb_palette(K1520Handle h, uint32_t* rgb, int cap);
K1520_API void           k1520_fb_clear_dirty(K1520Handle h);

/* ─── Console (CLI) mode ─────────────────────────────────────────────────── */
K1520_API void k1520_set_console_mode(K1520Handle h, bool enable);
K1520_API bool k1520_console_poll(K1520Handle h, int* x, int* y, char* ch);

/* ─── Keyboard ───────────────────────────────────────────────────────────── */
K1520_API void k1520_key_press(K1520Handle h, uint32_t keycode, bool shift, bool ctrl);
K1520_API void k1520_key_release(K1520Handle h, uint32_t keycode);
K1520_API void k1520_console_key(K1520Handle h, char c);
/**
 * @brief Zeitbasis der Tastenwiederholung: Echtzeit (true) oder Maschinentakte.
 *
 * Die echten Tastaturen (K7637, K7672) haben ihren eigenen Quarz.  Laeuft der
 * Rechner schneller als im Nenntakt, wiederholten sie in Maschinentakten
 * gezaehlt entsprechend frueher und schneller — bei 10 × kaeme schon ein
 * gewoehnlicher Anschlag mehrfach an.  Die Oberflaeche schaltet deshalb Echtzeit
 * ein; Vorgabe ist Maschinenzeit (wiederholbare Tests).  Fadensicher.
 */
K1520_API void k1520_set_key_repeat_realtime(K1520Handle h, bool realtime);
/**
 * @brief Zustand der Tastaturanzeigen — Bitbelegung je Tastaturmodell.
 *
 * **K8915 (K7672):** Abbild des Firmware-Registers 21H, nachgebildet Bit 3 =
 * Senden frei (an nach `DC1`, aus nach `DC3`) und Bit 0 = `ESC [?13h`/`l` [?].
 *
 * **A5120 (K7637):**
 *
 * Bit 0…4 = Funktionsanzeigen G00…G04 (der Rechner schaltet sie mit den fuenf
 * LED-Kommandos UM), Bit 5 = Fehleranzeige G53 — sie **blinkt**, solange das
 * Bit gesetzt ist —, Bit 7 = akustisches Signal laeuft (≈1 s).  Die
 * Betriebsanzeige E54 und die LOCK-Anzeige C99 stehen nicht darin: die eine
 * haengt an der Spannung, die andere am Umschaltfeststeller der Tastatur.
 *
 * **A5120 „alt“/KMBG (K7636):** Bit 0…3 = Wahllampen A58…D58, Bit 4 = INS MODE (E15),
 * Bit 5 = Fehlerlampe, Bit 6 = SHIFT/LOCK (C99), Bit 7 = akustisches Signal laeuft.
 */
K1520_API uint32_t k1520_keyboard_leds(K1520Handle h);
/**
 * @brief Sicherheitsstecker (Sicherheitsstecker) der K7637 (und, als Annahme, der K7636) stecken/ziehen (AP S3b, Entwurf 43).
 *
 * @param kennung 0 = keins (gezogen), 1..6 = Bedienerkennung (1 = Chefschalter, 2 = 1. Bedienebene,
 *                3 = 1+2, 4 = Stopfen 3, 5 = 1+3, 6 = 5. Bedienebene).
 * @param geraet_passt false = Geraetekennung stimmt nicht, alle Sonderleitungen bleiben High.
 * @return 0 = ok; -1 = keine A5120-Maschine; -2 = Kennung ungueltig.
 * Wirkt am Anfang des naechsten k1520_run; erzeugt die Codes der wechselnden Leitungen (A9H, AAH,
 * ABH) ueber die serielle Tastaturstrecke.  Kaltstart-Vorgabe: Konfigurationstext `sicherheitsstecker=N`.
 */
K1520_API int k1520_kbd_sicherheitsstecker_set(K1520Handle h, int kennung, bool geraet_passt);
/** @brief Gesteckter Sicherheitsstecker 0..6; -1 ohne A5120.  *geraet_passt (optional, darf NULL sein). */
K1520_API int k1520_kbd_sicherheitsstecker_get(K1520Handle h, bool* geraet_passt);
/**
 * @brief Welchen physischen K7637-Code erzeugt dieser Tastencode?
 *
 * Dieselbe Abbildung, die `k1520_key_press` benutzt — ohne Maschine und ohne
 * Seiteneffekt.  Gedacht fuer Tests und fuer die Fehlersuche an der Oberflaeche:
 * beantwortet „welche Taste der echten Tastatur spricht dieser Anschlag an?"
 * ohne den Umweg ueber einen laufenden Gast.  0 heisst: keine.
 */
K1520_API uint8_t k1520_translate_key(uint32_t keycode, bool shift, bool ctrl);

/* ─── Disk drives ────────────────────────────────────────────────────────── */
/** @brief Mount a disk image into a drive slot. */
K1520_API bool k1520_mount_disk(K1520Handle h, int drive,
                                const char* image_path,
                                const char* format_name,
                                bool write_protect);
/**
 * @brief Create a NEW disk and mount it.
 *
 * @p format_name NULL or "" → a genuinely BLANK (unformatted) disk in the geometry of
 * the *drive* (K5601 80×2, K5600.10 40×1, …), ready to be formatted by the guest OS —
 * including foreign systems such as UDOS that append data behind the data CRC.  A `.img`
 * target is rejected in that case (a raw sector image cannot express "unformatted");
 * use `.hfe` or `.dmk`.
 *
 * @p format_name set → a PRE-FORMATTED disk per catalog format (real IDAM/DATA/CRC,
 * 0xE5 data); `.img` is allowed then.
 *
 * Overwrites an existing file.  Returns false on error (see k1520_last_error).
 */
K1520_API bool k1520_create_disk(K1520Handle h, int drive,
                                 const char* image_path,
                                 const char* format_name,
                                 bool write_protect);
/**
 * @brief Save the mounted disk under a new name/container and re-bind to it.
 *
 * Container follows the extension (`.img` / `.hfe` / `.dmk`).  From then on all further
 * writes go (delayed) into the new file.  @p format_name is only needed for `.img`
 * (the other containers are self-describing) and is validated against the medium.
 */
K1520_API bool k1520_save_disk_as(K1520Handle h, int drive,
                                  const char* image_path,
                                  const char* format_name);
/** @brief True if the mounted disk may be saved as a raw sector image (.img). */
K1520_API bool k1520_disk_raw_compatible(K1520Handle h, int drive);
/** @brief Currently bound image file of a slot ("" = memory only / empty drive). */
K1520_API const char* k1520_disk_path(K1520Handle h, int drive);
/** @brief Container of the bound file ("img" | "hfe" | "dmk" | "cqm" | "td0" | "imd"; "" = none). */
K1520_API const char* k1520_disk_container(K1520Handle h, int drive);
/**
 * @brief Container metadata of the bound file (.cqm/.td0/.imd; "" otherwise).
 * @param key "type" | (.td0/.imd: "version" | "timestamp" | "comment" | "tracks" | "sectors" |
 *            "warnings", .td0 also "rate") | (.cqm: "description" | "label" | "comment" | "interleave" | "skew" |
 *            "cylinders" | "crc") (as k1520d_container_info of the DiskTool)
 */
K1520_API const char* k1520_disk_container_info(K1520Handle h, int drive, const char* key);
/**
 * @brief Catalog format DETECTED on the mounted disk ("" = unknown).
 *
 * The geometry detection of the k1520DiskTool (`GeometryProbe`), run over the medium
 * that is actually in the drive.  "" means *unknown* and covers all three cases the
 * GUI must treat alike: nothing mounted / no catalog format matches / two formats
 * match equally well.  A disk of unknown format must not be exported as `.img` —
 * the sector order would be guessed.  For a raw `.img` the format is not measured
 * but the one DECLARED at mount time.  See A5120Machine::detectedFormatName.
 */
K1520_API const char* k1520_disk_detected_format(K1520Handle h, int drive);
/**
 * @brief Operating notices about how the mounted disk had to be adapted to the drive.
 *
 * One line per restriction, separated by '\n'; "" = the disk fits as it is.  This is
 * NOT an error — the disk is mounted and readable, just translated (track pitch /
 * single-sided drive).  The GUI shows the lines in the drive box under the file name.
 */
K1520_API const char* k1520_disk_notice(K1520Handle h, int drive);

/**
 * @brief **Physische Diskette** aus einem echten Laufwerk am Greaseweazle anmelden.
 *
 * @p sync kommt aus @ref k1520s_create (core/api/k1520_sync_api.h) und wird von einem
 * fremden Arbeitsfaden bedient.  Es wird beim Anmelden **nichts gelesen** — Spuren
 * kommen einzeln, sobald der Gast sie anfasst.
 *
 * Ein Handle laesst sich nur EINMAL anmelden.
 *
 * @see doc/design/14_physische_diskette.md
 */
K1520_API bool k1520_mount_physical(K1520Handle h, int drive, K1520Sync sync,
                                    bool write_protect);
/** @brief Write pending changes of all drives to their files immediately. */
K1520_API bool k1520_flush_disks(K1520Handle h);
/** @brief Unmount disk image from a drive slot. */
K1520_API bool k1520_unmount_disk(K1520Handle h, int drive);

/* ─── Disk formats per drive ─────────────────────────────────────────────────
 * The built-in disk formats that geometrically fit the drive configured in a
 * slot (for the GUI format selection).  The drive-type default is index 0.
 * Returned name pointers stay valid until the next call on the same thread. */
/** @brief Number of built-in formats compatible with the drive in @p drive. */
K1520_API int         k1520_drive_format_count(K1520Handle h, int drive);
/** @brief Name of the @p index-th compatible format (NULL if out of range). */
K1520_API const char* k1520_drive_format_name(K1520Handle h, int drive, int index);
/** @brief Drive-type default format name for @p drive (what empty-create uses). */
K1520_API const char* k1520_drive_default_format(K1520Handle h, int drive);
/** @brief Human-readable description of a catalog format ("" if unknown). */
K1520_API const char* k1520_format_description(K1520Handle h, const char* name);
/** @brief Anzeigetitel eines Katalogformats (Katalogfeld `title`; "" = unbekannt/nicht gepflegt). */
K1520_API const char* k1520_format_title(K1520Handle h, const char* name);
/** @brief Marktbezeichnung der Kapazitaet ("800K", Katalogfeld `capacity`; "" = nicht gepflegt). */
K1520_API const char* k1520_format_capacity(K1520Handle h, const char* name);
/** @brief Echter Katalogname zu @p name (Alias aufgeloest); "" wenn unbekannt. */
K1520_API const char* k1520_format_resolve(K1520Handle h, const char* name);
/** @brief Colon-separated list of the loaded formats.yaml file(s) — diagnostics. */
K1520_API const char* k1520_formats_source(K1520Handle h);
/** @brief Return true if a disk image is mounted in the drive. */
K1520_API bool k1520_disk_active(K1520Handle h, int drive);
/** @brief Return true if mounted image is write protected. */
K1520_API bool k1520_disk_write_protected(K1520Handle h, int drive);
/** @brief Return true while the drive LED should be lit (drive selected or motor on). */
K1520_API bool k1520_disk_led(K1520Handle h, int drive);
/** @brief Return true while the drive's spindle motor is running (/LCK, port 0x18). */
K1520_API bool k1520_disk_motor(K1520Handle h, int drive);
/** @brief Return true while the read/write head is loaded (/HL, ctrl port A bit6). */
K1520_API bool k1520_head_loaded(K1520Handle h);
/** @brief Update mounted image write-protect state. */
K1520_API void k1520_set_write_protect(K1520Handle h, int drive, bool wp);

/* ─── Serial ports ───────────────────────────────────────────────────────── */
/* Alter Unterbau fuer Tests (Entwurf 19 §8): set_rx_cb liefert die Bytes, die der Gast
 * SENDET (cb == NULL meldet ab), send legt ein Byte in seinen Empfaenger.  Belegt ein
 * Transport oder der Rx/Tx-Loop die Schnittstelle, gehen beide ins Leere.
 * A5120: DFU = DFÜ/V.24 (K8025 A33-A), PRINTER = Drucker (A32-B);
 * K8915: DFU = DFÜ/IFSS2 (SIO2-A), PRINTER = Drucker/IFSS1 (SIO1-B). */
K1520_API void k1520_serial_set_rx_cb(K1520Handle h, K1520SerialPort port,
                                       K1520SerialCallback cb, void* ctx);
K1520_API void k1520_serial_send(K1520Handle h, K1520SerialPort port, uint8_t byte);

/* ─── Serielle Schnittstellen nach aussen (Entwurf 19 §8, AP-S6) ───────────────
 * Je Maschine eine Liste einstellbarer Schnittstellen (Index = Reihenfolge der Karten,
 * A5120: 0 DFÜ/V.24, 1 DFÜ/IFSS, 2 Drucker; K8915: 0 Drucker/IFSS1, 1 V.24, 2 DFÜ/IFSS2).
 * Die Betriebsart (Telnet / RFC 2217 / Datei / Raw-TCP) laeuft in einem eigenen I/O-Faden des
 * Kerns; die GUI FRAGT AB
 * (k1520_serial_status), es gibt keinen Rueckruf aus dem I/O-Faden.  Alle Funktionen duerfen
 * aus jedem Faden gerufen werden, auch waehrend k1520_run() laeuft.
 *
 * Regel fuer `groesse` (ABI-Erweiterung ohne Bruch): der Aufrufer setzt vor dem Aufruf
 * `groesse = sizeof(Struktur)` seiner Fassung des Headers.
 *   - Ausgabestrukturen (Info, Status): der Kern schreibt nur so viele Bytes, wie `groesse`
 *     angibt (nie ueber das Ende), und traegt in `groesse` die Zahl der tatsaechlich
 *     geschriebenen Bytes zurueck.  `groesse` < 4 → false, nichts geschrieben.
 *   - Eingabestruktur (Konfig): Felder jenseits von `groesse` behalten ihren aktuellen Wert;
 *     `groesse` < 4 → false.
 * Zeichenketten: UTF-8, nullterminiert, bei zu kleinem Feld an einer Zeichengrenze
 * abgeschnitten.  Aufzaehlungen sind `int` (Zahlenwerte = Entwurf 19 §8). */
/* K1520_SER_RAW: blanker TCP-Strom ohne Telnet-Verhandlung, jedes Byte unveraendert (auch FFH). */
typedef enum { K1520_SER_TELNET = 0, K1520_SER_RFC2217 = 1, K1520_SER_DATEI = 2,
               K1520_SER_RAW = 3 } K1520SerBetriebsart;
typedef enum { K1520_SER_SERVER = 0, K1520_SER_CLIENT = 1 } K1520SerRolle;
typedef enum { K1520_SER_AUS = 0, K1520_SER_VERBINDET, K1520_SER_LAUSCHT,
               K1520_SER_VERBUNDEN, K1520_SER_FEHLER } K1520SerZustand;
typedef enum { K1520_HOST_UNGUELTIG = 0, K1520_HOST_IPV4, K1520_HOST_IPV6,
               K1520_HOST_NAME } K1520HostArt;

typedef struct {
    uint32_t groesse;
    char     name[32];
    char     stecker[8];
    bool     v24;                       /* Steuerleitungen RTS/CTS/DTR/DSR/DCD vorhanden */
    int      taktquellen;               /* 0 = fester Takt; sonst Zahl der Eintraege (max. 4) */
    char     taktquelle_name[4][32];
} K1520SerInfo;

typedef struct {
    uint32_t groesse;
    int      betriebsart;               /* K1520SerBetriebsart */
    int      rolle;                     /* K1520SerRolle */
    char     host[256];
    uint16_t port;                      /* 1..65535; 0 wird von k1520_serial_configure abgewiesen */
    bool     loop, rtscts_bruecke, xonxoff;
    int      taktquelle;
    char     datei[1024];
} K1520SerKonfig;

typedef struct {
    uint32_t groesse;
    int      zustand;                   /* K1520SerZustand */
    uint16_t port_aktiv;                /* Server: tatsaechlicher Port */
    char     gegenstelle[96];
    char     meldung[160];
    uint32_t baud_nenn;
    uint8_t  daten, paritaet, stopp_halbe;
    bool     format_gueltig;
    uint32_t baud_gegenseite;           /* RFC 2217; 0 = unbekannt */
    bool     baud_abweichend;
    bool     rts, cts, dtr, dsr, dcd;
    uint64_t bytes_gesendet, bytes_empfangen;
    uint32_t puffer_senden, puffer_empfangen;
    uint16_t port_vorschlag;            /* freier Port, wenn der eingestellte belegt war (start_auto) */
    int      rolle, betriebsart;
    uint32_t versuche;                  /* Client: Versuche seit dem letzten Verbinden */
    /* AP-S11: Format und Steuerleitungen der Gegenseite (nur RFC 2217; Telnet/Datei: nichts
     * bekannt).  Rolle Server (Gegenseite = Client): Format = zuletzt GEWUENSCHTE Werte
     * (SET-DATASIZE/-PARITY/-STOPSIZE); Leitungen = RTS, DTR des Clients (ab dem ersten
     * SET-CONTROL der jeweiligen Leitung).  Rolle Client (Gegenseite = Server): Format =
     * Antwort des Servers auf unsere SET-*; Leitungen = CTS, DSR, DCD, RI aus
     * NOTIFY-MODEMSTATE (ab der ersten Meldung).  Was die Rolle nicht liefert, bleibt in
     * leitungen_gegenseite_bekannt aus. */
    uint8_t  daten_gegenseite;          /* 5..8; 0 = unbekannt */
    uint8_t  paritaet_gegenseite;       /* K1520_SER_PAR_*; nur mit format_gegenseite_bekannt */
    uint8_t  stopp_halbe_gegenseite;    /* halbe Stoppbits (2, 3, 4); 0 = unbekannt */
    bool     format_gegenseite_bekannt; /* alle drei Formatfelder bekannt */
    bool     format_abweichend;         /* Format bekannt und != Format des Gastes (ohne Baud) */
    uint8_t  leitungen_gegenseite;      /* Bitmaske K1520_SER_L_*; nur Bits aus ..._bekannt */
    uint8_t  leitungen_gegenseite_bekannt;  /* Bitmaske: welche Leitungen die Rolle kennt */
} K1520SerStatus;

/* Paritaet der Gegenseite (paritaet_gegenseite) */
#define K1520_SER_PAR_KEINE 0
#define K1520_SER_PAR_UNGERADE 1
#define K1520_SER_PAR_GERADE 2
#define K1520_SER_PAR_MARK 3
#define K1520_SER_PAR_SPACE 4
/* Bits von leitungen_gegenseite(_bekannt) */
#define K1520_SER_L_RTS 0x01
#define K1520_SER_L_DTR 0x02
#define K1520_SER_L_CTS 0x04
#define K1520_SER_L_DSR 0x08
#define K1520_SER_L_DCD 0x10
#define K1520_SER_L_RI  0x20

/** @brief Zahl der einstellbaren Schnittstellen (0 bei einer Maschine ohne). */
K1520_API int  k1520_serial_count(K1520Handle h);
K1520_API bool k1520_serial_info(K1520Handle h, int i, K1520SerInfo* out);
/** @brief Name der @p i-ten FESTEN Schnittstelle (Tastatur-Zeilen; nicht einstellbar).
 *         false jenseits der Liste — so wird sie durchlaufen. */
K1520_API bool k1520_serial_fixed_name(K1520Handle h, int i, char* buf, int n);
/** @brief Einstellungen lesen (die zuletzt uebernommenen). */
K1520_API bool k1520_serial_get_config(K1520Handle h, int i, K1520SerKonfig* out);
/** @brief Einstellungen uebernehmen.  false (nichts uebernommen) bei: ungueltigem Index,
 *         Port 0 oder ungueltiger Betriebsart/Rolle/Taktquelle, oder wenn die Schnittstelle
 *         aktiv ist und ein gesperrtes Feld (Betriebsart, Rolle, Host, Port, Datei) geaendert wird. */
K1520_API bool k1520_serial_configure(K1520Handle h, int i, const K1520SerKonfig* k);
/** @brief Start von Hand: Server mit Portsuche, Client im Dauerversuch, Datei ueberschreibend. */
K1520_API bool k1520_serial_start(K1520Handle h, int i);
/** @brief Wiederaufnahme beim Programmstart: Server NUR auf dem eingestellten Port (belegt →
 *         false, Status AUS mit `port_vorschlag`), Datei anhaengend. */
K1520_API bool k1520_serial_start_auto(K1520Handle h, int i);
K1520_API void k1520_serial_stop(K1520Handle h, int i);
K1520_API bool k1520_serial_status(K1520Handle h, int i, K1520SerStatus* out);
/** @brief Host-Feld klassifizieren (K1520HostArt). */
K1520_API int  k1520_serial_classify_host(const char* host);

/* Monitor (Fehlersuche): was an der Schnittstelle geschah, in Maschinenzeit.  Der Kern zeichnet
 * immer auf (Ring zu 8192 Eintraegen je Schnittstelle); abgefragt wird ab einer laufenden Nummer.
 * Eine Luecke in `nr` heisst: vom Ring ueberschrieben. */
typedef enum { K1520_MON_GESENDET = 0,    /* wert = Byte, Rechner/Drucker -> Leitung */
               K1520_MON_EMPFANGEN = 1,   /* wert = Byte, Leitung -> Gast (zugestellt) */
               K1520_MON_VERFALLEN = 2,   /* wert = Byte, gesendet ohne Verbindung */
               K1520_MON_LEITUNGEN = 3,   /* wert = K1520_SER_L_* (RTS DTR CTS DSR DCD) | K1520_MON_L_BRK */
               K1520_MON_VERBINDUNG = 4,  /* wert 1 verbunden, 0 getrennt, 2 Loop an, 3 Loop aus */
               K1520_MON_HALT = 5,        /* Empfang zum Gast: 0 frei, 1 XOFF des Gastes, 2 RTS des Gastes weg */
               K1520_MON_FORMAT = 6       /* wert = (daten-5) | paritaet<<2 | (stopp_halbe-2)<<4 | gueltig<<7,
                                             zusatz = Baud */
} K1520MonArt;
#define K1520_MON_L_BRK 0x80

typedef struct {
    uint64_t nr;          /* laufende Nummer ab 0 */
    uint64_t mikros;      /* Maschinenzeit in Mikrosekunden (nach dem Nenntakt der Schnittstelle) */
    uint32_t zusatz;
    uint8_t  art;         /* K1520MonArt */
    uint8_t  wert;
} K1520SerEreignis;

/** @brief Monitor-Eintraege der Schnittstelle @p i mit Nummer >= @p ab (aelteste zuerst), hoechstens
 *         @p max.  Rueckgabe = Anzahl (0 bei ungueltigem Index).  Jeder Faden. */
K1520_API int  k1520_serial_monitor(K1520Handle h, int i, uint64_t ab, K1520SerEreignis* out, int max);

/* ─── A5120.16: Erweiterungsmodul EM064/EM256 mit U8001 ─────────────────────
 * doc/design/17_a5120_16.md (S4/S5).  Ohne EM (k1520_create/_configured) liefern
 * alle k1520_em_* „nichts": Variante "", LEDs aus, Zustand false. */

/**
 * @brief Wie k1520_create_configured, zusaetzlich mit Erweiterungsmodul.
 *
 * @param em  "none" / NULL / "" = A5120 ohne EM, "em064" (U8002, 64 KB),
 *            "em256" (U8001, 256 KB) = A5120.16, "em1024" (1 MB, Neuentwicklung),
 *            "em1024+mapper" (EM1024 mit Seitenabbildung/Schutz, Entwurf 52), "em1024+mapper+4m" (dazu 4 MB).  Unbekannter Name → NULL
 *            (Grund in k1520_last_init_error).
 */
K1520_API K1520Handle k1520_create_with_em(K1520MachineType type,
                                           const char* drive0, const char* drive1,
                                           const char* drive2, const char* drive3,
                                           const char* em);
/** @brief Bestueckung: "" (kein EM), "em064", "em256" oder "em1024". */
K1520_API const char* k1520_em_variant(K1520Handle h);
/** @brief true, wenn die EM1024 mit Mapper bestueckt ist (`em1024+mapper`); sonst (auch ohne EM) false. */
K1520_API bool k1520_em_mapper(K1520Handle h);
/** @brief LED V1 der Steuerkarte — zeigt RAMEN (nicht den Paritaetsfehler). */
K1520_API bool k1520_em_led_v1(K1520Handle h);
/** @brief LED V2 der Steuerkarte — leuchtet im 8-Bit-Mode (FF A29). */
K1520_API bool k1520_em_led_v2(K1520Handle h);
/** @brief true im 16-Bit-Mode (FF A29 zurueckgesetzt, der U8001 hat den Bus). */
K1520_API bool k1520_em_mode16(K1520Handle h);

/** Zustand von U8001 und Steuerkarte (Momentaufnahme, nur lesen). */
typedef struct {
    uint16_t r[14];          /* R0..R13 (ungebankt) */
    uint16_t r14[2];         /* R14 [0] = Normal, [1] = System */
    uint16_t r15[2];         /* R15 [0] = Normal, [1] = System */
    uint16_t fcw;
    uint16_t pc;
    uint16_t psap_seg;       /* wie LDCTL PSAPSEG */
    uint16_t psap_off;
    uint16_t refresh;
    uint8_t  pc_seg;
    uint8_t  model;          /* 1 = U8001 (Z8001), 2 = U8002 */
    uint64_t cycles;         /* Takte des U8001 */
    /* Zustand der CPU */
    bool     in_reset, halted, stopped, bus_ack, mo_active;
    /* Steuerkarte */
    bool     mode8;          /* FF A29: 1 = 8-Bit-Mode */
    bool     ramen, tren, trq8, busrq16, stop16, reset16, vi_pending, nvi, parity_error;
    uint8_t  a33, a35, status8, vector8, a53, segment, seg_mode, reserved;
} K1520EmState;

/** @brief sizeof(K1520EmState) — damit die Bindung ihren Aufbau pruefen kann. */
K1520_API int  k1520_em_state_size(void);
/** @brief Zustand lesen; false ohne EM (dann bleibt @p out unveraendert). */
K1520_API bool k1520_em_state(K1520Handle h, K1520EmState* out);

/* ─── RAM-Floppy RAF 128/512/2M (doc/design/22_raf512.md §6) ────────────────
 * Bestueckung nach dem Anlegen, VOR dem ersten k1520_run/k1520_reset; A5120
 * (auch A5120.16), K8915 und PRG 710/710-1.  Ohne RAF: Variante "", peek 0xFF,
 * load/save false. */

/** @brief Steckt eine RAF auf 88H/89H.  @p typ "raf128"/"raf512"/"raf2m";
 *  NULL/""/"none" = keine (true, ohne Karte).  Unbekannter Typ oder zu spaet:
 *  false, Grund in k1520_last_init_error. */
K1520_API bool        k1520_raf_install(K1520Handle h, const char* typ);
/** @brief "" = keine RAF, sonst "raf128"/"raf512"/"raf2m". */
K1520_API const char* k1520_raf_variant(K1520Handle h);
/** @brief Byte an linearer Adresse des RAF-Inhalts (Test/Debug). */
K1520_API uint8_t     k1520_raf_peek(K1520Handle h, uint32_t adr);
/** @brief Stand-by-Ablage laden; false ohne RAF oder bei Groesse != Kapazitaet. */
K1520_API bool        k1520_raf_load(K1520Handle h, const char* pfad);
/** @brief Inhalt als Rohdatei sichern; false ohne RAF. */
K1520_API bool        k1520_raf_save(K1520Handle h, const char* pfad);

/* ─── RAM-Floppy mit Speicherfenster (doc/design/55_k1520_karten.md) ────────
 * NANOS-RAF 256K (1 bis 4 Karten), OSS 062-8471 (48 KB, ohne Stand-by-Ablage) oder
 * MKD256 (256/512 KB, Tor 88H).  Bestueckung nach dem Anlegen, VOR dem ersten
 * k1520_run/k1520_reset; nur A5120/A5130/K8924.  Ohne Karte: Variante "", Groesse 0,
 * Basis -1, peek 0xFF, load/save false. */

/** @brief Steckt @p typ ("nanos1".."nanos4", "oss", "mkd256", "mkd512"; NULL/""/"none" = keine, true ohne Karte).
 *  @p basis erstes E/A-Tor, -1 = Vorgabe (NANOS C0H, weitere Karten +8).  Unbekannter Typ,
 *  belegtes Tor, falsche Maschine oder zu spaet: false, Grund in k1520_last_init_error. */
K1520_API bool        k1520_ramfloppy_install(K1520Handle h, const char* typ, int basis);
/** @brief "" = keine, sonst der Typ. */
K1520_API const char* k1520_ramfloppy_variant(K1520Handle h);
/** @brief Kapazitaet in Byte (0 ohne Karte). */
K1520_API uint32_t    k1520_ramfloppy_size(K1520Handle h);
/** @brief Erstes E/A-Tor oder -1 ohne Karte. */
K1520_API int         k1520_ramfloppy_basis(K1520Handle h);
/** @brief Byte an linearer Adresse des Inhalts (Test/Debug). */
K1520_API uint8_t     k1520_ramfloppy_peek(K1520Handle h, uint32_t adr);
/** @brief Stand-by-Ablage laden; false ohne Karte oder bei Groesse != Kapazitaet. */
K1520_API bool        k1520_ramfloppy_load(K1520Handle h, const char* pfad);
/** @brief Inhalt als Rohdatei sichern; false ohne Karte. */
K1520_API bool        k1520_ramfloppy_save(K1520Handle h, const char* pfad);

/* ─── K3521.30, akkugepuffertes 4-KB-RAM (Entwurf 33 N10b) ───────────────────
 * Gesteckt ueber den Konfigurationstext von k1520_create_a5120_text (k3521=…).  Ohne Karte
 * (und an anderen Maschinen): basis -1, peek 0xFF, die Schreibaufrufe false. */

/** @brief Startadresse der K3521 (0000H..F000H) oder -1 ohne Karte. */
K1520_API int         k1520_k3521_basis(K1520Handle h);
/** @brief Ablagedatei binden: existiert sie, wird sie geladen (genau 4096 Byte, sonst false +
 *  k1520_last_init_error), sonst entsteht sie beim Zurueckschreiben (nach 0,5 s Schreibpause
 *  Maschinenzeit, bei k1520_k3521_flush und beim Zerstoeren des Handles). */
K1520_API bool        k1520_k3521_datei(K1520Handle h, const char* pfad);
/** @brief Sofort zurueckschreiben; true auch, wenn nichts zu tun ist; false ohne Karte/bei Fehler. */
K1520_API bool        k1520_k3521_flush(K1520Handle h);
/** @brief Byte des Karteninhalts (Offset 0..4095); 0xFF ohne Karte/ausserhalb. */
K1520_API uint8_t     k1520_k3521_peek(K1520Handle h, uint16_t offset);
/** @brief /SUE (Akku leer): 1/0, -1 ohne Karte.  Nur ein Zustand, nirgends verdrahtet. */
K1520_API int         k1520_k3521_sue(K1520Handle h);
/** @brief /SUE setzen/loeschen (Test/Oberflaeche); false ohne Karte.  Der Inhalt bleibt. */
K1520_API bool        k1520_k3521_akku_leer(K1520Handle h, int leer);

/* Mehrere Karten (N10h): bis zu 4 K3521, im Konfigurationstext mit '+' verbunden
 * (`k3521=8000+9000`; das Komma trennt dort schon die Schluessel).  Die Funktionen oben meinen
 * Karte 0; die mit `_n` nehmen den Index 0..anzahl-1 (ausserhalb: -1 / 0xFF / false). */
K1520_API int         k1520_k3521_anzahl(K1520Handle h);
K1520_API int         k1520_k3521_basis_n(K1520Handle h, int n);
K1520_API bool        k1520_k3521_datei_n(K1520Handle h, int n, const char* pfad);
K1520_API bool        k1520_k3521_flush_n(K1520Handle h, int n);
K1520_API uint8_t     k1520_k3521_peek_n(K1520Handle h, int n, uint16_t offset);
K1520_API int         k1520_k3521_sue_n(K1520Handle h, int n);
K1520_API bool        k1520_k3521_akku_leer_n(K1520Handle h, int n, int leer);

/* ─── AUP 062-8531, Tastaturteil (Entwurf 33 N10c, core/cards/aup/aup.h) ─────────────────────
 * Nur A5120: E/A 40H-43H, vom Gast abgefragt (kein Interrupt).  Gesteckt ueber `aup=1` im
 * Konfigurationstext von k1520_create_a5120_text oder k1520_aup_install (nach dem Anlegen, VOR
 * dem ersten k1520_run/k1520_reset).  Kennungen (Vertrag): @p tastatur 0 = K7633
 * (Terminaltastatur), 1 = Kundentastatur; @p pos = Matrixposition des Belegs (K7633 00H-47H,
 * Kundentastatur 38H-47H).  Schluesselschalter SS1/SS2 = K7633-Position 00H/01H (Code AAH/A9H).
 * Ohne Karte: false / -1 / 0. */

/** @brief AUP stecken; false + Grund in k1520_last_init_error (Maschine, Zeitpunkt, Tor belegt). */
K1520_API bool        k1520_aup_install(K1520Handle h);
K1520_API bool        k1520_aup_installed(K1520Handle h);
/** @brief Wie k1520_aup_install, mit Sonderschnittstelle (N10d): CTC B0H-B3H + SIO B4H-B7H, Kette
 *  hinter der K8025, SIO-Kanal B als letzter serieller Anschluss (k1520_serial_*: Index 3, mit K7636 Index 4 -
 *  dort ist Index 3 der IFSS-Zusatzkanal X4).  Ansprechen ueber den Namen, nicht ueber die Nummer. */
K1520_API bool        k1520_aup_install_sonder(K1520Handle h);
/** @brief Steckt die AUP MIT Sonderschnittstelle?  false ohne Karte. */
K1520_API bool        k1520_aup_sonder(K1520Handle h);
/** @brief Taste druecken (@p gedrueckt != 0) oder loesen (fadensicher); false ohne Karte oder
 *  wenn an der Position keine Taste ist. */
K1520_API bool        k1520_aup_taste(K1520Handle h, int tastatur, int pos, int gedrueckt);
/** @brief Schluesselschalter @p n (1 = SS1, 2 = SS2) ein/aus; JEDE Drehung (ein und aus) sendet seinen Code. */
K1520_API bool        k1520_aup_schluessel(K1520Handle h, int n, int an);
/** @brief Stellung des Schluesselschalters: 1/0; -1 ohne Karte oder bei falschem @p n. */
K1520_API int         k1520_aup_schluessel_stand(K1520Handle h, int n);
/** @brief Zuletzt angenommenes Kommandobyte (OUT 43H; FFH nach Reset); -1 ohne Karte. */
K1520_API int         k1520_aup_kommando(K1520Handle h);
/** @brief Lampen, 1 = leuchtet: Bit 0 SEL, Bit 1 ALPHA, Bit 2 GET, Bit 3 Fehler (blinkend);
 *  -1 ohne Karte. */
K1520_API int         k1520_aup_lampen(K1520Handle h);
/** @brief Fortlaufender Zaehler der Hupensignale (Oberflaeche bildet die Differenz); 0 ohne Karte. */
K1520_API uint32_t    k1520_aup_hupe(K1520Handle h);
/** @brief Code einer Position laut AUP-EPROM-Tabelle (@p alpha != 0: K7633 "mit Alpha");
 *  -1 = keine Taste, 0 = Taste ohne Code.  Ohne Handle. */
K1520_API int         k1520_aup_code(int tastatur, int pos, int alpha);
/** @brief Positionsname (K7633 "A10", "SS1"; Kundentastatur "0".."9", "F3D"/"F3F"); "" = keine Taste. */
K1520_API const char* k1520_aup_tastenname(int tastatur, int pos);

/* ─── Debug ──────────────────────────────────────────────────────────────── */
/** @brief Read memory through the machine bus for diagnostics. */
K1520_API uint8_t     k1520_mem_read(K1520Handle h, uint16_t addr);
/** @brief Write memory through the machine bus for diagnostics. */
K1520_API void        k1520_mem_write(K1520Handle h, uint16_t addr, uint8_t data);
/**
 * @brief PC and SP of a CPU of the A5120 for diagnostics (additive).
 *
 * @p cpu 0 = ZVE1 (main Z80), 1 = ZVE2 (DMA Z80).  Used by the hardware test group
 * (doc/design/40_hardware_testgruppe.md) to locate a guest stall without a debugger.
 * Not thread-safe (like mem_read).
 * @return false on other machines or an invalid @p cpu.
 */
K1520_API bool        k1520_debug_cpu(K1520Handle h, int cpu, uint16_t* pc, uint16_t* sp);
/**
 * @brief Load a binary file byte by byte into memory starting at @p addr (additive, all machines).
 *
 * Goes through the same path as k1520_mem_write (machine bus / CPU view, so on the MC80 it
 * is the currently selected segment, ROM areas ignore the writes).  Not thread-safe.
 * @return number of bytes written (>= 0), or a negative code:
 *         -1 invalid handle/arguments, -2 file cannot be opened, -3 file does not fit
 *         below 10000H (nothing is written in that case).
 */
K1520_API int         k1520_mem_load(K1520Handle h, uint16_t addr, const char* path);
/** @brief Read I/O port through the machine bus for diagnostics. */
K1520_API uint8_t     k1520_io_read(K1520Handle h, uint8_t port);
K1520_API const char* k1520_last_error(K1520Handle h);
K1520_API const char* k1520_version(void);

/* ─── Machine-neutral indicators (appended 2026-09-28, AP-E4b) ────────────────
 * Every machine answers these; the A5120 has no panel and no bell counter and
 * returns 0.  The K8915 mirrors its indicators at the end of each k1520_run(),
 * so they may be read from any thread. */
/** @brief K1520MachineType of the handle (0 = A5120, 1 = PRG 710/710-1, 2 = K8915, 3 = PC 1715). */
K1520_API int      k1520_machine_type(K1520Handle h);
/**
 * @brief Raw byte of the text screen memory (80 × 24, bit 7 = attribute/cursor),
 *        read directly from the screen card — NOT through the CPU view.
 *
 * On the K8915 the CPU view (k1520_mem_read) of the screen memory at 1000H is
 * covered by ZRE RAM as soon as port A8H bit0 is set; use this function to read
 * the screen.  0 for col/row outside 0…79 / 0…23 (PC 1715: 0…24, row 24 = CP/A status line; MC80: 0…24, text recovered from the bitmap).  Not thread-safe (like mem_read).
 */
K1520_API uint8_t  k1520_screen_char(K1520Handle h, int col, int row);
/**
 * @brief Front panel lamps: raw byte of the K8915 display latch at port 61H,
 *        ACTIVE LOW (bit4 read, bit5 write, bit6 ready, bit7 error; FFH after
 *        /RESET = all dark).  A5120: 0 (no panel — check k1520_machine_type).
 */
K1520_API uint8_t  k1520_panel_lamps(K1520Handle h);
/**
 * @brief Running count of bell tones (K8915: BEL received by the K7672).
 *        Never decreases; the GUI beeps on the difference.  A5120: 0.
 */
K1520_API uint32_t k1520_bell_count(K1520Handle h);
/**
 * @brief NMI button (K8915 front panel): one /NMI edge, delivered at the start of
 *        the next k1520_run().  No /RESET — memory map, SIO, CTC stay as they are.
 *        With the boot ROM mapped (A8H bit0 = 0) the ROM restarts its self-test
 *        (0066H); under SCPX RAM sits at 0066H and the CPU jumps there, exactly
 *        as on the device (not intercepted).  A5120: no effect (no NMI button).
 *        Thread-safe.
 */
K1520_API void     k1520_nmi(K1520Handle h);

/**
 * @brief Variante eines PRG-Handles: 0 = PRG 710, 1 = PRG 710-1; -1 bei anderer Maschine.
 */
K1520_API int      k1520_prg710_variant(K1520Handle h);
/**
 * @brief Bauform eines K8915-Handles: 0 = V3, 1 = Gen 2; -1 bei anderer Maschine.
 */
K1520_API int      k1520_k8915_generation(K1520Handle h);
/**
 * @brief Speicherverwaltung des PRG (Ports E8H/EAH), Diagnose fuer Debugger/Oberflaeche.
 * @param n      Seite 0…15 (A12–A15).
 * @param attr   E8H dieser Seite (unteres Halbbyte 0 oder 4 = OPS-RAM, sonst Systemkarte); darf NULL sein.
 * @param seite  EAH dieser Seite (physische OPS-Seite, 4 Bit); darf NULL sein.
 * @return false bei anderer Maschine oder n ausserhalb 0…15 (Ausgaben unberuehrt).
 */
K1520_API bool     k1520_prg710_page(K1520Handle h, int n, uint8_t* attr, uint8_t* seite);
/** @brief Freigabe-Register EBH (0 = Abbildung aus); -1 bei anderer Maschine. */
K1520_API int      k1520_prg710_freigabe(K1520Handle h);
/**
 * @brief ATP-Zusatz des PRG stecken (Entwurf 48, AP-B1): SIO C0H–C3H mit Kanalschleife,
 *        Anzeige F4H/F5H, Takt an CLK/TRG0/1 der CTC CCH–CFH.  Nur vor dem ersten
 *        Lauf/Reset; Vorgabe ungesteckt (UDOS/SCPX unveraendert, BS600 verlangt ihn).
 * @return false bei anderer Maschine, schon gesteckt oder nach dem ersten Lauf.
 */
K1520_API bool     k1520_prg710_atp_install(K1520Handle h);
/** @brief Steckt der ATP-Zusatz?  false auch bei anderer Maschine. */
K1520_API bool     k1520_prg710_atp_installed(K1520Handle h);
/**
 * @brief Zuletzt auf die Anzeige F4H/F5H geschriebene Werte und Zahl der Zugriffe.
 *        Ausgaben duerfen NULL sein.  false ohne ATP-Zusatz oder bei anderer Maschine.
 */
K1520_API bool     k1520_prg710_atp_display(K1520Handle h, uint8_t* f4, uint8_t* f5, uint32_t* anzahl);

/* ─── EPROMmer des PRG (ATP 590068, virtueller Sockel; doc/prg710/eprommer.md, AP-P7b) ───
 * Typ: 1 = U555 (1 KB, 2708-artig), 2 = U2716 (2 KB); 0 beim Einlegen = aus der Dateigroesse.
 * Andere Maschinen: false bzw. -1 bzw. "".  Thread-sicher (Sockel unter Sperre). */
/** @brief Rohes `.bin` einlegen (kuerzer = mit FFH aufgefuellt).  Fehlertext: k1520_eprom_error. */
K1520_API bool        k1520_eprom_insert(K1520Handle h, const char* path, int type);
/**
 * @brief PROM aus dem Speicher einlegen (Hinuebertragen auf eine neu erzeugte Maschine):
 *        @p len ≤ Groesse des Typs, @p path = gebundene Datei (NULL/""), @p modified = „geaendert“.
 */
K1520_API bool        k1520_eprom_insert_data(K1520Handle h, const uint8_t* data, int len, int type,
                                              const char* path, bool modified);
/** @brief Leeres (geloeschtes) PROM des Typs einlegen, ohne Datei. */
K1520_API bool        k1520_eprom_insert_blank(K1520Handle h, int type);
/** @brief PROM entnehmen (ungespeicherte Aenderungen gehen verloren). */
K1520_API bool        k1520_eprom_remove(K1520Handle h);
/** @brief Inhalt als `.bin` schreiben; NULL/"" = an die gebundene Datei.  Bindet neu. */
K1520_API bool        k1520_eprom_save(K1520Handle h, const char* path);
/** @brief UV-Loeschen (Bedienung): alles FFH. */
K1520_API bool        k1520_eprom_erase(K1520Handle h);
/** @brief Gesteckter Typ: 0 = Sockel leer, 1 = U555, 2 = U2716; -1 = kein EPROMmer. */
K1520_API int         k1520_eprom_type(K1520Handle h);
/** @brief Eingestellter Typ (ZRE-PIO 84H Bit 0): 1 = U555, 2 = U2716; -1 = kein EPROMmer. */
K1520_API int         k1520_eprom_selected_type(K1520Handle h);
/** @brief Steuerregister D4H (Bit 0+1 Programmierspannung, 2 Impuls, 3/4 Versorgung, 5–7 A8–A10); -1. */
K1520_API int         k1520_eprom_control(K1520Handle h);
/** @brief Inhalt nach @p buf (hoechstens @p len Byte); Rueckgabe = Groesse des PROM (0 = leer, -1). */
K1520_API int         k1520_eprom_read(K1520Handle h, uint8_t* buf, int len);
/** @brief Seit Einlegen/Speichern gebrannt oder geloescht. */
K1520_API bool        k1520_eprom_modified(K1520Handle h);
/** @brief Gebundene Datei ("" = keine). */
K1520_API const char* k1520_eprom_path(K1520Handle h);
/**
 * @brief Protokoll als Zeilen ("[  12.345 s] Text\n…").  @p only_new: nur Zeilen seit dem
 *        letzten Aufruf mit only_new (EIN Abnehmer, die Oberflaeche); sonst der ganze
 *        Ringpuffer (≤ 1000 Zeilen).
 */
K1520_API const char* k1520_eprom_log(K1520Handle h, bool only_new);
/** @brief Fehlertext des letzten fehlgeschlagenen insert/save (dieses Fadens). */
K1520_API const char* k1520_eprom_error(K1520Handle h);

/* ─── Lochband an der ADA K6022 (doc/design/23_lochstreifen.md, AP-P8b/AP-L1) ───
 * Leser daro 1210 (E4H–E7H) und Stanzer daro 1215 (E0H–E3H).  Ein Band ist eine Datei mit
 * den Bytes wie gestanzt.  Die Karte ist eine Option in jeder Maschine, gesteckt mit
 * k1520_ptape_install nach dem Anlegen, VOR dem ersten k1520_run/k1520_reset.  Alle
 * Funktionen sind thread-sicher; ohne gesteckte Karte: false/-1. */

/** @brief Steckt die K6022 auf E0H–E7H.  Zu spaet, doppelt oder Tor belegt: false,
 *  Grund in k1520_last_init_error. */
K1520_API bool     k1520_ptape_install(K1520Handle h);
/** @brief true = K6022 gesteckt. */
K1520_API bool     k1520_ptape_installed(K1520Handle h);

/** @brief Band (Datei, UTF-8-Pfad) in den Leser legen — ersetzt ein eingelegtes, Stellung auf Anfang. */
K1520_API bool     k1520_ptape_load(K1520Handle h, const char* path);
/** @brief Band aus dem Leser nehmen. */
K1520_API bool     k1520_ptape_eject(K1520Handle h);
/**
 * @brief Stand des Lesers.
 * @param inserted 1 = Band eingelegt; @param pos gelesene Bytes der Datei; @param len Laenge der
 *        Datei; @param at_end 1 = ganz durchgelaufen (STA Bandende).  Ausgaben duerfen NULL sein.
 */
K1520_API bool     k1520_ptape_reader_status(K1520Handle h, int* inserted, uint64_t* pos,
                                             uint64_t* len, int* at_end);
/** @brief Laenge des Stanzbandes in Bytes; -1 ohne Karte. */
K1520_API int64_t  k1520_ptape_punch_length(K1520Handle h);
/** @brief Stanzband in eine Datei schreiben (ueberschreibt); false bei Schreibfehler. */
K1520_API bool     k1520_ptape_punch_save(K1520Handle h, const char* path);
/** @brief Stanzband leeren — wie k1520_ptape_punch_new_tape (leert auch eine gebundene Datei). */
K1520_API bool     k1520_ptape_punch_clear(K1520Handle h);
/** @brief Stanzer ein/aus (Vorgabe ein; aus = kein END, der Treiber meldet C2). */
K1520_API bool     k1520_ptape_punch_enable(K1520Handle h, bool on);
/** @brief 1 = Stanzer ein, 0 = aus, -1 ohne Karte. */
K1520_API int      k1520_ptape_punch_enabled(K1520Handle h);

/* Bandformate (doc/design/23_lochstreifen.md §4, AP-L3).  Stabile Kennungen — nicht
 * umnummerieren (= lochstreifen::Format im Kern).  Die alten Funktionen oben arbeiten
 * im Format Roh. */
#define K1520_PTAPE_FMT_RAW   0   /* ein Byte je Sprosse (.ptp, .bin) */
#define K1520_PTAPE_FMT_IHEX  1   /* Intel HEX, Adresse = Bandposition (.hex, .ihx) */
#define K1520_PTAPE_FMT_ASCII 2   /* ASCII-Art, eine Zeile je Sprosse (.txt, .tape) */

/** @brief Grund des letzten gescheiterten install/load/bind/unbind/new_tape/flush/save
 *  (dieses Fadens); "" nach einem Erfolg.  Mit Zeilennummer, wenn der Inhalt nicht zum
 *  Format passt.  Braucht keine Karte. */
K1520_API const char* k1520_ptape_error(K1520Handle h);
/** @brief Format einer Datei aus ihrem INHALT erraten (Vorauswahl des Leser-Dialogs);
 *  -1, wenn sie nicht lesbar ist.  Ohne Handle. */
K1520_API int      k1520_ptape_detect_format(const char* path);
/** @brief Format nach der Endung von @p path (Vorauswahl des Stanzer-Dialogs); sonst
 *  K1520_PTAPE_FMT_RAW.  Ohne Handle, die Datei muss nicht existieren. */
K1520_API int      k1520_ptape_format_from_ext(const char* path);

/** @brief Band aus einer Datei im Format @p fmt in den Leser legen; false (+ k1520_ptape_error)
 *  bei unlesbarer Datei, unpassendem Inhalt, unbekanntem Format oder ohne Karte. */
K1520_API bool     k1520_ptape_load_fmt(K1520Handle h, const char* path, int fmt);
/** @brief Datei des eingelegten Bandes ("" = keins, ohne Karte ebenfalls ""). */
K1520_API const char* k1520_ptape_reader_file(K1520Handle h);
/** @brief Format des eingelegten Bandes; -1 ohne Karte. */
K1520_API int      k1520_ptape_reader_format(K1520Handle h);

/** @brief Stanzer an eine Datei im Format @p fmt binden (laufend mitgeschrieben, §5): eine
 *  vorhandene Datei ist der Anfang des Bandes, eine fehlende wird leer angelegt.  false
 *  (+ k1520_ptape_error; eine alte Bindung bleibt dann bestehen). */
K1520_API bool     k1520_ptape_punch_bind(K1520Handle h, const char* path, int fmt);
/** @brief Bindung loesen (zuvor zurueckschreiben; das Band bleibt im Speicher).  false ohne
 *  Karte oder wenn das Zurueckschreiben scheiterte (geloest wird trotzdem). */
K1520_API bool     k1520_ptape_punch_unbind(K1520Handle h);
/** @brief „Neues Band": Stanzband leeren, eine gebundene Datei sofort leer schreiben. */
K1520_API bool     k1520_ptape_punch_new_tape(K1520Handle h);
/** @brief Gebundene Datei sofort zurueckschreiben (sonst nach ≈ 0,5 s Stanzpause).  true
 *  auch ohne Bindung oder ohne Aenderung; false ohne Karte oder bei Schreibfehler. */
K1520_API bool     k1520_ptape_punch_flush(K1520Handle h);
/** @brief Gebundene Datei des Stanzers ("" = nicht gebunden, ohne Karte ebenfalls ""). */
K1520_API const char* k1520_ptape_punch_file(K1520Handle h);
/** @brief Format der Bindung; -1 ohne Karte. */
K1520_API int      k1520_ptape_punch_format(K1520Handle h);

/* ─── Kassette: AKB K5020 + zwei K5200 (Entwurf 29, AP K5; steckbar wie die K6022) ───────────
 * Gesteckt wird nach dem Anlegen, VOR dem ersten k1520_run/k1520_reset: A5120 (auch .16) 30H–37H,
 * K8915 D0H–D7H, PRG 710 30H–37H; am PC 1715 nur wenn die Tore frei sind (BWS 34H liegt dort).
 * @p drive ist 0 oder 1 (Geraete X3/X4).  Bandpositionen in µm der Seitenkoordinate; Seite 0 = A,
 * 1 = B.  Fehlertext in k1520_tape_error.  Ohne Karte: false / -1 / "". */
K1520_API bool     k1520_tape_install(K1520Handle h);
K1520_API bool     k1520_tape_installed(K1520Handle h);
/** @brief Grund des letzten gescheiterten k1520_tape_*-Aufrufs ("" nach Erfolg). */
K1520_API const char* k1520_tape_error(K1520Handle h);
/** @brief Kassettendatei (.k52) einlegen und BINDEN; gibt es sie nicht, entsteht eine leere.
 *  Aenderungen werden nach ≈ 0,5 s Schreibpause zurueckgeschrieben. */
K1520_API bool     k1520_tape_load(K1520Handle h, int drive, const char* path);
/** @brief Leere Kassette ohne Datei einlegen (nur im Speicher). */
K1520_API bool     k1520_tape_new(K1520Handle h, int drive);
/** @brief Kassette entnehmen (gebundene Datei wird vorher geschrieben); false, solange das
 *  Geraet reserviert ist oder das Band laeuft. */
K1520_API bool     k1520_tape_eject(K1520Handle h, int drive);
/** @brief Gebundene Datei sofort zurueckschreiben (true auch ohne Bindung). */
K1520_API bool     k1520_tape_flush(K1520Handle h, int drive);
/** @brief Gebundene Datei von @p drive ("" = keine). */
K1520_API const char* k1520_tape_file(K1520Handle h, int drive);
/** @brief Aktive Seite (0 = A, 1 = B); -1 ohne Karte/Kassette. */
K1520_API int      k1520_tape_side(K1520Handle h, int drive);
/** @brief Kassette wenden (nur bei stehendem, nicht reserviertem Geraet). */
K1520_API bool     k1520_tape_flip(K1520Handle h, int drive);
/** @brief Schreibschutz einer Seite setzen. */
K1520_API bool     k1520_tape_protect(K1520Handle h, int drive, int side, bool on);
/** @brief Schreibschutz einer Seite: 1/0; -1 ohne Karte/Kassette. */
K1520_API int      k1520_tape_protected(K1520Handle h, int drive, int side);
/** @brief Kopfstelle (µm) setzen; nur bei stehendem Band. */
K1520_API bool     k1520_tape_set_position(K1520Handle h, int drive, int64_t um);
/** @brief Zustand: eingelegt, Seite, Kopfstelle (µm), Bandlaenge (µm), Bloecke der aktiven Seite,
 *  Band bewegt sich (alle Zeiger optional); false ohne Karte. */
K1520_API bool     k1520_tape_status(K1520Handle h, int drive, int* loaded, int* side,
                                     int64_t* pos_um, int64_t* len_um, int* blocks, int* moving);
/** @brief Zahl der Bloecke (einschliesslich Bandmarken) einer Seite; -1 ohne Karte/Kassette. */
K1520_API int      k1520_tape_block_count(K1520Handle h, int drive, int side);
/** @brief Block i einer Seite: Startstelle (µm), Bytezahl, 1 = Bandmarke; false bei ungueltigem i. */
K1520_API bool     k1520_tape_block_info(K1520Handle h, int drive, int side, int i,
                                         int64_t* start_um, int* bytes, int* mark);
/** @brief Rohbytes von Block i (hoechstens @p cap); Rueckgabe = Blocklaenge, -1 ungueltig. */
K1520_API int      k1520_tape_block_data(K1520Handle h, int drive, int side, int i,
                                         uint8_t* buf, int cap);

/* ─── Terminals des P8000 (Entwurf 25 §10.9, P20d; andere Maschinen: 0 / -1 / false) ───────
 * Index i zaehlt die Terminals: am P8000 die Konsole tty1 (Kern- ODER Originalterminal, je nach
 * `terminal=`), an „P8000 Terminal" das Terminal selbst (i = 0).  80 × 24 Zellen, 0-basiert. */

/** @brief Zahl der Terminals (0 an Maschinen ohne). */
K1520_API int      k1520_term_count(K1520Handle h);
/** @brief Kanalnummer (ttyN) des Terminals i; -2 = eigenstaendiges Terminal (Leitung XB5 am Hub),
 *  -1 bei ungueltigem i. */
K1520_API int      k1520_term_tty(K1520Handle h, int i);
/** @brief Art des Terminals i: 0 = Kern-Terminal (P6), 1 = Originalterminal Typ 2; -1 ungueltig. */
K1520_API int      k1520_term_kind(K1520Handle h, int i);
/** @brief Zeichen der Zelle (Attributfeld = Leerzeichen); 0 ausserhalb oder bei ungueltigem i. */
K1520_API uint8_t  k1520_term_char(K1520Handle h, int i, int col, int row);
/** @brief Wirksames Attribut der Zelle (Bit 0 blink, 1 invers, 2 leer, 3 hell, 4 unterstrichen). */
K1520_API uint8_t  k1520_term_attr(K1520Handle h, int i, int col, int row);
/** @brief Zeile @p row als Text (80 Zeichen) nach @p buf (hoechstens @p cap-1 Zeichen + NUL);
 *  Rueckgabe = Laenge, 0 bei ungueltigem i/row. */
K1520_API int      k1520_term_text(K1520Handle h, int i, int row, char* buf, int cap);
/** @brief Cursor des Terminals; false bei ungueltigem i. */
K1520_API bool     k1520_term_cursor(K1520Handle h, int i, int* col, int* row);
/** @brief Betriebsart: 0 ADM31, 1 VT100, 2 = unbekannt (Originalterminal: Zustand der Firmware),
 *  -1 bei ungueltigem i. */
K1520_API int      k1520_term_mode(K1520Handle h, int i);
/** @brief Taste des Terminals (Qt-Code oder ASCII wie k1520_key_press); false bei ungueltigem i.
 *  Am Originalterminal wird sie ueber die K7673 getippt (Matrixdruck mit Haltezeit 80 ms +
 *  80 ms Pause, SHIFT/CTRL aus den Tabellen der Firmware); ohne Taste auf der K7673.09 (NL,
 *  LINE ERASE) ohne Wirkung. */
K1520_API bool     k1520_term_key(K1520Handle h, int i, uint32_t keycode, bool shift, bool ctrl);
/** @brief @p len Zeichen wie getippt senden ('\r'/'\n' = Return); false bei ungueltigem i. */
K1520_API bool     k1520_term_send(K1520Handle h, int i, const char* text, int len);

/** @brief Das ganze Bild des Terminals auf einmal (P16): 80 × 24 Zellen, zeilenweise, je Zelle 3 Byte —
 *  Zeichen (Attributfeld = Leerzeichen), wirksames Attribut (wie k1520_term_attr) und Flags
 *  (Bit 0 = mit Zeichensatz 2 geschrieben, Bit 1 = Attributfeld).  Ein Aufruf statt 3840, damit die
 *  Oberflaeche im Bildtakt abfragen kann.  Rueckgabe = 5760 bei ausreichendem @p cap, sonst 0
 *  (auch bei ungueltigem i). */
K1520_API int      k1520_term_snapshot(K1520Handle h, int i, uint8_t* buf, int cap);
/** @brief Zustand des Terminals: Bit 0 On-Line, 1 Video-Attribute an, 2 Programm-Mode, 3 Zeichensatz 2
 *  (SI/SO), 4 Caps lock; -1 bei ungueltigem i.  Originalterminal: nur Bit 3 (RS-Flipflop des ZG),
 *  Bit 4 (LED CAPS LOCK) und Bit 5 = 1 (Originalterminal). */
K1520_API int      k1520_term_flags(K1520Handle h, int i);
/** @brief Anzahl BEL des Terminals seit dem Einschalten (Piezophon); 0 bei ungueltigem i. */
K1520_API uint32_t k1520_term_bell_count(K1520Handle h, int i);

/* Nur Originalterminal (k1520_term_kind = 1; sonst 0 / false / -1): Pixelbild und Tastatur K7673. */

/** @brief Pixelbild des letzten Bildes (Firmware + 8275 + Zeichengenerator) nach @p buf: Breite ×
 *  Hoehe Byte zeilenweise (640 × 312), je Punkt 0 dunkel, 1 normal, 2 hell (Highlight).  @p breite
 *  /@p hoehe (duerfen NULL sein) erhalten die Groesse auch bei zu kleinem @p cap.  Rueckgabe =
 *  Bytezahl, 0 bei zu kleinem Puffer oder ohne Originalterminal. */
K1520_API int      k1520_term_framebuffer(K1520Handle h, int i, uint8_t* buf, int cap, int* breite, int* hoehe);
/** @brief Zahl der gezeigten Bilder seit dem Einschalten (62,8 Hz) — aendert sie sich nicht, ist das
 *  Pixelbild unveraendert. */
K1520_API uint32_t k1520_term_frame_count(K1520Handle h, int i);
/** @brief Taste der K7673-Matrix (Zeile 0–7, Spalte 0–15) druecken bzw. loslassen — gehalten, bis
 *  sie losgelassen wird (Wiederholung macht die Tastatur selbst).  Gleichwertig: k1520_key_press
 *  bzw. k1520_key_release mit `0x04000000 | Zeile << 8 | Spalte`. */
K1520_API bool     k1520_term_matrix_key(K1520Handle h, int i, int zeile, int spalte, bool gedrueckt);
/** @brief Wie k1520_term_matrix_key, die Taste ueber ihre Make-Folge (IBM-XT Satz 1, robotron-
 *  Belegung) gewaehlt: 1CH = RETURN, E048H = Pfeil hoch, …; false, wenn keine Taste sie sendet. */
K1520_API bool     k1520_term_scancode_key(K1520Handle h, int i, uint32_t scancode, bool gedrueckt);
/** @brief Make-Folge der Matrixtaste (wie k1520_term_scancode_key; 0 = keine Taste) — fuer das
 *  Tastaturbild der Oberflaeche, aus dem EPROM-Abzug der K7673.09 gelesen. */
K1520_API uint32_t k1520_term_matrix_scancode(K1520Handle h, int i, int zeile, int spalte);
/** @brief LEDs der K7673: Bit 0 ON/OFF, 1 CAPS LOCK, 2 MODE; -1 ohne Originalterminal. */
K1520_API int      k1520_term_leds(K1520Handle h, int i);

/** @brief Mitschrift der vom Rechner EMPFANGENEN Zeichen am Originalterminal ein-/ausschalten
 *  (Rohbytes; ausgeschaltet wird ein Rest verworfen).  false ohne Originalterminal. */
K1520_API bool     k1520_term_log_enable(K1520Handle h, int i, bool an);
/** @brief Holt die seit dem letzten Aufruf mitgeschriebenen Bytes nach @p buf (hoechstens @p cap;
 *  der Rest bleibt fuer den naechsten Aufruf).  Rueckgabe = Bytezahl, 0 = nichts/ungueltig. */
K1520_API int      k1520_term_log_read(K1520Handle h, int i, char* buf, int cap);

/* ─── Save-State des P8000 (P8KS v4) und des „P8000 Terminal" (P8TM v1), Entwurf 25 §10.2; andere
 * Maschinen: false.  Gesichert wird der
 * Maschinenzustand, nicht der Medieninhalt (Disketten und Platten vor dem Laden anschliessen). */

/** @brief Zustand in eine Datei schreiben; false bei Schreibfehler oder an anderen Maschinen. */
K1520_API bool        k1520_state_save(K1520Handle h, const char* path);
/** @brief Zustand laden — nur bei uebereinstimmender Konfiguration; sonst false, die Maschine
 *  bleibt unveraendert.  Grund: k1520_state_error. */
K1520_API bool        k1520_state_load(K1520Handle h, const char* path);
/** @brief Grund des letzten gescheiterten k1520_state_load ("" = keiner). */
K1520_API const char* k1520_state_error(K1520Handle h);

/* ─── Uhrenkarte des P8000 (Entwurf 38, AP R2b): die Uhr zaehlt in MASCHINENZEIT.
 * Zeiten sind Kalenderzeit als Unix-Sekunden kodiert (die Wanduhr, als waere sie UTC; Ortszeit bzw. UTC
 * wie konfiguriert).  *_zeit/*_startzeit liefern sie GASTSICHTIG (mit Jahresversatz), *_stellen* nehmen sie im
 * Jahr des Wirts (ohne Versatz, wie die Batteriedatei sie speichert).  Die Rechnung lebt im Kern (Startregel
 * max(Stand + Abwesenheit, Wirtszeit)); die Oberflaeche rechnet nicht nach. */

/** @brief Uhr wie der Gast sie sieht; -1 ohne Uhrenkarte oder an anderen Maschinen. */
K1520_API int64_t k1520_rtc_zeit(K1520Handle h);
/** @brief Uhr auf @p unix_wirt stellen (Jahr des Wirts; der Jahresversatz wirkt wie beim Lesen) und die
 *  Batteriedatei schreiben.  0 = ok, -1 ohne Uhrenkarte. */
K1520_API int      k1520_rtc_stellen(K1520Handle h, int64_t unix_wirt);
/** @brief Netz-Aus melden (Oberflaeche schaltet die Maschine aus): die Karte sichert Stand + Wirtszeit; beim naechsten
 *  k1520_power_on laeuft die Uhr um die Aus-Dauer weiter (Startregel).  0 = ok, -1 ohne Uhrenkarte. */
K1520_API int      k1520_rtc_netz_aus(K1520Handle h);
/** @brief OHNE Maschine: Zeit, mit der eine Karte mit dieser Batteriedatei JETZT starten wuerde, gastsichtig.
 *  @p zustandsdatei NULL/"" oder nicht vorhanden = Wirtszeit.  @p utc 0 = Ortszeit des Wirts. */
K1520_API int64_t k1520_rtc_startzeit(const char* zustandsdatei, int jahresversatz, int utc);
/** @brief OHNE Maschine: Batteriedatei auf @p unix_wirt (Jahr des Wirts) stellen.  0 = ok, -1 Fehler. */
K1520_API int      k1520_rtc_stellen_datei(const char* zustandsdatei, int64_t unix_wirt);

/* ─── Winchesterplatten am WDC (P8000, Entwurf 25 §10.9; andere Maschinen bzw. ohne WDC:
 * false / "") — Laufwerk 0–2, Abbild roh/LBA (Sektor Z/K/S bei ((Z·K+K)·S+S−1)·512). */

/** @brief Abbild an Laufwerk @p unit anschliessen.  @p wp = true wird abgewiesen (ein
 *  Winchesterlaufwerk hat keinen Schreibschutz).  Grund: k1520_hd_error. */
K1520_API bool        k1520_hd_mount(K1520Handle h, int unit, const char* path, bool wp);
/** @brief Neues Abbild des Typs @p typ ("K5504.50", "D5126", …; NULL/"" = K5504.50) anlegen
 *  — Datenbytes E5, Z0/K0/S1 = gueltiger PAR/BTT-Sektor — und anschliessen.  Mit dem Suffix
 *  ":unformatiert" ("K5504.50:unformatiert") entsteht ein Laufwerk wie neu: durchgehend E5,
 *  KEIN Parametersatz (WDC: "Error in PAR&BTT"; sa.format legt ihn an). */
K1520_API bool        k1520_hd_create(K1520Handle h, int unit, const char* path, const char* typ);
/** @brief Laufwerk loesen; geaenderte Spuren werden vorher zurueckgeschrieben. */
K1520_API bool        k1520_hd_unmount(K1520Handle h, int unit);
/** @brief Alle geaenderten Spuren sofort zurueckschreiben; false ohne Platte. */
K1520_API bool        k1520_hd_flush(K1520Handle h);
/** @brief Pfad des Abbilds an @p unit ("" = keins). */
K1520_API const char* k1520_hd_path(K1520Handle h, int unit);
/** @brief Zugriffslampe des Laufwerks (gewaehlt und in den letzten 0,1 s Maschinenzeit aktiv). */
K1520_API bool        k1520_hd_led(K1520Handle h, int unit);
/** @brief Grund des letzten gescheiterten k1520_hd_mount/k1520_hd_create. */
K1520_API const char* k1520_hd_error(K1520Handle h);
/** @brief Plattentyp, den das WDC-EPROM der Fassung @p firmware ("4.2" | "4.0.05" | "3.4.05")
 *  festlegt ("K5504.50"); "" bei 4.2 (laufwerksunabhaengig, PAR von der Platte) oder unbekannter
 *  Fassung.  Ohne Handle — eine Eigenschaft der Abzuege (P24). */
K1520_API const char* k1520_hd_rom_typ(const char* firmware);
/** @brief Dateinamenkuerzel eines Plattentyps ("K5504.50" → "k5504"); "" bei unbekanntem Typ.
 *  Plattenabbilder heissen `<name>.<kuerzel>.img` (P24). */
K1520_API const char* k1520_hd_typ_kuerzel(const char* typ);

/* ─── XT-Festplattenadapter: WD1002S-WX2 / OMTI auf E/A 40H-43H (doc/design/55_k1520_karten.md K9) ───
 * Nur A5120/A5130/K8924 (CP/A `hdsk=1`, Laufwerk H:).  Bestueckung nach dem Anlegen, VOR dem ersten
 * k1520_run/k1520_reset; nicht zusammen mit der AUP (gleiche Tore).  Kein Interrupt, kein Save-State.
 * Platte: Rohabbild Zylinder x Koepfe x 17 x 512 Byte (.img / .img.gz).  Geometrie: zylinder 0 = aus
 * der Abbildgroesse, koepfe 0 = 4.  Ohne Karte: false / "". */

/** @brief Steckt den Adapter; @p abbild = Plattenabbild ("" oder NULL = keine Platte).
 *  Fehler (Maschine, Zeitpunkt, Tor belegt, Abbild): false, Grund in k1520_xt_error. */
K1520_API bool        k1520_xt_install(K1520Handle h, const char* abbild, int zylinder, int koepfe);
K1520_API bool        k1520_xt_installed(K1520Handle h);
/** @brief Grund des letzten gescheiterten k1520_xt_*-Aufrufs. */
K1520_API const char* k1520_xt_error(K1520Handle h);
K1520_API bool        k1520_xt_image_mount(K1520Handle h, const char* pfad, int zylinder, int koepfe);
/** @brief Platte trennen (ausstehendes Schreiben sofort); false ohne Karte. */
K1520_API bool        k1520_xt_image_eject(K1520Handle h);
/** @brief Leere, UNFORMATIERTE Platte anlegen (zylinder 0 = 612, koepfe 0 = 4; .gz = gepackt); eine
 *  vorhandene Datei wird NICHT ueberschrieben.  @p h darf NULL sein. */
K1520_API bool        k1520_xt_image_create(K1520Handle h, const char* pfad, int zylinder, int koepfe);
/** @brief Pfad der eingelegten Platte ("" = keine). */
K1520_API const char* k1520_xt_image_path(K1520Handle h);
/** @brief Schreibschutz (Schreiben/Formatieren meldet "Write Fault"). */
K1520_API bool        k1520_xt_set_write_protect(K1520Handle h, bool an);
/** @brief Zustand ohne Nebenwirkung.  @p phase 0 Leerlauf, 1 Kommando, 2 Daten vom Rechner, 3 Daten zum
 *  Rechner, 4 arbeitet, 5 Ergebnis.  @p zaehler = 4 Werte: Kommandos, Sektoren gelesen, geschrieben,
 *  Fehler.  Jeder Zeiger darf NULL sein.  false ohne Karte. */
K1520_API bool        k1520_xt_status(K1520Handle h, int* phase, int* letzter_befehl, int* fehlercode,
                                      int* abbild_vorhanden, int* schreibschutz, int* zylinder, int* koepfe,
                                      uint64_t* zaehler);

/* ─── Festplattencontroller 045-8767 des K8915 (E/A 70H-7FH, doc/design/55a_k8915_festplatte.md) ───
 * Nur K8915 V3.  WD1010 + Z80-DMA + Z80-CTC, Platte K5504.  Bestueckung nach dem Anlegen, VOR dem
 * ersten k1520_run/k1520_reset.  Kein Save-State.  Platte: Rohabbild Zylinder x 5 x 17 x 512 Byte
 * (.img / .img.gz), Zylinder aus der Groesse (hoechstens 1024).  Ohne Karte: false / "". */

/** @brief Steckt den Controller; @p abbild = Plattenabbild ("" oder NULL = keine Platte).
 *  Fehler (Maschine, Zeitpunkt, Tor belegt, Abbild): false, Grund in k1520_hdc_error. */
K1520_API bool        k1520_hdc_install(K1520Handle h, const char* abbild);
K1520_API bool        k1520_hdc_installed(K1520Handle h);
/** @brief Grund des letzten gescheiterten k1520_hdc_*-Aufrufs. */
K1520_API const char* k1520_hdc_error(K1520Handle h);
K1520_API bool        k1520_hdc_image_mount(K1520Handle h, const char* pfad);
/** @brief Platte trennen (ausstehendes Schreiben sofort); false ohne Karte. */
K1520_API bool        k1520_hdc_image_eject(K1520Handle h);
/** @brief Neue Platte anlegen (zylinder 0 = 1024; .gz = gepackt); eine vorhandene Datei wird NICHT
 *  ueberschrieben.  @p formatiert = false: durchgehend 00H, gilt als UNFORMATIERT (INTE12.COM
 *  formatiert); true: E5H, sofort benutzbar.  @p h darf NULL sein. */
K1520_API bool        k1520_hdc_image_create(K1520Handle h, const char* pfad, int zylinder, bool formatiert);
/** @brief Pfad der eingelegten Platte ("" = keine). */
K1520_API const char* k1520_hdc_image_path(K1520Handle h);
/** @brief Schreibschutz (Schreiben/Formatieren bricht mit "Aborted Command" ab). */
K1520_API bool        k1520_hdc_set_write_protect(K1520Handle h, bool an);
/** @brief Zustand ohne Nebenwirkung.  @p status / @p fehler = Register 7 / 1 des WD1010.  @p zaehler =
 *  6 Werte: Kommandos, Sektoren gelesen, geschrieben, Spuren formatiert, DMA-Bytes, Fehler.  Jeder
 *  Zeiger darf NULL sein.  false ohne Karte. */
K1520_API bool        k1520_hdc_status(K1520Handle h, int* status, int* fehler, int* abbild_vorhanden,
                                       int* schreibschutz, int* zylinder, uint64_t* zaehler);

/* ─── GIDE: IDE-Karte mit ATA-Platte und RTC 72421 (doc/design/50_gun_gide.md, AP G4) ───────
 * Bestueckung nach dem Anlegen, VOR dem ersten k1520_run/k1520_reset; alle Maschinen mit K1520-Bus
 * (nicht P8000).  Die Karte belegt basis+4 .. basis+F.  Ohne Karte: false / 0 / "". */

/** @brief Steckt eine GIDE.  @p basis = Hochnibble-Jumper (Vielfaches von 0x10, Vorgabe 0x90),
 *  @p rtc_vorhanden = RTC bestueckt, @p abbild = Plattenabbild ("" oder NULL = keins),
 *  @p rtc_zustand = Batteriedatei der RTC ("" oder NULL = nur im Speicher).
 *  Fehler (zu spaet, doppelt, Tor belegt, Abbild): false, Grund in k1520_gide_error. */
K1520_API bool        k1520_gide_install(K1520Handle h, int basis, bool rtc_vorhanden,
                                         const char* abbild, const char* rtc_zustand);
/** @brief Wie k1520_gide_install, dazu @p rtc_jahresversatz = Jahre, um die die Uhr dem Gast die Wirtszeit
 *  verschoben zeigt (0, -28, -40; negativ = zurueck; wie `P8000RtcConfig::jahresversatz`).  Die Uhr zaehlt
 *  in UTC und in Maschinenzeit; die Batteriedatei traegt den Stand OHNE Versatz. */
K1520_API bool        k1520_gide_install_ex(K1520Handle h, int basis, bool rtc_vorhanden,
                                            const char* abbild, const char* rtc_zustand, int rtc_jahresversatz);
K1520_API bool        k1520_gide_installed(K1520Handle h);
/** @brief Grund des letzten gescheiterten k1520_gide_*-Aufrufs. */
K1520_API const char* k1520_gide_error(K1520Handle h);
/** @brief Abbild in die gesteckte Karte legen (Geometrie aus der Groesse). */
K1520_API bool        k1520_gide_image_mount(K1520Handle h, const char* pfad);
/** @brief Abbild auswerfen (ausstehendes Schreiben sofort); false ohne Karte. */
K1520_API bool        k1520_gide_image_eject(K1520Handle h);
/** @brief Leeres Abbild von @p mbyte MB anlegen (Endung .gz = gepackt); eine vorhandene Datei
 *  wird NICHT ueberschrieben.  Braucht keine Karte (@p h darf NULL sein; dann kein Fehlertext). */
K1520_API bool        k1520_gide_image_create(K1520Handle h, const char* pfad, uint32_t mbyte);
/** @brief Pfad des eingelegten Abbilds ("" = keins). */
K1520_API const char* k1520_gide_image_path(K1520Handle h);
/** @brief Zustand ohne Nebenwirkung.  @p zaehler = 4 Werte: Datenworte lesen, schreiben (+8),
 *  Task-File-Zugriffe (+9..+F), Befehle.  Jeder Zeiger darf NULL sein.  false ohne Karte. */
K1520_API bool        k1520_gide_status(K1520Handle h, int* basis, int* lh, int* letzter_befehl,
                                        int* abbild_vorhanden, uint64_t* sektoren, uint64_t* zaehler);
/** @brief Uhr der RTC wie der Gast sie sieht (Kalenderzeit als Unix-Sekunden); false ohne Karte/RTC. */
K1520_API bool        k1520_gide_rtc_zeit(K1520Handle h, int64_t* out);
/** @brief Uhr auf @p unix_wirt stellen (Kalenderzeit im Jahr des Wirts, UTC, OHNE Jahresversatz) und die
 *  Batteriedatei schreiben; false ohne Karte/RTC. */
K1520_API bool        k1520_gide_rtc_stellen(K1520Handle h, int64_t unix_wirt);
/** @brief Netz-Aus an die Uhr melden: Stand + Wirtszeit in die Batteriedatei; beim naechsten Netz-Ein
 *  (power_on) laeuft die Uhr um die Aus-Dauer weiter, nie hinter die Wirtszeit zurueck.  false ohne Karte/RTC. */
K1520_API bool        k1520_gide_rtc_netz_aus(K1520Handle h);
/** @brief Ohne Maschine: Zeit (gastsichtig, mit @p jahresversatz), mit der eine GIDE-Uhr mit dieser
 *  Batteriedatei JETZT starten wuerde (Startregel); fehlende Datei = Wirtszeit.  @p utc != 0: UTC. */
K1520_API int64_t     k1520_gide_rtc_startzeit(const char* zustandsdatei, int jahresversatz, int utc);
/** @brief Besitzer des E/A-Ports @p port (deviceName() des am Bus angemeldeten Geraets), "" = frei
 *  oder Port ausserhalb 0..255.  Die Wahrheit des Busses -- Grundlage der Basiswahl der Steckkarten. */
K1520_API const char* k1520_io_owner(K1520Handle h, int port);

/* ─── GUN-USB: Z80-PIO + VDIP1 mit Wirtsverzeichnis als "USB-Stick" (doc/design/50_gun_gide.md, AP U2) ───
 * Bestueckung nach dem Anlegen, VOR dem ersten k1520_run/k1520_reset; alle Maschinen mit K1520-Bus
 * (nicht P8000).  Die Karte belegt vier Tore ab basis (GUN: 84H, am K8915/PRG 710 von der ZRE belegt).
 * Ohne Karte: false / "". */

/** @brief Steckt die GUN-USB.  @p basis = erstes Tor (Vielfaches von 4; GUN 0x84, UTools-CP/M-Fassung 0xDC),
 *  @p ordner = Wirtsverzeichnis des Sticks ("" oder NULL = Stick-Fach leer), @p schreibgeschuetzt = Stick
 *  nur lesbar.  Fehler (zu spaet, doppelt, Tor belegt, Ordner nicht oeffenbar): false, Grund in k1520_usb_error. */
K1520_API bool        k1520_usb_install(K1520Handle h, int basis, const char* ordner, bool schreibgeschuetzt);
K1520_API bool        k1520_usb_installed(K1520Handle h);
/** @brief Grund des letzten gescheiterten k1520_usb_*-Aufrufs. */
K1520_API const char* k1520_usb_error(K1520Handle h);
/** @brief Stick einstecken (Wirtsverzeichnis; ein steckender Stick wird vorher gezogen). */
K1520_API bool        k1520_usb_stick_insert(K1520Handle h, const char* pfad, bool schreibgeschuetzt);
/** @brief Stick ziehen; false ohne Karte. */
K1520_API bool        k1520_usb_stick_remove(K1520Handle h);
/** @brief Zustand ohne Nebenwirkung.  @p zaehler = 3 Werte: Bytes VDIP1 -> Gast, Gast -> VDIP1, RES#-Impulse.
 *  Jeder Zeiger darf NULL sein.  false ohne Karte. */
K1520_API bool        k1520_usb_status(K1520Handle h, int* basis, int* stick_vorhanden, uint64_t* zaehler);

/* ─── KCNet-Netzkarte: Z80-PIO + ATmega-Modell + W5100 (doc/design/50_gun_gide.md AP N2, Protokoll 50a) ───
 * Bestueckung nach dem Anlegen, VOR dem ersten k1520_run/k1520_reset; alle Maschinen mit K1520-Bus
 * (nicht P8000).  Vier Tore ab basis (GUN: 88H, K1520-Netzkarte C0H oder 28H; 88H/89H gehoeren der RAF).
 * Die Karte benutzt das Netz des WIRTS; ein Filter ist nur mit nur_loopback gesetzt.  Ohne Karte: false / -1. */

/** @brief Steckt die Netzkarte.  @p basis = erstes Tor (Vielfaches von 4), @p nur_loopback = ausgehende Ziele nur
 *  127.x.x.x (sonst frei), @p link_online = Kommando 0B meldet "Kabel steckt", @p dns = Text "a.b.c.d" des DNS-Servers
 *  (NULL oder "" = 0.0.0.0).  Fehler (zu spaet, doppelt, Tor belegt, ungueltig): false, Grund in k1520_net_error. */
K1520_API bool        k1520_net_install(K1520Handle h, int basis, bool nur_loopback, bool link_online, const char* dns);
K1520_API bool        k1520_net_installed(K1520Handle h);
/** @brief Grund des letzten gescheiterten k1520_net_*-Aufrufs. */
K1520_API const char* k1520_net_error(K1520Handle h);
/** @brief Kabelzustand (Kommando 0B) zur Laufzeit; false ohne Karte. */
K1520_API bool        k1520_net_set_link(K1520Handle h, bool online);
/** @brief Zustand ohne Nebenwirkung.  @p zaehler = 4 Werte: Kommandos, ungueltige Kommandos, Bytes Gast -> Karte,
 *  Bytes Karte -> Gast.  Jeder Zeiger darf NULL sein.  false ohne Karte. */
K1520_API bool        k1520_net_status(K1520Handle h, int* basis, uint64_t* zaehler);
/** @brief Register/Speicher des W5100 (15-Bit-Adresse, ohne Nebenwirkung auf Sockets); -1 ohne Karte. */
K1520_API int         k1520_net_w5100_read(K1520Handle h, int adr);

/* ─── SOUND-Karte K1520: AY-3-8910/8912 + eigene CTC, Tonausgabe (doc/design/51_soundkarte_k1520.md, AP S5) ───
 * Bestueckung nach dem Anlegen, VOR dem ersten k1520_run/k1520_reset; alle Maschinen mit K1520-Bus (nicht P8000).
 * Die Tonausgabe (Wirtsgeraet, WAV) gehoert der Maschine; ohne Karte sind die Audio-Aufrufe wirkungslos
 * (Status Aus bzw. 0/false, Fehlertext "Keine SOUND-Karte gesteckt"), nie ein Absturz. */

/** Werte von k1520_audio_status. */
enum {
    K1520_AUDIO_AUS        = 0,   /**< nicht gestartet */
    K1520_AUDIO_STUMM      = 1,   /**< laeuft, aber nichts zu hoeren */
    K1520_AUDIO_HOERBAR    = 2,   /**< gibt an das Wirtsgeraet aus */
    K1520_AUDIO_KEIN_GERAET = 3   /**< kein Wirtsgeraet oeffenbar */
};

/** @brief Steckt die SOUND-Karte.  @p basis = erstes Tor (Vielfaches von 8, Vorauswahl 0x38), @p chip 0 = AY-3-8910,
 *  1 = AY-3-8912, @p takt 0 = Quarz, 1 = Quarz/2, 2 = Systemtakt, @p quarz_hz bestueckter Quarz (3579545),
 *  @p kanal 0 = ABC, 1 = ACB, 2 = Mono, @p tiefpass = Tiefpass C16/C17: 0 = ueberbrueckt (ungefiltert), 1 = 8000 Hz (Altbedeutung),
 *  >= 1000 = Grenzfrequenz in Hz (Butterworth 4. Ordnung, 24 dB/Okt.; ab 21,6 kHz ueberbrueckt; Vorgabe der Karte 24000; live umstellbar), @p kaskade Bit0 TO0->TR1, Bit1 TO1->TR2,
 *  Bit2 TO2->TR3 (die Vorgabe der Karte im Kern ist 7, die Python-Bindung reicht sie durch).  @return 1 = gesteckt, 0 = Fehler (zu spaet, doppelt, Tor belegt, Basis ungueltig, P8000),
 *  Grund in k1520_sound_fehler. */
K1520_API int         k1520_sound_install(K1520Handle h, int basis, int chip, int takt, uint32_t quarz_hz, int kanal,
                                          int tiefpass, int kaskade);
/** @brief Stellt die gesteckte Karte IM LAUF um (gleiche Werte wie k1520_sound_install, aber ohne @p basis: die bleibt;
 *  kein Neuaufbau, keine Bus-Neuanmeldung).  @return 1 = ok, 0 = Fehler (keine Karte, Werte ausserhalb, Quarz 0;
 *  Grund in k1520_sound_fehler). */
K1520_API int         k1520_sound_umstellen(K1520Handle h, int chip, int takt, uint32_t quarz_hz, int kanal,
                                            int tiefpass, int kaskade);
/** @brief Grund des letzten gescheiterten k1520_sound_install ("" = keiner). */
K1520_API const char* k1520_sound_fehler(K1520Handle h);
/** @brief 1, wenn eine SOUND-Karte steckt. */
K1520_API int         k1520_sound_present(K1520Handle h);
/** @brief Die 16 AY-Register (Rohwerte) nach @p out; 1 = ok, 0 = keine Karte (out unberuehrt). */
K1520_API int         k1520_sound_regs(K1520Handle h, uint8_t out[16]);
/** @brief Zuletzt gewaehlte AY-Registeradresse (Latch); -1 ohne Karte. */
K1520_API int         k1520_sound_latch(K1520Handle h);
/** @brief Test-/Debughaken: schreibt @p wert in AY-Register @p reg (0..15) ueber die Tore basis/basis+1 der Karte,
 *  wie ein OUT des Gastes.  1 = ok, 0 = keine Karte oder reg ausserhalb. */
K1520_API int         k1520_sound_reg_write(K1520Handle h, int reg, uint8_t wert);
/** @brief Nenntakt der Maschine in Hz (CTC-/Tonzeit). */
K1520_API uint32_t    k1520_nenntakt_hz(K1520Handle h);

/** @brief Wirtsausgabe starten.  1 = ok, 0 = Fehler (k1520_audio_fehler); ohne Karte 0. */
K1520_API int         k1520_audio_start(K1520Handle h);
K1520_API void        k1520_audio_stop(K1520Handle h);
/** @brief Lautstaerke 0.0 .. 1.0 der Wirtsausgabe. */
K1520_API void        k1520_audio_lautstaerke(K1520Handle h, float v);
K1520_API void        k1520_audio_stumm(K1520Handle h, int stumm);
/** @brief Huelle um k1520_audio_tempo: 1 = Tempo 1.0, 0 = Tempo 0 (unbegrenzt, Wirtsausgabe stumm). */
K1520_API void        k1520_audio_echtzeit(K1520Handle h, int an);
/** @brief Tempo-Faktor der Maschine (1.0 = Echtzeit).  @p faktor > 0: hoerbar, der AY laeuft in echter Zeit (Tonhoehe
 *  bleibt, die Musik wird schneller; die WAV-Mitschrift folgt derselben Umrechnung).  0 = unbegrenzt: Wirtsausgabe
 *  stumm.  Schafft der Wirt den Faktor nicht, laeuft der Puffer leer (Aussetzer). */
K1520_API void        k1520_audio_tempo(K1520Handle h, double faktor);
/** @brief K1520_AUDIO_*; ohne Karte K1520_AUDIO_AUS. */
K1520_API int         k1520_audio_status(K1520Handle h);
/** @brief Grund des letzten Audio-Fehlers ("" = keiner). */
K1520_API const char* k1520_audio_fehler(K1520Handle h);
/** @brief WAV-Mitschrift (48 kHz Stereo, Maschinenzeit) in @p pfad starten.  1 = ok, 0 = Fehler (k1520_audio_fehler). */
K1520_API int         k1520_audio_wav_start(K1520Handle h, const char* pfad);
K1520_API void        k1520_audio_wav_stop(K1520Handle h);

#ifdef __cplusplus
}
#endif
