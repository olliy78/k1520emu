/**
 * @file zeit.h
 * @brief Laufzeiten des Netzmodells (doc/design/53_em1024_netzmodell.md §7.1, Stufe N6): Betriebsarten,
 *        Wege der Bausteine und die Befunde der Zeitpruefungen.
 *
 * Zeiten in Ticks zu 0,1 ns (zeitdaten.h).
 */
#pragma once

#include <cstdint>
#include <string>

#include "zeitdaten.h"

namespace emnetz {

/// Lang = alle groessten Zeiten, Kurz = alle kleinsten, Ecken = gewuerfelt eine von beiden, Zufall = dazwischen.
enum class Betriebsart { Lang, Kurz, Ecken, Zufall };

/**
 * Ein Weg eines Bausteins: Eingang -> Ausgang mit dem Namen des Werts in laufzeiten.json.  Das Abschalten
 * (hochohmig) benutzt nur Wege mit @c abschalten, jede andere Aenderung nur die uebrigen.
 */
struct Weg {
    int aus, ein;                  ///< Pins des Bausteins
    const char* name;              ///< muss dauerhaft gueltig sein (Literal)
    bool abschalten = false;
    int wennPin = -1;              ///< Weg gilt nicht, solange an diesem Pin @c nichtBei liegt
    int nichtBei = 0;              ///< 0 = L, 1 = H
    bool minNull = false;          ///< Wert ist nur eine Obergrenze (kleinste Zeit 0)
    const char* plus = nullptr;    ///< zweiter Wert, der dazukommt (Weg durch zwei Stufen desselben Bausteins)
};

enum class Pruefart {
    Setz,                          ///< Setzzeit an Takt- oder Latchflanke
    Halt,                          ///< Haltezeit
    Puls,                          ///< Impuls zu kurz (Takt, LE, /MR, /S, /R, IDE-Strobe)
    AdresseSetz,                   ///< Adresse zu spaet vor dem Strobe (tAS, tAR, t1)
    SchreibPuls,                   ///< Schreibimpuls zu kurz (tWP, ww)
    DatenSetz,                     ///< Daten zu spaet vor dem Schreibende (tDW, ds, t3)
    DatenHalt,                     ///< Daten zu kurz nach dem Schreibende (tDH, dh, t4)
    AdresseImSchreiben             ///< Adresswechsel im Schreibimpuls
};
const char* text(Pruefart a);

struct Verstoss {
    uint64_t zeit = 0;
    std::string teil, pin, netz;
    Pruefart art = Pruefart::Setz;
    uint32_t soll = 0, ist = 0;    ///< Ticks
};
/// Je Ort (Baustein, Pin, Art): der erste Fall, die Zahl aller und der knappste
struct Verstossort {
    Verstoss erster;
    uint64_t anzahl = 0;
    uint32_t kleinstes = 0;
};

/// Zwei starke Treiber mit L und H: je Netz die laengste Dauer
struct Ueberlappung {
    std::string netz, treiber;     ///< Treiber zu Beginn der laengsten
    uint64_t zeit = 0;             ///< Beginn der laengsten
    uint64_t dauer = 0;            ///< 0 nie: gleichzeitiges Uebergeben zaehlt nicht
    uint64_t anzahl = 0;
};

/// Moegliche Schaltspitze eines GAL-Ausgangs, der einen Takt-, Latch- oder Schreibeingang speist
struct Spitze {
    std::string teil, pin, netz;
    uint64_t zeit = 0;             ///< erster Fall
    uint64_t anzahl = 0;
};

}  // namespace emnetz
