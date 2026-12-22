#include "gal22v10.h"

#include <string>

namespace emnetz {

Gal22V10::Gal22V10(Netzwerk& n, std::string name, std::vector<int> netze, const GalProgramm& prog)
    : Baustein(n, std::move(name), std::move(netze)), prog_(prog), regL_(0x00FFFFFEu) {
    uint32_t gelesen = prog.mitReset ? prog.reset.ein1 | prog.reset.ein0 : 0;
    for (int i = 0; i < prog.anzahl; ++i) {
        const GalAusgang& a = prog.aus[i];
        gelesen |= a.oe.ein1 | a.oe.ein0;
        for (int t = 0; t < a.anzahl; ++t) gelesen |= a.terme[t].ein1 | a.terme[t].ein0;
        if (a.registriert) gelesen |= 1u << 1;
        ausgang(index(a.pin), std::to_string(a.pin));
    }
    for (int p = 1; p < 24; ++p)
        if (p != 12 && (gelesen >> p & 1)) eingang(index(p));
}

Pegel Gal22V10::term(const GalTerm& t, uint32_t h, uint32_t l) const {
    if ((t.ein1 & l) || (t.ein0 & h) || (t.reg1 & regL_) || (t.reg0 & regH_)) return Pegel::L;
    if ((t.ein1 & ~h) || (t.ein0 & ~l) || (t.reg1 & ~regH_) || (t.reg0 & ~regL_)) return Pegel::U;
    return Pegel::H;
}

Pegel Gal22V10::zustand(int pin) const {
    const uint32_t b = 1u << pin;
    return (regH_ & b) ? Pegel::H : (regL_ & b) ? Pegel::L : Pegel::U;
}

void Gal22V10::auswerten() {
    uint32_t h = 0, l = 0, hAlt = 0, lAlt = 0;
    for (int p = 1; p < 24; ++p) {
        if (p == 12) continue;
        const Pegel v = lies(index(p)), a = vorher(index(p));
        if (v == Pegel::H) h |= 1u << p;
        if (v == Pegel::L) l |= 1u << p;
        if (a == Pegel::H) hAlt |= 1u << p;
        if (a == Pegel::L) lAlt |= 1u << p;
    }
    const auto summe = [this](const GalAusgang& a, uint32_t eh, uint32_t el) {
        Pegel s = Pegel::L;
        for (int i = 0; i < a.anzahl; ++i) {
            const Pegel t = term(a.terme[i], eh, el);
            if (t == Pegel::H) return Pegel::H;
            if (t == Pegel::U) s = Pegel::U;
        }
        return s;
    };
    // Register: steigende Flanke an Pin 1, D mit den Pegeln von vorher
    const Pegel taktAlt = vorher(index(1)), takt = lies(index(1));
    const bool sicher = taktAlt == Pegel::L && takt == Pegel::H;
    const bool vielleicht = !sicher && taktAlt != takt && taktAlt != Pegel::H && takt != Pegel::L;
    if (sicher || vielleicht) {
        uint32_t neuH = regH_, neuL = regL_;
        for (int i = 0; i < prog_.anzahl; ++i) {
            const GalAusgang& a = prog_.aus[i];
            if (!a.registriert) continue;
            const uint32_t b = 1u << a.pin;
            const Pegel d = summe(a, hAlt, lAlt);
            const bool bleibtH = sicher ? d == Pegel::H : (d == Pegel::H && (regH_ & b));
            const bool bleibtL = sicher ? d == Pegel::L : (d == Pegel::L && (regL_ & b));
            neuH = bleibtH ? (neuH | b) : (neuH & ~b);
            neuL = bleibtL ? (neuL | b) : (neuL & ~b);
        }
        regH_ = neuH;
        regL_ = neuL;
    }
    if (prog_.mitReset) {
        const Pegel r = term(prog_.reset, h, l);
        if (r == Pegel::H) { regH_ = 0; regL_ = 0x00FFFFFEu; }
        if (r == Pegel::U) regH_ = 0;
    }
    for (int i = 0; i < prog_.anzahl; ++i) {
        const GalAusgang& a = prog_.aus[i];
        const int k = index(a.pin);
        const Pegel oe = term(a.oe, h, l);
        if (oe == Pegel::L) { loslassen(k); continue; }
        Pegel s = a.registriert ? zustand(a.pin) : summe(a, h, l);
        if (!a.aktivHoch) s = nicht(s);
        setze(k, oe == Pegel::U ? Pegel::U : s);
    }
}

}  // namespace emnetz
