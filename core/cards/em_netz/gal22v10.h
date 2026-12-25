/**
 * @file gal22v10.h
 * @brief GAL22V10 aus den Sicherungen: Summen aus Produkttermen, Ausgangsfreigabe, Register.
 *
 * Die Tabellen erzeugt mutos8k tools/em1024/cpp.py aus den zurueckgelesenen .jed-Sicherungen.  Ein Term ist wahr,
 * wenn alle Bits aus @c ein1 H und alle aus @c ein0 L sind (Bit n = Pin n, 1..23); @c reg1 / @c reg0 dasselbe
 * fuer den Zustand der Flipflops (registrierte Ausgaenge koppeln aus dem Flipflop zurueck, nicht vom Pin).
 * Dreiwertig: falsch geht vor unbestimmt.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "kern.h"

namespace emnetz {

struct GalTerm {
    uint32_t ein1, ein0, reg1, reg0;
};

struct GalAusgang {
    int pin;                 ///< 14..23
    bool registriert;
    bool aktivHoch;          ///< Sicherung S0
    GalTerm oe;
    const GalTerm* terme;    ///< Summenterme (bei Registern: D-Eingang)
    int anzahl;
};

struct GalProgramm {
    const char* name;
    const GalAusgang* aus;
    int anzahl;
    bool mitReset;           ///< asynchroner Reset (AR)
    GalTerm reset;
};

/** Netze: Pins 1..11 und 13..23 in dieser Reihenfolge (22 Stueck). */
class Gal22V10 : public Baustein {
public:
    Gal22V10(Netzwerk& n, std::string name, std::vector<int> netze, const GalProgramm& prog);
    void auswerten() override;
    /// Power-up reset des ATF22V10C: alle Register L.  Noetig nach dem ersten Einschwingen, weil ein Takt, der
    /// dabei von unbestimmt auf H geht, sonst als moegliche Flanke zaehlt.
    void einschalten() { regH_ = 0; regL_ = 0x00FFFFFEu; anstossen(); }
    /// Nur Tests: dieser Baustein sieht an seinem Eingang @p pin fest den Pegel @p p (das Netz bleibt unveraendert)
    void halte(int pin, Pegel p) { fest_ |= 1u << pin; festH_ |= p == Pegel::H ? 1u << pin : 0; festL_ |= p == Pegel::L ? 1u << pin : 0; anstossen(); }
    /// Ende von halte(): der Pin folgt wieder seinem Netz
    void loese(int pin) { fest_ &= ~(1u << pin); festH_ &= ~(1u << pin); festL_ &= ~(1u << pin); anstossen(); }
    /// Flipflop eines registrierten Ausgangs (Pin 14..23)
    Pegel zustand(int pin) const;

    std::string pinName(int pin) const override { return std::to_string(chip(pin)); }
    void wege(std::vector<Weg>& w) const override;
    bool istTaktEingang(int pin) const override { return pin == 0 && registriert_; }

protected:
    void holeGrenzen() override;

private:
    static int index(int pin) { return pin < 12 ? pin - 1 : pin - 2; }
    static int chip(int i) { return i < 11 ? i + 1 : i + 2; }
    void pruefeRegister();
    void sucheSpitzen(uint32_t h, uint32_t l, uint32_t hAlt, uint32_t lAlt, uint32_t rhAlt, uint32_t rlAlt);
    bool registriert_ = false;
    uint32_t daten_ = 0;                     ///< Pins in den D-Termen der Register
    uint32_t speist_ = 0;                    ///< Ausgaenge (Pinbits), die Takt-, Latch- oder Schreibeingaenge speisen
    int64_t su_ = -1, h_ = -1, tw_ = -1;
    uint64_t flanke_ = 0;
    const GalProgramm& prog_;
    uint32_t fest_ = 0, festH_ = 0, festL_ = 0;   ///< siehe halte()
    uint32_t regH_ = 0, regL_;               ///< Zustand der Flipflops (Einschalten: alle L)
};

}  // namespace emnetz
