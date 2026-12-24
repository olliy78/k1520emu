/**
 * @file zeitdaten.h
 * @brief Laufzeitdaten des Netzmodells (Entwurf 53 §7.1, Stufe N6): nur Daten, kein Verhalten.
 *
 * Die Tabelle erzeugt mutos8k tools/em1024/cpp.py aus em1024mmu/schaltung/laufzeiten.json, der Netzliste und den
 * Leitungslaengen der Platine (em1024_zeiten.gen.{h,cpp}).  Alle Zeiten in Zehntel-Nanosekunden (@ref TICKS_JE_NS),
 * Kapazitaeten in Zehntel-Picofarad.
 */
#pragma once

#include <cstdint>

namespace emnetz {

constexpr uint32_t TICKS_JE_NS = 10;

/// Ein Wert aus laufzeiten.json.  Einzelwerte ("wert": Setz-, Haltezeit, Pulsbreite) stehen in min UND max.
struct Zeitwert {
    const char* name;            ///< wie in laufzeiten.json: "pd", "ea", "er", "co", "su", "h", "tw", ...
    uint32_t min, max;
};

struct Zeitgruppe {              ///< ein Bauteiltyp ("74HCT245") oder eine Busgruppe ("u8001", "bus880", "ata")
    const char* name;
    uint32_t lastPf;             ///< Last, fuer die die Werte gelten (bei Busgruppen 0)
    const Zeitwert* werte;
    int anzahl;
};

struct Teilzeit {                ///< Bezeichner -> Bauteiltyp
    const char* ref;
    const Zeitgruppe* gruppe;
};

/// Je Netz, Index = Netznummer aus em1024_netz.gen.h VOR Netzwerk::netz(); verbundene Netze tragen dieselben Werte.
struct Netzlast {
    uint32_t pf;                 ///< Leiterbahn und Pins OHNE den treibenden Pin
    uint32_t weg;                ///< Laufzeit entlang der ganzen Leitung (obere Grenze)
};

struct Zeittabelle {
    const Teilzeit* teile;
    int anzahlTeile;
    const Zeitgruppe* bus;
    int anzahlBus;
    const Netzlast* netze;       ///< ANZAHL_NETZE Eintraege
    int anzahlNetze;
    uint32_t nsJePf;             ///< Zuschlag oberhalb von lastPf, in Zehntel-ns je pF
};
// Zuschlag eines Ausgangs in Ticks (nur auf die groesste Zeit): max(0, pf - lastPf) * nsJePf / 10 + weg, wie laufzeit.py Board.derating()

}  // namespace emnetz
