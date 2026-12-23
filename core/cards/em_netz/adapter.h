/**
 * @file adapter.h
 * @brief Buszyklen als Pegelfolgen an X1 und U401 des Netzmodells (doc/design/53_em1024_netzmodell.md §4).
 *
 * Die Folgen sind dieselben wie in der Python-Platinensimulation (mutos8k tests/test_em1024mmu_schaltplan.py);
 * nach jeder Flanke wird eingeschwungen.
 */
#pragma once

#include <cstdint>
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

class Adapter {
public:
    Adapter();

    /// Neue Platine, Versorgung an, /RESET, PIO zurueckgesetzt.
    void netzEin();
    void reset();
    Abtastung u880(bool ea, bool schreiben, uint16_t adr, uint8_t data);
    void m1();
    void reti();                                   ///< ED 4D in zwei Holezyklen
    Wert quittung();                               ///< /M1 mit /IORQ: Vektor der PIO
    void iei(bool iei);
    void cpuPins(bool mo, bool busack, bool normal);
    Abtastung z8k(const Z8kBusCycle& c, bool schreiben, uint16_t wert);
    void takte(int n);                             ///< CPU-Takte aus dem Oszillator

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

    Pegel pegelVon(int netz) const { return netz < 0 ? Pegel::U : p_->netz.pegel(netz); }
    std::unique_ptr<Platine> p_;
    struct Pins {
        int d[8], a[16], wr, rd, mreq, iorq, m1, reset, iei;
        int ad[16], sn[7], st[4], as, ds, zmreq, rw, ns, bw, busack, mo, osz;
        int dnetz[8], adnetz[16], memdinetz, rdynetz, waitnetz;
    } s_{};
    bool busack_ = false, mo_ = true, normal_ = false, schwingt_ = false;
};

}  // namespace emnetz
