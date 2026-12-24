#include "u855.h"

#include <string>

namespace emnetz {

U855::U855(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
    for (int i = CE; i <= IEI; ++i) eingang(i);
    ausgang(IEO, "IEO");
    ausgang(INT, "/INT");
    for (int k = 0; k < 8; ++k) {
        eingang(D0 + k);
        eingang(PA0 + k);
        eingang(PB0 + k);
        ausgang(D0 + k, "D" + std::to_string(k));
        ausgang(PA0 + k, "PA" + std::to_string(k));
        ausgang(PB0 + k, "PB" + std::to_string(k));
    }
}

std::string U855::pinName(int pin) const {
    static const char* const n[] = {"/CE", "C/D", "B/A", "/IORQ", "/RD", "/M1", "IEI", "IEO", "/INT"};
    if (pin <= INT) return n[pin];
    const std::string k = std::to_string((pin - D0) % 8);
    return (pin < PA0 ? "D" : pin < PB0 ? "PA" : "PB") + k;
}

// Werte wie in laufzeit.py; Quittung (/M1 L) kommt ueber "inta", ein Lesen ueber "rd"
void U855::wege(std::vector<Weg>& w) const {
    for (int k = 0; k < 8; ++k) {
        for (const int s : {CE, CD, BA, IORQ, RD}) w.push_back({D0 + k, s, "rd", false, M1, 0});
        w.push_back({D0 + k, IORQ, "inta", false, M1, 1});
        for (const int s : {CE, IORQ, RD}) w.push_back({D0 + k, s, "rdz", true});
        for (const int pin : {PA0 + k, PB0 + k}) {
            w.push_back({pin, IORQ, "pd"});
            w.push_back({pin, IORQ, "rdz", true});
        }
    }
    w.push_back({IEO, M1, "m1_ieo"});
    w.push_back({IEO, IEI, "iei_ieo"});
    for (const int s : {IORQ, M1, IEI}) {
        w.push_back({INT, s, "pd"});
        w.push_back({INT, s, "rdz", true});
    }
    for (int pin = PA0; pin < PB0 + 8; ++pin) {
        w.push_back({IEO, pin, "pd"});
        w.push_back({INT, pin, "pd"});
        w.push_back({INT, pin, "rdz", true});
    }
}

bool U855::bus(int ab, unsigned& w, bool alt) const {
    w = 0;
    bool gueltig = true;
    for (int k = 0; k < 8; ++k) {
        const Pegel p = alt ? vorher(ab + k) : lies(ab + k);
        gueltig = gueltig && p != Pegel::U;
        w |= static_cast<unsigned>(p == Pegel::H) << k;
    }
    return gueltig;
}

/// Bestimmte Pegel der Port-Pins an das Primitiv (nur bei Aenderung: Modus 3 prueft sonst die Bedingung erneut)
void U855::stelleEingaenge() {
    for (int port = 0; port < 2; ++port) {
        int w = 0, m = 0;
        for (int k = 0; k < 8; ++k) {
            const Pegel p = lies((port ? PB0 : PA0) + k);
            if (p != Pegel::U) m |= 1 << k;
            if (p == Pegel::H) w |= 1 << k;
        }
        const auto d = pio_.debugState().port[port];
        const int treibt = d.mode == 0 ? 0xFF : d.mode == 3 ? (~d.dir & 0xFF) : 0;
        w &= ~treibt;
        m &= ~treibt;
        if (w == extern_[port] && m == maske_[port]) continue;
        extern_[port] = w;
        maske_[port] = m;
        if (port) pio_.setExternB(static_cast<uint8_t>(w), static_cast<uint8_t>(m));
        else pio_.setExternA(static_cast<uint8_t>(w), static_cast<uint8_t>(m));
    }
}

void U855::stellePorts() {
    for (int port = 0; port < 2; ++port) {
        const auto d = pio_.debugState().port[port];
        const int treibt = d.mode == 0 ? 0xFF : d.mode == 3 ? (~d.dir & 0xFF) : 0;
        for (int k = 0; k < 8; ++k) {
            const int pin = (port ? PB0 : PA0) + k;
            if (treibt >> k & 1) setze(pin, emnetz::pegel(d.out >> k & 1));
            else loslassen(pin);
        }
    }
}

void U855::auswerten() {
    const Pegel ce = lies(CE), iorq = lies(IORQ), rd = lies(RD), m1 = lies(M1);
    stelleEingaenge();

    // Ende eines Schreibimpulses
    if (vorher(IORQ) == Pegel::L && iorq != Pegel::L && vorher(CE) == Pegel::L && vorher(RD) == Pegel::H && vorher(M1) == Pegel::H &&
        vorher(CD) != Pegel::U && vorher(BA) != Pegel::U) {
        unsigned w = 0;
        if (bus(D0, w, true)) {
            const unsigned tor = (vorher(BA) == Pegel::H ? 2u : 0u) | (vorher(CD) == Pegel::H ? 1u : 0u);
            pio_.ioWrite(static_cast<uint8_t>(tor), static_cast<uint8_t>(w));
            extern_[0] = extern_[1] = -1;
            stelleEingaenge();
        }
    }

    // Holezyklus: Ruecksetzen und RETI
    if (m1 == Pegel::L) {
        if (vorher(M1) != Pegel::L) { m1Zyklus_ = false; holen_ = -1; }
        if (rd == Pegel::L || iorq == Pegel::L) m1Zyklus_ = true;
        unsigned w = 0;
        if (rd == Pegel::L && iorq != Pegel::L && bus(D0, w, false)) holen_ = static_cast<int>(w);
    } else if (vorher(M1) == Pegel::L && m1 == Pegel::H) {
        if (!m1Zyklus_) {
            pio_.reset();
            extern_[0] = extern_[1] = -1;
            warED_ = false;
            stelleEingaenge();
        } else if (holen_ >= 0) {
            if (warED_ && holen_ == 0x4D) pio_.onRETI();
            warED_ = holen_ == 0xED;
        }
    }

    pio_.setIEI(lies(IEI) == Pegel::H);
    stellePorts();

    // Datenbus: Lesen eines Datenregisters oder Interruptquittung
    const bool quittung = m1 == Pegel::L && iorq == Pegel::L;
    const bool lesen = ce == Pegel::L && iorq == Pegel::L && rd == Pegel::L && m1 == Pegel::H;
    if (quittung && !quittiert_ && pio_.hasInterrupt()) {
        const uint8_t v = pio_.getVector();
        for (int k = 0; k < 8; ++k) daten_[k] = emnetz::pegel(v >> k & 1);
        quittiert_ = true;
    }
    if (!quittung) quittiert_ = false;
    if (lesen && !liest_) {
        const Pegel cd = lies(CD), ba = lies(BA);
        if (cd == Pegel::L && ba != Pegel::U) {
            const int port = ba == Pegel::H;
            const uint8_t v = pio_.ioRead(static_cast<uint8_t>(port ? 2 : 0));
            const auto d = pio_.debugState().port[port];
            const int treibt = d.mode == 0 ? 0xFF : d.mode == 3 ? (~d.dir & 0xFF) : 0;
            for (int k = 0; k < 8; ++k) {
                const bool offen = !(treibt >> k & 1) && lies((port ? PB0 : PA0) + k) == Pegel::U;
                daten_[k] = offen ? Pegel::U : emnetz::pegel(v >> k & 1);
            }
            liest_ = true;
        } else {
            for (Pegel& p : daten_) p = Pegel::U;     // Steuerregister lesen ist undefiniert
            liest_ = true;
        }
    }
    if (!lesen) liest_ = false;
    for (int k = 0; k < 8; ++k) {
        if (quittiert_ || liest_) setze(D0 + k, daten_[k]);
        else loslassen(D0 + k);
    }

    if (pio_.hasInterrupt()) setze(INT, Pegel::L);   // offener Drain
    else loslassen(INT);
    setze(IEO, emnetz::pegel(pio_.getIEO()));
}

}  // namespace emnetz
