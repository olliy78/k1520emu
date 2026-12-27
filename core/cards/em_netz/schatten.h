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

/// Ein Ort mit verletzter Zeit (Baustein/Pin/Art bzw. Randpruefung des Adapters)
struct Zeitverstoss {
    uint64_t anzahl = 0, zyklus = 0;     ///< Zyklus, in dessen Fenster der erste Fall liegt
    int64_t schlimmste = 0;              ///< Reserve in Ticks (negativ)
    std::string erster;
};

struct Befunde {
    // --- nur mit Zeiten, ueber alle Fenster gesammelt ---
    std::string zeit;                    ///< Zeitoption als Text, leer = ohne Zeiten
    uint64_t zeitzyklen = 0;
    std::map<std::string, Zeitverstoss> verstoesse;    ///< zaehlen fuer gut()
    std::map<std::string, uint64_t> erwartet;          ///< erwartete Verletzungen (Liste mit Grund in adapter_zeit.cpp)
    std::map<std::string, Ueberlappung> ueberlappungen;///< Netz -> laengste; Hinweis, einzeln zu beurteilen
    std::map<std::string, uint64_t> spitzen;           ///< "Teil Pin Netz" -> Zahl; Hinweis
    std::map<std::string, Reserve> reserven;           ///< Randpruefung -> knappste Reserve

    uint64_t zyklen = 0, abweichungen = 0, konflikte = 0;
    bool schwingt = false;
    std::vector<std::string> meldungen;            ///< die ersten Abweichungen, je mit den Zyklen davor
    std::map<std::string, uint64_t> unbestimmt;    ///< Ort -> Zahl gelesener Bits, die EM als 0 kennt, das Netz nicht
    std::map<std::string, std::string> erstesUnbestimmt;   ///< Ort -> erstes Beispiel
    std::string abgebrochen;                       ///< Grund, falls der Vergleich frueher endete
    uint64_t fenster = 0;                          ///< Lesezyklen im Tabellenfenster an einer Karte ohne Mapper
    uint64_t gide = 0, ide = 0;                    ///< Torzugriffe auf GIDE/Uhr, davon Zyklen am IDE-Stecker
    uint64_t danach = 0;                           ///< Speicher-/EA-Zyklen nach dem Abbruch
    bool gut() const { return !abweichungen && !konflikte && !schwingt && verstoesse.empty(); }
    std::string bericht() const;
};

class Schatten : public EmSpiegel, public k1520::GideSpiegel {
public:
    /// Haengt sich an die Karte.  Nur EM256/EM1024 an A8H; der Vergleich beginnt mit dem naechsten powerOn().
    explicit Schatten(EM& em, const Zeitoption& zeit = {});
    static bool passt(const EM& em);
    /// Wie oben; die Bestueckung em256 verhaelt sich nur wie die Karte EM256
    static bool passt(const EM& em, const Zeitoption& zeit) {
        return passt(em) && (!zeit.em256 || em.config().variante == EM::Variante::EM256);
    }

    const Befunde& befunde() const { return b_; }
    /// Hauptspeicher, Attributspeicher und Tabellen vollstaendig vergleichen.
    void pruefeSpeicher();
    /// Vor powerOn()
    void zeitoption(const Zeitoption& z) { zeit_ = z; bestuecke(); }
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
    /// Pegel, die EM nach einem Zyklus zeigt (mit Zeiten wird ein Speicherzyklus des U8001 erst spaeter gefahren)
    struct Soll {
        bool iei = false, reset16 = false;
        bool low[9] = {};
    };
    struct Offen {
        Z8kBusCycle c{};
        bool schreiben = false, fenster = false;
        uint16_t wert = 0;
        Soll soll;
    };
    bool zeitFaellig() const;
    void bestuecke() {                             ///< Bestueckung aus der Zeitoption an den Adapter (wirkt bei netzEin)
        if (em_.size() > 0x100000u) zeit_.ram4m = true;   // die Karte mit 4 MB gibt es nur als voll4m
        Optionen o;
        o.em256 = zeit_.em256;
        o.ram512 = zeit_.ram512;
        o.ram4m = zeit_.ram4m;
        o.takt8 = zeit_.takt8();
        a_.bestuecke(o);
    }
    void schalte();                                ///< vor jedem Zyklus: Fenster, neu wuerfeln
    void flush();                                  ///< zurueckgehaltenen U8001-Zyklus fahren
    void sammle();                                 ///< Befunde der Zeitpruefungen aus Kern und Adapter holen
    Soll soll() const;
    void fahreZ8k(const Offen& o, const Z8kBusCycle* naechster);
    void abweichung(const std::string& was);
    void vergleiche(const char* ort, uint16_t em, const Wert& netz, uint16_t maske);
    void pegelVergleich() { pegelVergleich(soll()); }
    void pegelVergleich(const Soll& s);
    void angleichen(bool reset16);
    void nach(const char* art, uint32_t adr, uint16_t wert, uint8_t st = 0);

    EM& em_;
    Adapter a_;
    Befunde b_;
    Zeitoption zeit_;
    Offen offen_;
    bool haelt_ = false;                           ///< offen_ steht aus
    uint64_t seitWurf_ = 0, wuerfe_ = 0;
    bool mo_ = false, busack_ = false;             ///< zuletzt an cpuPins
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
