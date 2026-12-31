/**
 * @file bws_poppe.cpp
 * @brief Farb-BWS von Heiko Poppe, s. bws_poppe.h.
 */
#include "core/cards/bws_poppe/bws_poppe.h"
#include <algorithm>
#include "core/cards/bws_poppe/chargen_bws_poppe.h"   // EPROM 2764 (ZG6480.BIN)

BwsPoppe::BwsPoppe(const Config& cfg) : cfg_(cfg) { powerOn(); }

void BwsPoppe::attachToBus(K1520Bus& bus) {
    bus.registerIO(this, kPortSteuer, 2);
    bus.addMemdiDriver(this, /*nachrangig=*/true);
}

uint8_t BwsPoppe::memRead(uint16_t addr) {
    const int a = addr - kBasis;
    return (reg_ & kFarbRam) ? farb_[a] : zeichen_[a];
}

void BwsPoppe::memWrite(uint16_t addr, uint8_t d) {
    const int a = addr - kBasis;
    uint8_t& zelle = (reg_ & kFarbRam) ? farb_[a] : zeichen_[a];
    if (zelle == d) return;
    zelle = d;
    if (a < cols() * rows()) {
        zeichne(a % cols(), a / cols());
        dirty_ = true;
    }
}

uint8_t BwsPoppe::ioRead(uint8_t port) {
    return port == kPortFarbe ? uint8_t(0xF0 | reg_) : 0xFF;
}

void BwsPoppe::ioWrite(uint8_t port, uint8_t d) {
    if (port == kPortSteuer)     setze(uint8_t((reg_ & 0x01) | (d & 0x0E)));
    else if (port == kPortFarbe) setze(uint8_t((reg_ & 0x0E) | (d & 0x01)));
}

void BwsPoppe::setze(uint8_t wert) {
    const uint8_t alt = reg_;
    reg_ = wert;
    if ((alt ^ wert) & (kModus80 | kPseudo | kSatz2)) {
        zeichneAlles();
        dirty_ = true;
    }
}

void BwsPoppe::powerOn() {
    zeichen_.fill(0xFF);
    farb_.fill(0x07);
    reset();
    zeichneAlles();
    dirty_ = true;
}

void BwsPoppe::reset() { setze(cfg_.start64 ? 0x00 : kModus80); }

uint8_t BwsPoppe::zeichen(int col, int row) const {
    if (col < 0 || col >= cols() || row < 0 || row >= rows()) return 0;
    return zeichen_[row * cols() + col];
}

uint8_t BwsPoppe::farbe(int col, int row) const {
    if (col < 0 || col >= cols() || row < 0 || row >= rows()) return 0;
    return farb_[row * cols() + col];
}

const std::array<uint32_t, 16>& BwsPoppe::palette() {
    // Ausgangsstufe je Kanal (Schaltplan 1a): Farbbit ueber 2k7, Intensivbit ueber Diode + 3k6 an
    // die Basis (2k7 nach Masse), Emitterfolger, 75 Ohm in den 75-Ohm-Eingang.  Mit 0,6 V Dioden-
    // und 0,65 V Basis-Emitter-Spannung [?] ergeben sich 0 / 0,28 / 0,93 / 1,18 V, auf 255 bezogen:
    static const std::array<uint32_t, 16> p = [] {
        constexpr uint32_t stufe[4] = {0, 60, 200, 255};   // [Farbbit*2 + Intensiv]
        std::array<uint32_t, 16> f{};
        for (int i = 0; i < 16; ++i) {
            const int in = (i >> 3) & 1;
            f[i] = (stufe[((i >> 0) & 1) * 2 + in] << 16) | (stufe[((i >> 1) & 1) * 2 + in] << 8) |
                   stufe[((i >> 2) & 1) * 2 + in];
        }
        return f;
    }();
    return p;
}

void BwsPoppe::zeichne(int col, int row) {
    const int a = row * cols() + col;
    const uint8_t ch = zeichen_[a];
    const uint8_t vorn = farb_[a] & 0x0F, hinten = farb_[a] >> 4;
    const bool breit = format80();
    const int w = fbWidth();
    const int zellb = breit ? 8 : 6, zellh = breit ? 10 : 8;
    // ZG-Adresse: A12 = 80x24, A11 = Zeilenzaehler Bit 3 bzw. Zeichensatz, A10..A3 = Zeichen.
    const int basis = breit ? 0x1000 : ((reg_ & kSatz2) ? 0x0800 : 0x0000);
    for (int y = 0; y < zellh; ++y) {
        uint8_t muster = 0;
        if (y < 8)                 muster = CHARGEN_BWS_POPPE[basis + ch * 8 + y];
        else if (reg_ & kPseudo)   muster = CHARGEN_BWS_POPPE[0x1800 + ch * 8 + (y - 8)];
        // sonst Zwischenzeile dunkelgetastet (DG15): Hintergrundfarbe
        uint8_t* z = &fb_[(row * zellh + y) * w + col * zellb];
        for (int x = 0; x < zellb; ++x) z[x] = (muster & (0x80 >> x)) ? vorn : hinten;
    }
}

void BwsPoppe::zeichneAlles() {
    fb_.fill(0);
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c < cols(); ++c) zeichne(c, r);
}

void BwsPoppe::serialize(std::vector<uint8_t>& out) const {
    out.push_back(reg_);
    out.insert(out.end(), zeichen_.begin(), zeichen_.end());
    out.insert(out.end(), farb_.begin(), farb_.end());
}

bool BwsPoppe::deserialize(const std::vector<uint8_t>& block) {
    if (block.size() != kZustandBytes) return false;
    reg_ = block[0] & 0x0F;
    std::copy_n(block.begin() + 1, kRamBytes, zeichen_.begin());
    std::copy_n(block.begin() + 1 + kRamBytes, kRamBytes, farb_.begin());
    zeichneAlles();
    dirty_ = true;
    return true;
}
