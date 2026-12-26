#include "bausteine.h"

#include <string>

namespace emnetz {
namespace {

std::string nr(const char* s, int k) { return s + std::to_string(k); }

/// Flanke L->H sicher, moeglich (mit unbestimmtem Takt) oder keine
enum class Flanke { Nein, Ja, Unklar };
Flanke flanke(Pegel alt, Pegel neu) {
    if (alt == neu) return Flanke::Nein;
    if (alt == Pegel::L && neu == Pegel::H) return Flanke::Ja;
    if (alt == Pegel::H || neu == Pegel::L) return Flanke::Nein;
    return Flanke::Unklar;
}
/// Nach einer unklaren Uebernahme: nur gleich gebliebene Werte sind noch bekannt
Pegel gemischt(Pegel a, Pegel b) { return a == b ? a : Pegel::U; }

/// Weg fuer das Abschalten
Weg ab(int aus, int ein, const char* name) { return {aus, ein, name, true}; }
/// Flankenweg: gilt nur nach der steigenden Flanke (die fallende aendert nichts)
Weg takt(int aus, int ein, const char* name = "co") { return {aus, ein, name, false, ein, 0}; }

}  // namespace

// ─── 74x245 ──────────────────────────────────────────────────────────────────
Treiber245::Treiber245(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    eingang(0);
    eingang(1);
    for (int k = 0; k < 8; ++k) {
        eingang(2 + k);
        eingang(10 + k);
        ausgang(2 + k, nr("A", k));
        ausgang(10 + k, nr("B", k));
    }
}

std::string Treiber245::pinName(int pin) const {
    return pin == 0 ? "DIR" : pin == 1 ? "/OE" : pin < 10 ? nr("A", pin - 2) : nr("B", pin - 10);
}

void Treiber245::wege(std::vector<Weg>& w) const {
    for (int k = 0; k < 8; ++k) {
        const int a = 2 + k, b = 10 + k;
        for (const auto& [aus, ein] : {std::pair{b, a}, std::pair{a, b}}) {
            w.push_back({aus, ein, "pd"});
            for (const int s : {0, 1}) {          // DIR, /OE
                w.push_back({aus, s, "ea"});
                w.push_back(ab(aus, s, "er"));
            }
        }
    }
}

void Treiber245::auswerten() {
    const Pegel dir = lies(0), oe = lies(1);
    for (int k = 0; k < 8; ++k) {
        const int a = 2 + k, b = 10 + k;
        if (oe == Pegel::H) {
            loslassen(a);
            loslassen(b);
        } else if (dir == Pegel::H) {
            loslassen(a);
            setze(b, oe == Pegel::U ? Pegel::U : lies(a));
        } else if (dir == Pegel::L) {
            loslassen(b);
            setze(a, oe == Pegel::U ? Pegel::U : lies(b));
        } else {
            setze(a, Pegel::U);
            setze(b, Pegel::U);
        }
    }
}

// ─── 74x244 / 74x240 ─────────────────────────────────────────────────────────
Treiber244::Treiber244(Netzwerk& n, std::string name, std::vector<int> netze, bool invertierend)
    : Baustein(n, std::move(name), std::move(netze)), inv_(invertierend) {
    for (int h = 0; h < 2; ++h) {
        eingang(9 * h);
        for (int k = 0; k < 4; ++k) {
            eingang(9 * h + 1 + k);
            ausgang(9 * h + 5 + k, std::to_string(h + 1) + nr("Y", k));
        }
    }
}

std::string Treiber244::pinName(int pin) const {
    const std::string h = std::to_string(pin / 9 + 1);
    const int i = pin % 9;
    return i == 0 ? "/" + h + "OE" : h + (i < 5 ? nr("A", i - 1) : nr("Y", i - 5));
}

void Treiber244::wege(std::vector<Weg>& w) const {
    for (int h = 0; h < 2; ++h)
        for (int k = 0; k < 4; ++k) {
            const int y = 9 * h + 5 + k;
            w.push_back({y, 9 * h + 1 + k, "pd"});
            w.push_back({y, 9 * h, "ea"});
            w.push_back(ab(y, 9 * h, "er"));
        }
}

void Treiber244::auswerten() {
    for (int h = 0; h < 2; ++h) {
        const Pegel oe = lies(9 * h);
        for (int k = 0; k < 4; ++k) {
            const int y = 9 * h + 5 + k;
            if (oe == Pegel::H) { loslassen(y); continue; }
            Pegel v = lies(9 * h + 1 + k);
            if (inv_) v = nicht(v);
            setze(y, oe == Pegel::U ? Pegel::U : v);
        }
    }
}

// ─── 74x573 ──────────────────────────────────────────────────────────────────
Latch573::Latch573(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (Pegel& w : wert_) w = Pegel::U;
    eingang(0);
    eingang(1);
    for (int k = 0; k < 8; ++k) {
        eingang(2 + k);
        ausgang(10 + k, nr("Q", k));
    }
}

std::string Latch573::pinName(int pin) const {
    return pin == 0 ? "/OE" : pin == 1 ? "LE" : pin < 10 ? nr("D", pin - 2) : nr("Q", pin - 10);
}

void Latch573::wege(std::vector<Weg>& w) const {
    for (int k = 0; k < 8; ++k) {
        const int q = 10 + k;
        w.push_back({q, 2 + k, "pd", false, 1, 0});   // nur bei offenem Latch
        w.push_back({q, 1, "le", false, 1, 0});
        w.push_back({q, 0, "ea"});
        w.push_back(ab(q, 0, "er"));
    }
}

void Latch573::holeGrenzen() {
    su_ = grenze("su");
    h_ = grenze("h");
    tw_ = grenze("tw");
    flanke_ = 0;
}

void Latch573::auswerten() {
    const Pegel oe = lies(0), le = lies(1), leAlt = vorher(1);
    if (zeiten()) {
        pruefePuls(1, tw_);
        if (leAlt == Pegel::H && le == Pegel::L) {
            flanke_ = jetzt();
            for (int k = 0; k < 8; ++k) pruefeSetz(2 + k, su_);
        }
        if (le == Pegel::L)
            for (int k = 0; k < 8; ++k) pruefeHalt(2 + k, flanke_, h_);
    }
    for (int k = 0; k < 8; ++k) {
        if (le == Pegel::H) wert_[k] = lies(2 + k);
        else if (le == Pegel::L && leAlt != Pegel::L) wert_[k] = leAlt == Pegel::H ? vorher(2 + k) : gemischt(wert_[k], vorher(2 + k));
        else if (le == Pegel::U) wert_[k] = gemischt(wert_[k], lies(2 + k));
        if (oe == Pegel::H) loslassen(10 + k);
        else setze(10 + k, oe == Pegel::U ? Pegel::U : wert_[k]);
    }
}

// ─── 74x574 / 74x273 ─────────────────────────────────────────────────────────
Register8::Register8(Netzwerk& n, std::string name, std::vector<int> netze, bool mitReset)
    : Baustein(n, std::move(name), std::move(netze)), reset_(mitReset) {
    for (Pegel& w : wert_) w = Pegel::U;
    eingang(0);
    eingang(1);
    for (int k = 0; k < 8; ++k) {
        eingang(2 + k);
        ausgang(10 + k, nr("Q", k));
    }
}

std::string Register8::pinName(int pin) const {
    return pin == 0 ? (reset_ ? "/MR" : "/OE") : pin == 1 ? "CLK" : pin < 10 ? nr("D", pin - 2) : nr("Q", pin - 10);
}

void Register8::wege(std::vector<Weg>& w) const {
    for (int k = 0; k < 8; ++k) {
        const int q = 10 + k;
        w.push_back(takt(q, 1));
        if (reset_) w.push_back({q, 0, "mr", false, 0, 1});
        else {
            w.push_back({q, 0, "ea"});
            w.push_back(ab(q, 0, "er"));
        }
    }
}

void Register8::holeGrenzen() {
    su_ = grenze("su");
    h_ = grenze("h");
    tw_ = grenze("tw");
    twr_ = reset_ ? grenze("twr") : -1;
    flanke_ = 0;
}

void Register8::pruefe() {
    pruefePuls(1, tw_);
    if (reset_) {
        pruefePuls(0, twr_, true);
        if (lies(0) == Pegel::L) { flanke_ = 0; return; }   // der Takt ist gesperrt
    }
    if (vorher(1) == Pegel::L && lies(1) == Pegel::H) {
        flanke_ = jetzt();
        for (int k = 0; k < 8; ++k) pruefeSetz(2 + k, su_);
    }
    for (int k = 0; k < 8; ++k) pruefeHalt(2 + k, flanke_, h_);
}

void Register8::auswerten() {
    if (zeiten()) pruefe();
    const Pegel st = lies(0);                // /OE bzw. /MR
    const Flanke f = flanke(vorher(1), lies(1));
    for (int k = 0; k < 8; ++k) {
        if (reset_ && st == Pegel::L) wert_[k] = Pegel::L;
        else if (f == Flanke::Ja) wert_[k] = vorher(2 + k);
        else if (f == Flanke::Unklar) wert_[k] = gemischt(wert_[k], vorher(2 + k));
        if (reset_ && st == Pegel::U) wert_[k] = gemischt(wert_[k], Pegel::L);
        if (!reset_ && st == Pegel::H) loslassen(10 + k);
        else setze(10 + k, !reset_ && st == Pegel::U ? Pegel::U : wert_[k]);
    }
}

// ─── 74x74 ───────────────────────────────────────────────────────────────────
Flipflop74::Flipflop74(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (int k = 0; k < 2; ++k) {
        const int b = 6 * k;
        for (int i = 0; i < 4; ++i) eingang(b + i);
        ausgang(b + 4, std::to_string(k + 1) + "Q");
        ausgang(b + 5, "/" + std::to_string(k + 1) + "Q");
    }
}

std::string Flipflop74::pinName(int pin) const {
    static const char* const n[] = {"/R", "D", "C", "/S", "Q", "/Q"};
    const std::string h = std::to_string(pin / 6 + 1), s = n[pin % 6];
    return s[0] == '/' ? "/" + h + s.substr(1) : h + s;
}

void Flipflop74::wege(std::vector<Weg>& w) const {
    for (int k = 0; k < 2; ++k) {
        const int b = 6 * k;
        for (const int q : {b + 4, b + 5}) {
            w.push_back(takt(q, b + 2));
            for (const int s : {b, b + 3}) w.push_back({q, s, "sr", false, s, 1});
        }
    }
}

void Flipflop74::holeGrenzen() {
    su_ = grenze("su");
    h_ = grenze("h");
    tw_ = grenze("tw");
    twr_ = grenze("twr");
    flanke_[0] = flanke_[1] = 0;
}

void Flipflop74::pruefe(int k) {
    const int b = 6 * k;
    pruefePuls(b, twr_, true);
    pruefePuls(b + 3, twr_, true);
    pruefePuls(b + 2, tw_);
    if (lies(b) != Pegel::H || lies(b + 3) != Pegel::H) { flanke_[k] = 0; return; }
    if (vorher(b + 2) == Pegel::L && lies(b + 2) == Pegel::H) {
        flanke_[k] = jetzt();
        pruefeSetz(b + 1, su_);
    }
    pruefeHalt(b + 1, flanke_[k], h_);
}

void Flipflop74::auswerten() {
    for (int k = 0; k < 2; ++k) {
        const int b = 6 * k;
        if (zeiten()) pruefe(k);
        const Pegel r = lies(b), s = lies(b + 3);
        const Flanke f = flanke(vorher(b + 2), lies(b + 2));
        Pegel& q = wert_[k];
        if (s == Pegel::L) q = Pegel::H;
        else if (r == Pegel::L) q = Pegel::L;
        else {
            if (f == Flanke::Ja) q = vorher(b + 1);
            else if (f == Flanke::Unklar) q = gemischt(q, vorher(b + 1));
            if (s == Pegel::U) q = gemischt(q, Pegel::H);
            if (r == Pegel::U) q = gemischt(q, Pegel::L);
        }
        const bool beide = s == Pegel::L && r == Pegel::L;
        setze(b + 4, q);
        setze(b + 5, beide ? Pegel::H : nicht(q));
    }
}

// ─── 74HCT646 ────────────────────────────────────────────────────────────────
Treiber646::Treiber646(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (auto& seite : reg_)
        for (Pegel& w : seite) w = Pegel::U;
    for (int i = 0; i < 6; ++i) eingang(i);
    for (int k = 0; k < 8; ++k) {
        eingang(6 + k);
        eingang(14 + k);
        ausgang(6 + k, nr("A", k));
        ausgang(14 + k, nr("B", k));
    }
}

std::string Treiber646::pinName(int pin) const {
    static const char* const n[] = {"/OE", "DIR", "SAB", "SBA", "CPAB", "CPBA"};
    return pin < 6 ? n[pin] : pin < 14 ? nr("A", pin - 6) : nr("B", pin - 14);
}

void Treiber646::wege(std::vector<Weg>& w) const {
    for (int seite = 0; seite < 2; ++seite)       // 0: A -> B
        for (int k = 0; k < 8; ++k) {
            const int quelle = (seite ? 14 : 6) + k, ziel = (seite ? 6 : 14) + k, sel = 2 + seite;
            w.push_back({ziel, quelle, "pd", false, sel, 1});
            w.push_back({ziel, 4 + seite, "co", false, 4 + seite, 0});
            w.push_back({ziel, sel, "sel"});
            for (const int s : {0, 1}) {          // /OE, DIR
                w.push_back({ziel, s, "ea"});
                w.push_back(ab(ziel, s, "er"));
            }
        }
}

void Treiber646::holeGrenzen() {
    su_ = grenze("su");
    h_ = grenze("h");
    tw_ = grenze("tw");
    flanke_[0] = flanke_[1] = 0;
}

void Treiber646::auswerten() {
    const Pegel oe = lies(0), dir = lies(1);
    if (zeiten())
        for (int seite = 0; seite < 2; ++seite) {
            const int b = seite ? 14 : 6;
            pruefePuls(4 + seite, tw_);
            if (vorher(4 + seite) == Pegel::L && lies(4 + seite) == Pegel::H) {
                flanke_[seite] = jetzt();
                for (int k = 0; k < 8; ++k) pruefeSetz(b + k, su_);
            }
            for (int k = 0; k < 8; ++k) pruefeHalt(b + k, flanke_[seite], h_);
        }
    for (int seite = 0; seite < 2; ++seite) {
        const Flanke f = flanke(vorher(4 + seite), lies(4 + seite));
        if (f == Flanke::Nein) continue;
        const int b = seite ? 14 : 6;
        for (int k = 0; k < 8; ++k)
            reg_[seite][k] = f == Flanke::Ja ? vorher(b + k) : gemischt(reg_[seite][k], vorher(b + k));
    }
    for (int k = 0; k < 8; ++k) {
        const int a = 6 + k, b = 14 + k;
        if (oe == Pegel::H) {
            loslassen(a);
            loslassen(b);
            continue;
        }
        if (dir == Pegel::U) {
            setze(a, Pegel::U);
            setze(b, Pegel::U);
            continue;
        }
        const bool ab = dir == Pegel::H;
        const Pegel sel = lies(ab ? 2 : 3);
        const Pegel direkt = lies(ab ? a : b), gemerkt = reg_[ab ? 0 : 1][k];
        Pegel v = sel == Pegel::H ? gemerkt : sel == Pegel::L ? direkt : gemischt(gemerkt, direkt);
        if (oe == Pegel::U) v = Pegel::U;
        loslassen(ab ? a : b);
        setze(ab ? b : a, v);
    }
}

// ─── SRAM ────────────────────────────────────────────────────────────────────
Sram::Sram(Netzwerk& n, std::string name, std::vector<int> netze, int adressbits)
    : Baustein(n, std::move(name), std::move(netze)), bits_(adressbits),
      daten_(size_t{1} << adressbits, 0), maske_(size_t{1} << adressbits, 0) {
    for (int i = 0; i < bits_ + 3; ++i) eingang(i);
    for (int k = 0; k < 8; ++k) {
        eingang(bits_ + 3 + k);
        ausgang(bits_ + 3 + k, nr("DQ", k));
    }
}

bool Sram::adresse(bool alt, uint32_t& a) const {
    a = 0;
    for (int i = 0; i < bits_; ++i) {
        const Pegel p = alt ? vorher(i) : lies(i);
        if (p == Pegel::U) return false;
        a |= static_cast<uint32_t>(p) << i;
    }
    return true;
}

std::string Sram::pinName(int pin) const {
    return pin < bits_ ? nr("A", pin) : pin == bits_ ? "/CE" : pin == bits_ + 1 ? "/OE" : pin == bits_ + 2 ? "/WE" : nr("DQ", pin - bits_ - 3);
}

void Sram::wege(std::vector<Weg>& w) const {
    const int ce = bits_, oe = bits_ + 1, we = bits_ + 2;
    for (int k = 0; k < 8; ++k) {
        const int q = bits_ + 3 + k;
        for (int a = 0; a < bits_; ++a) w.push_back({q, a, "aa"});
        w.push_back({q, ce, "ace"});
        w.push_back({q, oe, "oe"});
        w.push_back({q, we, "oe"});               // Ausgang wieder an nach dem Schreiben
        for (const int s : {ce, oe, we}) w.push_back(ab(q, s, "ohz"));
    }
}

void Sram::holeGrenzen() {
    as_ = grenze("as");
    wp_ = grenze("wp");
    dw_ = grenze("dw");
    dh_ = grenze("dh");
    beginn_ = ende_ = 0;
}

void Sram::pruefe() {
    const int ce = bits_, we = bits_ + 2, dq = bits_ + 3;
    const bool war = vorher(ce) == Pegel::L && vorher(we) == Pegel::L, ist = lies(ce) == Pegel::L && lies(we) == Pegel::L;
    if (ist && !war) {
        beginn_ = jetzt();
        ende_ = 0;
        for (int a = 0; a < bits_; ++a)
            if (as_ >= 0 && alter(a) < static_cast<uint64_t>(as_)) melde(a, Pruefart::AdresseSetz, as_, alter(a));
    }
    if (ist && war && beginn_)
        for (int a = 0; a < bits_; ++a)
            if (geaendert(a)) melde(a, Pruefart::AdresseImSchreiben, 0, jetzt() - beginn_);
    if (war && !ist && beginn_) {
        if (wp_ >= 0 && jetzt() - beginn_ < static_cast<uint64_t>(wp_)) melde(we, Pruefart::SchreibPuls, wp_, jetzt() - beginn_);
        for (int k = 0; k < 8; ++k)
            if (dw_ >= 0 && alterVorher(dq + k) < static_cast<uint64_t>(dw_))
                melde(dq + k, Pruefart::DatenSetz, dw_, alterVorher(dq + k));
            // Daten im Schreibimpuls weggenommen: auch wenn das laenger als tDW her ist, stehen sie am Ende nicht
            else if (dw_ >= 0 && vorher(dq + k) == Pegel::U && alterVorher(dq + k) < jetzt() - beginn_)
                melde(dq + k, Pruefart::DatenSetz, dw_, 0);
        ende_ = jetzt();
    }
    if (!ist)
        for (int k = 0; k < 8; ++k) pruefeHalt(dq + k, ende_, dh_, Pruefart::DatenHalt);
}

void Sram::auswerten() {
    const int ce = bits_, oe = bits_ + 1, we = bits_ + 2, dq = bits_ + 3;
    if (zeiten()) pruefe();
    if (vorher(ce) == Pegel::L && vorher(we) == Pegel::L && (lies(ce) != Pegel::L || lies(we) != Pegel::L)) {
        uint32_t a;
        if (adresse(true, a)) {
            uint8_t d = 0, m = 0;
            for (int k = 0; k < 8; ++k) {
                const Pegel p = vorher(dq + k);
                if (p != Pegel::U) m |= static_cast<uint8_t>(1u << k);
                if (p == Pegel::H) d |= static_cast<uint8_t>(1u << k);
            }
            daten_[a] = d;
            maske_[a] = m;
        } else {
            ++unklar_;
        }
    }
    const Pegel c = lies(ce), o = lies(oe), w = lies(we);
    const bool aus = c == Pegel::H || o == Pegel::H || w == Pegel::L;
    const bool sicher = c == Pegel::L && o == Pegel::L && w == Pegel::H;
    uint32_t a = 0;
    const bool gueltig = sicher && adresse(false, a);
    // Neuer Zugriff: die Daten sind bis zur Zugriffszeit unbestimmt, auch wenn sie gleich bleiben
    bool zugriff = zeiten() && (geaendert(ce) || geaendert(oe) || geaendert(we));
    for (int i = 0; zeiten() && !zugriff && i < bits_; ++i) zugriff = geaendert(i);
    for (int k = 0; k < 8; ++k) {
        if (aus) { loslassen(dq + k); continue; }
        const Pegel v = gueltig && (maske_[a] >> k & 1) ? emnetz::pegel(daten_[a] >> k & 1) : Pegel::U;
        if (zugriff) setzeFenster(dq + k, v);
        else setze(dq + k, v);
    }
}

// ─── RTC 72421 ───────────────────────────────────────────────────────────────
Rtc72421::Rtc72421(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (int i = 0; i < 12; ++i) eingang(i);
    for (int k = 0; k < 4; ++k) ausgang(8 + k, nr("D", k));
}

std::string Rtc72421::pinName(int pin) const {
    static const char* const n[] = {"/CS0", "CS1", "/RD", "/WR"};
    return pin < 4 ? n[pin] : pin < 8 ? nr("A", pin - 4) : nr("D", pin - 8);
}

void Rtc72421::wege(std::vector<Weg>& w) const {
    for (int d = 8; d < 12; ++d) {
        for (int e = 0; e < 8; ++e)
            if (e != 3) w.push_back({d, e, "rd"});
        for (const int s : {0, 1, 2}) w.push_back(ab(d, s, "er"));
    }
}

void Rtc72421::holeGrenzen() {
    ds_ = grenze("ds");
    dh_ = grenze("dh");
    ar_ = grenze("ar");
    ww_ = grenze("ww");
    beginn_ = ende_ = 0;
}

void Rtc72421::pruefe() {
    const int cs0 = 0, cs1 = 1, rd = 2, wr = 3, a0 = 4, d0 = 8;
    const bool war = vorher(cs0) == Pegel::L && vorher(wr) == Pegel::L, ist = lies(cs0) == Pegel::L && lies(wr) == Pegel::L;
    if (ist && !war) { beginn_ = jetzt(); ende_ = 0; }
    if (war && !ist && beginn_) {
        if (ww_ >= 0 && jetzt() - beginn_ < static_cast<uint64_t>(ww_)) melde(wr, Pruefart::SchreibPuls, ww_, jetzt() - beginn_);
        for (int k = 0; k < 4; ++k)
            if (ds_ >= 0 && alterVorher(d0 + k) < static_cast<uint64_t>(ds_))
                melde(d0 + k, Pruefart::DatenSetz, ds_, alterVorher(d0 + k));
        ende_ = jetzt();
    }
    if (!ist)
        for (int k = 0; k < 4; ++k) pruefeHalt(d0 + k, ende_, dh_, Pruefart::DatenHalt);
    const bool liest = lies(cs0) == Pegel::L && lies(cs1) == Pegel::H && lies(rd) == Pegel::L;
    const bool las = vorher(cs0) == Pegel::L && vorher(cs1) == Pegel::H && vorher(rd) == Pegel::L;
    if (liest && !las)
        for (int k = 0; k < 4; ++k)
            if (ar_ >= 0 && alter(a0 + k) < static_cast<uint64_t>(ar_)) melde(a0 + k, Pruefart::AdresseSetz, ar_, alter(a0 + k));
}

void Rtc72421::auswerten() {
    const int cs0 = 0, cs1 = 1, rd = 2, wr = 3, a0 = 4, d0 = 8;
    if (zeiten()) pruefe();
    if (vorher(cs0) == Pegel::L && vorher(wr) == Pegel::L && (lies(cs0) != Pegel::L || lies(wr) != Pegel::L)) {
        ++schreibzyklen_;
        unsigned a = 0, d = 0;
        bool gueltig = true;
        for (int k = 0; k < 4; ++k) {
            gueltig = gueltig && vorher(a0 + k) != Pegel::U && vorher(d0 + k) != Pegel::U;
            a |= static_cast<unsigned>(vorher(a0 + k) == Pegel::H) << k;
            d |= static_cast<unsigned>(vorher(d0 + k) == Pegel::H) << k;
        }
        if (gueltig) schreibe(a, static_cast<uint8_t>(d));
    }
    const bool aus = lies(cs0) == Pegel::H || lies(cs1) == Pegel::L || lies(rd) == Pegel::H;
    unsigned a = 0;
    bool gueltig = lies(cs0) == Pegel::L && lies(cs1) == Pegel::H && lies(rd) == Pegel::L;
    for (int k = 0; k < 4; ++k) {
        gueltig = gueltig && lies(a0 + k) != Pegel::U;
        a |= static_cast<unsigned>(lies(a0 + k) == Pegel::H) << k;
    }
    for (int k = 0; k < 4; ++k) {
        if (aus) loslassen(d0 + k);
        else if (gueltig && bekannt_[a]) setze(d0 + k, emnetz::pegel(reg_[a] >> k & 1));
        else setze(d0 + k, Pegel::U);
    }
}

// ─── Oszillator, IDE ─────────────────────────────────────────────────────────
Oszillator::Oszillator(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    ausgang(0, "OUT");
}

Ziehwiderstand::Ziehwiderstand(Netzwerk& n, std::string name, std::vector<int> netze, uint64_t rc)
    : Baustein(n, std::move(name), std::move(netze)), rc_(rc) {
    eingang(0);
    ausgang(1, "2");
}

void Ziehwiderstand::auswerten() {
    const Pegel p = lies(0);
    if (p == letzter_) return;
    letzter_ = p;
    ziehe(1, p, rc_);
}

namespace {
/// ATA-3 t6: die Platte haelt die Daten nach /IORD mindestens 5 ns (steht noch nicht in laufzeiten.json)
constexpr uint64_t kAtaHalten = 50;
}  // namespace

IdeAttrappe::IdeAttrappe(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (int i = 0; i < 23; ++i) eingang(i);
    for (int k = 0; k < 16; ++k) ausgang(7 + k, nr("D", k));
}

std::string IdeAttrappe::pinName(int pin) const {
    static const char* const n[] = {"/IORD", "/IOWR", "/CS0", "/CS1", "DA0", "DA1", "DA2"};
    return pin < 7 ? n[pin] : nr("D", pin - 7);
}

void IdeAttrappe::wege(std::vector<Weg>& w) const {
    // Nur die Obergrenze ist bekannt; das Abschalten hat keinen Wert (naechster Schritt)
    for (int d = 7; d < 23; ++d) w.push_back({d, 0, "data_after_iord", false, -1, 0, true});
}

void IdeAttrappe::holeGrenzen() {
    t1_ = grenze("t1");
    t2_ = grenze("t2");
    t2reg_ = grenze("t2_reg");
    t3_ = grenze("t3");
    t4_ = grenze("t4");
    ende_ = 0;
}

void IdeAttrappe::pruefe() {
    const int cs0 = 2, cs1 = 3, da = 4, d0 = 7;
    for (int strobe = 0; strobe < 2; ++strobe) {
        if (!geaendert(strobe)) continue;
        if (lies(strobe) == Pegel::L) {
            if (t1_ < 0) continue;
            for (const int p : {cs0, cs1, da, da + 1, da + 2})
                if (alter(p) < static_cast<uint64_t>(t1_)) melde(p, Pruefart::AdresseSetz, t1_, alter(p));
        } else if (vorher(strobe) == Pegel::L) {
            // 16 bit nur am Datenregister
            const bool daten = vorher(cs0) == Pegel::L && vorher(da) == Pegel::L && vorher(da + 1) == Pegel::L && vorher(da + 2) == Pegel::L;
            pruefePuls(strobe, daten ? t2_ : t2reg_, true);
            if (strobe == 1) {
                for (int k = 0; k < 16; ++k)
                    if (t3_ >= 0 && alterVorher(d0 + k) < static_cast<uint64_t>(t3_))
                        melde(d0 + k, Pruefart::DatenSetz, t3_, alterVorher(d0 + k));
                ende_ = jetzt();
            }
        }
    }
    for (int k = 0; k < 16; ++k) pruefeHalt(d0 + k, ende_, t4_, Pruefart::DatenHalt);
}

void IdeAttrappe::auswerten() {
    const int iord = 0, iowr = 1, cs0 = 2, cs1 = 3, da = 4, d0 = 7;
    if (zeiten()) pruefe();
    const auto gruppe = [this](bool alt, unsigned& cs, unsigned& reg) {
        const Pegel c0 = alt ? vorher(cs0) : lies(cs0), c1 = alt ? vorher(cs1) : lies(cs1);
        if (c0 != Pegel::L && c1 != Pegel::L) return false;
        cs = c0 == Pegel::L ? 0 : 1;
        reg = 0;
        for (int i = 0; i < 3; ++i) {
            const Pegel p = alt ? vorher(da + i) : lies(da + i);
            if (p == Pegel::U) return false;
            reg |= static_cast<unsigned>(p == Pegel::H) << i;
        }
        return true;
    };
    unsigned cs = 0, reg = 0;
    const auto beide = [this](bool alt) {          // /CS0 und /CS1 zugleich gibt es am Stecker nicht
        return (alt ? vorher(cs0) : lies(cs0)) == Pegel::L && (alt ? vorher(cs1) : lies(cs1)) == Pegel::L;
    };
    if (schatten_) {
        if (flanke(vorher(iowr), lies(iowr)) == Flanke::Ja) {
            Zyklus z{true, gruppe(true, cs, reg) && !beide(true), cs, reg, 0, 0};
            for (int k = 0; k < 16; ++k) {
                if (vorher(d0 + k) == Pegel::H) z.wert |= static_cast<uint16_t>(1u << k);
                if (vorher(d0 + k) == Pegel::U) z.unbekannt |= static_cast<uint16_t>(1u << k);
            }
            zyklen_.push_back(z);
        }
        const bool aktiv = lies(iord) == Pegel::L, ok = aktiv && gruppe(false, cs, reg) && !beide(false);
        if (aktiv && vorher(iord) != Pegel::L) zyklen_.push_back({false, ok, cs, reg, 0, 0});
        const bool treffer = ok && cs == cs_ && reg == regnr_;
        const int breite = treffer && cs == 0 && reg == 0 ? 16 : 8;     // D8..D15 treibt die Platte nur am Datenregister
        for (int k = 0; k < 16; ++k) {
            if (!aktiv) loslassenNach(d0 + k, kAtaHalten);
            else if (ok && k >= breite) loslassen(d0 + k);
            else setze(d0 + k, treffer ? emnetz::pegel(antwort_ >> k & 1) : Pegel::U);
        }
        return;
    }
    if (flanke(vorher(iowr), lies(iowr)) == Flanke::Ja && gruppe(true, cs, reg)) {
        uint16_t w = 0, u = 0;
        for (int k = 0; k < 16; ++k) {
            if (vorher(d0 + k) == Pegel::H) w |= static_cast<uint16_t>(1u << k);
            if (vorher(d0 + k) == Pegel::U) u |= static_cast<uint16_t>(1u << k);
        }
        reg_[{cs, reg}] = w;
        unbekannt_[{cs, reg}] = u;
    }
    const bool liest = lies(iord) == Pegel::L && gruppe(false, cs, reg);
    const uint16_t w = liest ? wert(cs, reg) : 0;
    const uint16_t u = liest ? unbekannt_[{cs, reg}] : 0;
    for (int k = 0; k < 16; ++k) {
        if (liest) setze(d0 + k, (u >> k & 1) ? Pegel::U : emnetz::pegel(w >> k & 1));
        else loslassenNach(d0 + k, kAtaHalten);
    }
}

}  // namespace emnetz
