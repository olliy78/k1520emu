#include "kern.h"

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
    Netz n;
    n.name = name;
    netze_.push_back(std::move(n));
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
    if (t.sollStaerke == s && t.soll == p) return;
    t.soll = p;
    t.sollStaerke = s;
    const uint32_t d = laufzeiten_ && t.baustein ? laufzeiten_->verzoegerung(*t.baustein, t.pin, p) : 1;
    const uint64_t faellig = zeit_ + (d ? d : 1);
    if (t.faellig == faellig) return;         // steht schon in der Liste
    t.faellig = faellig;                      // ueberholt eine noch ausstehende Aenderung
    if (faellig == zeit_ + 1) naechste_.push_back(id);
    else spaeter_.emplace(faellig, id);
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

bool Netzwerk::beruhige(unsigned grenze) {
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
        if (naechste_.empty() && spaeter_.empty()) return true;
        if (lauf >= grenze) {
            schwingt_ = "schwingt";
            for (int id : naechste_) schwingt_ += " " + netze_[static_cast<size_t>(treiber_[static_cast<size_t>(id)].netz)].name;
            naechste_.clear();
            spaeter_.clear();
            for (Treiber& t : treiber_) { t.faellig = 0; t.soll = t.wert; t.sollStaerke = t.staerke; }
            return false;
        }
        // Zeit weiterstellen
        jetzt_.swap(naechste_);
        naechste_.clear();
        zeit_ = jetzt_.empty() ? spaeter_.begin()->first : zeit_ + 1;
        while (!spaeter_.empty() && spaeter_.begin()->first == zeit_) {
            jetzt_.push_back(spaeter_.begin()->second);
            spaeter_.erase(spaeter_.begin());
        }
        ++delta_;
        betroffen_.clear();
        for (int id : jetzt_) {
            Treiber& t = treiber_[static_cast<size_t>(id)];
            if (t.faellig != zeit_) continue;  // ueberholt
            t.faellig = 0;
            Netz& n = netze_[static_cast<size_t>(t.netz)];
            const bool vorKonflikt = n.stark[0] && n.stark[1];
            zaehle(n, t.wert, t.staerke, -1);
            t.wert = t.soll;
            t.staerke = t.sollStaerke;
            zaehle(n, t.wert, t.staerke, +1);
            konflikte_ += static_cast<int>(n.stark[0] && n.stark[1]) - static_cast<int>(vorKonflikt);
            if (!n.geaendert) { n.geaendert = true; betroffen_.push_back(t.netz); }
        }
        for (int i : betroffen_) {
            Netz& n = netze_[static_cast<size_t>(i)];
            n.geaendert = false;
            const Pegel neu = aufloesen(n);
            if (neu == n.wert) continue;
            n.alt = n.wert;
            n.stempel = delta_;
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
        if (n.stark[0] && n.stark[1]) aus.push_back(n.name + ":" + treiberText(static_cast<int>(i)));
    }
    return aus;
}

}  // namespace emnetz
