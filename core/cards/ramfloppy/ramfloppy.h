/**
 * @file ramfloppy.h
 * @brief Gemeinsamer Unterbau der steckbaren RAM-Floppys mit Speicherfenster (Entwurf 55 §5.2):
 *        NANOS-RAF, OSS 062-8471; spaeter MKD256.  (Die aeltere RAF auf 88H/89H hat kein
 *        Fenster und bleibt fuer sich, core/cards/raf/.)
 *
 * Eine Karte = E/A-Tore (BusDevice) + Vorrangspeicher ueber /MEMDI (MemdiDriver) + ein linearer
 * Inhalt.  Die Basisklasse kennt Inhalt, Stand-by-Ablage, Save-State und das Stecken; die
 * Ableitung kennt nur Tore, Latches und die Adressrechnung.
 *
 * Neue Karte (K4): Ableitung + eine Zeile in ramFloppyTypen()/ramFloppyErzeugen().
 */

#pragma once
#include "core/bus/k1520_bus.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class RamFloppyKarte : public BusDevice, public MemdiDriver {
public:
    /// Katalogname der Bestueckung ("nanos2"); Kennung in Save-State und C-ABI.
    const std::string& typ() const { return typ_; }
    /** @brief Erste E/A-Adresse (fuer Anzeige). */
    virtual uint8_t basis() const = 0;

    uint32_t kapazitaet() const { return uint32_t(mem_.size()); }        ///< in Byte
    /// Linearer Inhalt ohne Nebenwirkung; ausserhalb: 0xFF bzw. ignoriert.
    uint8_t peek(uint32_t adr) const { return adr < mem_.size() ? mem_[adr] : 0xFF; }
    void    poke(uint32_t adr, uint8_t v) { if (adr < mem_.size()) mem_[adr] = v; }

    /** @brief Tore und /MEMDI anmelden; false + @p fehler, wenn ein Tor belegt ist (dann ist
     *         NICHTS angemeldet). */
    bool attachToBus(K1520Bus& bus, std::string& fehler);

    /// Netz-Ein: Inhalt 00H (reproduzierbar), Latches aus.
    virtual void powerOn();
    /// /RESET: nur die Latches, der Inhalt bleibt.
    virtual void reset() { latchesAus(); }

    /** @brief Latchstand als Text fuer den Debugger (eine Zeile je Karte). */
    virtual std::string latchText() const = 0;

    // ─── Stand-by-Ablage: Rohdatei, Groesse muss exakt passen ────────────────
    /// false = die Karte verliert den Inhalt (OSS): Laden und Speichern lehnen ab.
    virtual bool standbyFaehig() const { return true; }
    bool ladeInhalt(const std::string& pfad);
    bool speichereInhalt(const std::string& pfad) const;

    // ─── Save-State: [Version][Name][Latches][Inhalt] ────────────────────────
    /// @param mit_inhalt false = Inhaltslaenge 0 (Rueckwaerts-Historie des Debuggers).
    void saveState(std::vector<uint8_t>& out, bool mit_inhalt = true) const;
    /// Passt der Block zu dieser Karte?  Aendert nichts; false + @p fehler.
    bool pruefeState(const std::vector<uint8_t>& block, std::string& fehler) const;
    /// Uebernimmt den Block; false (nichts veraendert) wie @ref pruefeState.
    bool loadState(const std::vector<uint8_t>& block, std::string& fehler);
    /** @brief Kartenname aus einem Block ("" = beschaedigt) -- fuer Meldungen ohne Karte. */
    static std::string blockTyp(const std::vector<uint8_t>& block);

protected:
    RamFloppyKarte(std::string typ, uint32_t groesse) : typ_(std::move(typ)), mem_(groesse, 0) {}

    /// Belegte Torbereiche {erstes Tor, Anzahl}.
    virtual std::vector<std::pair<uint8_t, uint8_t>> tore() const = 0;
    virtual void latchesAus() = 0;
    virtual void latchesSichern(std::vector<uint8_t>& out) const = 0;
    virtual size_t latchLaenge() const = 0;
    virtual void latchesLaden(const uint8_t* p) = 0;

    std::vector<uint8_t> mem_;

private:
    std::string typ_;
};

/** @brief Bekannte Bestueckungen in Anzeigereihenfolge ("nanos1" …). */
const std::vector<std::string>& ramFloppyTypen();

/**
 * @brief Karte der Bestueckung @p typ.
 * @param basis erstes E/A-Tor, -1 = Vorgabe der Karte (NANOS: C0H).
 * @return nullptr + @p fehler bei unbekanntem Typ oder unmoeglicher Basis.
 */
std::unique_ptr<RamFloppyKarte> ramFloppyErzeugen(const std::string& typ, int basis, std::string& fehler);
