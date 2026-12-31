/**
 * @file nanos_raf.h
 * @brief NANOS-RAF 256K (IH Seefahrt Warnemuende), 1 bis 4 Karten (Entwurf 55 §3.2).
 *
 * Belegt durch den CP/A-Treiber (biosrna*.mac), EPOS und das hc-ddr-Wiki; kein Schaltplan.
 *
 * @code
 *   Basis+0  LDAH    Datenbyte = Kartenadresse A8-A15 (Seite im Fenster)
 *   Basis+2  LDBB    Bits 7/6 = Kartenadresse A17/A16; Bits 0-5 ohne Wirkung [?]
 *   Basis+4  RAMDI   Speicher aus              Basis+5  RAMEN   Speicher ein
 *   Basis+6  READDI  Lesen gesperrt            Basis+7  READEN  Lesen freigegeben
 *   Basis+1, +3      belegt, ohne Funktion
 *   Fenster F700H-F7FFH
 * @endcode
 *
 * Speicher ein: Schreibzyklen im Fenster gehen auf die Karte (Hauptspeicher ueber /MEMDI
 * gesperrt); Lese- und Befehlszyklen nur mit READEN.  [?] Ohne READEN zieht die Karte beim
 * Lesen nicht, der Hauptspeicher antwortet.  Weitere Karten liegen auf Basis+8, +16, +24
 * (CP/A: C0H/C8H/D0H/D8H).  Sind mehrere eingeschaltet, schreiben alle, gelesen wird von der
 * ersten.
 *
 * Inhalt linear: Karte * 256 KB + Bank * 64 KB + Seite * 256 + Fensteroffset.
 */

#pragma once
#include "core/cards/ramfloppy/ramfloppy.h"
#include <array>

class NanosRaf : public RamFloppyKarte {
public:
    static constexpr uint8_t  kBasis = 0xC0;
    static constexpr uint32_t kJeKarte = 256 * 1024;
    static constexpr uint8_t  kFensterSeite = 0xF7;          ///< Fenster F700H

    NanosRaf(int karten, uint8_t basis);

    const char* deviceName() const override { return "NANOS-RAF"; }
    uint8_t basis() const override { return basis_; }
    int     karten() const { return karten_; }

    void ioWrite(uint8_t port, uint8_t d) override;

    bool drivesMemdi(uint16_t addr, Zyklus zyklus) override {
        // Heisser Pfad: ohne eingeschaltete Karte nur ein Vergleich.
        if (!schreib_maske_ || (addr >> 8) != kFensterSeite) return false;
        return zyklus == Zyklus::Schreiben || lese_maske_;
    }
    uint8_t memRead(uint16_t addr) override;
    void    memWrite(uint16_t addr, uint8_t data) override;

    std::string latchText() const override;

protected:
    std::vector<std::pair<uint8_t, uint8_t>> tore() const override {
        return {{basis_, uint8_t(8 * karten_)}};
    }
    void latchesAus() override;
    void latchesSichern(std::vector<uint8_t>& out) const override;
    size_t latchLaenge() const override { return size_t(karten_) * 3; }
    void latchesLaden(const uint8_t* p) override;

private:
    struct Latch {
        uint8_t seite = 0;      ///< LDAH
        uint8_t bank  = 0;      ///< LDBB (ganzes Byte, ausgewertet Bits 7/6)
        bool    ramen = false;
        bool    readen = false;
    };
    uint32_t zelle(int k, uint16_t addr) const {
        return uint32_t(k) * kJeKarte + (uint32_t(latch_[k].bank >> 6) << 16) +
               (uint32_t(latch_[k].seite) << 8) + (addr & 0xFF);
    }
    void masken();

    int                  karten_;
    uint8_t              basis_;
    std::array<Latch, 4> latch_{};
    uint8_t              schreib_maske_ = 0;   ///< Bit k: Karte k mit RAMEN
    uint8_t              lese_maske_ = 0;      ///< Bit k: Karte k mit RAMEN und READEN
};
