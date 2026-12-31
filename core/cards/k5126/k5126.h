/**
 * @file k5126.h
 * @brief Floppy-Controller K5126 (062-8620): U8272 + DMA 8257 + PIO, wie im BC25.
 *
 * E/A-Tore (A5120-Lage, Betriebsdokumentation K5126 und Lade-ROM des BC25):
 * @code
 *   10H-13H  PIO (A Daten, A Steuer, B Daten, B Steuer)
 *   14H/15H  U8272 Hauptstatus/Daten, gespiegelt auf 16H/17H
 *   60H-6FH  DMA 8257 (60H/61H Kanal 0, 68H Betriebsart/Status)
 * @endcode
 * PIO A (Ausgaenge): Bit 0..3 Motor/Verriegelung (LCK0..3), 4 TC (TCP), 5 Praekompensation aus,
 * 6 /MIN (0 = Mini, FDC-Takt 4 MHz, sonst 8 MHz), /ASTB = Indeximpuls.
 * PIO B: Bit 0 INT des FDC (ein), 1 /DC Diskettenwechsel (ein), 2 Indexsperre (aus), 3..5
 * Laufwerkskodierung (ein), 6 DS1, 7 DS0 (aus).  Die Laufwerkswahl kommt allein von der PIO
 * (Bruecken 32-33/35-36 im Stromlaufplan), die DS-Ausgaenge des FDC sind unbeschaltet.
 * TC des FDC = TC der DMA ODER PIO A4.
 *
 * DMA: je DRQ ein Byte ueber /BUSRQ.  Der Zyklus laeuft hier am Befehlsende der CPU (dort
 * gibt die echte CPU den Bus frei) und stiehlt ihr @ref kBusTakte Takte.  Die Speicherzugriffe
 * gehen direkt ueber den Bus (ohne Q240-Schutz).  Das Bus-/BUSRQ des K1520Bus wird NICHT
 * gesetzt: die A5120-Laufschleife haelt daran die ZVE2 fest (Bootweg der K5122).
 *
 * Die Mechanik (vier FloppyDriveV2) gehoert dem Aufrufer -- am A5120 sind es die Laufwerke
 * der (dann nicht am Bus liegenden) K5122, damit Einlegen/Speichern unveraendert bleiben.
 */
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "core/bus/k1520_bus.h"
#include "core/primitives/i8257.h"
#include "core/primitives/upd765.h"
#include "core/primitives/z80_pio.h"

namespace k1520 {

class K5126 : public BusDevice {
public:
    static constexpr uint8_t kPioBasis = 0x10, kFdcBasis = 0x14, kDmaBasis = 0x60;
    static constexpr int kBusTakte = 4;   ///< gestohlene CPU-Takte je DMA-Byte [Schluss]

    // PIO A / PIO B
    static constexpr uint8_t A_TC = 0x10, A_NMIN = 0x40;
    static constexpr uint8_t B_INT = 0x01, B_DC = 0x02, B_IXV = 0x04, B_KODIERUNG = 0x38,
                             B_DS1 = 0x40, B_DS0 = 0x80;

    /**
     * @param bus    Systembus (DMA-Speicherzugriffe, Interrupt-Neubewertung)
     * @param lw     die vier Laufwerke (nicht nullptr)
     * @param cpu_hz Maschinentakt, in dem @ref takt zaehlt
     */
    K5126(K1520Bus& bus, const std::array<FloppyDriveV2*, 4>& lw, uint32_t cpu_hz);

    /// Meldet PIO, FDC (samt Spiegel) und DMA am Bus an.
    void attachToBus();

    // ---- BusDevice (ABSOLUTE Portnummer) ----
    uint8_t ioRead(uint8_t port) override;
    void ioWrite(uint8_t port, uint8_t d) override;
    const char* deviceName() const override { return "K5126"; }

    /// Zeit voranbringen; Rueckgabe = der CPU durch DMA gestohlene Takte.
    int takt(int cycles);
    void reset();                        ///< /RESET des Busses

    /// Angewaehltes Laufwerk (PIO B6/B7).
    int gewaehlt() const;
    bool motorAn(int d) const;           ///< LCK-Leitung des Laufwerks (LCK0 = alle Mini)
    bool ledAn(int d) const;             ///< Laufwerk angewaehlt und im FDC-Befehl
    bool mini() const;                   ///< PIO A6 = 0

    Z80PIO& pio() { return pio_; }
    const Z80PIO& pio() const { return pio_; }
    Upd765& fdc() { return fdc_; }
    const Upd765& fdc() const { return fdc_; }
    I8257& dma() { return dma_; }
    const I8257& dma() const { return dma_; }
    uint64_t dmaBytes() const { return dma_bytes_; }

    void serialize(std::vector<uint8_t>& out) const;
    bool deserialize(const uint8_t*& p, const uint8_t* end);

private:
    void pinsAuswerten();
    bool tcVonPio() const;
    void eingaengeSetzen();
    void dmaBedienen(int& gestohlen);

    K1520Bus& bus_;
    std::array<FloppyDriveV2*, 4> lw_;
    Upd765 fdc_;
    I8257 dma_;
    Z80PIO pio_{"K5126-PIO"};
    uint32_t cpu_hz_;
    uint32_t index_rest_ = 0;     ///< Takte bis zum naechsten Indeximpuls
    uint64_t dma_bytes_ = 0;
};

}  // namespace k1520
