/**
 * @file nachspiel.h
 * @brief Gleichheitsnachweis (Entwurf 53 N2): eine aufgezeichnete Reizfolge der Python-Platinensimulation
 *        (mutos8k tools/em1024/gleich.py) auf dem Netzmodell abspielen und nach jedem Einschwingen vergleichen.
 *
 * Zeilen:  "NETZE name ..." (Netze der Aufzeichnung) · "B diagnose jp109 [em256 ram512]" (neue Platine) ·
 *          "D ref pin 0|1|z" · "I cs reg wort" (IDE-Register) ·
 *          "S idx ..." (einschwingen; genannt sind die Netze, die sich in der Aufzeichnung seit dem letzten S
 *          umgedreht haben; Anfang: alle 1, GND 0).
 * Verglichen wird jedes Netz, das im Netzmodell einen bestimmten Pegel hat.
 */
#pragma once

#include <cstdint>
#include <istream>
#include <set>
#include <string>
#include <vector>

namespace emnetz {

struct Nachspiel {
    uint64_t platinen = 0, schritte = 0;
    uint64_t verglichen = 0, unbestimmt = 0;      ///< Netz-Vergleiche / uebersprungene (Netzmodell unbestimmt)
    uint64_t abweichungen = 0, konflikte = 0, schwingt = 0;
    std::vector<std::string> meldungen;           ///< die ersten Befunde
    std::set<std::string> abweichendeNetze;
    std::set<std::string> nieBestimmt;            ///< Netze, die in keinem Schritt verglichen wurden
    std::string fehler;                           ///< Datei unbrauchbar

    bool gleich() const { return fehler.empty() && schritte && !abweichungen && !konflikte && !schwingt; }
    /// eine Zeile Zahlen, dann die Meldungen
    std::string bericht() const;
};

Nachspiel nachspielen(std::istream& ein, unsigned meldungenHoechstens = 20);

}  // namespace emnetz
