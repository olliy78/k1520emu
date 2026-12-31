#include "core/cards/oss/oss.h"
#include "core/logger.h"
#include <algorithm>
#include <cstdio>

void OssKarte::powerOn() {
    std::fill(mem_.begin(), mem_.end(), kFuellung);
    latchesAus();
}

void OssKarte::ioWrite(uint8_t, uint8_t d) {
    wort_ = d;
    ein_ = d == 0x3C;
    if (d != 0x00 && d != 0x3C && !gemeldet_[d]) {
        gemeldet_[d] = true;
        LOG_WARN("OSS", "Steuerwort 0x%02X nicht nachgebildet (nur SIOS), Karte aus", d);
    }
}

std::string OssKarte::latchText() const {
    char buf[64];
    std::snprintf(buf, sizeof buf, "OSS (EEH/EFH): Steuerwort=%02X Karte=%s\n", wort_, ein_ ? "ein" : "aus");
    return buf;
}
