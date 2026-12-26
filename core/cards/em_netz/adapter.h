/**
 * @file adapter.h
 * @brief Buszyklen als Pegelfolgen an X1 und U401 des Netzmodells (doc/design/53_em1024_netzmodell.md §4).
 *
 * Die Folgen sind dieselben wie in der Python-Platinensimulation (mutos8k tests/test_em1024mmu_schaltplan.py);
 * nach jeder Flanke wird eingeschwungen.
 */
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../../primitives/z8000.h"
#include "platine.h"

namespace emnetz {

/// Ein gelesener Wert: Bits, die das Netz nicht treibt oder nicht kennt, fehlen in @p bekannt.
struct Wert {
    uint16_t daten = 0;
    uint16_t bekannt = 0;
};

/// Was waehrend eines Zyklus an den Leitungen stand.
struct Abtastung {
    Wert wert;
    Pegel memdi = Pegel::U, rdy = Pegel::U, wait = Pegel::U;
};

/// Betrieb mit Buszeiten (Stufe N6).  Ohne @c an faehrt der Adapter wie bisher Flanke fuer Flanke bis zur Ruhe.
struct Zeitoption {
    bool an = false;
    Betriebsart art = Betriebsart::Lang;
    uint64_t saat = 1;
    uint64_t neu = 0;                     ///< Schatten: alle N Zyklen neu wuerfeln (0 = nie)
    uint64_t ab = 0;                      ///< Schatten: erster Zyklus mit Zeiten
    uint64_t fensterW = 0, fensterP = 0;  ///< Schatten: alle P Zyklen W Zyklen mit Zeiten (P = 0: ab @c ab immer)
    int mhz = 4;                          ///< Takt des U8001 samt zugehoeriger Bestueckung (mutos8k laufzeiten.json "tempo"): 4, 7 (= 7,3728) oder 8
    bool taktfrei = false;                ///< ohne die Bedingung an die H-Phase des CLK, die ein Tempo stellt (u8001.twchMax)
    bool osz = false;                     ///< Oszillator laeuft auch waehrend der U880-Zyklen
    /// Bestueckung des Netzmodells ("bestueckung=em256", dazu "ram=128|512"): gilt auch ohne Zeiten
    bool em256 = false, ram512 = false, ram4m = false;
    /// ANNAHME, nicht Datenblatt: die Ausgaenge EINES Chips sind gleich schnell bis auf +-n/2 ns (nur Ecken/Zufall);
    /// -1 = aus, jeder Weg wird fuer sich gewuerfelt (strenge Datenblattgrenzen)
    int gleichlauf = -1;
    /// ANNAHME: /MREQ des U8001 faellt fruehestens so viele ns nach CLK (Nr. 18; das Datenbuch nennt nur den Hoechstwert)
    int mreq = 0;
    const Zeittabelle* tabelle = nullptr; ///< nur Tests (verfaelschte Zeiten); nullptr = erzeugte Tabelle, muss lange genug leben
    /// "lang|kurz|ecken|zufall[,saat=N][,neu=N][,ab=N][,fenster=W/P][,osz][,gleichlauf=NS][,mreq=NS][,mhz=4|7|8[,taktfrei]]"; an beliebiger Stelle
    /// "bestueckung=voll|em256" und "ram=128|512" (nur em256), auch allein (dann ohne Zeiten).
    /// false + @p fehler bei falscher Schreibweise
    static bool lies(const std::string& text, Zeitoption& o, std::string& fehler);
    std::string text() const;
    bool takt8() const;                   ///< JP401 steht bei diesem Takt auf 8 MHz
    /// Aus EM_NETZ_ZEIT (Tests); leer oder fehlend = ohne Zeiten, falsche Schreibweise beendet das Programm
    static Zeitoption ausUmgebung();
};

/// Knappste beobachtete Reserve einer Randpruefung (Name wie in mutos8k tools/em1024/laufzeit.py), Ticks; negativ = verletzt
struct Reserve {
    int64_t wert = 0;
    uint64_t zeit = 0, anzahl = 0;
};
/// Verletzte Randpruefung des Adapters
struct Randverstoss {
    uint64_t anzahl = 0, zeit = 0;
    int64_t schlimmste = 0;               ///< Ticks
    std::string erster;                   ///< Zyklus und Netz des ersten Falls
};

/// Ein auf die Zeitachse gelegter Zyklus: die Treiber sind vorgemerkt, die Abtastpunkte stehen aus.
struct Ablauf {
    struct Punkt {
        uint64_t t;
        std::function<void()> f;
    };
    std::vector<Punkt> punkte;
    uint64_t beginn = 0, ende = 0;        ///< T1 und T1 des folgenden Zyklus
    std::shared_ptr<Abtastung> ergebnis = std::make_shared<Abtastung>();
};

class Adapter {
public:
    Adapter();
    explicit Adapter(const Optionen& bestueckung);
    ~Adapter();

    /// Bestueckung der Platine; wirkt beim naechsten netzEin()
    void bestuecke(const Optionen& o) { best_ = o; }

