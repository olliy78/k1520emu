#pragma once
/**
 * @file a5120_konfig_text.h
 * @brief Konfigurationstext des A5120 (`schluessel=wert;…`) -> A5120Machine::Config.
 *
 * EINE Stelle fuer die C-ABI (`k1520_create_a5120_text`) und die Werkzeuge (`--ram`,
 * `--bildschirm`, `--schalter`, …), damit beide dieselben Namen und dieselben Fehlermeldungen
 * haben (Entwurf 33 §8 N4).
 *
 * Schluessel (Gross-/Kleinschreibung egal, Trenner `;` oder `,`):
 *   ausfuehrung = neu | alt | kmbg   Huelle: setzt die Einzelfelder einer Ausfuehrung; wird
 *                                    IMMER zuerst ausgewertet, die anderen Schluessel
 *                                    ueberschreiben danach einzeln
 *   ram         = k3526 | k3525_1 | k3525_2 | k3525_4
 *   bildschirm  = k7024 | k7023 | beide | dsy5 | bws | bws64
 *                                    bws = Farb-BWS (H. Poppe), bws64 = dieselbe mit JP4 auf 64x32 nach Reset
 *   schalter    = k7024 | k7023      Anfangsstellung des Umschalters, nur mit bildschirm=beide
 *   tastatur    = k7637 | k7636
 *   laderom     = v09_2 | v09_1 | v06 | ul4
 *   kassette    = 0 | 1
 *   afs         = k5122 | k5120 | k5126   Floppy-Controller
 *   em          = none | em064 | em256
 *   k3521       = aus | <Hex-Adresse im 4-KB-Raster, 0 .. f000>[+<Hex>...]   akkugepuffertes RAM K3521.30
 *                 (bis zu 4 Karten mit '+' verbunden, z. B. k3521=8000+9000 — das Komma trennt schon die Paare; N10h; Basen duerfen sich nicht ueberdecken)
 *   k3521_memdi = bus | memdi1 | memdi2   (S1:02, nur mit k3521)
 *   aup         = 0 | 1           AUP 062-8531, Tastaturteil auf 40H-43H (Entwurf 33 N10c)
 *   aup_alpha   = led | ohne | mit   Annahme A3: wer die K7633-Tabelle waehlt (nur mit aup=1)
 *   aup_sonder  = 0 | 1           AUP-Sonderschnittstelle: CTC B0H-B3H + SIO B4H-B7H, Kanal B nach aussen
 *                                 (vierte Schnittstelle des SerialHub), nur mit aup=1 (Entwurf 33 N10d)
 *   sicherheitsstecker = 0 | 1..6    Sicherheitsstecker (Sicherheitsstecker) der K7637, 0 = keins (Vorgabe); AP S3b
 *   sicherheitsstecker_geraet = passt | falsch   Geraetekennung des Elements (falsch: alle SL High)
 *   (die Ablagedatei der K3521 steht NICHT im Text — Werte werden kleingeschrieben und
 *    Leerraum entfernt; Pfad ueber k1520_k3521_datei bzw. --k3521-datei)
 */
