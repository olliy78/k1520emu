/**
 * @file drucker_rom.h
 * @brief Test-Hilfe: ROM-Saetze der Drucker aus dem Katalog `data/drucker_roms.yaml` (WP9, Entwurf 49 §12).
 *
 * Die Karten haben kein eingebettetes Abbild mehr; Tests, die eine Karte (nicht die PrinterMachine) direkt bauen,
 * holen sich hier die Bytes.  Ein fehlender/fehlerhafter Katalog wirft mit der Meldung des Lesers.
 */
#pragma once
#include <stdexcept>
#include <string>
#include <vector>

#include "core/machines/printer/drucker_rom_katalog.h"

namespace k1520test {

/// Bytes des Katalogeintrags `schluessel` fuer (Grundgeraet, Interface); ohne Schluessel die Vorgabe der Kombination.
inline std::vector<uint8_t> druckerRom(const std::string& geraet, const std::string& schluessel = "", const std::string& interface = "v24")
{
    const auto kat = DruckerRomKatalog::gemeinsam();
    if (!kat->ok()) throw std::runtime_error(kat->fehler());
    const DruckerRomEintrag* e = schluessel.empty() ? kat->vorgabe(geraet, interface) : kat->finde(geraet, interface, schluessel);
    if (!e || !e->daten) throw std::runtime_error("Drucker-ROM-Katalog: kein Eintrag " + geraet + "/" + interface + "/" + schluessel);
    return *e->daten;
}

}  // namespace k1520test
