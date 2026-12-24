#include "gal22v10.h"

#include <string>

namespace emnetz {
namespace {

/// Ein Produktterm bzw. die Summe eines Ausgangs bei Pinpegeln h/l und Registerstand rh/rl
Pegel term(const GalTerm& t, uint32_t h, uint32_t l, uint32_t rh, uint32_t rl) {
    if ((t.ein1 & l) || (t.ein0 & h) || (t.reg1 & rl) || (t.reg0 & rh)) return Pegel::L;
    if ((t.ein1 & ~h) || (t.ein0 & ~l) || (t.reg1 & ~rh) || (t.reg0 & ~rl)) return Pegel::U;
    return Pegel::H;
}

Pegel summe(const GalAusgang& a, uint32_t h, uint32_t l, uint32_t rh, uint32_t rl) {
    Pegel s = Pegel::L;
    for (int i = 0; i < a.anzahl; ++i) {
        const Pegel t = term(a.terme[i], h, l, rh, rl);
        if (t == Pegel::H) return Pegel::H;
        if (t == Pegel::U) s = Pegel::U;
    }
    return s;
}

}  // namespace

Gal22V10::Gal22V10(Netzwerk& n, std::string name, std::vector<int> netze, const GalProgramm& prog)
    : Baustein(n, std::move(name), std::move(netze)), prog_(prog), regL_(0x00FFFFFEu) {
    uint32_t gelesen = prog.mitReset ? prog.reset.ein1 | prog.reset.ein0 : 0;
    for (int i = 0; i < prog.anzahl; ++i) {
        const GalAusgang& a = prog.aus[i];
        gelesen |= a.oe.ein1 | a.oe.ein0;
        for (int t = 0; t < a.anzahl; ++t) gelesen |= a.terme[t].ein1 | a.terme[t].ein0;
        if (a.registriert) {
            gelesen |= 1u << 1;
            registriert_ = true;
            for (int t = 0; t < a.anzahl; ++t) daten_ |= a.terme[t].ein1 | a.terme[t].ein0;
        }
        ausgang(index(a.pin), std::to_string(a.pin));
    }
    for (int p = 1; p < 24; ++p)
        if (p != 12 && (gelesen >> p & 1)) eingang(index(p));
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
    h = (h & ~fest_) | festH_;
    l = (l & ~fest_) | festL_;
    hAlt = (hAlt & ~fest_) | festH_;
    lAlt = (lAlt & ~fest_) | festL_;
    const uint32_t rhAlt = regH_, rlAlt = regL_;
    if (zeiten() && registriert_) pruefeRegister();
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
            const Pegel d = summe(a, hAlt, lAlt, rhAlt, rlAlt);
            const bool bleibtH = sicher ? d == Pegel::H : (d == Pegel::H && (regH_ & b));
            const bool bleibtL = sicher ? d == Pegel::L : (d == Pegel::L && (regL_ & b));
            neuH = bleibtH ? (neuH | b) : (neuH & ~b);
            neuL = bleibtL ? (neuL | b) : (neuL & ~b);
        }
        regH_ = neuH;
        regL_ = neuL;
    }
    if (prog_.mitReset) {
        const Pegel r = term(prog_.reset, h, l, regH_, regL_);
        if (r == Pegel::H) { regH_ = 0; regL_ = 0x00FFFFFEu; }
        if (r == Pegel::U) regH_ = 0;
    }
    for (int i = 0; i < prog_.anzahl; ++i) {
        const GalAusgang& a = prog_.aus[i];
        const int k = index(a.pin);
        const Pegel oe = term(a.oe, h, l, regH_, regL_);
        if (oe == Pegel::L) { loslassen(k); continue; }
        Pegel s = a.registriert ? zustand(a.pin) : summe(a, h, l, regH_, regL_);
        if (!a.aktivHoch) s = nicht(s);
        setze(k, oe == Pegel::U ? Pegel::U : s);
    }
    if (speist_ && zeiten()) sucheSpitzen(h, l, hAlt, lAlt, rhAlt, rlAlt);
}