#include "core/machines/a5120/a5120.h"
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace a5120konfig {

inline std::string klein(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

/// Ein Schluessel/Wert-Paar auf @p cfg anwenden; false + @p err bei unbekanntem Schluessel/Wert.
/// Startzahl fuer em_zufall / --em-zufall: nur Ziffern, 0..4294967295 (0 = aus).
inline bool saat(const std::string& v, uint32_t& aus) {
    if (v.empty() || v.size() > 10) return false;
    uint64_t n = 0;
    for (char c : v) {
        if (c < '0' || c > '9') return false;
        n = n * 10 + unsigned(c - '0');
    }
    if (n > 0xFFFFFFFFull) return false;
    aus = uint32_t(n);
    return true;
}

/// Takt des U8001 fuer em_mhz / --em-mhz: ganze MHz, 1..20.
inline bool mhz(const std::string& v, uint32_t& aus) {
    uint32_t n = 0;
    if (!saat(v, n) || n < 1 || n > 20) return false;
    aus = n;
    return true;
}

inline bool wert(A5120Machine::Config& cfg, const std::string& schluessel_in,
                 const std::string& wert_in, std::string& err) {
    using C = A5120Machine::Config;
    const std::string k = klein(schluessel_in), v = klein(wert_in);
    if (v.empty()) { err = "A5120-Konfiguration: '" + k + "' ohne Wert"; return false; }
    if (k == "ausfuehrung") {
        C::Ausfuehrung a;
        if      (v == "neu")  a = C::Ausfuehrung::Neu;
        else if (v == "alt")  a = C::Ausfuehrung::Alt;
        else if (v == "kmbg") a = C::Ausfuehrung::Kmbg;
        else { err = "ausfuehrung: unbekannt '" + v + "' (neu|alt|kmbg)"; return false; }
        const auto em = cfg.em;
        cfg = C::fuerAusfuehrung(a);
        cfg.em = em;
    } else if (k == "ram") {
        if      (v == "k3526")    cfg.ram = C::Ram::K3526;
        else if (v == "k3525_1")  cfg.ram = C::Ram::K3525_1x;
        else if (v == "k3525_2")  cfg.ram = C::Ram::K3525_2x;
        else if (v == "k3525_4")  cfg.ram = C::Ram::K3525_4x;
        else { err = "ram: unbekannt '" + v + "' (k3526|k3525_1|k3525_2|k3525_4)"; return false; }
    } else if (k == "bildschirm") {
        if      (v == "k7024") cfg.bildschirm = C::Bildschirm::K7024;
        else if (v == "k7023") cfg.bildschirm = C::Bildschirm::K7023;
        else if (v == "beide") cfg.bildschirm = C::Bildschirm::Beide;
        else if (v == "dsy5")  cfg.bildschirm = C::Bildschirm::DSY5;
        else if (v == "bws" || v == "bws64") cfg.bildschirm = C::Bildschirm::BWS;
        else { err = "bildschirm: unbekannt '" + v + "' (k7024|k7023|beide|dsy5|bws|bws64)"; return false; }
        cfg.bws_start64 = v == "bws64";
    } else if (k == "schalter") {
        if      (v == "k7024") cfg.bildschirm_schalter = C::Bildschirm::K7024;
        else if (v == "k7023") cfg.bildschirm_schalter = C::Bildschirm::K7023;
        else { err = "schalter: unbekannt '" + v + "' (k7024|k7023)"; return false; }
    } else if (k == "tastatur") {
        if      (v == "k7637") cfg.tastatur = C::Tastatur::K7637;
        else if (v == "k7636") cfg.tastatur = C::Tastatur::K7636;
        else { err = "tastatur: unbekannt '" + v + "' (k7637|k7636)"; return false; }
    } else if (k == "laderom") {
        if      (v == "v09_2") cfg.laderom = K2526::Laderom::V09_2;
        else if (v == "v09_1") cfg.laderom = K2526::Laderom::V09_1;
        else if (v == "v06")   cfg.laderom = K2526::Laderom::V06;
        else if (v == "ul4")   cfg.laderom = K2526::Laderom::UL4;
        else if (v == "bc25_lr3") cfg.laderom = K2526::Laderom::BC25_LR3;
        else if (v == "bc25_lr1") cfg.laderom = K2526::Laderom::BC25_LR1;
        else { err = "laderom: unbekannt '" + v + "' (v09_2|v09_1|v06|ul4|bc25_lr3|bc25_lr1)"; return false; }
    } else if (k == "afs") {
        if      (v == "k5122") cfg.afs = C::Afs::K5122;
        else if (v == "k5120") cfg.afs = C::Afs::K5120;
        else if (v == "k5126") cfg.afs = C::Afs::K5126;
        else { err = "afs: unbekannt '" + v + "' (k5122|k5120|k5126)"; return false; }
    } else if (k == "kassette") {
        if      (v == "1" || v == "ja")   cfg.kassette = true;
        else if (v == "0" || v == "nein") cfg.kassette = false;
        else { err = "kassette: unbekannt '" + v + "' (0|1)"; return false; }
    } else if (k == "em") {
        cfg.em_ram4m = false;
        if      (v == "none")  cfg.em = C::Em::none;
        else if (v == "em064") cfg.em = C::Em::em064;
        else if (v == "em256") cfg.em = C::Em::em256;
        else if (v == "em1024") { cfg.em = C::Em::em1024; cfg.em_mapper = false; }
        else if (v == "em1024+mapper") { cfg.em = C::Em::em1024; cfg.em_mapper = true; }   // Entwurf 52
        else if (v == "em1024+mapper+4m") { cfg.em = C::Em::em1024; cfg.em_mapper = true; cfg.em_ram4m = true; }
        else { err = "em: unbekannt '" + v + "' (none|em064|em256|em1024|em1024+mapper|em1024+mapper+4m)"; return false; }
    } else if (k == "em_mapper") {
        if      (v == "1" || v == "ja")   cfg.em_mapper = true;
        else if (v == "0" || v == "nein") cfg.em_mapper = false;
        else { err = "em_mapper: unbekannt '" + v + "' (0|1; nur mit em=em1024)"; return false; }
    } else if (k == "em_zufall") {
        if (!saat(v, cfg.em_zufall)) { err = "em_zufall: '" + v + "' ist keine Zahl 0..4294967295 (0 = aus)"; return false; }
    } else if (k == "em_mhz") {
        if (!mhz(v, cfg.em_mhz)) { err = "em_mhz: '" + v + "' ist kein Takt 1..20 (MHz)"; return false; }
    } else if (k == "k3521") {
        // Liste kommagetrennter Hex-Basen (bis 4 Karten, N10h): "8000" oder "8000,9000".
        cfg.k3521_basis = -1;
        cfg.k3521_weitere.clear();
        if (v == "aus" || v == "none") return true;
        size_t pos = 0;
        int n = 0;
        while (true) {
            const size_t komma = v.find('+', pos);
            const std::string t = v.substr(pos, komma == std::string::npos ? std::string::npos : komma - pos);
            if (t.empty() || t.size() > 4 || t.find_first_not_of("0123456789abcdef") != std::string::npos) {
                err = "k3521: unbekannt '" + t + "' (aus|Hex-Adresse 0..f000 im 4-KB-Raster, bis zu 4 mit '+' verbunden)";
                return false;
            }
            const long a = std::stol(t, nullptr, 16);
            if (a % 0x1000 != 0) {
                err = "k3521: '" + t + "' liegt nicht im 4-KB-Raster (0, 1000, 2000 ... f000)";
                return false;
            }
            if (n >= 4) { err = "k3521: hoechstens 4 Karten"; return false; }
            if (n == 0) cfg.k3521_basis = static_cast<int>(a);
            else cfg.k3521_weitere.push_back({static_cast<int>(a), {}});
            ++n;
            if (komma == std::string::npos) break;
            pos = komma + 1;
        }
    } else if (k == "k3521_memdi") {
        if      (v == "bus")    cfg.k3521_memdi = K3521::Memdi::Bus;
        else if (v == "memdi1") cfg.k3521_memdi = K3521::Memdi::Memdi1;
        else if (v == "memdi2") cfg.k3521_memdi = K3521::Memdi::Memdi2;
        else { err = "k3521_memdi: unbekannt '" + v + "' (bus|memdi1|memdi2)"; return false; }
    } else if (k == "aup") {
        if      (v == "1" || v == "ja")   cfg.aup = true;
        else if (v == "0" || v == "nein") cfg.aup = false;
        else { err = "aup: unbekannt '" + v + "' (0|1)"; return false; }
    } else if (k == "aup_alpha") {
        if      (v == "led")  cfg.aup_alpha = AUP::Alpha::NachLed;
        else if (v == "ohne") cfg.aup_alpha = AUP::Alpha::Ohne;
        else if (v == "mit")  cfg.aup_alpha = AUP::Alpha::Mit;
        else { err = "aup_alpha: unbekannt '" + v + "' (led|ohne|mit)"; return false; }
    } else if (k == "aup_sonder") {
        if      (v == "1" || v == "ja")   cfg.aup_sonder = true;
        else if (v == "0" || v == "nein") cfg.aup_sonder = false;
        else { err = "aup_sonder: unbekannt '" + v + "' (0|1)"; return false; }
    } else if (k == "sicherheitsstecker") {
        if (v.size() == 1 && v[0] >= '0' && v[0] <= '6') cfg.sicherheitsstecker = v[0] - '0';
        else { err = "sicherheitsstecker: unbekannt '" + v + "' (0..6)"; return false; }
    } else if (k == "sicherheitsstecker_geraet") {
        if      (v == "passt")  cfg.sicherheitsstecker_geraet_passt = true;
        else if (v == "falsch") cfg.sicherheitsstecker_geraet_passt = false;
        else { err = "sicherheitsstecker_geraet: unbekannt '" + v + "' (passt|falsch)"; return false; }
    } else {
        err = "A5120-Konfiguration: unbekannter Schluessel '" + k +
              "' (ausfuehrung|afs|ram|bildschirm|schalter|tastatur|laderom|kassette|em|k3521|k3521_memdi|aup|aup_alpha|aup_sonder|sicherheitsstecker|sicherheitsstecker_geraet)";
        return false;
    }
    return true;
}

/// Folgefehler, die erst die fertige Konfiguration zeigt (Schalter ohne zwei Karten).
inline bool pruefe(const A5120Machine::Config& cfg, bool schalter_gesetzt, std::string& err) {
    if (schalter_gesetzt && cfg.bildschirm != A5120Machine::Config::Bildschirm::Beide) {
        err = "schalter: nur mit bildschirm=beide";
        return false;
    }
    if (cfg.k3521_basis < 0 && cfg.k3521_memdi != K3521::Memdi::Bus) {
        err = "k3521_memdi: nur mit k3521";
        return false;
    }
    if (!cfg.aup && cfg.aup_alpha != AUP::Alpha::NachLed) {
        err = "aup_alpha: nur mit aup=1";
        return false;
    }
    if (!cfg.aup && cfg.aup_sonder) {
        err = "aup_sonder: nur mit aup=1";
        return false;
    }
    return true;
}

/// Ganzen Text auswerten.  `ausfuehrung` zuerst (es setzt die Einzelfelder neu auf), der
/// Rest in Textreihenfolge.  Leerer Text = nichts zu tun.
inline bool text(A5120Machine::Config& cfg, const std::string& t, std::string& err) {
    std::vector<std::pair<std::string, std::string>> paare;
    size_t pos = 0;
    while (pos <= t.size()) {
        size_t ende = t.find_first_of(";,", pos);
        if (ende == std::string::npos) ende = t.size();
        std::string teil = t.substr(pos, ende - pos);
        pos = ende + 1;
        teil.erase(std::remove_if(teil.begin(), teil.end(),
                                  [](unsigned char c) { return std::isspace(c); }), teil.end());
        if (teil.empty()) continue;
        const size_t gl = teil.find('=');
        if (gl == std::string::npos) {
            err = "A5120-Konfiguration: '" + teil + "' ohne '=' (schluessel=wert)";
            return false;
        }
        paare.emplace_back(teil.substr(0, gl), teil.substr(gl + 1));
    }
    bool schalter = false;
    for (const auto& p : paare)
        if (klein(p.first) == "ausfuehrung" && !wert(cfg, p.first, p.second, err)) return false;
    for (const auto& p : paare) {
        const std::string k = klein(p.first);
        if (k == "ausfuehrung") continue;
        if (k == "schalter") schalter = true;
        if (!wert(cfg, p.first, p.second, err)) return false;
    }
    return pruefe(cfg, schalter, err);
}

}  // namespace a5120konfig
