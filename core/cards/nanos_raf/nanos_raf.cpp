#include "core/cards/nanos_raf/nanos_raf.h"
#include <cstdio>

NanosRaf::NanosRaf(int karten, uint8_t basis)
    : RamFloppyKarte("nanos" + std::to_string(karten), uint32_t(karten) * kJeKarte),
      karten_(karten), basis_(basis) {}

void NanosRaf::masken() {
    schreib_maske_ = lese_maske_ = 0;
    for (int k = 0; k < karten_; ++k) {
        if (latch_[k].ramen) schreib_maske_ |= uint8_t(1u << k);
        if (latch_[k].ramen && latch_[k].readen) lese_maske_ |= uint8_t(1u << k);
    }
}

void NanosRaf::ioWrite(uint8_t port, uint8_t d) {
    const int rel = uint8_t(port - basis_);
    const int k = rel / 8;
    if (k >= karten_) return;
    Latch& l = latch_[k];
    switch (rel % 8) {
        case 0: l.seite = d; break;
        case 2: l.bank = d; break;
        case 4: l.ramen = false; break;     // Datenbyte ohne Bedeutung
        case 5: l.ramen = true; break;
        case 6: l.readen = false; break;
        case 7: l.readen = true; break;
        default: break;                     // +1, +3: ohne Funktion
    }
    masken();
}

uint8_t NanosRaf::memRead(uint16_t addr) {
    for (int k = 0; k < karten_; ++k)
        if (lese_maske_ & (1u << k)) return mem_[zelle(k, addr)];
    return 0xFF;
}

void NanosRaf::memWrite(uint16_t addr, uint8_t data) {
    for (int k = 0; k < karten_; ++k)
        if (schreib_maske_ & (1u << k)) mem_[zelle(k, addr)] = data;
}

std::string NanosRaf::latchText() const {
    std::string s;
    for (int k = 0; k < karten_; ++k) {
        const Latch& l = latch_[k];
        char buf[128];
        std::snprintf(buf, sizeof buf, "Karte %d (%02XH): Seite=%02X Bank=%d (LDBB=%02X) Speicher=%s Lesen=%s\n",
                      k + 1, basis_ + 8 * k, l.seite, l.bank >> 6, l.bank,
                      l.ramen ? "ein" : "aus", l.readen ? "frei" : "gesperrt");
        s += buf;
    }
    return s;
}

void NanosRaf::latchesAus() {
    latch_.fill(Latch{});
    masken();
}

void NanosRaf::latchesSichern(std::vector<uint8_t>& o) const {
    for (int k = 0; k < karten_; ++k) {
        o.push_back(latch_[k].seite);
        o.push_back(latch_[k].bank);
        o.push_back(uint8_t((latch_[k].ramen ? 1 : 0) | (latch_[k].readen ? 2 : 0)));
    }
}

void NanosRaf::latchesLaden(const uint8_t* p) {
    for (int k = 0; k < karten_; ++k, p += 3)
        latch_[k] = Latch{p[0], p[1], (p[2] & 1) != 0, (p[2] & 2) != 0};
    masken();
}
