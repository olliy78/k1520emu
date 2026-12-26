/**
 * @file bausteine.h
 * @brief Pin-genaue Bausteinmodelle des Netzmodells (doc/design/53_em1024_netzmodell.md §3.2).
 *
 * Die Netze stehen je Baustein in der im Kommentar genannten Reihenfolge; der Generator (mutos8k,
 * tools/em1024/cpp.py) liefert sie genau so.  Ein unbestimmter Steuerpegel macht die betroffenen Ausgaenge
 * und Speicherzellen unbestimmt.
 */
#pragma once

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "kern.h"

namespace emnetz {

/** 74x245: DIR, /OE, A0..A7, B0..B7.  DIR = H: A -> B. */
class Treiber245 : public Baustein {
public:
    Treiber245(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
};

/** 74x244 / 74x240 (invertierend): /1OE, 1A0..3, 1Y0..3, /2OE, 2A0..3, 2Y0..3. */
class Treiber244 : public Baustein {
public:
    Treiber244(Netzwerk& n, std::string name, std::vector<int> netze, bool invertierend = false);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
private:
    bool inv_;
};

/** 74x573, transparenter Speicher: /OE, LE, D0..D7, Q0..Q7. */
class Latch573 : public Baustein {
public:
    Latch573(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin == 1; }
protected:
    void holeGrenzen() override;
private:
    Pegel wert_[8];
    int64_t su_ = -1, h_ = -1, tw_ = -1;
    uint64_t flanke_ = 0;
};

/** 74x574 (/OE, CLK, D0..D7, Q0..Q7) und 74x273 (/MR, CLK, D0..D7, Q0..Q7). */
class Register8 : public Baustein {
public:
    Register8(Netzwerk& n, std::string name, std::vector<int> netze, bool mitReset);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin == 1 || (reset_ && pin == 0); }
protected:
    void holeGrenzen() override;
private:
    void pruefe();
    int64_t su_ = -1, h_ = -1, tw_ = -1, twr_ = -1;
    uint64_t flanke_ = 0;
    bool reset_;                             ///< true = 74x273
    Pegel wert_[8];
};

/** 74x74: /1R, 1D, 1C, /1S, 1Q, /1Q, /2R, 2D, 2C, /2S, 2Q, /2Q. */
class Flipflop74 : public Baustein {
public:
    Flipflop74(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin % 6 != 1 && pin % 6 < 4; }
    /// Zustand beim Einschalten (Vorgabe unbestimmt).  Der echte Baustein kommt in IRGENDEINEM Zustand hoch;
    /// ein Teiler ohne Ruecksetzleitung bliebe unbestimmt fuer immer, deshalb setzt Platine::einschalten() L.
    void einschalten(Pegel p) { wert_[0] = wert_[1] = p; anstossen(); }
protected:
    void holeGrenzen() override;
private:
    void pruefe(int k);
    Pegel wert_[2] = {Pegel::U, Pegel::U};
    int64_t su_ = -1, h_ = -1, tw_ = -1, twr_ = -1;
    uint64_t flanke_[2] = {0, 0};
};

/** 74HCT646: /OE, DIR, SAB, SBA, CPAB, CPBA, A0..A7, B0..B7. */
class Treiber646 : public Baustein {
public:
    Treiber646(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin == 4 || pin == 5; }
protected:
    void holeGrenzen() override;
private:
    Pegel reg_[2][8];                        ///< [0] = von A, [1] = von B
    int64_t su_ = -1, h_ = -1, tw_ = -1;
    uint64_t flanke_[2] = {0, 0};
};

/**
 * Statisches RAM x 8: A0..A(n-1), /CE, /OE, /WE, DQ0..DQ7.  Geschrieben wird am Ende des Schreibimpulses
 * (/CE oder /WE steigt) mit Adresse und Daten von vorher.  Ungeschriebene Zellen sind unbestimmt.
 */
class Sram : public Baustein {
public:
    Sram(Netzwerk& n, std::string name, std::vector<int> netze, int adressbits);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin == bits_ || pin == bits_ + 2; }

    uint32_t groesse() const { return 1u << bits_; }
    bool bekannt(uint32_t adr) const { return maske_[adr] == 0xFF; }
    uint8_t lese(uint32_t adr) const { return daten_[adr]; }
    /// Inhalt von aussen setzen (Anfangszustand aus EM, Stufe N3)
    void schreibe(uint32_t adr, uint8_t d) { daten_[adr] = d; maske_[adr] = 0xFF; }
    /// Schreibzyklen mit unbestimmter Adresse (Wirkung unbekannt, Inhalt unveraendert)
    uint64_t unklareSchreibzyklen() const { return unklar_; }

protected:
    void holeGrenzen() override;
private:
    void pruefe();
    bool adresse(bool alt, uint32_t& a) const;
    int64_t as_ = -1, wp_ = -1, dw_ = -1, dh_ = -1;
    uint64_t beginn_ = 0, ende_ = 0;         ///< des Schreibimpulses
    int bits_;
    std::vector<uint8_t> daten_, maske_;
    uint64_t unklar_ = 0;
};

