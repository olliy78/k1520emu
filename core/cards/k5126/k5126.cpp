/**
 * @file k5126.cpp
 * @brief Floppy-Controller K5126 (siehe k5126.h).
 */
#include "core/cards/k5126/k5126.h"

#include "core/logger.h"

namespace k1520 {

K5126::K5126(K1520Bus& bus, const std::array<FloppyDriveV2*, 4>& lw, uint32_t cpu_hz)
    : bus_(bus), lw_(lw), fdc_(Upd765::Config{cpu_hz, 500, 0}), cpu_hz_(cpu_hz)
{
    for (int u = 0; u < 4; ++u) fdc_.setDrive(u, lw_[u]);
    fdc_.unitAuswahl = [this](int) { return gewaehlt(); };
    fdc_.ready = [this](int) { return lw_[gewaehlt()]->isMounted(); };
    fdc_.onIrq = [this](bool) { eingaengeSetzen(); };
    pio_.setPortAOutputCallback([this](uint8_t) { pinsAuswerten(); });
    reset();
}

void K5126::attachToBus()
{
    bus_.registerIO(this, kPioBasis, 8);    // PIO 10-13, FDC 14/15 und Spiegel 16/17
    bus_.registerIO(this, kDmaBasis, 16);
}

uint8_t K5126::ioRead(uint8_t port)
{
    if (port >= kDmaBasis) return dma_.read(port & 0x0F);
    if (port >= kFdcBasis) { pinsAuswerten(); return fdc_.read((port & 1) != 0); }
    eingaengeSetzen();
    return pio_.ioRead(port - kPioBasis);
}

void K5126::ioWrite(uint8_t port, uint8_t d)
{
    if (port >= kDmaBasis) { dma_.write(port & 0x0F, d); return; }
    if (port >= kFdcBasis) { pinsAuswerten(); fdc_.write((port & 1) != 0, d); return; }
    pio_.ioWrite(port - kPioBasis, d);
    pinsAuswerten();
    eingaengeSetzen();
    bus_.markIntDirty();
}

int K5126::gewaehlt() const
{
    const uint8_t b = pio_.pinsB(0xFF);
    return ((b & B_DS0) ? 1 : 0) | ((b & B_DS1) ? 2 : 0);
}

bool K5126::mini() const { return !(pio_.pinsA(0xFF) & A_NMIN); }

bool K5126::motorAn(int d) const
{
    if (d < 0 || d > 3 || !lw_[d]->isMounted()) return false;
    const uint8_t a = pio_.pinsA(0xFF);
    // Das Lade-ROM setzt fuer jedes Mini-Laufwerk nur LCK0 (gemeinsamer Motor) [Schluss].
    return (a & (1u << d)) != 0 || (mini() && (a & 0x01));
}

bool K5126::ledAn(int d) const
{
    // Die Unit im Befehl wirkt nicht auf die Mechanik: die Lampe gehoert dem per PIO gewaehlten
    // Laufwerk, solange der FDC irgendeinen Befehl ausfuehrt.
    if (d != gewaehlt()) return false;
    for (int u = 0; u < 4; ++u)
        if (fdc_.unitBusy(u)) return true;
    return false;
}

// Offene Leitung (PIO noch im Eingabemodus) gibt kein TC.
bool K5126::tcVonPio() const { return (pio_.pinsA(static_cast<uint8_t>(~A_TC)) & A_TC) != 0; }

void K5126::pinsAuswerten()
{
    const uint8_t a = pio_.pinsA(0xFF);
    fdc_.setDatenrate((a & A_NMIN) ? 500 : 250);       // FDC-Takt 8 MHz bzw. 4 MHz (Mini)
    fdc_.setTC(tcVonPio());
}

void K5126::eingaengeSetzen()
{
    // /DC = 1 (kein Wechsel) und Laufwerkskodierung offen = 1 [?]; kein Gast wertet sie aus.
    pio_.portBWrite(static_cast<uint8_t>((fdc_.irq() ? B_INT : 0) | B_DC | B_KODIERUNG));
    bus_.markIntDirty();
}

void K5126::dmaBedienen(int& gestohlen)
{
    dma_.setDrq(0, fdc_.drq());
    if (!fdc_.drq()) return;
    I8257::Zyklus z;
    if (!dma_.zyklus(z)) return;
    gestohlen += kBusTakte;
    ++dma_bytes_;
    switch (z.art) {
        case I8257::Art::Schreiben: bus_.memWrite(z.adresse, fdc_.dmaRead()); break;
        case I8257::Art::Lesen:     fdc_.dmaWrite(bus_.memRead(z.adresse)); break;
        case I8257::Art::Pruefen:   (void)fdc_.dmaRead(); break;   // Byte verfaellt [?]
    }
    dma_.setDrq(0, fdc_.drq());
    if (z.tc) {                      // TC nach dem letzten Byte; PIO A4 liegt parallel
        fdc_.setTC(true);
        fdc_.setTC(tcVonPio());
    }
}

int K5126::takt(int cycles)
{
    if (cycles <= 0) return 0;
    fdc_.tick(static_cast<uint32_t>(cycles));
    int gestohlen = 0;
    if (fdc_.drq()) dmaBedienen(gestohlen);
    // Indeximpuls des angewaehlten Laufwerks an /ASTB (B2 sperrt).
    if (index_rest_ <= static_cast<uint32_t>(cycles)) {
        FloppyDriveV2* d = lw_[gewaehlt()];
        const int rpm = d->profile().rpm > 0 ? d->profile().rpm : 300;
        index_rest_ = cpu_hz_ * 60u / static_cast<uint32_t>(rpm);
        if (d->isMounted() && !(pio_.pinsB(0xFF) & B_IXV)) {
            pio_.setASTB(true);
            pio_.setASTB(false);
            bus_.markIntDirty();
        }
    } else {
        index_rest_ -= static_cast<uint32_t>(cycles);
    }
    return gestohlen;
}

void K5126::reset()
{
    pio_.reset();
    dma_.reset();
    fdc_.setTC(false);
    fdc_.setReset(true);
    fdc_.setReset(false);
    index_rest_ = 0;
    pinsAuswerten();
    eingaengeSetzen();
}

void K5126::serialize(std::vector<uint8_t>& out) const
{
    fdc_.serialize(out);
    dma_.serialize(out);
    pio_.serialize(out);
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(index_rest_ >> (8 * i)));
}

bool K5126::deserialize(const uint8_t*& p, const uint8_t* end)
{
    if (!fdc_.deserialize(p, end) || !dma_.deserialize(p, end)) return false;
    pio_.deserialize(p, end);
    if (end - p < 4) return false;
    index_rest_ = 0;
    for (int i = 0; i < 4; ++i) index_rest_ |= static_cast<uint32_t>(*p++) << (8 * i);
    pinsAuswerten();
    bus_.markIntDirty();
    return true;
}

}  // namespace k1520
