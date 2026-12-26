/**
 * @file platine.h
 * @brief Die bestueckte Platine: Netzwerk, Bausteine nach Bezeichner und die Pins fuer den Zugriff von aussen.
 *
 * Den Inhalt legt das erzeugte em1024_netz.gen.cpp an (em1024::baue).  Stecker und CPU sind keine Bausteine:
 * ihre Pins werden hier von aussen getrieben und gelesen.
 */
#pragma once

#include <map>
#include <string>

#include "bausteine.h"
#include "gal22v10.h"
#include "kern.h"

namespace emnetz {

struct Optionen {
    bool diagnose = false;        ///< GAL mode_diag im Sockel MODE
    bool jp109Gekreuzt = false;   ///< JP109: MDI/MDO getauscht
    bool em256 = false;           ///< Bestueckung em256: ohne Mapper und GIDE, Draehte in U502/U504 (mutos8k em256.md)
    bool ram512 = false;          ///< nur mit em256: 2 x 512K x 8 statt 2 x 128K x 8 (JP301 1-2)
    bool ram4m = false;           ///< Bestueckung voll4m: RAM-Platine 2 x 2M x 8, MAPCTL-Fassung voll4m (mutos8k ram4m.md)
    bool takt8 = false;           ///< JP401 auf 8 MHz: Takt des U8001 aus der ersten Teilerstufe (Oszillator / 2 statt / 4)
    int teiler() const { return takt8 ? 2 : 4; }
};

struct Platine {
    Netzwerk netz;
    std::map<std::string, Baustein*> teile;   ///< "U101" -> Baustein
    std::map<std::string, int> pins;          ///< "X1.A26" -> Netznummer

    /// Versorgung anlegen, den Oszillator (U402) auf einen Anfangspegel und die Flipflops auf L stellen
    /// (GAL-Register beginnen ohnehin so; Latches, Register und Speicher bleiben unbestimmt).  Die Reihenfolge
    /// zaehlt: solange +5 V nicht an /S und /R liegt oder der Takt noch unbestimmt ist, waere L wieder verloren.
    void einschalten(Pegel oszillator = Pegel::H) {
        treibe("U402", "8", oszillator);
        netz.beruhige();
        for (auto& [ref, b] : teile)
            if (auto* f = dynamic_cast<Flipflop74*>(b)) f->einschalten(Pegel::L);
            else if (auto* g = dynamic_cast<Gal22V10*>(b)) g->einschalten();
        netz.beruhige();
    }

    /// Netz eines Pins; -1 = Pin gibt es nicht oder er ist offen
    int netzVon(const std::string& ref, const std::string& pin) const {
        const auto i = pins.find(ref + "." + pin);
        return i == pins.end() ? -1 : netz.netz(i->second);
    }
    Pegel pegel(const std::string& ref, const std::string& pin) const {
        const int n = netzVon(ref, pin);
        return n < 0 ? Pegel::U : netz.pegel(n);
    }
    /// Aeusserer Treiber an einem Pin (beim ersten Aufruf angelegt); -1 = Pin offen oder unbekannt
    int treiber(const std::string& ref, const std::string& pin) {
        const std::string key = ref + "." + pin;
        const auto i = aussen_.find(key);
        if (i != aussen_.end()) return i->second;
        const int n = netzVon(ref, pin);
        const int t = n < 0 ? -1 : netz.neuerTreiber(n, key);
        aussen_[key] = t;
        return t;
    }
    void treibe(const std::string& ref, const std::string& pin, Pegel p) {
        const int t = treiber(ref, pin);
        if (t >= 0) netz.treibe(t, p);
    }
    void loslassen(const std::string& ref, const std::string& pin) {
        const int t = treiber(ref, pin);
        if (t >= 0) netz.loslassen(t);
    }
    /// Baustein eines Typs; nullptr, wenn es ihn nicht gibt oder er anders ist
    template <class T>
    T* teil(const std::string& ref) const {
        const auto i = teile.find(ref);
        return i == teile.end() ? nullptr : dynamic_cast<T*>(i->second);
    }

private:
    std::map<std::string, int> aussen_;
};

}  // namespace emnetz