/** RTC 72421 (nur Registerzugriff): /CS0, CS1, /RD, /WR, A0..A3, D0..D3. */
class Rtc72421 : public Baustein {
public:
    Rtc72421(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin == 0 || pin == 3; }
    void schreibe(unsigned reg, uint8_t d) { reg_[reg & 15] = d & 15; bekannt_[reg & 15] = true; }
    uint8_t wert(unsigned reg) const { return reg_[reg & 15]; }
    unsigned schreibzyklen() const { return schreibzyklen_; }   ///< auch solche mit unbestimmter Adresse
protected:
    void holeGrenzen() override;
private:
    void pruefe();
    int64_t ds_ = -1, dh_ = -1, ar_ = -1, ww_ = -1;
    uint64_t beginn_ = 0, ende_ = 0;
    unsigned schreibzyklen_ = 0;
    uint8_t reg_[16] = {};
    bool bekannt_[16] = {};
};

/** Quarzoszillator: OUT.  Er schwingt nicht selbst; der Adapter stellt den Pegel. */
class Oszillator : public Baustein {
public:
    Oszillator(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override {}
    std::string pinName(int) const override { return "OUT"; }
    bool ohneZeiten() const override { return true; }
    void stelle(Pegel p) { setze(0, p); }
};

/**
 * Widerstand zwischen einem Ausgang und einem Netz, das zeitweise ein anderer treibt (R303, R304: B0H Bit 3, 4 -> MA20, MA21).
 * Netze: Quelle, Ziel.  Er zieht das Ziel auf den Pegel der Quelle; jeder starke Treiber setzt sich durch.  @p rc = Ticks, bis das
 * Ziel nach einem Wechsel der Quelle gueltig ist (vorher unbestimmt).  Laesst der andere Treiber los, gilt der Pegel sofort: diese
 * Zeit prueft das Modell NICHT (mutos8k em1024mmu/doc/ram4m.md).
 */
class Ziehwiderstand : public Baustein {
public:
    Ziehwiderstand(Netzwerk& n, std::string name, std::vector<int> netze, uint64_t rc);
    void auswerten() override;
    std::string pinName(int pin) const override { return pin ? "2" : "1"; }
    bool ohneZeiten() const override { return true; }
private:
    uint64_t rc_;
    Pegel letzter_ = Pegel::U;
};

/**
 * Platte am IDE-Stecker: als Registerfeld (Nachspiel gegen die Python-Simulation) oder, nach erwarte(), als
 * Schatten der GIDE des Emulators: sie antwortet nur auf den erwarteten Zyklus und schreibt jeden Strobe mit.
 * Netze: /IORD, /IOWR, /CS0, /CS1, DA0, DA1, DA2, D0..D15.
 */
class IdeAttrappe : public Baustein {
public:
    IdeAttrappe(Netzwerk& n, std::string name, std::vector<int> netze);
    void auswerten() override;
    std::string pinName(int pin) const override;
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin < 2; }
    const char* busgruppe() const override { return "ata"; }
    /// Register @p reg (0..7) der Gruppe @p cs (0 = /CS0, 1 = /CS1)
    void stelle(unsigned cs, unsigned reg, uint16_t w) { reg_[{cs, reg}] = w; unbekannt_[{cs, reg}] = 0; anstossen(); }
    uint16_t wert(unsigned cs, unsigned reg) const {
        const auto i = reg_.find({cs, reg});
        return i == reg_.end() ? 0 : i->second;
    }
    struct Zyklus {
        bool schreiben, gueltig;                   ///< gueltig: genau eine Gruppe gewaehlt, Adresse bestimmt
        unsigned cs, reg;
        uint16_t wert, unbekannt;                  ///< nur beim Schreiben
    };
    /// Naechster Zyklus: Lesen von (@p cs, @p reg) liefert @p w; jedes andere Lesen bleibt unbestimmt.
    void erwarte(unsigned cs, unsigned reg, uint16_t w) { schatten_ = true; cs_ = cs; regnr_ = reg; antwort_ = w; zyklen_.clear(); }
    const std::vector<Zyklus>& zyklen() const { return zyklen_; }   ///< Strobes seit erwarte()
protected:
    void holeGrenzen() override;
private:
    void pruefe();
    int64_t t1_ = -1, t2_ = -1, t2reg_ = -1, t3_ = -1, t4_ = -1;
    uint64_t ende_ = 0;                      ///< des letzten Schreibstrobes
    bool schatten_ = false;
    unsigned cs_ = 0, regnr_ = 0;
    uint16_t antwort_ = 0;
    std::vector<Zyklus> zyklen_;
    std::map<std::pair<unsigned, unsigned>, uint16_t> reg_, unbekannt_;   ///< Wert, unbestimmt geschriebene Bits
};

}  // namespace emnetz
