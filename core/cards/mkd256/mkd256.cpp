#include "core/cards/mkd256/mkd256.h"
#include <cstdio>

namespace {
/// Nummer des einzigen gesetzten Bits von @p bits, sonst -1 (keines oder mehrere).
int eins_aus(unsigned bits) {
    if (bits == 0 || (bits & (bits - 1)) != 0) return -1;
    int n = 0;
    while (!(bits & 1u)) { bits >>= 1; ++n; }
    return n;
}
}  // namespace

void Mkd256::steuern(uint8_t wort) {
    wort_ = wort;
    const int seite = eins_aus((wort >> 2) & 0x0F);
    const int block = eins_aus(wort >> 6);
    const bool da = seite >= 0 && block >= 0 && block < bloecke_;
    lesen_ = da && (wort & 0x02);
    schreiben_ = da && (wort & 0x01);
    seite_ = da ? uint32_t(block) * kBlock + uint32_t(seite) * 0x10000 : 0;
}

void Mkd256::ioWrite(uint8_t, uint8_t d) { steuern(d); }

std::string Mkd256::latchText() const {
    std::string seite = "-";
    if (lesen_ || schreiben_)
        seite = "Block " + std::to_string(seite_ / kBlock + 1) + " Seite " +
                std::to_string((seite_ % kBlock) >> 16);
    char buf[128];
    std::snprintf(buf, sizeof buf, "MKD256 (88H): Steuerwort=%02X %s Lesen=%s Schreiben=%s\n",
                  wort_, seite.c_str(), lesen_ ? "ein" : "aus", schreiben_ ? "ein" : "aus");
    return buf;
}
