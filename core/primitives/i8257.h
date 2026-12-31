/**
 * @file i8257.h
 * @brief I8257 -- programmierbarer DMA-Controller Intel 8257 (vier Kanaele).
 *
 * Primitiv ohne Bus-Kenntnis: der Baustein fuehrt Register, Prioritaet, TC/MARK und Autoload;
 * den Datentransport selbst (Speicher <-> Peripherie) macht die Karte.  Sie meldet die
 * DMA-Anforderungen mit @ref setDrq und holt je Byte mit @ref zyklus die Adresse und die Art
 * des Zugriffs (ein Aufruf = ein DMA-Zyklus samt Zaehlerfortschritt).
 *
 * Register (A3..A0, Datenblatt 8257 / 8257-5):
 * @code
 *   0/1  Kanal 0 Adresse/Zaehler   2/3 Kanal 1   4/5 Kanal 2   6/7 Kanal 3
 *   8    schreiben: Betriebsart (Mode Set)        lesen: Status
 * @endcode
 * Adress- und Zaehlregister sind 16 Bit breit und werden in zwei Zugriffen (LSB, MSB)
 * angesprochen; das First/Last-Flipflop ist allen Kanaelen gemeinsam und wird durch RESET und
 * durch Schreiben der Betriebsart zurueckgesetzt.  Zaehlregister: Bit 13..0 = Laenge - 1,
 * Bit 15..14 = Art (00 Pruefen, 01 Schreiben: Peripherie -> Speicher, 10 Lesen: Speicher ->
 * Peripherie, 11 verboten -- hier wie Pruefen [?]).
 * Betriebsart: Bit 0..3 Kanalfreigabe, 4 rotierende Prioritaet, 5 verlaengertes Schreiben (nur
 * Zeitverhalten, ohne Wirkung), 6 TC-Stopp, 7 Autoload (Kanal 2 laedt aus Kanal 3).
 * Status: Bit 0..3 TC je Kanal (Lesen loescht), Bit 4 Update-Flag (Autoload steht an).
 *
 * Unbelegte Adressen 9..F: A0..A2 werden mit gesetztem A3 nicht ausgewertet [?].
 */
#pragma once
#include <cstdint>
#include <vector>

class I8257 {
public:
    static constexpr int kKanaele = 4;

    // Betriebsart-Bits
    static constexpr uint8_t BA_ROTIEREND = 0x10, BA_LANGSCHREIBEN = 0x20, BA_TC_STOPP = 0x40,
                             BA_AUTOLOAD = 0x80;
    // Status
    static constexpr uint8_t ST_UPDATE = 0x10;

    enum class Art : uint8_t { Pruefen = 0, Schreiben = 1, Lesen = 2 };

    /// Ein DMA-Zyklus.
    struct Zyklus {
        int      kanal = 0;
        Art      art = Art::Pruefen;   ///< Schreiben = Peripherie -> Speicher
        uint16_t adresse = 0;
        bool     tc = false;           ///< Terminal Count in diesem Zyklus (Blockende)
        bool     mark = false;         ///< MARK: die unteren 7 Zaehlerbits sind 0
    };

    void reset();                       ///< RESET-Pin: Betriebsart, Status, Flipflop
    void write(uint8_t reg, uint8_t d);
    uint8_t read(uint8_t reg);          ///< Status lesen loescht die TC-Bits

    void setDrq(int kanal, bool pegel);
    /// Kanal, der den naechsten Zyklus bekaeme (Anforderung + Freigabe), -1 = keiner (HRQ = 0).
    int  anstehend() const;
    /// Fuehrt den naechsten Zyklus aus; false = keine freigegebene Anforderung.
    bool zyklus(Zyklus& z);

    // Beobachtung (Tests/Debugger)
    uint16_t adresse(int k) const { return adr_[k & 3]; }
    uint16_t zaehler(int k) const { return anz_[k & 3]; }   ///< Rohregister samt Art-Bits
    uint8_t  betriebsart() const { return art_; }
    uint8_t  status() const { return static_cast<uint8_t>(tc_ | (update_ ? ST_UPDATE : 0)); }
    bool     flipflopOben() const { return oben_; }
    bool     drq(int k) const { return (drq_ >> (k & 3)) & 1; }

    void serialize(std::vector<uint8_t>& out) const;
    bool deserialize(const uint8_t*& p, const uint8_t* end);

private:
    uint16_t adr_[kKanaele] = {0, 0, 0, 0};
    uint16_t anz_[kKanaele] = {0, 0, 0, 0};
    uint8_t  art_ = 0, tc_ = 0, drq_ = 0;
    bool     oben_ = false;       ///< First/Last-Flipflop: naechster Zugriff = MSB
    bool     update_ = false;     ///< Autoload: Kanal 2 wird beim naechsten Zyklus neu geladen
    uint8_t  vorrang_ = 0;        ///< Kanal mit hoechster Prioritaet (rotierend)
};
