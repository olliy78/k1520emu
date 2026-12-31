/**
 * @file dbg_machine.h
 * @brief Die Maschine hinter k1520dbg — A5120, K8915 (§8a AP-E4d), PRG 710/710-1 (AP-P5c) ODER PC 1715 (AP-4b).
 *
 * Der Debugger ist ueber Jahre am A5120 gewachsen und spricht die Maschine an rund
 * 200 Stellen als `m.xxx()` an.  Statt jede Stelle zu verzweigen, steht hier EINE
 * Klasse mit genau diesen Methodennamen, die an die gewaehlte Maschine weiterreicht:
 *
 *  - **gemeinsam** (Lauf, Speicher in CPU-Sicht, Tastatur, Disketten, Haltepunkt-
 *    Schnittstelle): beide Maschinen haben dieselbe Semantik — Beobachter vor jedem
 *    Befehl, Halt VOR dem Befehl ueber `stop()` + `abortBeforeExecute`, `run()` kehrt
 *    dann mit 0 Takten zurueck;
 *  - **nur A5120** (ZVE2, /BUSRQ, DMA-Beobachter, Savestates, BS-PIO, K8025): am K8915
 *    ruhige Ersatzwerte (kein /BUSRQ, „ZVE2 im Reset“), damit gemeinsame Anzeigen wie
 *    `where`/`stateLine` nicht verzweigen muessen.  Die KOMMANDOS, die es nur am A5120
 *    gibt, faengt der Debugger vorher ab und meldet „nicht vorhanden“
 *    (@ref nurA5120Kommando) — hier wird nichts davon wirklich ausgefuehrt;
 *  - **nur K8915**: ueber @ref k8915() (A8H-Speicherbild, Baenke, ATS, K7672);
 *  - **nur PRG 710/710-1**: ueber @ref prg() (Speicherverwaltung E8H–EBH, K2521, K8025,
 *    8279/K7609 bzw. K7672 an A32-B).  Der PRG zaehlt wie der K8915 als „eine CPU“
 *    (@ref einCpu) — ZVE2-/Snapshot-Kommandos sind dort ebenfalls „nicht vorhanden“.
 *
 * Header-only, weil nur k1520dbg sie benutzt; boot_trace faehrt den K8915 in einem
 * eigenen Zweig (tools/boot_trace_k8915.cpp).
 *
 * @license MIT
 */
