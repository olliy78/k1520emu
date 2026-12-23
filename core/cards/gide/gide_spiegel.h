/**
 * @file gide_spiegel.h
 * @brief Zweitempfaenger der E/A-Zyklen der GIDE: Anschluss des EM1024-Netzmodells als Schatten (Entwurf 53, N5).
 *
 * Die GIDE bleibt fuehrend.  Der Aufruf kommt, NACHDEM sie den Zyklus ausgefuehrt hat.
 */
#pragma once
#include <cstdint>

namespace k1520 {

/// Was ein Torzugriff am 40poligen IDE-Stecker ausloest (hoechstens ein Zyklus).
struct GideZugriff {
    enum class Art : uint8_t { Keiner, Lesen, Schreiben } art = Art::Keiner;
    bool cs1 = false;
    uint8_t reg = 0;          ///< DA2..DA0
    uint16_t wert = 0;        ///< 16 Bit nur am Datenregister, sonst D0..D7
};

class GideSpiegel {
public:
    virtual ~GideSpiegel() = default;
    /// @p adr volle E/A-Adresse (A8..A11 = Registernummer der Uhr), @p lh Wechsel-Flipflop nach dem Zugriff
    virtual void gide(uint16_t adr, bool schreiben, uint8_t data, const GideZugriff& z, bool lh) = 0;
};

}  // namespace k1520