    /// Neue Platine, Versorgung an, /RESET, PIO zurueckgesetzt.
    void netzEin();
    void reset();
    Abtastung u880(bool ea, bool schreiben, uint16_t adr, uint8_t data);
    void m1();
    void reti();                                   ///< ED 4D in zwei Holezyklen
    Wert quittung();                               ///< /M1 mit /IORQ: Vektor der PIO
    void iei(bool iei);
    void cpuPins(bool mo, bool busack, bool normal);
    /// @p naechster: nur mit Zeiten; Speicherzyklus, der ohne Pause folgt (seine SN erscheint schon in diesem T3)
    Abtastung z8k(const Z8kBusCycle& c, bool schreiben, uint16_t wert, const Z8kBusCycle* naechster = nullptr);
    void takte(int n);                             ///< CPU-Takte aus dem Oszillator

    // --- Betrieb mit Buszeiten -----------------------------------------------
    /// Schalten in Ruhe.  Ein netzEin() danach faehrt ohne Zeiten hoch und schaltet dann wieder auf Zeiten.
    void stelleZeit(const Zeitoption& o);
    bool mitZeiten() const { return z_ != nullptr; }
    void wuerfle(uint64_t saat);
    void pruefungen(bool an);
    /// Alles Ausstehende ausrechnen (Wirkungen, die nach dem Zyklusende ankommen); beendet den luekenlosen Anschluss
    void nachlauf();
    uint64_t jetzt() const { return p_->netz.zeit(); }
    /// Zyklen auf die Zeitachse legen (Beginn fruehestens @p t0) und gemeinsam fahren: so koennen sie sich ueberlappen.
    Ablauf planeU880(uint64_t t0, bool ea, bool schreiben, uint16_t adr, uint8_t data);
    Ablauf planeZ8k(uint64_t t0, const Z8kBusCycle& c, bool schreiben, uint16_t wert, const Z8kBusCycle* naechster = nullptr);
    void fahre(std::vector<Ablauf*> a);
    const std::map<std::string, Reserve>& reserven() const { return reserven_; }
    const std::map<std::string, Randverstoss>& randverstoesse() const { return rand_; }
    void loescheRandbefunde() { reserven_.clear(); rand_.clear(); }

    /// Pegel eines Pins ("X1", "C23"), ("U401", "12")
    Pegel pegel(const char* ref, const char* pin) { return p_->pegel(ref, pin); }
    int netz(const char* ref, const char* pin) const { return p_->netzVon(ref, pin); }
    Platine& platine() { return *p_; }
    bool schwingt() const { return schwingt_; }

private:
    void ruhe() { if (!p_->netz.beruhige()) schwingt_ = true; }
    void setze(int treiber, bool w) { if (treiber >= 0) p_->netz.treibe(treiber, emnetz::pegel(w)); }
    void frei(int treiber) { if (treiber >= 0) p_->netz.loslassen(treiber); }
    Wert lies(const int* netze, int n) const;
    void cpuRuhe();                                ///< Ausgaenge des U8001 zwischen den Zyklen

    struct Zeitlage;                               ///< gewaehlte CPU-Zeiten, Oszillatorraster, Vorgaenger
    uint64_t taktZ8k() const;                      ///< Taktperiode des U8001 in Ticks (nur mit Zeiten)
    void zeitAn();
    void zeitAb();
    void zeitWeg();                                ///< die Platine verfaellt: ohne Abschlusslauf
    void kalibriere();
    void planeOsz(uint64_t bis);
    Ablauf planeQuittung(uint64_t t0);
    Ablauf planeHolen(uint64_t t0, int byte);
    void um(int treiber, int w, uint64_t t);       ///< w: 0, 1, -1 = loslassen
    void pruefeStabil(const std::string& name, const int* netze, uint16_t maske, uint64_t flanke, uint64_t su, const char* was);
    void pruefeGehalten(const std::string& name, const int* netze, uint16_t maske, uint64_t flanke, const char* was);
    void pruefeAnkunft(const std::string& name, int netz, uint64_t flanke);
    void reserve(const std::string& name, int64_t wert, bool hart, const std::string& was);
    std::unique_ptr<Zeitlage> z_;
    Zeitoption opt_;
    bool pruefen_ = true;
    std::map<std::string, Reserve> reserven_;
    std::map<std::string, Randverstoss> rand_;

    Pegel pegelVon(int netz) const { return netz < 0 ? Pegel::U : p_->netz.pegel(netz); }
    Optionen best_, gebaut_;                      ///< gewuenschte bzw. in p_ gebaute Bestueckung
    std::unique_ptr<Platine> p_;
    struct Pins {
        int d[8], a[16], wr, rd, mreq, iorq, m1, reset, iei;
        int ad[16], sn[7], st[4], as, ds, zmreq, rw, ns, bw, busack, mo, osz;
        int dnetz[8], adnetz[16], memdinetz, rdynetz, waitnetz;
    } s_{};
    bool busack_ = false, mo_ = true, normal_ = false, schwingt_ = false;
};

}  // namespace emnetz