#pragma once
#include "tools/sound_opts.h"
#include "core/machines/a5120/a5120.h"
#include "core/machines/a5120/a5120_konfig_text.h"
#include "core/machines/k8915/k8915.h"
#include "core/machines/prg710/prg710.h"
#include "core/machines/pc1715/pc1715.h"
#include "core/machines/mc80/mc80.h"   // AP M8
#include "core/machines/mc80/mc80_2x.h" // AP M12
#include "core/machines/printer/printer_machine.h"   // Entwurf 49, WP1
#include "core/machines/p8000/p8000.h"
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace dbgm {

/** @brief Eine Interruptquelle der Daisy-Chain (maschinenneutral, fuer `ivt`). */
using IntSource = A5120Machine::IntSource;

/** @brief Maschinenwahl aus `--machine`; false bei unbekanntem Namen. */
enum class Art { A5120, K8915, K8915G2, Prg710, Prg710_1, Pc1715, Pc1715W, P8000, P8000_16, Mc80_30, Mc80_21, Mc80_22, Drucker };
/// Drucker (Entwurf 49 §14, WP12): Grundgeraet aus --machine, Interface-Kassette aus --interface (v24 | ifss).
inline std::string& druckerGeraet() { static std::string g; return g; }
inline std::string& druckerInterface() { static std::string i = "v24"; return i; }
inline bool parseMachine(const std::string& s, Art& art) {
    if (s == "a5120" || s == "A5120")       { art = Art::A5120;    return true; }
    if (s == "k8915" || s == "K8915")       { art = Art::K8915;    return true; }
    if (s == "k8915-g2" || s == "K8915-G2") { art = Art::K8915G2;  return true; }   // AP-V6b
    if (s == "prg710" || s == "PRG710")     { art = Art::Prg710;   return true; }
    if (s == "prg710-1" || s == "PRG710-1") { art = Art::Prg710_1; return true; }
    if (s == "pc1715" || s == "PC1715")     { art = Art::Pc1715;   return true; }
    if (s == "pc1715w" || s == "PC1715W")   { art = Art::Pc1715W;  return true; }   // AP-W3
    if (s == "mc80" || s == "mc80-30" || s == "MC80" || s == "MC80.30") { art = Art::Mc80_30; return true; }   // AP M8
    if (s == "mc80-21" || s == "MC80.21")   { art = Art::Mc80_21;  return true; }   // AP M12
    if (s == "mc80-22" || s == "MC80.22")   { art = Art::Mc80_22;  return true; }
    if (s == "sd1157" || s == "k6316" || s == "k6313" || s == "k6314" || s == "k6311") {   // Drucker: Grundgeraet (WP12)
        art = Art::Drucker; druckerGeraet() = s; return true; }
    if (s == "p8000" || s == "P8000")       { art = Art::P8000;    return true; }   // AP P12a: nur 8-Bit-Seite
    if (s == "p8000-16" || s == "P8000-16") { art = Art::P8000_16; return true; }   // mit 16-Bit-Karte + Kopplung
    return false;
}

/** @brief RAF-Bauart aus `--raf`; false bei unbekanntem Namen (`none` = keine Karte, @p keine). */
inline bool parseRaf(const std::string& s, RAF::Typ& typ, bool& keine) {
    keine = false;
    if (s == "none")        { keine = true; return true; }
    if (s == "raf128")      { typ = RAF::Typ::RAF128; return true; }
    if (s == "raf512")      { typ = RAF::Typ::RAF512; return true; }
    if (s == "raf2m")       { typ = RAF::Typ::RAF2M;  return true; }
    return false;
}

/** @brief Steckt die RAF @p name (leer/`none` = nichts) in @p m; false + @p err bei Fehler. */
inline bool steckeRaf(K1520Machine& m, const std::string& name, std::string& err) {
    if (name.empty()) return true;
    RAF::Typ t = RAF::Typ::RAF512; bool keine = false;
    if (!parseRaf(name, t, keine)) { err = "unbekannte Karte '" + name + "' (none|raf128|raf512|raf2m)"; return false; }
    if (keine) return true;
    if (!m.installRaf(t)) { err = m.rafFehler(); return false; }
    return true;
}

/** @brief Steckt die RAM-Floppy `--ramfloppy typ[@basis]` (leer/`none` = nichts; Basis hex). */
inline bool steckeRamFloppy(K1520Machine& m, const std::string& opt, std::string& err) {
    if (opt.empty() || opt == "none") return true;
    std::string typ = opt;
    int basis = -1;
    if (const size_t at = opt.find('@'); at != std::string::npos) {
        typ = opt.substr(0, at);
        const std::string z = opt.substr(at + 1);
        char* ende = nullptr;
        const long v = std::strtol(z.c_str(), &ende, 16);
        if (z.empty() || *ende != 0 || v < 0 || v > 0xFF) { err = "ungueltige Basis '" + z + "' (hex 00..FF)"; return false; }
        basis = static_cast<int>(v);
    }
    if (!m.installRamFloppy(typ, basis)) { err = m.ramFloppyFehler(); return false; }
    return true;
}

/**
 * @brief Steckt den Festplattencontroller 045-8767 (`--hdc`, `--hdc-image`, Entwurf 55a; nur K8915 V3).
 *        Vor dem ersten Lauf; @p abbild leer = ohne Platte.  false + Grund in @p err.
 */
inline bool steckeHdc(K1520Machine& m, bool an, const std::string& abbild, std::string& err) {
    if (!an) return true;
    if (!m.installHdc(abbild)) { err = m.hdcFehler(); return false; }
    return true;
}

/** @brief Zustand des HDC als Text (Debugbefehl `hdc`), ohne Nebenwirkung. */
inline std::string hdcText(const k1520::Hdc8767& k) {
    const k1520::Wd1010::Sicht w = k.wd().sicht();
    char b[320];
    snprintf(b, sizeof b, "  HDC 045-8767  Tore 70H-7FH  71H=%02XH 72H=%02XH (%s, Lw %d, Kopf %d)  Kamm %u\n",
             k.latch71(), k.latch72(), (k.latch72() & 0x80) ? "DMA Puffer->RAM" : "DMA RAM->Puffer",
             (k.latch72() >> 3) & 3, k.latch72() & 7, k.kamm());
    std::string s = b;
    snprintf(b, sizeof b, "  WD1010: Status %02XH Fehler %02XH Befehl %02XH  Anzahl %u Sektor %u Zyl %u SDH %02XH  "
             "Puffer %d BDRQ %d INTRQ %d\n", w.status, w.fehler, w.befehl, w.anzahl, w.sektor, w.zylinder, w.sdh,
             w.puffer, w.bdrq ? 1 : 0, w.intrq ? 1 : 0);
    s += b;
    const auto& z = k.zaehler();
    snprintf(b, sizeof b, "  Zaehler: %llu Kommandos, %llu gelesen, %llu geschrieben, %llu Spuren formatiert, "
             "%llu DMA-Byte, %llu Fehler\n", (unsigned long long)z.kommandos,
             (unsigned long long)z.sektoren_gelesen, (unsigned long long)z.sektoren_geschrieben,
             (unsigned long long)z.spuren_formatiert, (unsigned long long)z.dma_bytes, (unsigned long long)z.fehler);
    s += b;
    if (!k.mediumVorhanden()) return s + "  keine Platte\n";
    snprintf(b, sizeof b, "  Platte: %u Zylinder, 5 Koepfe, 17 Sektoren%s: ", k.zylinder(),
             k.schreibschutz() ? ", schreibgeschuetzt" : "");
    return s + b + k.pfad() + "\n";
}

/**
 * @brief Steckt den XT-Festplattenadapter (`--xt`, `--xt-image`, Entwurf 55 K9) in @p m, wenn @p an.
 *        Vor dem ersten Lauf; @p abbild leer = ohne Platte.  false + Grund in @p err.
 */
inline bool steckeXt(K1520Machine& m, bool an, const std::string& abbild, std::string& err) {
    if (!an) return true;
    if (!m.installXtAdapter(abbild)) { err = m.xtFehler(); return false; }
    return true;
}

/** @brief Zustand des XT-Adapters als Text (Debugbefehl `xt`), ohne Nebenwirkung. */
inline std::string xtText(const k1520::XtAdapter& x) {
    static const char* PHASE[] = {"Leerlauf", "Kommando", "Daten vom Rechner", "Daten zum Rechner", "arbeitet",
                                  "Ergebnis"};
    char b[256];
    const auto& k = x.letztesKommando();
    snprintf(b, sizeof b, "  XT  Tore 40H-43H  Phase %s  Status %02XH  letztes Kommando %02X %02X %02X %02X %02X %02X"
             "  Sense %02XH\n", PHASE[static_cast<int>(x.phase())], x.status(), k[0], k[1], k[2], k[3], k[4], k[5],
             x.fehlercode());
    std::string s = b;
    const auto& z = x.zaehler();
    snprintf(b, sizeof b, "  Zaehler: %llu Kommandos, %llu Sektoren gelesen, %llu geschrieben, %llu Fehler\n",
             (unsigned long long)z.kommandos, (unsigned long long)z.sektoren_gelesen,
             (unsigned long long)z.sektoren_geschrieben, (unsigned long long)z.fehler);
    s += b;
    if (!x.mediumVorhanden()) return s + "  keine Platte\n";
    snprintf(b, sizeof b, "  Platte: %u Zylinder, %u Koepfe, 17 Sektoren%s: ", x.geometrie().zylinder,
             x.geometrie().koepfe, x.schreibschutz() ? ", schreibgeschuetzt" : "");
    return s + b + x.pfad() + "\n";
}

/**
 * @brief Steckt die GIDE (`--gide[=basis]`, `--gide-image`, Entwurf 50 AP G4) in @p m, wenn @p an.
 *        @p basis < 0 = Vorgabe 90H.  Die RTC ist bestueckt (Wirtszeit, nur im Speicher).
 */
inline bool steckeGide(K1520Machine& m, bool an, int basis, const std::string& abbild, std::string& err) {
    if (!an) return true;
    k1520::Gide::Config c;
    if (basis >= 0) c.basis = static_cast<uint8_t>(basis);
    if (!m.installGide(c, nullptr, abbild)) { err = m.gideFehler(); return false; }
    return true;
}

/// `--gide` bzw. `--gide=<basis>` (Zahl, 0x.. erlaubt): true, wenn @p arg die Option ist; @p basis = -1 ohne Wert.
inline bool parseGideOpt(const char* arg, int& basis) {
    if (!strcmp(arg, "--gide")) { basis = -1; return true; }
    if (!strncmp(arg, "--gide=", 7)) { basis = static_cast<int>(strtol(arg + 7, nullptr, 0)); return true; }
    return false;
}

/** @brief Zustand der GIDE als Text (Debugbefehl `gide`), ohne Nebenwirkung. */
inline std::string gideText(const k1520::Gide& g) {
    char b[200];
    std::string s;
    const auto& z = g.zaehler();
    snprintf(b, sizeof b, "  GIDE  Basis %02XH (Tore %02XH-%02XH)  LH=%d  letzter Befehl %02XH\n", g.config().basis,
             g.config().basis + 4, g.config().basis + 0xF, g.lh() ? 1 : 0, g.letzterBefehl());
    s += b;
    snprintf(b, sizeof b, "  Zugriffe: Daten lesen %llu, schreiben %llu, Task-File %llu, Befehle %llu\n",
             (unsigned long long)z.daten_lesen, (unsigned long long)z.daten_schreiben,
             (unsigned long long)z.taskfile, (unsigned long long)z.befehle);
    s += b;
    const auto& p = g.platte();
    if (p.mediumVorhanden()) {
        const auto geo = p.geometrie();
        snprintf(b, sizeof b, "  Platte: %llu Sektoren (%u/%u/%u), %s%s\n", (unsigned long long)p.sektorenGesamt(),
                 geo.zylinder, geo.koepfe, geo.sektoren, p.schmutzig() ? "ungesichert, " : "", p.pfad().c_str());
    } else snprintf(b, sizeof b, "  Platte: kein Abbild\n");
    s += b;
    const auto t = p.taskFile();
    snprintf(b, sizeof b, "  Task-File: Error %02X  Features %02X  SC %02X  SN %02X  CL %02X  CH %02X  SDH %02X  Status %02X%s%s%s  Cmd %02X\n",
             t.error, t.features, t.sektoranzahl, t.sektornummer, t.zyl_low, t.zyl_high, t.sdh, t.status,
             (t.status & 0x80) ? " BSY" : "", (t.status & 0x08) ? " DRQ" : "", (t.status & 0x01) ? " ERR" : "", t.befehl);
    s += b;
    if (g.config().rtc_vorhanden && const_cast<k1520::Gide&>(g).rtc()) s += "  RTC: " + const_cast<k1520::Gide&>(g).rtc()->text() + "\n";
    else s += "  RTC: nicht bestueckt\n";
    return s;
}

/**
 * @brief Steckt die GUN-USB (`--usb[=basis]`, `--usb-dir`, Entwurf 50 AP U2) in @p m, wenn @p an.
 *        @p basis < 0 = Vorgabe 84H; @p ordner = Wirtsverzeichnis des Sticks ("" = Fach leer).
 */
inline bool steckeUsb(K1520Machine& m, bool an, int basis, const std::string& ordner, std::string& err) {
    if (!an) return true;
    k1520::GunUsb::Config c;
    if (basis >= 0) c.basis = static_cast<uint8_t>(basis);
    c.ordner = ordner;
    if (!m.installGunUsb(c)) { err = m.gunUsbFehler(); return false; }
    return true;
}

/// `--usb` bzw. `--usb=<basis>` (Zahl, 0x.. erlaubt): true, wenn @p arg die Option ist; @p basis = -1 ohne Wert.
inline bool parseUsbOpt(const char* arg, int& basis) {
    if (!strcmp(arg, "--usb")) { basis = -1; return true; }
    if (!strncmp(arg, "--usb=", 6)) { basis = static_cast<int>(strtol(arg + 6, nullptr, 0)); return true; }
    return false;
}

/** @brief Zustand der GUN-USB als Text (Debugbefehl `usb`), ohne Nebenwirkung. */
inline std::string usbText(const k1520::GunUsb& g) {
    char b[240];
    std::string s;
    const auto& z = g.zaehler();
    snprintf(b, sizeof b, "  GUN-USB  Basis %02XH (Tore %02XH-%02XH)  Stick: %s\n", g.config().basis, g.config().basis,
             g.config().basis + 3, g.vdip().stickVorhanden() ? "gesteckt" : "keiner");
    s += b;
    snprintf(b, sizeof b, "  Bytes VDIP1->Gast %llu, Gast->VDIP1 %llu, RES#-Impulse %llu  Ausgabe-FIFO %zu  Befehlssatz %s\n",
             (unsigned long long)z.gelesen, (unsigned long long)z.geschrieben, (unsigned long long)z.resets,
             g.vdip().datenAnzahl(), g.vdip().kurzSatz() ? "SCS" : "ECS");
    s += b;
    const auto d = g.pio().debugState();
    snprintf(b, sizeof b, "  PIO A: Modus %u out %02X in %02X  B: Modus %u out %02X in %02X dir %02X  ARDY=%d BRDY=%d  Pins B %02X\n",
             d.port[0].mode, d.port[0].out, d.port[0].in, d.port[1].mode, d.port[1].out, d.port[1].in, d.port[1].dir,
             g.pio().ardy() ? 1 : 0, g.pio().brdy() ? 1 : 0, g.pio().pinsB());
    s += b;
    return s;
}

/**
 * @brief Steckt die SOUND-Karte (`--sound...`, Entwurf 51 AP S6) in @p m, wenn @p o.an, und startet die WAV-Mitschrift.
 *        Basis ohne Wert: 38H, am PC 1715W (@p pc) E0H (38H-3FH belegt).  Die Tonausgabe an den Wirt wird NICHT gestartet.
 */
inline bool steckeSound(K1520Machine& m, const SoundOpts& o, bool pc, std::string& err) {
    if (!o.fehler.empty()) { err = o.fehler; return false; }
    if (!o.an) {
        if (!o.wav.empty()) { err = "--wav braucht --sound"; return false; }
        return true;
    }
    k1520::SoundK1520::Config c;
    c.basis = o.basis >= 0 ? static_cast<uint8_t>(o.basis) : (pc ? 0xE0 : 0x38);
    c.takt = o.takt == "quarz" ? k1520::SoundK1520::Takt::Quarz
           : o.takt == "system" ? k1520::SoundK1520::Takt::System : k1520::SoundK1520::Takt::QuarzHalbe;
    c.kanal = o.kanal == "abc" ? k1520::SoundK1520::Kanal::ABC
            : o.kanal == "mono" ? k1520::SoundK1520::Kanal::Mono : k1520::SoundK1520::Kanal::ACB;
    c.chip = o.chip == "8912" ? Ay38910::Variante::AY8912 : Ay38910::Variante::AY8910;
    c.kaskade = static_cast<uint8_t>(o.kaskade);
    if (o.basis >= 0 && (o.basis & 7)) { err = "Basis muss ein Vielfaches von 8 sein"; return false; }
    if (!m.installSound(c)) { err = m.soundFehler(); return false; }
    if (!o.wav.empty() && !m.audioWavStart(o.wav)) { err = "WAV: " + m.audioFehler(); return false; }
    return true;
}

/// Beendet die WAV-Mitschrift beim Programmende (jeder Rueckkehrweg) und meldet die Frames.
struct WavWaechter {
    K1520Machine& m;
    bool an;
    WavWaechter(K1520Machine& mm, const SoundOpts& o) : m(mm), an(!o.wav.empty() && o.an) {}
    ~WavWaechter() {
        if (!an) return;
        const unsigned long long f = m.audioWavFrames();
        m.audioWavStop();
        fprintf(stderr, "--wav: %llu Frames (48000 Hz, 2 Kanaele) geschrieben\n", f);
    }
};

/** @brief Zustand der SOUND-Karte (AY + CTC) als Text (Debugbefehl `ay`), ohne Nebenwirkung. */
inline std::string soundText(const k1520::SoundK1520& k) {
    char b[300];
    std::string s;
    const Ay38910& ay = k.ay();
    const double f = ay.chipTakt();
    const auto& cfg = k.config();
    snprintf(b, sizeof b, "  SOUND-K1520  Basis %02XH (Tore %02XH,%02XH,%02XH-%02XH)  %s  Chiptakt %.0f Hz  Mischer %s\n",
             cfg.basis, cfg.basis, cfg.basis + 1, cfg.basis + 4, cfg.basis + 7,
             ay.variante() == Ay38910::Variante::AY8912 ? "AY-3-8912" : "AY-3-8910", f,
             cfg.kanal == k1520::SoundK1520::Kanal::ABC ? "ABC" : cfg.kanal == k1520::SoundK1520::Kanal::ACB ? "ACB" : "Mono");
    s += b;
    s += "  R0-R15:";
    for (int i = 0; i < 16; ++i) { snprintf(b, sizeof b, " %02X", ay.reg(i)); s += b; }
    snprintf(b, sizeof b, "\n  Latch %02XH\n", ay.latch());
    s += b;
    const uint8_t r7 = ay.reg(7);
    for (int c = 0; c < 3; ++c) {
        int tp = ay.reg(2 * c) | ((ay.reg(2 * c + 1) & 0x0F) << 8);
        if (tp == 0) tp = 1;
        const uint8_t amp = ay.reg(8 + c);
        char pegel[24];
        if (amp & 0x10) snprintf(pegel, sizeof pegel, "Huellkurve"); else snprintf(pegel, sizeof pegel, "Pegel %u", amp & 0x0F);
        snprintf(b, sizeof b, "  Kanal %c: Tonperiode %4d (%8.1f Hz)  Ton %-3s  Rauschen %-3s  %s\n", 'A' + c, tp, f / (16.0 * tp),
                 (r7 >> c) & 1 ? "aus" : "an", (r7 >> (c + 3)) & 1 ? "aus" : "an", pegel);
        s += b;
    }
    int np = ay.reg(6) & 0x1F;
    if (np == 0) np = 1;
    int ep = ay.reg(11) | (ay.reg(12) << 8);
    const int ep_eff = ep ? ep : 1;
    snprintf(b, sizeof b, "  Rauschen: Periode %d (%.1f Hz)\n", np, f / (16.0 * np));
    s += b;
    // Form R13 (C Att Alt Hold): ASCII-Verlauf
    const int r13 = ay.reg(13) & 0x0F;
    const char* name;
    switch (r13) {
        case 0: case 1: case 2: case 3: case 9: name = "\\___  (einmal ab, dann 0)"; break;
        case 4: case 5: case 6: case 7: case 15: name = "/___  (einmal auf, dann 0)"; break;
        case 8: name = "\\\\\\\\  (Saege abwaerts, wiederholt)"; break;
        case 10: name = "\\/\\/  (Dreieck, ab beginnend)"; break;
        case 11: name = "\\\"\"\"  (einmal ab, dann Pegel 15)"; break;
        case 12: name = "////  (Saege aufwaerts, wiederholt)"; break;
        case 13: name = "/\"\"\"  (einmal auf, dann Pegel 15)"; break;
        default: name = "/\\/\\  (Dreieck, auf beginnend)"; break;
    }
    snprintf(b, sizeof b, "  Huellkurve: Periode EP=%d (Durchlauf %.1f ms)  Form R13=%X %s  aktuelle Stufe %d\n", ep,
             256.0 * ep_eff * 1000.0 / f, r13, name, ay.huellkurvePegel());
    s += b;
    for (int p = 0; p < 2; ++p) {
        const bool aus = (ay.reg(7) >> (6 + p)) & 1;
        snprintf(b, sizeof b, "  Port %c: %s  Register %02X  Pins %02X\n", 'A' + p, aus ? "Ausgang" : "Eingang", ay.reg(14 + p), ay.portPins(p));
        s += b;
    }
    return s;
}

/**
 * @brief Steckt die KCNet-Netzkarte (`--net[=basis]`, Entwurf 50 AP N2) in @p m, wenn @p an.
 *        @p basis < 0 = Vorgabe 88H.  Das Netz ist das des Wirts (Ziele frei).
 */
inline bool steckeNet(K1520Machine& m, bool an, int basis, std::string& err) {
    if (!an) return true;
    k1520::GunNet::Config c;
    if (basis >= 0) c.basis = static_cast<uint8_t>(basis);
    if (!m.installGunNet(c)) { err = m.gunNetFehler(); return false; }
    return true;
}

/// `--net` bzw. `--net=<basis>` (Zahl, 0x.. erlaubt): true, wenn @p arg die Option ist; @p basis = -1 ohne Wert.
inline bool parseNetOpt(const char* arg, int& basis) {
    if (!strcmp(arg, "--net")) { basis = -1; return true; }
    if (!strncmp(arg, "--net=", 6)) { basis = static_cast<int>(strtol(arg + 6, nullptr, 0)); return true; }
    return false;
}

/** @brief Zustand der KCNet-Karte als Text (Debugbefehl `net`), ohne Nebenwirkung (auch die W5100-Register nur gelesen). */
inline std::string netText(k1520::GunNet& g) {
    char b[300];
    std::string s;
    const auto& z = g.zaehler();
    snprintf(b, sizeof b, "  KCNet  Basis %02XH (Tore %02XH-%02XH)  Firmware %u.%u  Link %s  letztes Kommando %02XH  Zeiger %04XH\n",
             g.config().basis, g.config().basis, g.config().basis + 3, g.config().firmware_haupt, g.config().firmware_neben,
             g.config().link_online ? "online" : "offline", g.letztesKommando(), g.zeiger());
    s += b;
    snprintf(b, sizeof b, "  Kommandos %llu, ungueltige %llu, Bytes Gast->Karte %llu, Karte->Gast %llu, Antworten offen %zu\n",
             (unsigned long long)z.kommandos, (unsigned long long)z.fehlerkommandos, (unsigned long long)z.bytes_zur_karte,
             (unsigned long long)z.bytes_zum_gast, g.antwortenOffen());
    s += b;
    auto& w = g.w5100();
    namespace R = k1520::w5100::reg;
    snprintf(b, sizeof b, "  W5100: MR %02X  SIPR %u.%u.%u.%u  Verbindungsversuche %u, abgewiesen %u\n", w.lese(R::MR),
             w.lese(R::SIPR), w.lese(R::SIPR + 1), w.lese(R::SIPR + 2), w.lese(R::SIPR + 3), w.verbindungsversuche(), w.abgewieseneZiele());
    s += b;
    for (int n = 0; n < 4; ++n) {
        snprintf(b, sizeof b, "  Socket %d: MR %02X SR %02X IR %02X  Port %u  Ziel %u.%u.%u.%u:%u  TX_WR %04X RX_RSR %04X  Wirtsport %d\n", n,
                 w.lese(R::sock(n, R::Sn_MR)), w.lese(R::sock(n, R::Sn_SR)), w.lese(R::sock(n, R::Sn_IR)), w.lese16(R::sock(n, R::Sn_PORT)),
                 w.lese(R::sock(n, R::Sn_DIPR)), w.lese(R::sock(n, R::Sn_DIPR + 1)), w.lese(R::sock(n, R::Sn_DIPR + 2)),
                 w.lese(R::sock(n, R::Sn_DIPR + 3)), w.lese16(R::sock(n, R::Sn_DPORT)), w.lese16(R::sock(n, R::Sn_TX_WR)),
                 w.lese16(R::sock(n, R::Sn_RX_RSR)), w.wirtsPort(n));
        s += b;
    }
    const auto d = g.pio().debugState();
    snprintf(b, sizeof b, "  PIO A: Modus %u out %02X in %02X  B: Modus %u dir %02X  ARDY=%d BRDY=%d  Pins B %02X\n",
             d.port[0].mode, d.port[0].out, d.port[0].in, d.port[1].mode, d.port[1].dir,
             g.pio().ardy() ? 1 : 0, g.pio().brdy() ? 1 : 0, g.pio().pinsB());
    s += b;
    return s;
}

/** @brief Steckt die K6022 (`--ptape`, Entwurf 23 AP-L1) in @p m, wenn @p an; false + @p err bei Fehler. */
inline bool steckeK6022(K1520Machine& m, bool an, std::string& err) {
    if (!an) return true;
    if (!m.installK6022()) { err = m.k6022Fehler(); return false; }
    return true;
}

/**
 * @brief Steckt die Kassettenkarte K5020 (`--tape`, Entwurf 29 AP K5) in @p m, wenn @p an, und
 *        bindet ggf. `.k52`-Dateien an Geraet 1/2 (@p d1/@p d2; fehlende Datei = leere Kassette).
 */
inline bool steckeK5020(K1520Machine& m, bool an, const std::string& d1, const std::string& d2,
                        std::string& err) {
    if (!an) return true;
    // Am KMBG (--ausfuehrung kmbg) steckt sie schon fest — dann nur die Dateien binden.
    // MC80.2x (AP M12): das Laufwerk SK 1200 der MBI ist fest eingebaut (kein K5020, nur Geraet 1).
    if (!m.k5020() && m.kassettenLaufwerk(0)) {
        if (!d2.empty()) { err = "dieses Geraet hat nur ein Kassettenlaufwerk (--tape2 entfaellt)"; return false; }
        return d1.empty() || m.kassettenLaufwerk(0)->dateiBinden(d1, err);
    }
    if (!m.k5020() && !m.installK5020()) { err = m.k5020Fehler(); return false; }
    const std::string* d[2] = {&d1, &d2};
    for (int i = 0; i < 2; ++i)
        if (!d[i]->empty() && !m.k5020()->laufwerk(i).dateiBinden(*d[i], err)) return false;
    return true;
}

/**
 * @brief `--ausfuehrung neu|alt|kmbg` und `--laufwerke P0,P1,…` (AP A6, Entwurf 30) in die
 *        A5120-Konfiguration uebernehmen.
 *
 * @p ausf (nullptr = nicht angegeben) setzt die Ausfuehrung samt ihrer Laufwerksvorgabe
 * (`Config::fuerAusfuehrung`, am alten Geraet 3× K5600.10); @p lw (nullptr = Vorgabe) ersetzt
 * danach die Laufwerksprofile von vorn an — z. B. `K5601`, wenn ein altes Geraet wie im Feld
 * auf die K5601 umgeruestet ist.  Das EM (`cfg.em`) bleibt erhalten.
 */
inline bool parseAusfuehrung(const char* ausf, const char* lw, A5120Machine::Config& cfg,
                             std::string& err, const char* laderom = nullptr,
                             const char* tastatur = nullptr, const char* ram = nullptr,
                             const char* bildschirm = nullptr, const char* schalter = nullptr,
                             const char* k3521 = nullptr, const char* k3521_memdi = nullptr,
                             const char* k3521_datei = nullptr, const char* afs = nullptr) {
    // `--laderom v06|v09_1|v09_2` (AP A7, doc/a5120_alt/laderom.md): gestecktes Lade-ROM.
    K2526::Laderom lr = cfg.laderom;
    if (laderom) {
        const std::string s = laderom;
        if      (s == "v06")   lr = K2526::Laderom::V06;
        else if (s == "v09_1") lr = K2526::Laderom::V09_1;
        else if (s == "v09_2") lr = K2526::Laderom::V09_2;
        else if (s == "ul4")   lr = K2526::Laderom::UL4;
        else if (s == "bc25_lr3") lr = K2526::Laderom::BC25_LR3;
        else if (s == "bc25_lr1") lr = K2526::Laderom::BC25_LR1;
        else { err = "--laderom: unbekannt '" + s + "' (v06|v09_1|v09_2|ul4|bc25_lr3|bc25_lr1)"; return false; }
    }
    // `--tastatur k7636|k7637` (AP A7): Tastatur abweichend von der Ausfuehrung (BCU 880 V1.2:
    // `neu` + K7636).
    using T = A5120Machine::Config::Tastatur;
    T ta = cfg.tastatur;   // nur uebernommen, wenn --tastatur angegeben (sonst gilt die Ausfuehrung)
    if (tastatur) {
        const std::string s = tastatur;
        if      (s == "k7636") ta = T::K7636;
        else if (s == "k7637") ta = T::K7637;
        else { err = "--tastatur: unbekannt '" + s + "' (k7636|k7637)"; return false; }
    }
    using A = A5120Machine::Config::Ausfuehrung;
    if (ausf) {
        const std::string s = ausf;
        A a;
        if      (s == "neu")  a = A::Neu;
        else if (s == "alt")  a = A::Alt;
        else if (s == "kmbg") a = A::Kmbg;
        else { err = "--ausfuehrung: unbekannt '" + s + "' (neu|alt|kmbg)"; return false; }
        const auto em = cfg.em;
        cfg = A5120Machine::Config::fuerAusfuehrung(a);
        cfg.em = em;
    }
    cfg.laderom  = lr;   // nach fuerAusfuehrung, die die Config neu aufsetzt
    if (tastatur) cfg.tastatur = ta;
    // `--ram`, `--bildschirm`, `--schalter` (Entwurf 33 N4): Einzeloptionen, gleiche Namen und
    // Meldungen wie der Konfigurationstext der C-ABI (a5120_konfig_text.h).
    if (ram        && !a5120konfig::wert(cfg, "ram", ram, err)) { err = "--" + err; return false; }
    if (bildschirm && !a5120konfig::wert(cfg, "bildschirm", bildschirm, err)) { err = "--" + err; return false; }
    if (schalter   && !a5120konfig::wert(cfg, "schalter", schalter, err)) { err = "--" + err; return false; }
    if (afs        && !a5120konfig::wert(cfg, "afs", afs, err)) { err = "--" + err; return false; }
    // `--k3521 ADR|aus`, `--k3521-memdi bus|memdi1|memdi2`, `--k3521-datei PFAD` (N10b): Datei
    // unveraendert uebernehmen (der Konfigurationstext wuerde Gross-/Kleinschreibung ueberfahren).
    if (k3521      && !a5120konfig::wert(cfg, "k3521", k3521, err)) { err = "--" + err; return false; }
    if (k3521_memdi && !a5120konfig::wert(cfg, "k3521_memdi", k3521_memdi, err)) { err = "--" + err; return false; }
    if (k3521_datei) cfg.k3521_datei = k3521_datei;
    if (k3521_datei && cfg.k3521_basis < 0) { err = "--k3521-datei: nur mit --k3521"; return false; }
    if (!a5120konfig::pruefe(cfg, schalter != nullptr, err)) { err = "--" + err; return false; }
    if (lw) {
        std::string s = lw;
        size_t i = 0, p = 0;
        while (i < 4) {
            const size_t k = s.find(',', p);
            const std::string t = s.substr(p, k == std::string::npos ? std::string::npos : k - p);
            if (t.empty()) { err = "--laufwerke: leerer Eintrag in '" + s + "'"; return false; }
            cfg.drive_profiles[i++] = t;
            if (k == std::string::npos) break;
            p = k + 1;
        }
    }
    return true;
}

inline const char* rafName(RAF::Typ t) {
    return t == RAF::Typ::RAF128 ? "RAF 128" : t == RAF::Typ::RAF2M ? "RAF-2M" : "RAF 512";
}

/**
 * @brief Kommandos, die es am K8915 nicht gibt (ZVE2, /BUSRQ-/DMA-Ereignisse,
 *        Snapshots/Reverse/Savestates).  Unit-getestet ueber tests/cli.
 */
inline bool nurA5120Kommando(const std::string& cmd) {
    static const std::set<std::string> s = {
        "s2", "b2", "bd2", "be2", "bdis2", "bi2", "rj2",      // ZVE2
        "bbusrq",                                            // /BUSRQ-Flanken (bxfer geht seit AP-E4f auch am K8915)
        "snap", "restore", "rs", "bs", "rc",                 // Snapshots / Reverse
        "savestate", "loadstate",                            // Zustand auf Platte
    };
    return s.count(cmd) != 0;
}

/**
 * @brief Anzeige einer A8H-Abbildung als 16 Zeichen, je 4-KB-Seite eins:
 *        `R` Boot-ROM, `1` Bank 1, `2` Bank 2, `.` Systembus (K7024-Bildspeicher u. a.).
 */
inline std::string speicherbild(const K8915Zre& zre) {
    std::string s;
    for (int p = 0; p < 16; ++p) {
        switch (zre.ortVon((uint16_t)(p << 12)).quelle) {
            case K8915Zre::Quelle::Rom:   s += 'R'; break;
            case K8915Zre::Quelle::Bank1: s += '1'; break;
            case K8915Zre::Quelle::Bank2: s += '2'; break;
            case K8915Zre::Quelle::Bus:   s += '.'; break;
        }
    }
    return s;
}

/**
 * @brief Gen 2 (AP-V6b): je 4-KB-Seite `Z` ZRE K2521 (ROM 0000-0BFFH + 1 KB RAM), `M` RAM der
 *        K3528, `.` Systembus (K7024-Bildspeicher u. a.).
 */
inline std::string speicherbild(const K3528& ops) {
    std::string s;
    for (int p = 0; p < 16; ++p) {
        switch (ops.ortVon((uint16_t)(p << 12))) {
            case K3528::Quelle::Zre: s += 'Z'; break;
            case K3528::Quelle::Ram: s += 'M'; break;
            case K3528::Quelle::Bus: s += '.'; break;
        }
    }
    return s;
}

// ─── K8915 beider Bauformen (V3: ZRE 045-8762, Gen 2: K2521 + K3528) ─────────
// `K8915Machine::zre()` gilt nur am V3 (assert) — jede Stelle der Werkzeuge geht ueber diese Weichen.
inline bool gen2(const K8915Machine& k) { return k.generation() == K8915Machine::Generation::Gen2; }
inline uint8_t k8A8(K8915Machine& k)    { return gen2(k) ? k.ops().reg()    : k.zre().reg(); }
inline bool k8Memdi(K8915Machine& k)    { return gen2(k) ? k.ops().memdi()  : k.zre().memdi(); }
inline bool k8Memdi1(K8915Machine& k)   { return gen2(k) ? k.ops().memdi1() : k.zre().memdi1(); }
inline Z80& k8Cpu(K8915Machine& k)      { return gen2(k) ? k.k2521().cpu()  : k.zre().cpu(); }
inline Z80CTC& k8ZreCtc(K8915Machine& k){ return gen2(k) ? k.k2521().ctc()  : k.zre().ctc(); }
/// Antwortet an @p addr das ROM der ZRE (V3: Boot-ROM, Gen 2: K2521-Seite)?
inline bool k8RomEin(K8915Machine& k, uint16_t addr) {
    return gen2(k) ? k.ops().ortVon(addr) == K3528::Quelle::Zre
                   : k.zre().ortVon(addr).quelle == K8915Zre::Quelle::Rom;
}
inline std::string speicherbild(K8915Machine& k) {
    return gen2(k) ? speicherbild(static_cast<const K3528&>(k.ops())) : speicherbild(static_cast<const K8915Zre&>(k.zre()));
}

/**
 * @brief Speicherbild des PRG je 4-KB-Seite: `Z` ZRE, `V` Seite F mit VRAM,
 *        `0`–`F` physische OPS-Seite, `-` leer (wie boot_trace).
 */
inline std::string speicherbild(Prg710Machine& m) {
    std::string s;
    for (int n = 0; n < 16; ++n) {
        const uint16_t a = static_cast<uint16_t>((n << 12) | (n == 15 ? 0x800 : 0));
        const auto o = m.speicher().ortVon(a);
        switch (o.quelle) {
            case Prg710Speicher::Quelle::Zre:  s += 'Z'; break;
            case Prg710Speicher::Quelle::Vram: s += 'V'; break;
            case Prg710Speicher::Quelle::Ops:  s += "0123456789ABCDEF"[o.offset >> 12]; break;
            case Prg710Speicher::Quelle::Leer: s += '-'; break;
        }
    }
    return s;
}

/** @brief Die leuchtenden Lampen des Anzeigefelds 61H (aktiv low, §3.6). */
inline std::string lampen61(uint8_t v) {
    static const char* n[4] = {"Input File", "Output File", "RUN Mode", "ERROR"};
    std::string s;
    for (int b = 4; b < 8; ++b)
        if (!(v & (1u << b))) { if (!s.empty()) s += ", "; s += n[b - 4]; }
    return s.empty() ? "keine" : s;
}

class DbgMachine {
public:
    /// @p cfg gilt nur fuer den A5120 (dort u. a. das Erweiterungsmodul des A5120.16).
    /// @p p8cfg: Vorlage fuer den P8000 (WDC/Platte, P13d); `karte16` setzt die Maschinenart.
    explicit DbgMachine(Art art, const A5120Machine::Config& cfg = {}, const P8000Machine::Config* p8cfg = nullptr,
                        int mc80_spe = 1) {
        if (art == Art::K8915) k8_ = std::make_unique<K8915Machine>();
        else if (art == Art::K8915G2) {
            K8915Machine::Config c;
            c.generation = K8915Machine::Generation::Gen2;
            k8_ = std::make_unique<K8915Machine>(c);
        }
        else if (art == Art::P8000 || art == Art::P8000_16) {   // AP P12a
            P8000Machine::Config c = p8cfg ? *p8cfg : P8000Machine::Config{};
            c.karte16 = (art == Art::P8000_16);
            p8_ = std::make_unique<P8000Machine>(c);
        }
        else if (art == Art::Mc80_30) {   // AP M8: 1 oder 2 SPE 2
            Mc80Machine::Config c;
            c.spe_karten = mc80_spe;
            mc_ = std::make_unique<Mc80Machine>(c);
        }
        else if (art == Art::Mc80_21 || art == Art::Mc80_22) {   // AP M12: eigene Klasse, kein --spe
            Mc80_2xMachine::Config c;
            c.variante = art == Art::Mc80_21 ? Mc80_2xMachine::Config::Variante::Mc8021
                                             : Mc80_2xMachine::Config::Variante::Mc8022;
            m2_ = std::make_unique<Mc80_2xMachine>(c);
        }
        else if (art == Art::Drucker) {   // Drucker = Grundgeraet + Interface-Kassette (Entwurf 49 §14, WP12)
            PrinterMachine::Config c;
            std::string fehler;
            if (!PrinterMachine::typAus(druckerGeraet(), druckerInterface(), c.typ, fehler)) {
                fprintf(stderr, "%s\n", fehler.c_str());
                std::exit(2);
            }
            if (c.typ == PrinterMachine::Config::Typ::Sd1157_264 && druckerInterface() == "v24")
                c.sd1157.schnittstelle = Sd1157Steuerung::Config::Schnittstelle::V24;
            pr_ = std::make_unique<PrinterMachine>(c);
        }
        else if (art == Art::Pc1715) pc_ = std::make_unique<Pc1715Machine>();
        else if (art == Art::Pc1715W) {   // dieselbe Klasse, Variante 1715W (AP-W3)
            Pc1715Machine::Config c;
            c.variante = Pc1715Machine::Config::Variante::Pc1715W;
            pc_ = std::make_unique<Pc1715Machine>(c);
        }
        else if (art == Art::Prg710 || art == Art::Prg710_1) {
            Prg710Machine::Config pc;
            pc.variante = art == Art::Prg710_1 ? Prg710Machine::Config::Variante::Prg710_1
                                               : Prg710Machine::Config::Variante::Prg710;
            p7_ = std::make_unique<Prg710Machine>(pc);
        }
        else a5_ = std::make_unique<A5120Machine>(cfg);
    }

    bool isK8915() const { return k8_ != nullptr; }
    bool isPrg() const { return p7_ != nullptr; }
    bool isPc1715() const { return pc_ != nullptr; }
    bool isP8000() const { return p8_ != nullptr; }
    bool isMc80() const { return mc_ != nullptr; }          // MC80.3x
    bool isMc80_2x() const { return m2_ != nullptr; }       // MC80.21/.22 (AP M12)
    bool isPrinter() const { return pr_ != nullptr; }       // Drucker SD 1157 (Entwurf 49, WP1)
    /// P8000 mit 16-Bit-Karte (U8001, MMU, Kopplung).
    bool hasP8000Karte16() const { return p8_ && p8_->karte16() != nullptr; }
    bool isPrg1() const { return p7_ && p7_->variante() == Prg710Machine::Config::Variante::Prg710_1; }
    /// Eine CPU, keine ZVE2/BUSRQ/Snapshots (K8915 und PRG).
    bool einCpu() const { return a5_ == nullptr; }
    const char* name() const {
        if (m2_) return Mc80_2xMachine::variantenName(m2_->variante());
        if (pr_) return PrinterMachine::typName(pr_->typ());
        return mc_ ? "MC80.30" : p8_ ? "P8000" : k8_ ? (gen2(*k8_) ? "K8915 Gen 2" : "K8915") : pc_ ? "PC 1715" : p7_ ? (isPrg1() ? "PRG 710-1" : "PRG 710") : "A5120"; }
    /// Anzeigename der (Haupt-)CPU in Meldungen: am A5120 „ZVE1“ (es gibt zwei).
    const char* cpuName() const { return a5_ ? "ZVE1" : p8_ ? "U880" : mc_ ? "ZVE" : m2_ ? "ZRE" : "CPU"; }
    A5120Machine* a5120() { return a5_.get(); }
    K8915Machine* k8915() { return k8_.get(); }
    Prg710Machine* prg() { return p7_.get(); }
    Pc1715Machine* pc1715() { return pc_.get(); }
    Mc80Machine* mc80() { return mc_.get(); }
    Mc80_2xMachine* mc80_2x() { return m2_.get(); }
    PrinterMachine* printer() { return pr_.get(); }
    P8000Machine* p8000() { return p8_.get(); }
    /// Erweiterungsmodul (A5120.16); nullptr ohne `--em` und immer am K8915.
    EM* em() { return a5_ ? a5_->em() : nullptr; }
    K1520Machine& base() {
        if (k8_) return *k8_;
        if (p7_) return *p7_;
        if (pc_) return *pc_;
        if (p8_) return *p8_;
        if (mc_) return *mc_;
        if (m2_) return *m2_;
        if (pr_) return *pr_;
        return *a5_;
    }

    // ─── Lebenslauf ──────────────────────────────────────────────────────────
    void powerOn() { base().powerOn(); }
    void reset()   { base().reset(); }
    int  run(int n) { return base().run(n); }
    void stop()    { base().stop(); }
    void clearStop() { if (k8_) k8_->clearStop(); else if (p7_) p7_->clearStop(); else if (pc_) pc_->clearStop(); else if (p8_) p8_->clearStop(); else if (mc_) mc_->clearStop(); else if (m2_) m2_->clearStop(); else if (pr_) pr_->clearStop(); else a5_->clearStop(); }

    // ─── Disketten ───────────────────────────────────────────────────────────
    bool mountDisk(int d, const std::string& p, const std::string& f, bool wp) {
        return base().mountDisk(d, p, f, wp);
    }
    bool unmountDisk(int d) { return base().unmountDisk(d); }
    std::string lastError() { return base().lastError(); }
    std::string diskNotice(int d) { return base().diskNotice(d); }

    // ─── Tastatur (ueber die Warteschlange der Maschine) ─────────────────────
    void keyPress(uint32_t k, bool sh, bool ct) { base().keyPress(k, sh, ct); }
    void keyRelease(uint32_t k) { base().keyRelease(k); }

    // ─── Speicher/E/A in CPU-Sicht (K8915: mit A8H-Abbildung) ────────────────
    uint8_t memReadDebug(uint16_t a) { return base().memReadDebug(a); }
    void    memWriteDebug(uint16_t a, uint8_t v) { base().memWriteDebug(a, v); }

    /**
     * @brief Ein Zeichen des Textbildes (Zeile, Spalte).  A5120: Bildspeicher F800H
     *        ueber die CPU-Sicht (unveraendert gegenueber vor AP-E4d).  K8915: direkt von
     *        der K7024 bei 1000H — ueber die CPU waere er bei A8H-Bit0 = 1 vom RAM
     *        verdeckt; Bit 7 (Cursor) wird ausgeblendet, sonst verschwaende das
     *        Zeichen unter dem Cursor aus jeder Suche.
     */
    uint8_t screenByte(int row, int col) {
        if (k8_) return (uint8_t)(k8_->screenChar(col, row) & 0x7F);
        if (p7_) return (uint8_t)(p7_->screenChar(col, row) & 0x7F);   // VRAM nur bei E8H[F]=FFH in CPU-Sicht
        if (pc_) return (uint8_t)(pc_->screenChar(col, row) & 0x7F);   // Bild kommt per DMA, nie ueber mem_read
        if (p8_) return (uint8_t)(p8_->screenChar(col, row) & 0x7F);   // Kern-Terminal tty1 (80 × 24)
        if (mc_) return (uint8_t)(mc_->screenChar(col, row) & 0x7F);   // MC80: Mustervergleich des VIS-Bilds, nie mem_read
        if (m2_) return (uint8_t)(m2_->screenChar(col, row) & 0x7F);   // MC80.2x: Zelle der DPL (32 × 8), nie mem_read
        if (pr_) return 0x20;   // Drucker: kein Bild
        if (bwsBild()) {   // Farb-BWS: Zeichen-RAM der Karte, auch bei eingeblendetem Farb-RAM
            if (row >= screenRows() || col >= screenCols()) return 0x20;
            return (uint8_t)(a5_->screenChar(col, row) & 0x7F);
        }
        if (a5_->zeigtK7023()) {   // altes Geraet (AP A6): K7023 64×16 ab FC00H; ausserhalb = Leerzeichen
            if (row >= 16 || col >= 64) return 0x20;
            return (uint8_t)(a5_->screenChar(col, row) & 0x7F);
        }
        const uint8_t c = a5_->memReadDebug((uint16_t)(0xF800 + row * 80 + col));
        return bit7Invers() ? uint8_t(c & 0x7F) : c;   // DSY5: invers ist dasselbe Zeichen
    }
    /// DSY5: Bit 7 ist Invers, nicht Kursor (screenByte() blendet es dann aus).
    bool bit7Invers() const { return a5_ && a5_->k7024().bit7Invers(); }
    /// A5120 mit Farb-BWS (Format 80x24 oder 64x32, im Betrieb umschaltbar).
    bool bwsBild() const { return a5_ && a5_->bildschirm() == A5120Machine::Config::Bildschirm::BWS; }
    /// Wie screenByte(), aber am DSY5 mit Bit 7 (Konsolenmodus).
    uint8_t screenCell(int row, int col) {
        return bit7Invers() ? a5_->memReadDebug((uint16_t)(0xF800 + row * 80 + col))
                            : screenByte(row, col);
    }
    /// Sichtbares Textbild: 64×16 an der K7023 (A5120 alt), sonst 80×24.
    int screenCols() const { return bwsBild() ? a5_->fbWidth() == 640 ? 80 : 64 : (a5_ && a5_->zeigtK7023()) ? 64 : m2_ ? 32 : pr_ ? 1 : 80; }
    int screenRows() const { return bwsBild() ? a5_->fbWidth() == 640 ? 24 : 32 : (a5_ && a5_->zeigtK7023()) ? 16 : mc_ ? 25 : m2_ ? 8 : pr_ ? 1 : 24; }

    // ─── CPU ─────────────────────────────────────────────────────────────────
    Z80& cpuDebug() {
        if (k8_) return k8Cpu(*k8_);
        if (p7_) return p7_->zre().cpu();
        if (pc_) return pc_->zre().cpu();
        if (p8_) return p8_->karte8().cpu();
        if (mc_) return mc_->zve().cpu();
        if (m2_) return m2_->zre().cpu();
        if (pr_) return pr_->cpu();
        return a5_->cpuDebug();
    }
    uint16_t cpuPC() { return cpuDebug().PC; }
    uint16_t cpuSP() { return cpuDebug().SP; }
    uint64_t cpuCycles() { return cpuDebug().cycles; }
    /// Maschinenuhr: am A5120 beide CPUs, am K8915 = CPU-Takte samt /WAIT-Takten.
    uint64_t machineCycles() {
        if (k8_) return k8_->totalCycles();
        if (p7_) return p7_->totalCycles();
        if (pc_) return pc_->totalCycles();
        if (p8_) return p8_->totalCycles();
        if (mc_) return mc_->totalCycles();
        if (m2_) return m2_->totalCycles();
        if (pr_) return pr_->totalCycles();
        return a5_->machineCycles();
    }
    bool isRomEnabled() {
        if (k8_) return k8RomEin(*k8_, 0x0000);
        if (p7_) return p7_->speicher().ortVon(0x0000).quelle == Prg710Speicher::Quelle::Zre;
        if (pc_) return pc_->zre().romEin();
        if (p8_) return (p8_->karte8().speicher().selekt(0x0000) & 1) != 0;   // EPROM bei 0000H selektiert
        if (m2_) return true;   // BSYS-ROM 0000H–0FFFH ist fest
        if (mc_) return true;   // EGOS-ROM 0000H–1FFFH ist fest (kein Overlay)
        if (pr_) return true;   // SD 1157: ROM 0000H–297FH ist fest
        return a5_->isRomEnabled();
    }

    void setCpuTraceCallback(std::function<void(const Z80&)> cb) {
        if (k8_) k8_->setCpuTraceCallback(std::move(cb));
        else if (p7_) p7_->setCpuTraceCallback(std::move(cb));
        else if (pc_) pc_->setCpuTraceCallback(std::move(cb));
        else if (p8_) p8_->setCpuTraceCallback(std::move(cb));
        else if (mc_) mc_->setCpuTraceCallback(std::move(cb));
        else if (m2_) m2_->setCpuTraceCallback(std::move(cb));
        else if (pr_) pr_->setCpuTraceCallback(std::move(cb));
        else     a5_->setCpuTraceCallback(std::move(cb));
    }
    void setZVE2TraceCallback(std::function<void(const Z80&)> cb) {
        if (a5_) a5_->setZVE2TraceCallback(std::move(cb));   // K8915: keine ZVE2
    }
    void setBusTrace(K1520Bus::BusTrace cb) {
        if (k8_) k8_->setBusTrace(std::move(cb));
        else if (p7_) p7_->setBusTrace(std::move(cb));
        else if (pc_) pc_->setBusTrace(std::move(cb));
        else if (p8_) p8_->setBusTrace(std::move(cb));
        else if (mc_) mc_->setBusTrace(std::move(cb));
        else if (m2_) m2_->setBusTrace(std::move(cb));
        else if (pr_) pr_->setBusTrace(std::move(cb));
        else     a5_->setBusTrace(std::move(cb));
    }

    // ─── Nur A5120 — am K8915 ruhige Ersatzwerte (s. Dateikopf) ──────────────
    Z80& zve2Debug() { return a5_ ? a5_->zve2Debug() : dummy_zve2_; }
    uint16_t zve2PC() { return a5_ ? a5_->zve2PC() : 0; }
    bool isBUSRQ() { return a5_ ? a5_->isBUSRQ() : false; }
    bool isZVE2InReset() { return a5_ ? a5_->isZVE2InReset() : true; }
    bool isZVE2Waiting() { return a5_ ? a5_->isZVE2Waiting() : false; }
    bool busMasterIsZVE2() { return a5_ ? a5_->busMasterIsZVE2() : false; }
    uint16_t busMasterPC() { return a5_ ? a5_->busMasterPC() : cpuPC(); }

    void captureState(A5120Machine::MachineSnapshot& s, bool raf_inhalt = true) {
        if (a5_) a5_->captureState(s, raf_inhalt);
    }
    bool restoreState(const A5120Machine::MachineSnapshot& s) { return a5_ && a5_->restoreState(s); }
    // Save-State: A5120 (v7) und P8000 (P8KS v2); die uebrigen Maschinen haben keinen.
    bool saveState(const std::string& p) { return p8_ ? p8_->saveState(p) : (a5_ && a5_->saveState(p)); }
    bool loadState(const std::string& p) { return p8_ ? p8_->loadState(p) : (a5_ && a5_->loadState(p)); }
    std::string stateError() const { return p8_ ? p8_->stateError() : a5_ ? a5_->stateError() : std::string(); }

    // ─── Karten ──────────────────────────────────────────────────────────────
    K5122::DebugState k5122State() {
        if (k8_) return k8_->afs().debugState();
        if (p7_) return p7_->afs().debugState();
        if (pc_) return pc_->afs().debugState();
        if (p8_ || mc_ || m2_ || pr_) return K5122::DebugState{};   // P8000: U8272, kein K5122; MC80/Drucker: keine Diskette
        return a5_->k5122State();
    }
    Z80PIO::DebugState k5122CtrlPioState() {
        if (k8_) return k8_->afs().ctrlPio().debugState();
        if (p7_) return p7_->afs().ctrlPio().debugState();
        if (pc_) return pc_->afs().ctrlPio().debugState();
        if (p8_ || mc_ || m2_ || pr_) return Z80PIO::DebugState{};
        return a5_->k5122CtrlPioState();
    }
    Z80PIO::DebugState k5122DataPioState() {
        if (k8_) return k8_->afs().dataPio().debugState();
        if (p7_) return p7_->afs().dataPio().debugState();
        if (pc_) return pc_->afs().dataPio().debugState();
        if (p8_ || mc_ || m2_ || pr_) return Z80PIO::DebugState{};
        return a5_->k5122DataPioState();
    }
    const K1520Bus::IntAck& lastIntAck() {
        if (k8_) return k8_->lastIntAck();
        if (p7_) return p7_->lastIntAck();
        if (pc_) return pc_->bus().lastIntAck();
        if (p8_) return p8_->bus().lastIntAck();
        if (mc_) return mc_->bus().lastIntAck();
        if (m2_) return m2_->bus().lastIntAck();
        if (pr_) return pr_->bus().lastIntAck();
        return a5_->lastIntAck();
    }

    /** @brief Alle Interruptquellen in Kettenfolge (K8915: K5122 → ZRE-CTC → ATS). */
    std::vector<IntSource> interruptSources() {
        if (a5_) return a5_->interruptSources();
        std::vector<IntSource> out;
        int pos = 0;
        if (p8_) {   // Kette DMA – PIO2 – CTC0 – SIO0 – SIO1 – PIO0 – PIO1 – CTC1 (Schaltplan 8-Bit §3)
            P8000Karte8& k = p8_->karte8();
            auto addPio = [&](Z80PIO& pio, const char* name) {
                const auto st = pio.debugState();
                for (int p = 0; p < 2; ++p) {
                    IntSource s;
                    s.device = std::string(name) + " " + (p ? "B" : "A");
                    s.vector = st.port[p].vector; s.ie = st.port[p].ie;
                    s.pending = st.port[p].pending; s.ius = st.port[p].ius;
                    s.iei = st.port[p].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            auto addCtc = [&](Z80CTC& ctc, const char* name) {
                auto st = ctc.debugState();
                for (int c = 0; c < 4; ++c) {
                    IntSource s;
                    s.device = std::string(name) + " ch" + char('0' + c);
                    s.vector = (uint8_t)(st.vecBase | (c << 1));
                    s.ie = st.ch[c].intEn; s.pending = st.ch[c].intPending;
                    s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            auto addSio = [&](Z80SIO& sio, const char* name) {
                auto st = sio.debugState();
                for (int c = 0; c < 2; ++c) {
                    IntSource s;
                    s.device = std::string(name) + " " + (c ? "B" : "A");
                    s.vector = st.ch[1].wr2; s.exact = false;
                    s.ie = (st.ch[c].wr1 & 0x1F) != 0;
                    s.pending = st.ch[c].irqRx || st.ch[c].irqTx || st.ch[c].irqExt;
                    s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            {   // UA858: vorderstes Glied
                const auto d = p8_->floppy8().dma().sicht();
                IntSource s;
                s.device = "UA858 DMA";
                s.vector = d.vektorRoh; s.ie = d.intFreigabe; s.pending = d.intAnstehend; s.ius = d.ius;
                s.iei = d.iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            addPio(k.pio2(), "PIO2 (Floppy-Port)");
            addCtc(k.ctc0(), "CTC0");
            addSio(k.sio0(), "SIO0 (A tty0, B tty1)");
            addSio(k.sio1(), "SIO1 (A tty2, B tty3)");
            addPio(k.pio0(), "PIO0 (Kopplung)");
            addPio(k.pio1(), "PIO1 (EPROMmer)");
            addCtc(k.ctc1(), "CTC1");
            return out;
        }
        if (mc_) {   // MC80: ZVE (CTC → PIO), dann ASP (SIO → CTC → PIO) [? Kartenreihenfolge, hardware_3x.md §7]
            auto addPio = [&](const Z80PIO::DebugState& st, const char* name) {
                for (int p = 0; p < 2; ++p) {
                    IntSource s;
                    s.device = std::string(name) + " " + (p ? "B" : "A");
                    s.vector = st.port[p].vector; s.ie = st.port[p].ie;
                    s.pending = st.port[p].pending; s.ius = st.port[p].ius;
                    s.iei = st.port[p].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            auto addCtc = [&](Z80CTC& ctc, const char* name) {
                auto st = ctc.debugState();
                for (int c = 0; c < 4; ++c) {
                    IntSource s;
                    s.device = std::string(name) + " ch" + char('0' + c);
                    s.vector = (uint8_t)(st.vecBase | (c << 1));
                    s.ie = st.ch[c].intEn; s.pending = st.ch[c].intPending;
                    s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            addCtc(mc_->zve().ctc(), "ZVE CTC");
            addPio(mc_->zve().pio().debugState(), "ZVE PIO");
            auto ss = mc_->asp().sio().debugState();
            for (int c = 0; c < 2; ++c) {
                IntSource s;
                s.device = std::string("ASP SIO ") + (c ? "B" : "A (Tastatur)");
                s.vector = ss.ch[1].wr2; s.exact = false;
                s.ie = (ss.ch[c].wr1 & 0x1F) != 0;
                s.pending = ss.ch[c].irqRx || ss.ch[c].irqTx || ss.ch[c].irqExt;
                s.ius = ss.ch[c].ius; s.iei = ss.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            addCtc(mc_->asp().ctc(), "ASP CTC");
            addPio(mc_->asp().pio().debugState(), "ASP PIO");
            return out;
        }
        if (pr_ && pr_->istK6313()) {   // K6313: CTC D101 → CTC D102 → PIO D104 → PIO D105 → SIO (hardware.md §1, Reihenfolge gelesen [?])
            K6313Ccb& k3 = pr_->k6313();
            for (int i = 0; i < 2; ++i) {
                auto cs = (i ? k3.ctc102() : k3.ctc101()).debugState();
                for (int c = 0; c < 4; ++c) {
                    IntSource s;
                    s.device = std::string(i ? "CTC D102 ch" : "CTC D101 ch") + char('0' + c);
                    s.vector = (uint8_t)(cs.vecBase | (c << 1));
                    s.ie = cs.ch[c].intEn; s.pending = cs.ch[c].intPending;
                    s.ius = cs.ch[c].ius; s.iei = cs.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            }
            for (int q = 0; q < 2; ++q) {
                auto ps = (q ? k3.pio105() : k3.pio104()).debugState();
                for (int p = 0; p < 2; ++p) {
                    IntSource s;
                    s.device = std::string(q ? "PIO D105 " : "PIO D104 ") + (p ? "B" : "A");
                    s.vector = ps.port[p].vector; s.ie = ps.port[p].ie; s.pending = ps.port[p].pending;
                    s.ius = ps.port[p].ius; s.iei = ps.port[p].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            }
            auto ss = k3.sio().debugState();
            for (int c = 0; c < 2; ++c) {
                IntSource s;
                s.device = std::string("SIO ") + (c ? "B" : "A (V.24)");
                s.vector = ss.ch[1].wr2; s.exact = false;
                s.ie = (ss.ch[c].wr1 & 0x1F) != 0;
                s.pending = ss.ch[c].irqRx || ss.ch[c].irqTx || ss.ch[c].irqExt;
                s.ius = ss.ch[c].ius; s.iei = ss.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            return out;
        }
        if (pr_ && pr_->istK6316()) {   // K6316: CTC D5 → CTC D10 → PIO D12 → SIO (Schaltplan Blatt 03)
            K6316Steuerung& k6 = pr_->k6316();
            for (int i = 0; i < 2; ++i) {
                auto cs = (i ? k6.ctc10() : k6.ctc5()).debugState();
                for (int c = 0; c < 4; ++c) {
                    IntSource s;
                    s.device = std::string(i ? "CTC D10 ch" : "CTC D5 ch") + char('0' + c);
                    s.vector = (uint8_t)(cs.vecBase | (c << 1));
                    s.ie = cs.ch[c].intEn; s.pending = cs.ch[c].intPending;
                    s.ius = cs.ch[c].ius; s.iei = cs.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            }
            auto ps = k6.pio12().debugState();
            for (int p = 0; p < 2; ++p) {
                IntSource s;
                s.device = std::string("PIO D12 ") + (p ? "B" : "A");
                s.vector = ps.port[p].vector; s.ie = ps.port[p].ie; s.pending = ps.port[p].pending;
                s.ius = ps.port[p].ius; s.iei = ps.port[p].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            auto ss = k6.sio().debugState();
            for (int c = 0; c < 2; ++c) {
                IntSource s;
                s.device = std::string("SIO ") + (c ? "B (IFSS)" : "A (V.24)");
                s.vector = ss.ch[1].wr2; s.exact = false;
                s.ie = (ss.ch[c].wr1 & 0x1F) != 0;
                s.pending = ss.ch[c].irqRx || ss.ch[c].irqTx || ss.ch[c].irqExt;
                s.ius = ss.ch[c].ius; s.iei = ss.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            return out;
        }
        if (pr_) {   // SD 1157: CTC → PIO 2 → PIO 1 → SIO → PIO 3 [? Reihenfolge nicht belegt, hardware.md §8]
            auto addPio = [&](const Z80PIO::DebugState& st, const char* name) {
                for (int p = 0; p < 2; ++p) {
                    IntSource s;
                    s.device = std::string(name) + " " + (p ? "B" : "A");
                    s.vector = st.port[p].vector; s.ie = st.port[p].ie;
                    s.pending = st.port[p].pending; s.ius = st.port[p].ius;
                    s.iei = st.port[p].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            Sd1157Steuerung& st = pr_->sd1157();
            {
                auto cs = st.ctc().debugState();
                for (int c = 0; c < 4; ++c) {
                    IntSource s;
                    s.device = std::string("CTC ch") + char('0' + c);
                    s.vector = (uint8_t)(cs.vecBase | (c << 1));
                    s.ie = cs.ch[c].intEn; s.pending = cs.ch[c].intPending;
                    s.ius = cs.ch[c].ius; s.iei = cs.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            }
            addPio(st.pio2().debugState(), "PIO 2 (Wagen)");
            addPio(st.pio1().debugState(), "PIO 1 (Papier)");
            auto ss = st.sio().debugState();
            for (int c = 0; c < 2; ++c) {
                IntSource s;
                s.device = std::string("SIO ") + (c ? "B (IFSS)" : "A (V.24)");
                s.vector = ss.ch[1].wr2; s.exact = false;
                s.ie = (ss.ch[c].wr1 & 0x1F) != 0;
                s.pending = ss.ch[c].irqRx || ss.ch[c].irqTx || ss.ch[c].irqExt;
                s.ius = ss.ch[c].ius; s.iei = ss.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            addPio(st.pio3().debugState(), "PIO 3 (Bedienfeld)");
            return out;
        }
        if (m2_) {   // MC80.2x: DPL (CTC → PIO), MBI (CTC → PIO), ZRE (CTC → PIO) [? Kette DPL → MBI → ZRE]
            auto addPio = [&](const Z80PIO::DebugState& st, const char* name) {
                for (int p = 0; p < 2; ++p) {
                    IntSource s;
                    s.device = std::string(name) + " " + (p ? "B" : "A");
                    s.vector = st.port[p].vector; s.ie = st.port[p].ie;
                    s.pending = st.port[p].pending; s.ius = st.port[p].ius;
                    s.iei = st.port[p].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            auto addCtc = [&](Z80CTC& ctc, const char* name) {
                auto st = ctc.debugState();
                for (int c = 0; c < 4; ++c) {
                    IntSource s;
                    s.device = std::string(name) + " ch" + char('0' + c);
                    s.vector = (uint8_t)(st.vecBase | (c << 1));
                    s.ie = st.ch[c].intEn; s.pending = st.ch[c].intPending;
                    s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            addCtc(m2_->dpl().ctc(), "DPL CTC");
            addPio(m2_->dpl().pio().debugState(), "DPL PIO");
            addCtc(m2_->mbi().ctc(), "MBI CTC");
            addPio(m2_->mbi().pio().debugState(), "MBI PIO");
            addCtc(m2_->zre().ctc(), "ZRE CTC");
            addPio(m2_->zre().pio().debugState(), "ZRE PIO");
            return out;
        }
        if (pc_) {   // Kette Steuer-PIO → Daten-PIO → CTC0 → SIO0 (Plan §3.5, Merkposten)
            auto addPio = [&](const Z80PIO::DebugState& st, const char* name) {
                for (int p = 0; p < 2; ++p) {
                    IntSource s;
                    s.device = std::string(name) + " " + (p ? "B" : "A");
                    s.vector = st.port[p].vector; s.ie = st.port[p].ie;
                    s.pending = st.port[p].pending; s.ius = st.port[p].ius;
                    s.iei = st.port[p].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            auto st = pc_->zre().ctc().debugState();
            addPio(pc_->afs().ctrlPio().debugState(), "FD Steuer-PIO");
            addPio(pc_->afs().dataPio().debugState(), "FD Daten-PIO");
            for (int c = 0; c < 4; ++c) {
                IntSource s;
                s.device = std::string("ZRE CTC0 ch") + char('0' + c);
                s.vector = (uint8_t)(st.vecBase | (c << 1));
                s.ie = st.ch[c].intEn; s.pending = st.ch[c].intPending;
                s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            auto ss = pc_->zre().sio().debugState();
            for (int c = 0; c < 2; ++c) {
                IntSource s;
                s.device = std::string("ZRE SIO0 ") + (c ? "B" : "A (Tastatur)");
                s.vector = ss.ch[1].wr2; s.exact = false;
                s.ie = (ss.ch[c].wr1 & 0x1F) != 0;
                s.pending = ss.ch[c].irqRx || ss.ch[c].irqTx || ss.ch[c].irqExt;
                s.ius = ss.ch[c].ius; s.iei = ss.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
            return out;
        }
        if (p7_) {   // Kette K5122 → ZRE (CTC, PIO) → K8025 (SIO A33, SIO A32)
            auto addPio = [&](const Z80PIO::DebugState& st, const char* name) {
                for (int p = 0; p < 2; ++p) {
                    IntSource s;
                    s.device = std::string(name) + " " + (p ? "B" : "A");
                    s.vector = st.port[p].vector; s.ie = st.port[p].ie;
                    s.pending = st.port[p].pending; s.ius = st.port[p].ius;
                    s.iei = st.port[p].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            auto addCtc = [&](Z80CTC& ctc, const char* name) {
                auto st = ctc.debugState();
                for (int c = 0; c < 4; ++c) {
                    IntSource s;
                    s.device = std::string(name) + " ch" + char('0' + c);
                    s.vector = (uint8_t)(st.vecBase | (c << 1));
                    s.ie = st.ch[c].intEn; s.pending = st.ch[c].intPending;
                    s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            auto addSio = [&](Z80SIO& sio, const char* name) {
                auto st = sio.debugState();
                for (int c = 0; c < 2; ++c) {
                    IntSource s;
                    s.device = std::string(name) + " " + (c ? "B" : "A");
                    s.vector = st.ch[1].wr2; s.exact = false;
                    s.ie = (st.ch[c].wr1 & 0x1F) != 0;
                    s.pending = st.ch[c].irqRx || st.ch[c].irqTx || st.ch[c].irqExt;
                    s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                    out.push_back(std::move(s));
                }
            };
            addPio(p7_->afs().ctrlPio().debugState(), "K5122 ctrl-PIO");
            addPio(p7_->afs().dataPio().debugState(), "K5122 data-PIO");
            addCtc(p7_->zre().ctc(), "ZRE CTC");
            addPio(p7_->zre().pio().debugState(), "ZRE PIO");
            addSio(p7_->ass().sioA33(), "K8025 SIO A33");
            addSio(p7_->ass().sioA32(), isPrg1() ? "K8025 SIO A32 (B=Tastatur K7672)" : "K8025 SIO A32");
            return out;
        }
        auto addPio = [&](const Z80PIO::DebugState& st, const char* name) {
            for (int p = 0; p < 2; ++p) {
                IntSource s;
                s.device = std::string(name) + " " + (p ? "B" : "A");
                s.vector = st.port[p].vector; s.ie = st.port[p].ie;
                s.pending = st.port[p].pending; s.ius = st.port[p].ius;
                s.iei = st.port[p].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
        };
        auto addCtc = [&](Z80CTC& ctc, const char* name) {
            auto st = ctc.debugState();
            for (int c = 0; c < 4; ++c) {
                IntSource s;
                s.device = std::string(name) + " ch" + char('0' + c);
                s.vector = (uint8_t)(st.vecBase | (c << 1));
                s.ie = st.ch[c].intEn; s.pending = st.ch[c].intPending;
                s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
        };
        auto addSio = [&](Z80SIO& sio, const char* name) {
            auto st = sio.debugState();
            for (int c = 0; c < 2; ++c) {
                IntSource s;
                s.device = std::string(name) + " " + (c ? "B" : "A");
                s.vector = st.ch[1].wr2; s.exact = false;
                s.ie = (st.ch[c].wr1 & 0x1F) != 0;
                s.pending = st.ch[c].irqRx || st.ch[c].irqTx || st.ch[c].irqExt;
                s.ius = st.ch[c].ius; s.iei = st.ch[c].iei; s.chain = pos++;
                out.push_back(std::move(s));
            }
        };
        addPio(k8_->afs().ctrlPio().debugState(), "K5122 ctrl-PIO");
        addPio(k8_->afs().dataPio().debugState(), "K5122 data-PIO");
        if (gen2(*k8_)) {   // K2521: IEI → CTC → PIO → IEO
            addCtc(k8_->k2521().ctc(), "ZRE K2521 CTC");
            addPio(k8_->k2521().pio().debugState(), "ZRE K2521 PIO");
        } else addCtc(k8_->zre().ctc(), "ZRE CTC");
        addSio(k8_->ats().sio1(), "ATS SIO1");
        addSio(k8_->ats().sio2(), "ATS SIO2 (B=Tastatur)");
        addCtc(k8_->ats().ctc1(), "ATS CTC1");
        addCtc(k8_->ats().ctc2(), "ATS CTC2");
        return out;
    }

private:
    std::unique_ptr<A5120Machine> a5_;
    std::unique_ptr<K8915Machine> k8_;
    std::unique_ptr<Prg710Machine> p7_;
    std::unique_ptr<Pc1715Machine> pc_;
    std::unique_ptr<P8000Machine> p8_;
    std::unique_ptr<Mc80Machine> mc_;
    std::unique_ptr<Mc80_2xMachine> m2_;
    std::unique_ptr<PrinterMachine> pr_;
    Z80 dummy_zve2_;   ///< K8915: Platzhalter, nie ausgefuehrt (Kommandos sind abgefangen)
};

}  // namespace dbgm
