/**
 * @file u855.h
 * @brief U855 (Z80-PIO) als Baustein mit Pins: Huelle um das Primitiv Z80PIO.
 *
 * Netze: /CE, C/D, B/A, /IORQ, /RD, /M1, IEI, IEO, /INT, D0..D7, PA0..PA7, PB0..PB7.
 * Schreiben wirkt am Ende des /IORQ-Impulses, Lesen beginnt mit ihm.  /M1 ohne /RD und /IORQ setzt den
 * Baustein zurueck; ED 4D in Holezyklen (/M1 und /RD) ist RETI.  Die Handshake-Leitungen sind nicht verdrahtet.
 */
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../../primitives/z80_pio.h"
#include "kern.h"

namespace emnetz {

class U855 : public Baustein {
public:
    U855(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override;

    Z80PIO& pio() { return pio_; }
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin == IORQ; }

private:
    enum { CE, CD, BA, IORQ, RD, M1, IEI, IEO, INT, D0 = 9, PA0 = 17, PB0 = 25 };
    bool bus(int ab, unsigned& w, bool alt) const;
    void stelleEingaenge();
    void stellePorts();

    Z80PIO pio_{"U855"};
    bool liest_ = false, quittiert_ = false;
    Pegel daten_[8] = {};
    bool m1Zyklus_ = false;                  ///< im laufenden /M1 kam /RD oder /IORQ
    int holen_ = -1;                         ///< im /M1-Zyklus gelesenes Byte
    bool warED_ = false;
    int extern_[2] = {-1, -1}, maske_[2] = {-1, -1};
};

}  // namespace emnetz
