#include "nachspiel.h"

#include <memory>
#include <sstream>

#include "bausteine.h"
#include "em1024_netz.gen.h"

namespace emnetz {

std::string Nachspiel::bericht() const {
    std::ostringstream s;
    s << "platinen=" << platinen << " schritte=" << schritte << " verglichen=" << verglichen << " unbestimmt=" << unbestimmt
      << " abweichungen=" << abweichungen << " konflikte=" << konflikte << " schwingt=" << schwingt
      << " netze_abweichend=" << abweichendeNetze.size() << " netze_nie_verglichen=" << nieBestimmt.size() << "\n";
    if (!nieBestimmt.empty()) {
        s << "nie_verglichen:";
        for (const auto& n : nieBestimmt) s << " " << n;
        s << "\n";
    }
    if (!fehler.empty()) s << "fehler: " << fehler << "\n";
    for (const auto& m : meldungen) s << m << "\n";
    return s.str();
}

Nachspiel nachspielen(std::istream& ein, unsigned meldungenHoechstens) {
    Nachspiel r;
    std::vector<std::string> namen;
    std::vector<int> nummer;                       // Netz der Aufzeichnung -> Netz des Modells
    std::vector<char> soll;
    std::set<std::string> gesehen, alle;
    std::unique_ptr<Platine> p;
    const auto melde = [&](const std::string& m) {
        if (r.meldungen.size() < meldungenHoechstens) r.meldungen.push_back("Schritt " + std::to_string(r.schritte) + ": " + m);
    };

    std::string zeile;
    while (std::getline(ein, zeile)) {
        std::istringstream z(zeile);
        std::string was;
        z >> was;
        if (was == "NETZE") {
            std::string n;
            namen.clear();
            while (z >> n) namen.push_back(n);
            alle.insert(namen.begin(), namen.end());
        } else if (was == "B") {
            Optionen o;
            z >> o.diagnose >> o.jp109Gekreuzt;
            int em256 = 0, ram512 = 0;                 // fehlen in aelteren Reizfolgen
            z >> em256 >> ram512;
            o.em256 = em256 != 0;
            o.ram512 = ram512 != 0;
            p = std::make_unique<Platine>();
            em1024::baue(*p, o);
            p->einschalten();
            ++r.platinen;
            nummer.clear();
            soll.assign(namen.size(), 1);
            for (size_t i = 0; i < namen.size(); ++i) {
                nummer.push_back(p->netz.finde(namen[i]));
                if (nummer.back() < 0) r.fehler = "Netz unbekannt: " + namen[i];
                if (namen[i] == "GND") soll[i] = 0;
            }
            if (!r.fehler.empty()) return r;
        } else if (!p) {
            if (was.empty()) continue;
            r.fehler = "Zeile vor B: " + zeile;
            return r;
        } else if (was == "D") {
            std::string ref, pin, w;
            z >> ref >> pin >> w;
            if (w == "z") p->loslassen(ref, pin);
            else p->treibe(ref, pin, pegel(w == "1"));
        } else if (was == "I") {
            unsigned cs, reg, wort;
            z >> cs >> reg >> wort;
            if (auto* ide = p->teil<IdeAttrappe>("X3")) ide->stelle(cs, reg, static_cast<uint16_t>(wort));
        } else if (was == "S") {
            size_t i;
            while (z >> i) soll.at(i) ^= 1;
            ++r.schritte;
            if (!p->netz.beruhige()) {
                ++r.schwingt;
                melde(p->netz.schwingtBei());
            }
            if (p->netz.anzahlKonflikte()) {
                ++r.konflikte;
                for (const auto& k : p->netz.konflikte()) melde("Konflikt " + k);
            }
            for (i = 0; i < namen.size(); ++i) {
                const Pegel ist = p->netz.pegel(nummer[i]);
                if (ist == Pegel::U) { ++r.unbestimmt; continue; }
                ++r.verglichen;
                gesehen.insert(namen[i]);
                if (ist != pegel(soll[i] != 0)) {
                    ++r.abweichungen;
                    if (r.abweichendeNetze.insert(namen[i]).second)
                        melde("Netz " + namen[i] + " erwartet " + (soll[i] ? "1" : "0") + ", Netzmodell:" + p->netz.treiberText(nummer[i]));
                }
            }
        }
    }
    for (const auto& n : alle)
        if (!gesehen.count(n)) r.nieBestimmt.insert(n);
    if (!r.nieBestimmt.empty()) {
        std::string m = "nie verglichen:";
        for (const auto& n : r.nieBestimmt) m += " " + n;
        r.meldungen.push_back(m);
    }
    return r;
}

}  // namespace emnetz
