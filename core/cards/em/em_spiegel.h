/**
 * @file em_spiegel.h
 * @brief Zweitempfaenger der Buszyklen der EM-Karte: Anschluss des Netzmodells als Schatten (Entwurf 53 §4).
 *
 * EM bleibt fuehrend.  Jeder Aufruf kommt, NACHDEM EM den Zyklus selbst ausgefuehrt hat (die Pegel des
 * U8001 in cpuPins() ausgenommen: die aendern sich mitten in einer Operation und werden nicht verglichen).
 * Ohne Spiegel kostet jede Stelle nur einen Zeigervergleich.
 */
#pragma once
#include <cstdint>

#include "core/primitives/z8000.h"

class EmSpiegel {
public:
    virtual ~EmSpiegel() = default;
    virtual void netzEin() = 0;                   ///< nach EM::powerOn
    virtual void reset() = 0;                     ///< System-/RESET
    /// Speicherzyklus des U880.  @p em_treibt false: fremder Speicher (als Lesezyklus zu pruefen).
    virtual void speicher(uint16_t adr, bool schreiben, uint8_t data, bool em_treibt) = 0;
    virtual void ea(uint16_t adr, bool schreiben, uint8_t data) = 0;   ///< E/A-Zyklus auf ein Tor der Karte
    virtual void m1() = 0;                        ///< Holezyklus des U880 (Takt von A29)
    virtual void reti() = 0;                      ///< RETI, das die PIO der Karte angeht
    virtual void quittung(uint8_t vektor) = 0;    ///< Interruptquittung der PIO
    virtual void iei(bool iei) = 0;
    virtual void z8k(const Z8kBusCycle& c, bool schreiben, uint16_t wert) = 0;
    virtual void cpuPins(bool mo, bool busack, bool normal) = 0;
    virtual void poke(uint32_t zelle, uint8_t v) = 0;   ///< Testhaken: Speicher am Bus vorbei geschrieben
    virtual void abbruch(const char* grund) = 0;  ///< Zustand auf einem Weg geaendert, den die Platine nicht hat
    virtual void abweg(const char* grund) = 0;    ///< dieser Zyklus ist auf der Platine nicht darstellbar
    virtual void ende() = 0;                      ///< die Karte wird abgebaut
};
