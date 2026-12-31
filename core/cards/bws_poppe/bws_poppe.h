/**
 * @file bws_poppe.h
 * @brief Farb-BWS (Kombi-BWS 80x24 / 64x32) von Heiko Poppe (Entwurf 55 K7, Version 1a).
 *
 * Massgeblich: CPLD-Quelle `BWS_64_80_COLOR.vhd`, Schaltplan 1a und Kurzbeschreibung.
 *
 *  - 2 KB Zeichen-RAM und 2 KB Farb-RAM uebereinander auf F800H-FFFFH (JP1 offen); welcher fuer
 *    die CPU sichtbar ist, waehlt Registerbit 0.
 *  - Register 4 Bit: `OUT F1H` schreibt Bit 1..3, `OUT F2H` Bit 0, `IN F2H` liest alle vier (nur
 *    D0..D3 getrieben; D4..D7 offen = 1 [?]).  F1H ist nicht lesbar.
 *    Bit 0 = Farb-RAM, Bit 1 = 80x24, Bit 2 = Zwischenzeilen mit Pseudografik, Bit 3 = Satz 2 (64x32).
 *  - /RESET: 0010 (80x24) bzw. 0000 (64x32), je nach JP4.  Die RAMs bleiben.
 *  - /MEMDI (JP6 2-3 = Ausgang): `MEMDI_OUT <= not (Adresse und /MREQ und MEMDI_IN)` -- ohne
 *    /RD und /WR.  Die Karte zieht /MEMDI also beim Lesen UND beim Schreiben; der Hauptspeicher
 *    schreibt nicht mit.  MEMDI_IN liegt dabei ueber R1 an H: am Geraet hoert sie nicht auf
 *    fremdes /MEMDI.
 *  - Modellentscheidung (Abweichung vom Geraet, [?]): zieht ein anderer Vorrangspeicher (EM,
 *    RAM-Floppy) /MEMDI, verliert die Karte -- sonst beschriebe z. B. die MKD256 beim Fuellen
 *    ihrer Seiten das Bild (am Geraet ein Buskonflikt).  Deshalb ist sie der nachrangige
 *    Vorrangspeicher (@ref K1520Bus::addMemdiDriver).
 *
 * Jumper fest: JP1 F800H, JP2 F, JP3 lesen+schreiben (am A5120 noetig), JP5 normal, JP6 Ausgang,
 * JP7 Farbe.  Waehlbar: JP4 (@ref Config::start64).
 *
 * Bild: ein Byte je Bildpunkt = Farbindex 0..15 (Bit 0 Rot, 1 Gruen, 2 Blau, 3 intensiv;
 * Zeichenfarbe = untere, Hintergrund = obere Haelfte des Farbbytes), 640x240 bzw. 384x256.
 * Die Raender (DTVDU, schwarz) gehoeren nicht dazu.
 */
#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "core/bus/k1520_bus.h"

class BwsPoppe : public BusDevice, public MemdiDriver {
public:
    struct Config {
        bool start64 = false;   ///< JP4 geschlossen: nach /RESET 64x32 (sonst 80x24)
    };

    static constexpr uint16_t kBasis = 0xF800;   ///< JP1 offen
    static constexpr int      kRamBytes = 2048;
    static constexpr uint8_t  kPortSteuer = 0xF1;
    static constexpr uint8_t  kPortFarbe  = 0xF2;
    /// Groesstes Bild (80x24: 640x240, 64x32: 384x256).
    static constexpr int kFbMax = 640 * 256;

    static constexpr uint8_t kFarbRam = 0x01, kModus80 = 0x02, kPseudo = 0x04, kSatz2 = 0x08;

    explicit BwsPoppe(const Config& cfg);

    /** @brief F1H/F2H und den Vorrangspeicher anmelden (wirft bei belegtem Tor). */
    void attachToBus(K1520Bus& bus);

    // ─── Bus ─────────────────────────────────────────────────────────────────
    bool    drivesMemdi(uint16_t addr, Zyklus) override { return addr >= kBasis; }
    uint8_t memRead(uint16_t addr) override;
    void    memWrite(uint16_t addr, uint8_t d) override;
    uint8_t ioRead(uint8_t port) override;
    void    ioWrite(uint8_t port, uint8_t d) override;
    const char* deviceName() const override { return "Farb-BWS"; }

    /// Netz-Ein: Zeichen-RAM FFH (wie das DRAM darunter; das Lade-ROM holt seine erste
    /// Ruecksprungadresse aus FFFFH), Farb-RAM 07H (weiss auf schwarz; am Geraet zufaellig [?]).
    void powerOn();
    /// /RESET: nur das Register.
    void reset();

    // ─── Bild und Text ───────────────────────────────────────────────────────
    uint8_t reg() const { return reg_; }
    bool format80() const { return (reg_ & kModus80) != 0; }
    int  cols() const { return format80() ? 80 : 64; }
    int  rows() const { return format80() ? 24 : 32; }
    int  fbWidth()  const { return format80() ? 640 : 384; }
    int  fbHeight() const { return format80() ? 240 : 256; }
    const uint8_t* framebuffer() const { return fb_.data(); }
    bool fbDirty() const { return dirty_; }
    void fbClearDirty() { dirty_ = false; }

    /// Zeichen- bzw. Farbbyte einer Zelle im aktuellen Format (unabhaengig von der Bank);
    /// 0 ausserhalb.
    uint8_t zeichen(int col, int row) const;
    uint8_t farbe(int col, int row) const;

    /// Die 16 Farben als 0x00RRGGBB (aus dem Widerstandsnetz des Schaltplans).
    static const std::array<uint32_t, 16>& palette();

    // ─── Zwischenstand: Register, Zeichen-RAM, Farb-RAM ─────────────────────
    static constexpr size_t kZustandBytes = 1 + 2 * kRamBytes;
    void serialize(std::vector<uint8_t>& out) const;
    bool deserialize(const std::vector<uint8_t>& block);

private:
    void setze(uint8_t wert);
    void zeichne(int col, int row);
    void zeichneAlles();

    Config cfg_;
    uint8_t reg_ = 0;
    std::array<uint8_t, kRamBytes> zeichen_{};
    std::array<uint8_t, kRamBytes> farb_{};
    std::array<uint8_t, kFbMax>    fb_{};
    bool dirty_ = true;
};
