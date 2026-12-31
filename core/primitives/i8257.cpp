/**
 * @file i8257.cpp
 * @brief I8257 -- Implementierung (siehe i8257.h).
 */
#include "core/primitives/i8257.h"

void I8257::reset()
{
    // Datenblatt: RESET loescht die Betriebsart (alle Kanaele gesperrt) und das Flipflop; die
    // Kanalregister bleiben undefiniert -- hier bleiben sie stehen.
    art_ = 0;
    tc_ = 0;
    drq_ = 0;
    oben_ = false;
    update_ = false;
    vorrang_ = 0;
}

void I8257::write(uint8_t reg, uint8_t d)
{
    reg &= 0x0F;
    if (reg >= 8) {
        art_ = d;
        oben_ = false;
        if (!(d & BA_AUTOLOAD)) update_ = false;
        if (!(d & BA_ROTIEREND)) vorrang_ = 0;
        return;
    }
    const int k = reg >> 1;
    uint16_t& r = (reg & 1) ? anz_[k] : adr_[k];
    r = oben_ ? static_cast<uint16_t>((r & 0x00FF) | (d << 8))
              : static_cast<uint16_t>((r & 0xFF00) | d);
    // Autoload: Laden des Kanals 2 laedt zugleich Kanal 3 (Nachladewerte).
    if (k == 2 && (art_ & BA_AUTOLOAD)) ((reg & 1) ? anz_[3] : adr_[3]) = r;
    oben_ = !oben_;
}

uint8_t I8257::read(uint8_t reg)
{
    reg &= 0x0F;
    if (reg >= 8) {
        const uint8_t s = status();
        tc_ = 0;                       // Update-Flag bleibt
        return s;
    }
    const int k = reg >> 1;
    const uint16_t r = (reg & 1) ? anz_[k] : adr_[k];
    const uint8_t b = static_cast<uint8_t>(oben_ ? r >> 8 : r);
    oben_ = !oben_;
    return b;
}

void I8257::setDrq(int k, bool pegel)
{
    const uint8_t m = static_cast<uint8_t>(1u << (k & 3));
    if (pegel) drq_ |= m;
    else drq_ &= static_cast<uint8_t>(~m);
}

int I8257::anstehend() const
{
    const uint8_t offen = static_cast<uint8_t>(drq_ & art_ & 0x0F);
    if (!offen) return -1;
    const int start = (art_ & BA_ROTIEREND) ? vorrang_ : 0;
    for (int i = 0; i < kKanaele; ++i) {
        const int k = (start + i) & 3;
        if (offen & (1u << k)) return k;
    }
    return -1;
}

bool I8257::zyklus(Zyklus& z)
{
    const int k = anstehend();
    if (k < 0) return false;
    if (k == 2 && update_) {           // Update-Zyklus: Kanal 2 aus Kanal 3 nachladen
        adr_[2] = adr_[3];
        anz_[2] = anz_[3];
        update_ = false;
    }
    const uint16_t n = anz_[k] & 0x3FFF;
    const int art = anz_[k] >> 14;
    z.kanal = k;
    z.art = art == 1 ? Art::Schreiben : art == 2 ? Art::Lesen : Art::Pruefen;
    z.adresse = adr_[k];
    z.tc = n == 0;
    z.mark = (n & 0x7F) == 0;

    adr_[k] = static_cast<uint16_t>(adr_[k] + 1);
    anz_[k] = static_cast<uint16_t>((anz_[k] & 0xC000) | ((n - 1) & 0x3FFF));
    if (art_ & BA_ROTIEREND) vorrang_ = static_cast<uint8_t>((k + 1) & 3);
    if (z.tc) {
        tc_ |= static_cast<uint8_t>(1u << k);
        const bool nachladen = k == 2 && (art_ & BA_AUTOLOAD);
        if (nachladen) update_ = true;
        // TC-Stopp sperrt den Kanal; beim Autoload-Kanal 2 wirkt er nicht.
        else if (art_ & BA_TC_STOPP) art_ &= static_cast<uint8_t>(~(1u << k));
    }
    return true;
}

void I8257::serialize(std::vector<uint8_t>& out) const
{
    for (int k = 0; k < kKanaele; ++k) {
        out.push_back(static_cast<uint8_t>(adr_[k]));
        out.push_back(static_cast<uint8_t>(adr_[k] >> 8));
        out.push_back(static_cast<uint8_t>(anz_[k]));
        out.push_back(static_cast<uint8_t>(anz_[k] >> 8));
    }
    out.push_back(art_);
    out.push_back(tc_);
    out.push_back(drq_);
    out.push_back(oben_ ? 1 : 0);
    out.push_back(update_ ? 1 : 0);
    out.push_back(vorrang_);
}

bool I8257::deserialize(const uint8_t*& p, const uint8_t* end)
{
    if (end - p < kKanaele * 4 + 6) return false;
    for (int k = 0; k < kKanaele; ++k) {
        adr_[k] = static_cast<uint16_t>(p[0] | (p[1] << 8));
        anz_[k] = static_cast<uint16_t>(p[2] | (p[3] << 8));
        p += 4;
    }
    art_ = *p++;
    tc_ = *p++;
    drq_ = *p++;
    oben_ = *p++ != 0;
    update_ = *p++ != 0;
    vorrang_ = *p++ & 3;
    return true;
}
