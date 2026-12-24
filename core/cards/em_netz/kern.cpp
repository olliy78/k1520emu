#include "kern.h"

#include <algorithm>
#include <functional>
#include <utility>

namespace emnetz {

Baustein::Baustein(Netzwerk& netz, std::string name, std::vector<int> netze)
    : netz_(netz), name_(std::move(name)), netze_(std::move(netze)), treiber_(netze_.size(), -1) {
    for (int& n : netze_) n = netz_.netz(n);
}

void Baustein::eingang(int pin) {
    auto& leser = netz_.netze_[static_cast<size_t>(netze_[static_cast<size_t>(pin)])].leser;
    for (const Baustein* b : leser)
        if (b == this) return;
    leser.push_back(this);
}

void Baustein::ausgang(int pin, const std::string& pinname) {
    treiber_[static_cast<size_t>(pin)] = netz_.neuerTreiber(netzVon(pin), name_ + "." + pinname, this, pin);
}

Pegel Baustein::lies(int pin) const { return netz_.netze_[static_cast<size_t>(netze_[static_cast<size_t>(pin)])].wert; }

Pegel Baustein::vorher(int pin) const {
    const auto& n = netz_.netze_[static_cast<size_t>(netze_[static_cast<size_t>(pin)])];
    return n.stempel == netz_.delta_ ? n.alt : n.wert;
}

void Baustein::setze(int pin, Pegel p) { netz_.treibe(treiber_[static_cast<size_t>(pin)], p, Staerke::Stark); }
void Baustein::loslassen(int pin) { netz_.loslassen(treiber_[static_cast<size_t>(pin)]); }

void Baustein::anstossen() { netz_.vormerken(*this); }

int Netzwerk::neuesNetz(const std::string& name) {
    netze_.emplace_back();
    namen_.push_back(name);
    ersatz_.push_back(static_cast<int>(ersatz_.size()));
    return static_cast<int>(netze_.size() - 1);
}

int Netzwerk::netz(int nummer) const {
    while (ersatz_[static_cast<size_t>(nummer)] != nummer) nummer = ersatz_[static_cast<size_t>(nummer)];
    return nummer;
}

void Netzwerk::verbinde(int a, int b) {
    a = netz(a);
    b = netz(b);
    if (a != b) ersatz_[static_cast<size_t>(b)] = a;
}

void Netzwerk::setzePull(int n, Pegel p) {
    treibe(neuerTreiber(n, "Pull"), p, Staerke::Pull);
}

int Netzwerk::neuerTreiber(int n, const std::string& bezeichnung, Baustein* b, int pin) {
    Treiber t;
    t.netz = netz(n);
    t.name = bezeichnung;
    t.baustein = b;
    t.pin = pin;
    treiber_.push_back(std::move(t));
    const int id = static_cast<int>(treiber_.size() - 1);
    netze_[static_cast<size_t>(treiber_.back().netz)].treiber.push_back(id);
    return id;
}

void Netzwerk::treibe(int id, Pegel p, Staerke s) {
    Treiber& t = treiber_[static_cast<size_t>(id)];
    if (s == Staerke::Keine) p = Pegel::U;
    if (!mitZeiten_ && (warte_.empty() || warte_[static_cast<size_t>(id)].empty())) {
        if (t.sollStaerke == s && t.soll == p) return;
        t.soll = p;
        t.sollStaerke = s;
        if (t.faellig == zeit_ + 1) return;   // steht schon in der Liste
        t.faellig = zeit_ + 1;
        naechste_.push_back(id);
        return;
    }
    // Ein Baustein, der beim selben Ergebnis bleibt, verschiebt nichts; ein Aussentreiber gilt ab sofort.
    if (t.baustein && t.sollStaerke == s && t.soll == p) return;
    plane(id, p, s, mitZeiten_ && t.baustein ? faelligkeit(t, p, s) : zeit_ + 1);
}

void Netzwerk::treibeUm(int id, Pegel p, Staerke s, uint64_t um) {
    plane(id, s == Staerke::Keine ? Pegel::U : p, s, std::max(um, zeit_ + 1));
}

void Netzwerk::plane(int id, Pegel p, Staerke s, uint64_t um) {
    if (warte_.size() < treiber_.size()) warte_.resize(treiber_.size());
    Treiber& t = treiber_[static_cast<size_t>(id)];
    auto& w = warte_[static_cast<size_t>(id)];
    if (t.faellig) {                          // Aenderung der Einheitsverzoegerung uebernehmen
        w.push_back({t.faellig, t.soll, t.sollStaerke});
        schlange_.push_back(t.faellig << ID_BITS | static_cast<uint64_t>(id));
        std::push_heap(schlange_.begin(), schlange_.end(), std::greater<>());
        t.faellig = 0;
    }
    while (!w.empty() && w.back().zeit >= um) w.pop_back();
    t.soll = p;
    t.sollStaerke = s;
    const Pegel davor = w.empty() ? t.wert : w.back().wert;
    const Staerke davorS = w.empty() ? t.staerke : w.back().staerke;
    if (davor == p && davorS == s) return;
    w.push_back({um, p, s});
    schlange_.push_back(um << ID_BITS | static_cast<uint64_t>(id));
    std::push_heap(schlange_.begin(), schlange_.end(), std::greater<>());
}

uint64_t Netzwerk::faelligkeit(const Treiber& t, Pegel p, Staerke s) const {
    const Baustein& b = *t.baustein;
    uint64_t um = zeit_ + 1;
    if (b.ab_.empty()) return um;
    const bool aus = s == Staerke::Keine;
    for (uint32_t i = b.ab_[static_cast<size_t>(t.pin)]; i < b.ab_[static_cast<size_t>(t.pin) + 1]; ++i) {
        const auto& g = b.boegen_[i];
        if (g.abschalten != aus) continue;
        if (g.wennNetz >= 0 && netze_[static_cast<size_t>(g.wennNetz)].wert == g.nichtBei) continue;
        const uint64_t ein = netze_[static_cast<size_t>(g.netz)].wechsel;
        if (!ein) continue;
        const uint32_t d = aus || p == Pegel::L ? g.d[0] : p == Pegel::H ? g.d[1] : std::min(g.d[0], g.d[1]);
        um = std::max(um, ein + d);
    }
    return um;
}

void Netzwerk::zaehle(Netz& n, Pegel p, Staerke s, int d) {
    const size_t i = static_cast<size_t>(p);
    if (s == Staerke::Stark) n.stark[i] = static_cast<uint16_t>(n.stark[i] + d);
    else if (s == Staerke::Pull) n.pull[i] = static_cast<uint16_t>(n.pull[i] + d);
}

Pegel Netzwerk::aufloesen(const Netz& n) {
    const uint16_t* z = (n.stark[0] | n.stark[1] | n.stark[2]) ? n.stark : n.pull;
    if (z[2] || (z[0] && z[1])) return Pegel::U;
    if (z[0]) return Pegel::L;
    if (z[1]) return Pegel::H;
    return Pegel::U;
}

inline void Netzwerk::uebernimm(int id, Pegel p, Staerke s) {
    Treiber& t = treiber_[static_cast<size_t>(id)];
    Netz& n = netze_[static_cast<size_t>(t.netz)];
    const bool vorKonflikt = n.stark[0] && n.stark[1];
    zaehle(n, t.wert, t.staerke, -1);
    t.wert = p;
    t.staerke = s;
    zaehle(n, t.wert, t.staerke, +1);
    konflikte_ += static_cast<int>(n.stark[0] && n.stark[1]) - static_cast<int>(vorKonflikt);
    if (!n.geaendert) { n.geaendert = true; betroffen_.push_back(t.netz); }
}

bool Netzwerk::rechne(uint64_t bis, unsigned grenze) {
    schwingt_.clear();
    ++delta_;                                  // Flanken des letzten Laufs sind vorbei
    for (unsigned lauf = 0;; ++lauf) {
        // Bausteine auswerten, deren Eingaenge sich geaendert haben
        arbeit_.swap(offen_);
        offen_.clear();
        for (Baustein* b : arbeit_) {
            b->vorgemerkt_ = false;
            ++auswertungen_;
            b->auswerten();
        }
        arbeit_.clear();
        const uint64_t nah = naechste_.empty() ? NIE : zeit_ + 1;
        const uint64_t fern = schlange_.empty() ? NIE : schlange_.front() >> ID_BITS;
        const uint64_t um = std::min(nah, fern);
        if (um == NIE || um > bis) {
            if (bis != NIE && bis > zeit_) zeit_ = bis;
            return true;
        }
        if (lauf >= grenze) {
            schwingt_ = "schwingt";
            for (int id : naechste_) schwingt_ += " " + namen_[static_cast<size_t>(treiber_[static_cast<size_t>(id)].netz)];
            for (uint64_t e : schlange_)
                schwingt_ += " " + namen_[static_cast<size_t>(treiber_[static_cast<size_t>(e & ((1u << ID_BITS) - 1))].netz)];
            naechste_.clear();
            schlange_.clear();
            for (auto& w : warte_) w.clear();
            for (Treiber& t : treiber_) { t.faellig = 0; t.soll = t.wert; t.sollStaerke = t.staerke; }
            return false;
        }
        // Zeit weiterstellen
        jetzt_.clear();
        if (nah == um) jetzt_.swap(naechste_);
        zeit_ = um;
        ++delta_;
        betroffen_.clear();
        for (int id : jetzt_) {
            Treiber& t = treiber_[static_cast<size_t>(id)];
            if (t.faellig != zeit_) continue;  // ueberholt
            t.faellig = 0;
            uebernimm(id, t.soll, t.sollStaerke);
        }
        while (!schlange_.empty() && schlange_.front() >> ID_BITS == zeit_) {
            const int id = static_cast<int>(schlange_.front() & ((1u << ID_BITS) - 1));
            std::pop_heap(schlange_.begin(), schlange_.end(), std::greater<>());
            schlange_.pop_back();
            auto& w = warte_[static_cast<size_t>(id)];
            if (w.empty() || w.front().zeit != zeit_) continue;   // verdraengt
            const Aenderung a = w.front();
            w.erase(w.begin());
            uebernimm(id, a.wert, a.staerke);
        }
        for (int i : betroffen_) {
            Netz& n = netze_[static_cast<size_t>(i)];
            n.geaendert = false;
            if (mitZeiten_) {
                const bool k = n.stark[0] && n.stark[1];
                if (k != (n.konfliktSeit != 0)) ueberlappung(i, k);
            }
            const Pegel neu = aufloesen(n);
            if (neu == n.wert) continue;
            n.alt = n.wert;
            n.stempel = delta_;
            n.wechselVor = n.wechsel;
            n.wechsel = zeit_;
            n.wert = neu;
            for (Baustein* b : n.leser) vormerken(*b);
        }
    }
}

std::string Netzwerk::treiberText(int n) const {
    std::string s;
    for (int id : netze_[static_cast<size_t>(netz(n))].treiber) {
        const Treiber& t = treiber_[static_cast<size_t>(id)];
        if (t.staerke == Staerke::Keine) continue;
        s += " " + t.name + "=" + zeichen(t.wert);
        if (t.staerke == Staerke::Pull) s += "(Pull)";
    }
    return s;
}

std::vector<std::string> Netzwerk::konflikte() const {
    std::vector<std::string> aus;
    if (!konflikte_) return aus;
    for (size_t i = 0; i < netze_.size(); ++i) {
        const Netz& n = netze_[i];
        if (n.stark[0] && n.stark[1]) aus.push_back(namen_[i] + ":" + treiberText(static_cast<int>(i)));
    }
    return aus;
}

}  // namespace emnetz
