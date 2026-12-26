/// @file zeit.cpp
/// @brief Laufzeiten binden und waehlen, Zeitpruefungen und Befunde (Entwurf 53 §7.1).
#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "kern.h"

namespace emnetz {
namespace {

constexpr uint64_t NIE_GEAENDERT = ~uint64_t{0} >> 1;
/// Last der Datenblattwerte, wo die Gruppe keine nennt (Busgruppe ata), wie laufzeit.py
constexpr uint32_t ZEHNTEL_PF_UEBLICH = 500;

const Zeitwert* wertVon(const Zeitgruppe& g, const char* name) {
    for (int i = 0; i < g.anzahl; ++i)
        if (!std::strcmp(g.werte[i].name, name)) return &g.werte[i];
    return nullptr;
}

// Eigener Zufall: gleiche Startzahl = gleiche Zeiten auf jedem Rechner und in jeder Reihenfolge
uint64_t mische(uint64_t x) {
    x += 0x9E3779B97F4A7C15u;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9u;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBu;
    return x ^ (x >> 31);
}
uint64_t mischeText(uint64_t h, const char* s) {
    for (; *s; ++s) h = (h ^ static_cast<unsigned char>(*s)) * 0x100000001B3u;
    return mische(h);
}

}  // namespace

const char* text(Pruefart a) {
    static const char* const t[] = {"Setzzeit", "Haltezeit", "Impulsbreite", "Adresse vor Strobe", "Schreibimpuls",
                                    "Daten vor Schreibende", "Daten nach Schreibende", "Adresswechsel beim Schreiben"};
    return t[static_cast<int>(a)];
}

// ─── Baustein ────────────────────────────────────────────────────────────────
uint64_t Baustein::jetzt() const { return netz_.zeit_; }
bool Baustein::geaendert(int pin) const { return netz_.netze_[static_cast<size_t>(netzVon(pin))].stempel == netz_.delta_; }

uint64_t Baustein::alter(int pin) const {
    const auto& n = netz_.netze_[static_cast<size_t>(netzVon(pin))];
    return n.wechsel ? netz_.zeit_ - n.wechsel : NIE_GEAENDERT;
}

uint64_t Baustein::alterVorher(int pin) const {
    const auto& n = netz_.netze_[static_cast<size_t>(netzVon(pin))];
    const uint64_t t = n.stempel == netz_.delta_ ? n.wechselVor : n.wechsel;
    return t ? netz_.zeit_ - t : NIE_GEAENDERT;
}

void Baustein::pruefePuls(int pin, int64_t tw, bool nurL) {
    if (tw < 0 || !geaendert(pin)) return;
    const Pegel alt = vorher(pin), neu = lies(pin);
    if (alt == Pegel::U || neu == Pegel::U || (nurL && alt != Pegel::L)) return;
    if (alterVorher(pin) < static_cast<uint64_t>(tw)) melde(pin, Pruefart::Puls, tw, alterVorher(pin));
}

void Baustein::melde(int pin, Pruefart art, int64_t soll, uint64_t ist) {
    netz_.melde(*this, pin, art, static_cast<uint32_t>(soll), static_cast<uint32_t>(ist));
}

int64_t Baustein::grenze(const char* name) {
    if (const Zeitwert* w = wertVon(*gruppe_, name)) return w->max;
    netz_.uebersprungen_.push_back(name_ + " (" + gruppe_->name + "): " + name);
    return -1;
}

void Baustein::setzeFenster(int pin, Pegel p) {
    if (!netz_.mitZeiten_ || ab_.empty()) { setze(pin, p); return; }
    uint64_t frueh = netz_.zeit_ + 1, spaet = netz_.zeit_ + 1;
    for (uint32_t i = ab_[static_cast<size_t>(pin)]; i < ab_[static_cast<size_t>(pin) + 1]; ++i) {
        const Bogen& g = boegen_[i];
        const uint64_t ein = netz_.netze_[static_cast<size_t>(g.netz)].wechsel;
        if (g.abschalten || !ein) continue;
        frueh = std::max(frueh, ein + g.min);
        spaet = std::max(spaet, ein + g.max);
    }
    const int t = treiber_[static_cast<size_t>(pin)];
    if (p != Pegel::U && spaet > frueh) netz_.plane(t, Pegel::U, Staerke::Stark, frueh);
    netz_.plane(t, p, Staerke::Stark, p == Pegel::U ? frueh : std::max(frueh, spaet));
}

void Baustein::ziehe(int pin, Pegel p, uint64_t t) {
    const int id = treiber_[static_cast<size_t>(pin)];
    if (!netz_.mitZeiten_) { netz_.treibe(id, p, Staerke::Pull); return; }
    netz_.treibeUm(id, Pegel::U, Staerke::Pull, netz_.zeit_ + 1);   // bis dahin zwischen den Pegeln
    netz_.treibeUm(id, p, Staerke::Pull, netz_.zeit_ + t);
}

void Baustein::loslassenNach(int pin, uint64_t t) {
    if (!netz_.mitZeiten_) { loslassen(pin); return; }
    netz_.treibeUm(treiber_[static_cast<size_t>(pin)], Pegel::U, Staerke::Keine, netz_.zeit_ + t);
}

uint32_t Baustein::grenzwert(const char* name) const {
    const Zeitwert* w = gruppe_ ? wertVon(*gruppe_, name) : nullptr;
    return w ? w->max : 0;
}

bool Baustein::speistTakt(int pin) const { return netz_.speistTakt(netzVon(pin)); }
void Baustein::meldeSpitze(int pin) { netz_.meldeSpitze(*this, pin); }

// ─── Binden und Waehlen ──────────────────────────────────────────────────────
void Netzwerk::setzeZeiten(const Zeittabelle& tab, Betriebsart art, uint64_t startzahl) {
    if (!naechste_.empty() || !schlange_.empty()) throw std::runtime_error("setzeZeiten: das Netzwerk ist nicht in Ruhe");
    if (tab.netze && tab.anzahlNetze < static_cast<int>(netze_.size()))
        throw std::runtime_error("Zeittabelle: " + std::to_string(tab.anzahlNetze) + " Netzlasten fuer " +
                                 std::to_string(netze_.size()) + " Netze");
    if (treiber_.size() >= (1u << ID_BITS)) throw std::runtime_error("setzeZeiten: zu viele Treiber");
    std::map<std::string, const Zeitgruppe*> teile;
    for (int i = 0; i < tab.anzahlTeile; ++i) teile[tab.teile[i].ref] = tab.teile[i].gruppe;
    for (const auto& [ref, g] : teile) {
        bool da = false;
        for (const auto& b : bausteine_) da = da || b->name() == ref;
        if (!da) throw std::runtime_error("Zeittabelle: unbekannter Bezeichner " + ref);
    }

    mitZeiten_ = false;                        // bei einem Fehler bleibt es bei der Einheitsverzoegerung
    uebersprungen_.clear();
    std::vector<Weg> wege;
    for (auto& bp : bausteine_) {
        Baustein& b = *bp;
        b.boegen_.clear();
        b.ab_.clear();
        b.gruppe_ = nullptr;
        if (b.ohneZeiten()) continue;
        if (const char* bus = b.busgruppe()) {
            for (int i = 0; i < tab.anzahlBus; ++i)
                if (!std::strcmp(tab.bus[i].name, bus)) b.gruppe_ = &tab.bus[i];
            if (!b.gruppe_) throw std::runtime_error("Zeittabelle: Busgruppe " + std::string(bus) + " fehlt (" + b.name() + ")");
        } else {
            const auto i = teile.find(b.name());
            if (i == teile.end() || !i->second) throw std::runtime_error("Zeittabelle: kein Bauteiltyp fuer " + b.name());
            b.gruppe_ = i->second;
        }
        wege.clear();
        b.wege(wege);
        std::stable_sort(wege.begin(), wege.end(), [](const Weg& x, const Weg& y) { return x.aus < y.aus; });
        const uint32_t lastPf = b.gruppe_->lastPf ? b.gruppe_->lastPf : ZEHNTEL_PF_UEBLICH;
        b.ab_.assign(static_cast<size_t>(b.anzahlPins()) + 1, 0);
        for (const Weg& w : wege) {
            const Zeitwert* z = wertVon(*b.gruppe_, w.name);
            if (!z)
                throw std::runtime_error("Zeittabelle: " + b.name() + " (" + b.gruppe_->name + "): Wert \"" + w.name + "\" fehlt");
            uint32_t zuschlag = 0;
            if (tab.netze) {                   // Last und Leitung des Ausgangsnetzes
                const Netzlast& l = tab.netze[b.netzVon(w.aus)];
                // pf in Zehntel-pF, nsJePf in Ticks je pF
                if (l.pf > lastPf) zuschlag = (l.pf - lastPf) * tab.nsJePf / 10;
                zuschlag += l.weg;
            }
            const Zeitwert* p = w.plus ? wertVon(*b.gruppe_, w.plus) : nullptr;
            if (w.plus && !p)
                throw std::runtime_error("Zeittabelle: " + b.name() + " (" + b.gruppe_->name + "): Wert \"" + w.plus + "\" fehlt");
            b.boegen_.push_back({b.netzVon(w.ein), w.wennPin < 0 ? -1 : b.netzVon(w.wennPin), w.nichtBei ? Pegel::H : Pegel::L,
                                 w.abschalten, w.name, w.minNull ? 0 : z->min + (p ? p->min : 0),
                                 z->max + (p ? p->max : 0) + zuschlag, {0, 0}});
            ++b.ab_[static_cast<size_t>(w.aus) + 1];
        }
        for (size_t i = 1; i < b.ab_.size(); ++i) b.ab_[i] += b.ab_[i - 1];
    }
    for (Netz& n : netze_) n.wechsel = n.wechselVor = n.konfliktSeit = 0;
    mitZeiten_ = true;
    art_ = art;
    startzahl_ = startzahl;
    waehle();
    for (auto& b : bausteine_)
        if (b->gruppe_) b->holeGrenzen();
}

void Netzwerk::verlasseZeiten() {
    if (!mitZeiten_) return;
    beruhige(1000000);
    mitZeiten_ = false;
    for (auto& w : warte_) w.clear();
    schlange_.clear();
    for (Netz& n : netze_) n.konfliktSeit = 0;
}

void Netzwerk::wuerfle(uint64_t startzahl) {
    startzahl_ = startzahl;
    waehle();
}

void Netzwerk::waehle() {
    for (auto& bp : bausteine_) {
        Baustein& b = *bp;
        if (b.ab_.empty()) continue;
        const uint64_t teil = mischeText(mische(startzahl_), b.name().c_str());
        for (size_t pin = 0; pin + 1 < b.ab_.size(); ++pin)
            for (uint32_t i = b.ab_[pin]; i < b.ab_[pin + 1]; ++i) {
                auto& g = b.boegen_[i];
                const uint32_t lo = std::min(g.min, g.max), hi = g.max;
                for (int r = 0; r < 2; ++r) {
                    // je Baustein, Ausgang, Name und Richtung: alle Eingaenge desselben Namens gleich
                    const uint64_t z = mische(mischeText(teil ^ mische(pin << 2 | (g.abschalten ? 2u : static_cast<unsigned>(r))), g.name));
                    g.d[r] = art_ == Betriebsart::Lang    ? hi
                             : art_ == Betriebsart::Kurz  ? lo
                             : art_ == Betriebsart::Ecken ? (z & 1 ? hi : lo)
                                                          : lo + static_cast<uint32_t>(z % (hi - lo + 1u));
                    if (gleichlauf_ >= 0 && (art_ == Betriebsart::Ecken || art_ == Betriebsart::Zufall)) {
                        // Ein Tempo je Chip (0..1000 zwischen kleinster und groesster Zeit), dazu die Streuung je Weg
                        const uint64_t tempo = art_ == Betriebsart::Ecken ? (mische(teil) & 1) * 1000 : mische(teil) % 1001;
                        const int64_t streu = static_cast<int64_t>(z % (static_cast<uint64_t>(gleichlauf_) + 1)) - gleichlauf_ / 2;
                        const int64_t v = static_cast<int64_t>(lo + (hi - lo) * tempo / 1000) + streu;
                        g.d[r] = static_cast<uint32_t>(std::clamp<int64_t>(v, lo, hi));
                    }
                }
            }
    }
}

// ─── Befunde ─────────────────────────────────────────────────────────────────
void Netzwerk::melde(const Baustein& b, int pin, Pruefart art, uint32_t soll, uint32_t ist) {
    if (!pruefen_) return;
    if (ausnahme_ && ausnahme_(b.name(), b.pinName(pin), art)) {
        ++erwartet_[b.name() + " " + b.pinName(pin) + " " + text(art)];
        return;
    }
    ++verstoesseZahl_;
    Verstossort& o = verstoesse_[{&b, pin, art}];
    if (!o.anzahl++) {
        o.erster = {zeit_, b.name(), b.pinName(pin), netzName(b.netzVon(pin)), art, soll, ist};
        o.kleinstes = ist;
    }
    o.kleinstes = std::min(o.kleinstes, ist);
}

std::vector<Verstossort> Netzwerk::verstoesse() const {
    std::vector<Verstossort> aus;
    for (const auto& [k, v] : verstoesse_) aus.push_back(v);
    std::sort(aus.begin(), aus.end(), [](const Verstossort& a, const Verstossort& b) {
        return std::tie(a.erster.zeit, a.erster.teil, a.erster.pin) < std::tie(b.erster.zeit, b.erster.teil, b.erster.pin);
    });
    return aus;
}

void Netzwerk::ueberlappung(int netz, bool beginn) {
    Netz& n = netze_[static_cast<size_t>(netz)];
    Konfliktnetz& k = ueberlappt_[netz];
    if (beginn) {
        n.konfliktSeit = zeit_;
        k.treiber = treiberText(netz);        // die Treiber stehen nur jetzt fest
        return;
    }
    const uint64_t seit = n.konfliktSeit;
    n.konfliktSeit = 0;
    if (!pruefen_) return;
    Ueberlappung& u = k.laengste;
    ++u.anzahl;
    if (zeit_ - seit > u.dauer) u = {namen_[static_cast<size_t>(netz)], k.treiber, seit, zeit_ - seit, u.anzahl};
}

std::vector<Ueberlappung> Netzwerk::ueberlappungen() const {
    std::vector<Ueberlappung> aus;
    for (const auto& [i, k] : ueberlappt_) {
        Ueberlappung u = k.laengste;
        const Netz& n = netze_[static_cast<size_t>(i)];
        if (n.konfliktSeit && pruefen_) {     // laeuft noch
            ++u.anzahl;
            if (zeit_ - n.konfliktSeit > u.dauer) u = {namen_[static_cast<size_t>(i)], k.treiber, n.konfliktSeit, zeit_ - n.konfliktSeit, u.anzahl};
        }
        if (u.dauer) aus.push_back(std::move(u));
    }
    return aus;
}

bool Netzwerk::speistTakt(int n) const {
    for (const Baustein* b : netze_[static_cast<size_t>(n)].leser)
        for (int p = 0; p < b->anzahlPins(); ++p)
            if (b->netzVon(p) == n && b->istTaktEingang(p)) return true;
    return false;
}

void Netzwerk::meldeSpitze(const Baustein& b, int pin) {
    if (!pruefen_) return;
    Spitze& s = spitzen_[{&b, pin}];
    if (!s.anzahl++) s = {b.name(), b.pinName(pin), netzName(b.netzVon(pin)), zeit_, 1};
}

std::vector<Spitze> Netzwerk::spitzen() const {
    std::vector<Spitze> aus;
    for (const auto& [k, s] : spitzen_) aus.push_back(s);
    std::sort(aus.begin(), aus.end(), [](const Spitze& a, const Spitze& b) { return std::tie(a.teil, a.pin) < std::tie(b.teil, b.pin); });
    return aus;
}

uint64_t Netzwerk::kommtNoch(int start) const {
    uint64_t spaetestens = 0;
    std::vector<int> offen{netz(start)}, gesehen{netz(start)};
    for (size_t i = 0; i < offen.size() && i < 64; ++i)
        for (int id : netze_[static_cast<size_t>(offen[i])].treiber) {
            const Treiber& t = treiber_[static_cast<size_t>(id)];
            if (static_cast<size_t>(id) < warte_.size())
                for (const Aenderung& a : warte_[static_cast<size_t>(id)])
                    if (a.wert != Pegel::U) spaetestens = std::max(spaetestens, a.zeit);
            if (!t.baustein || t.staerke != Staerke::Stark || t.wert != Pegel::U) continue;
            const Baustein& b = *t.baustein;
            if (b.ab_.empty()) continue;
            // nur die unbestimmten Eingaenge, die laut Zeittabelle auf DIESEN Ausgang wirken: sonst holt ein anderer
            // Ausgang desselben GAL seine Eingaenge mit herein (SEGTQ wechselt mit jedem Takt)
            for (uint32_t i2 = b.ab_[static_cast<size_t>(t.pin)]; i2 < b.ab_[static_cast<size_t>(t.pin) + 1]; ++i2) {
                const int m = b.boegen_[i2].netz;
                if (m < 0 || netze_[static_cast<size_t>(m)].wert != Pegel::U ||
                    std::find(gesehen.begin(), gesehen.end(), m) != gesehen.end())
                    continue;
                gesehen.push_back(m);
                offen.push_back(m);
            }
        }
    return spaetestens;
}

void Netzwerk::loescheBefunde() {
    verstoesse_.clear();
    verstoesseZahl_ = 0;
    erwartet_.clear();
    spitzen_.clear();
    for (auto& [i, k] : ueberlappt_) k.laengste = {};
}

}  // namespace emnetz
