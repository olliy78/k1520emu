/**
 * @file schatten.h
 * @brief Das Netzmodell laeuft neben der Karte EM mit und wird nach jedem Zyklus verglichen (Entwurf 53 §5).
 *
 * Abweichungen sind nur Bits bzw. Pegel, die das Netzmodell BESTIMMT anders sieht.  Was es nicht treibt,
 * wird nach Ort gezaehlt (@ref Befunde::unbestimmt) und muss beurteilt werden.
 */
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../em/em.h"
#include "../gide/gide_spiegel.h"
#include "adapter.h"

namespace emnetz {

struct Befunde {
    uint64_t zyklen = 0, abweichungen = 0, konflikte = 0;
    bool schwingt = false;
    std::vector<std::string> meldungen;            ///< die ersten Abweichungen, je mit den Zyklen davor
    std::map<std::string, uint64_t> unbestimmt;    ///< Ort -> Zahl gelesener Bits, die EM als 0 kennt, das Netz nicht
    std::map<std::string, std::string> erstesUnbestimmt;   ///< Ort -> erstes Beispiel
    std::string abgebrochen;                       ///< Grund, falls der Vergleich frueher endete
    uint64_t fenster = 0;                          ///< Lesezyklen im Tabellenfenster an einer Karte ohne Mapper
    uint64_t gide = 0, ide = 0;                    ///< Torzugriffe auf GIDE/Uhr, davon Zyklen am IDE-Stecker
    uint64_t danach = 0;                           ///< Speicher-/EA-Zyklen nach dem Abbruch
    bool gut() const { return !abweichungen && !konflikte && !schwingt; }
    std::string bericht() const;
};

class Schatten : public EmSpiegel, public k1520::GideSpiegel {
public:
    /// Haengt sich an die Karte.  Nur EM256/EM1024 an A8H; der Vergleich beginnt mit dem naechsten powerOn().
    explicit Schatten(EM& em);
    static bool passt(const EM& em);

    const Befunde& befunde() const { return b_; }
    /// Hauptspeicher, Attributspeicher und Tabellen vollstaendig vergleichen.
    void pruefeSpeicher();
    Adapter& adapter() { return a_; }
    bool laeuft() const { return laeuft_; }

    void netzEin() override;
    void reset() override;
    void speicher(uint16_t adr, bool schreiben, uint8_t data, bool em_treibt) override;
    void ea(uint16_t adr, bool schreiben, uint8_t data) override;
    void m1() override;
    void reti() override;
    void quittung(uint8_t vektor) override;
    void iei(bool iei) override;
    void z8k(const Z8kBusCycle& c, bool schreiben, uint16_t wert) override;
    void cpuPins(bool mo, bool busack, bool normal) override;
    void poke(uint32_t zelle, uint8_t v) override;
    void abbruch(const char* grund) override;
    void abweg(const char* grund) override;
    void ende() override;
    /// GIDE und Uhr der Platine (Basis D0H, Uhr bestueckt): als Spiegel an die Karte GIDE haengen
    void gide(uint16_t adr, bool schreiben, uint8_t data, const k1520::GideZugriff& z, bool lh) override;

    std::function<void(const Befunde&)> beimEnde;  ///< nach dem Speichervergleich in ende()

private:
    struct Zyklus {
        const char* art;
        uint32_t adr;
        uint16_t wert;
        uint8_t st;
    };
    /// Eine Speicherart des Netzmodells: welche Zelle liegt wo in welchem Baustein.
    struct Ram {
        Sram* s = nullptr;
        std::vector<int> adrbit;                   ///< je Adresspin die Nummer im Netznamen
        uint32_t fest = 0;                         ///< Adresspins, die fest an +5 V liegen
        int datbit[8] = {};                        ///< je DQ-Pin die Bitnummer im Wort, -1 = offen
        uint32_t adresse(uint32_t logisch) const;
    };
    Ram ram(const char* ref, const char* const* vorsilben) const;
    void fuelle();
    /// Jede Zelle der beiden Tabellen-SRAMs: (Baustein, Adresse am Chip, Sollwert an den DQ-Pins)
    template <class F> void tabellen(F f);
    void abweichung(const std::string& was);
    void vergleiche(const char* ort, uint16_t em, const Wert& netz, uint16_t maske);
    void pegelVergleich();
    void angleichen();
    void nach(const char* art, uint32_t adr, uint16_t wert, uint8_t st = 0);

    EM& em_;
    Adapter a_;
    Befunde b_;
    bool laeuft_ = false;
    bool reset16_ = true;
    std::array<Zyklus, 64> spur_{};
    uint64_t spurn_ = 0;
    std::vector<int> pegelnetz_;                   ///< Netznummern der verglichenen Pegel
    int konflikte_ = 0;
    int lhnetz_ = -1;
    bool lhNachReset_ = false;                     ///< /RESET: die GIDE loescht LH, das GAL nicht
};

}  // namespace emnetz