void Gal22V10::wege(std::vector<Weg>& w) const {
    const auto pins = [](uint32_t bits, auto f) {
        for (int p = 1; p < 24; ++p)
            if (p != 12 && (bits >> p & 1)) f(index(p));
    };
    for (int i = 0; i < prog_.anzahl; ++i) {
        const GalAusgang& a = prog_.aus[i];
        const int aus = index(a.pin);
        uint32_t ein = 0, reg = 0;
        for (int t = 0; t < a.anzahl; ++t) {
            ein |= a.terme[t].ein1 | a.terme[t].ein0;
            reg |= a.terme[t].reg1 | a.terme[t].reg0;
        }
        pins(a.oe.ein1 | a.oe.ein0, [&](int e) {
            w.push_back({aus, e, "ea"});
            w.push_back({aus, e, "er", true});
        });
        if (a.registriert) {
            w.push_back({aus, 0, "co", false, 0, 0});
            if (prog_.mitReset) pins(prog_.reset.ein1 | prog_.reset.ein0, [&](int e) { w.push_back({aus, e, "pd"}); });
        } else {
            pins(ein, [&](int e) { w.push_back({aus, e, "pd"}); });
            // aus dem Flipflop zurueck: Takt bis Flipflop (hoechstens co) UND noch einmal durch die Matrix (pd).  Nur "co"
            // liesse solche Ausgaenge vor dem registrierten Pin desselben GAL wechseln (LH/SAB1/NIORD).
            if (reg || a.oe.reg1 || a.oe.reg0) w.push_back({aus, 0, "co", false, 0, 0, false, "pd"});
        }
    }
}

void Gal22V10::holeGrenzen() {
    su_ = registriert_ ? grenze("su") : -1;
    h_ = registriert_ ? grenze("h") : -1;
    tw_ = registriert_ ? grenze("tw") : -1;
    flanke_ = 0;
    speist_ = 0;
    for (int i = 0; i < prog_.anzahl; ++i)
        if (!prog_.aus[i].registriert && speistTakt(index(prog_.aus[i].pin))) speist_ |= 1u << prog_.aus[i].pin;
}

/// Setzzeit: nur melden, wenn die zu spaet gekommenen Eingaenge den D-Wert ueberhaupt bestimmen
void Gal22V10::pruefeRegister() {
    pruefePuls(0, tw_);
    const bool kante = vorher(0) == Pegel::L && lies(0) == Pegel::H;
    if (kante) flanke_ = jetzt();
    uint32_t h = 0, l = 0, spaet = 0;
    for (int p = 1; p < 24; ++p) {
        if (p == 12 || !(daten_ >> p & 1)) continue;
        const int k = index(p);
        pruefeHalt(k, flanke_, h_);
        if (!kante) continue;
        const Pegel v = vorher(k);
        if (v == Pegel::H) h |= 1u << p;
        if (v == Pegel::L) l |= 1u << p;
        if (su_ >= 0 && alterVorher(k) < static_cast<uint64_t>(su_)) spaet |= 1u << p;
    }
    if (!spaet) return;
    for (int i = 0; i < prog_.anzahl; ++i) {
        const GalAusgang& a = prog_.aus[i];
        if (!a.registriert || summe(a, h, l, regH_, regL_) == Pegel::U ||
            summe(a, h & ~spaet, l & ~spaet, regH_, regL_) != Pegel::U)
            continue;
        int pin = -1;                        // der zuletzt geaenderte
        for (int p = 1; p < 24; ++p)
            if ((spaet >> p & 1) && (pin < 0 || alterVorher(index(p)) < alterVorher(pin))) pin = index(p);
        melde(pin, Pruefart::Setz, su_, alterVorher(pin));
    }
}

/// Term A geht aus, Term B an: mit unbestimmten wechselnden Eingaengen ist die Summe dann offen
void Gal22V10::sucheSpitzen(uint32_t h, uint32_t l, uint32_t hAlt, uint32_t lAlt, uint32_t rhAlt, uint32_t rlAlt) {
    const uint32_t wechsel = (h ^ hAlt) | (l ^ lAlt), regWechsel = (regH_ ^ rhAlt) | (regL_ ^ rlAlt);
    if (!wechsel && !regWechsel) return;
    for (int i = 0; i < prog_.anzahl; ++i) {
        const GalAusgang& a = prog_.aus[i];
        if (!(speist_ >> a.pin & 1) || term(a.oe, h, l, regH_, regL_) != Pegel::H) continue;
        const Pegel alt = summe(a, hAlt, lAlt, rhAlt, rlAlt);
        if (alt == Pegel::U || summe(a, h, l, regH_, regL_) != alt) continue;
        if (summe(a, h & ~wechsel, l & ~wechsel, regH_ & ~regWechsel, regL_ & ~regWechsel) == Pegel::U)
            meldeSpitze(index(a.pin));
    }
}

}  // namespace emnetz
