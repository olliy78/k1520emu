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

void Latch573::auswerten() {
    const Pegel oe = lies(0), le = lies(1), leAlt = vorher(1);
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

void Register8::auswerten() {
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

void Flipflop74::auswerten() {
    for (int k = 0; k < 2; ++k) {
        const int b = 6 * k;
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

void Treiber646::auswerten() {
    const Pegel oe = lies(0), dir = lies(1);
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

void Sram::auswerten() {
    const int ce = bits_, oe = bits_ + 1, we = bits_ + 2, dq = bits_ + 3;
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
    for (int k = 0; k < 8; ++k) {
        if (aus) loslassen(dq + k);
        else if (gueltig && (maske_[a] >> k & 1)) setze(dq + k, emnetz::pegel(daten_[a] >> k & 1));
        else setze(dq + k, Pegel::U);
    }
}

// ─── RTC 72421 ───────────────────────────────────────────────────────────────
Rtc72421::Rtc72421(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (int i = 0; i < 12; ++i) eingang(i);
    for (int k = 0; k < 4; ++k) ausgang(8 + k, nr("D", k));
}

void Rtc72421::auswerten() {
    const int cs0 = 0, cs1 = 1, rd = 2, wr = 3, a0 = 4, d0 = 8;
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

IdeAttrappe::IdeAttrappe(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (int i = 0; i < 23; ++i) eingang(i);
    for (int k = 0; k < 16; ++k) ausgang(7 + k, nr("D", k));
}

void IdeAttrappe::auswerten() {
    const int iord = 0, iowr = 1, cs0 = 2, cs1 = 3, da = 4, d0 = 7;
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
            if (!aktiv || (ok && k >= breite)) loslassen(d0 + k);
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
        else loslassen(d0 + k);
    }
}

}  // namespace emnetz
