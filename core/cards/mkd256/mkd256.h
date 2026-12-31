/**
 * @file mkd256.h
 * @brief RAM-Floppy MKD256 (Messelektronik "Otto Schoen" Dresden), 256 oder 512 KB
 *        (Entwurf 55 §3.3).  Einzige Quelle ist der CP/A-Treiber (biosrmkc.mac); kein Handbuch,
 *        kein Schaltplan.
 *
 * @code
 *   Tor 88H, nur schreiben (Lesen FFH)
 *     Bit 0      Schreiben auf die Karte
 *     Bit 1      Lesen von der Karte
 *     Bits 2-5   Seite zu 64 KB, 1 aus 4
 *     Bits 6/7   Block zu 256 KB, 1 aus 2
 *     00H        aus
 * @endcode
 *
 * Das Fenster ist die ganze Seite 0000H-FFFFH.  "Lesen": nur Datenlesezyklen (auch Operanden)
 * kommen von der Karte, Befehlsholen (/M1) und Schreiben bleiben im Hauptspeicher.
 * "Schreiben": nur Schreibzyklen gehen auf die Karte, gelesen wird der Hauptspeicher.
 *
 * [?] Nicht genau ein Seiten- UND ein Blockbit: kein Baustein ist angewaehlt, die Karte
 * antwortet nicht.  [?] Lese- und Schreibbit zugleich (CP/A tut das nie): beides wirkt.
 * [?] /RESET schaltet ab, der Inhalt bleibt.
 *
 * `mkd256` ist nur mit Block 1 bestueckt: Bei Block 2 antwortet die Karte nicht, der
 * Treiber liest den Hauptspeicher zurueck und meldet 256 KByte.
 *
 * Inhalt linear: Block * 256 KB + Seite * 64 KB + Adresse.
 */

#pragma once
#include "core/cards/ramfloppy/ramfloppy.h"

class Mkd256 : public RamFloppyKarte {
public:
    static constexpr uint8_t  kTor = 0x88;
    static constexpr uint32_t kBlock = 256 * 1024;

    /// @param bloecke 1 = 256 KB ("mkd256"), 2 = 512 KB ("mkd512").
    explicit Mkd256(int bloecke)
        : RamFloppyKarte(bloecke == 2 ? "mkd512" : "mkd256", uint32_t(bloecke) * kBlock),
          bloecke_(bloecke) {}

    const char* deviceName() const override { return "MKD256"; }
    uint8_t basis() const override { return kTor; }

    void ioWrite(uint8_t port, uint8_t d) override;

    bool drivesMemdi(uint16_t, Zyklus zyklus) override {
        if (zyklus == Zyklus::Lesen) return lesen_;
        return schreiben_ && zyklus == Zyklus::Schreiben;
    }
    uint8_t memRead(uint16_t addr) override { return mem_[seite_ + addr]; }
    void    memWrite(uint16_t addr, uint8_t data) override { mem_[seite_ + addr] = data; }

    std::string latchText() const override;

protected:
    std::vector<std::pair<uint8_t, uint8_t>> tore() const override { return {{kTor, 1}}; }
    void latchesAus() override { steuern(0); }
    void latchesSichern(std::vector<uint8_t>& out) const override { out.push_back(wort_); }
    size_t latchLaenge() const override { return 1; }
    void latchesLaden(const uint8_t* p) override { steuern(p[0]); }

private:
    void steuern(uint8_t wort);

    int      bloecke_;
    uint8_t  wort_ = 0;
    bool     lesen_ = false;
    bool     schreiben_ = false;
    uint32_t seite_ = 0;        ///< Anfang der angewaehlten Seite in mem_
};
