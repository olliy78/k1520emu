/**
 * @file drucker_rom_katalog.h
 * @brief Katalog der EPROM-Saetze der Nadeldrucker - eine YAML-Datei mit Intel-HEX-Daten (WP9, Entwurf 49 §12; seit WP12 nach Grundgeraet + Interface-Kassette + Speicherkassette, §14).
 *
 * `data/drucker_roms.yaml` traegt Metadaten UND ROM-Bytes (`daten: |`, Intel-HEX, 16 Byte je Zeile, Adresse ab
 * 0000H).  Mehrfacheintraege (IFSS-Varianten) verweisen mit `daten_von: <schluessel>` auf dieselben Daten.
 * Keine MD5: die Pruefsumme jeder HEX-Zeile und das Feld `groesse` sind die Integritaetspruefung.  Ein Fehler in
 * der Datei meldet Zeile und Eintrag; es gibt keinen Rueckfall auf eingebettete Abbilder.
 *
 * Suchpfad (der erste vorhandene gewinnt): `K1520_PRINTER_ROMS` (Datei oder Verzeichnis, ausschliesslich, wenn
 * gesetzt) -> `<Modul>/../share/k1520emu/drucker_roms.yaml` -> `K1520_PRINTER_ROMS_DEFAULT` (CMake, Quellbaum;
 * in Release-Bauten leer) -> `data/drucker_roms.yaml` relativ zum Arbeitsverzeichnis.
 *
 * Schichtung: Maschinenebene (Karten kennen den Katalog nicht, sie bekommen die Bytes in ihrer Config).
 * @see core/util/yaml_lite.h, core/peripherals/floppy_drive/format_catalog.h (Muster)
 */
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace yaml { class Node; }

/// Aufbau der Speicherkassette (EPROM-Satz + Zusatz-RAM); leere Felder = nicht belegt (Entwurf 49 §14).
struct DruckerSpeicherkassette {
    std::string bezeichnung;  ///< z. B. "10 KiB (5 x 2 KiB EPROM)"
    std::string platine;      ///< z. B. "05-260-6111-0 / BIMAR 6312" oder "SDM 80-5"
    std::string ram;          ///< Zusatz-RAM der Kassette
};

struct DruckerRomEintrag {
    std::string schluessel;
    std::string grundgeraet;  ///< sd1157 | k6316 | k6313 | k6314 | k6311
    std::vector<std::string> interfaces;   ///< Interface-Kassetten, an denen der Abzug laeuft: "v24" | "ifss"
    std::string titel, pgm;
    DruckerSpeicherkassette speicherkassette;
    std::string zeichensatz;
    std::string guete;        ///< ok | unvollstaendig | defekt | unbekannt
    std::string hinweis;
    std::string herkunft;     ///< Beleg (Abzug unter doc/EPROMS), nur Anzeige/Wachter
    std::vector<std::string> vorgabe;   ///< Interfaces, fuer die dieser Eintrag die Vorgabe des Grundgeraets ist (Teilmenge von `interfaces`)
    int zeile = 0;            ///< Zeile des Eintrags in der Datei
    std::shared_ptr<const std::vector<uint8_t>> daten;   ///< geteilt bei `daten_von`
};

class DruckerRomKatalog {
public:
    /// Alle Grundgeraete in fester Reihenfolge (sd1157, k6316, k6313, k6314, k6311).
    static const std::vector<std::string>& geraete();
    /// Alle Interface-Kassetten ("v24", "ifss").
    static const std::vector<std::string>& interfaces();
    /// Erlaubte Laengen der Daten je Grundgeraet (Fassungen); leer bei unbekanntem Geraet.
    static std::vector<size_t> erlaubteGroessen(const std::string& geraet);

    /// Kandidaten der Suche in Rangfolge (nur Pfade, nicht auf Existenz geprueft).
    static std::vector<std::string> searchPaths();
    /// Gemeinsamer Katalog des Prozesses: laedt beim ersten Aufruf und wieder, wenn sich Pfad/Aenderungszeit/Groesse
    /// der Datei geaendert haben (Tests setzen die Umgebung um).  Bei Fehler: `ok() == false`, `fehler()` gefuellt.
    static std::shared_ptr<const DruckerRomKatalog> gemeinsam();
    /// Datei laden (Pfad ohne Suche); Fehler siehe `fehler()`.
    static DruckerRomKatalog laden(const std::string& pfad);
    /// Aus Text laden (Tests); `name` erscheint in Fehlermeldungen.
    static DruckerRomKatalog ausText(const std::string& text, const std::string& name);

    bool ok() const { return fehler_.empty(); }
    /// Mehrzeilige Fehlerbeschreibung (leer bei ok); mit Zeile und Eintrag, ggf. Abhilfe-Hinweis.
    const std::string& fehler() const { return fehler_; }
    const std::string& pfad() const { return pfad_; }
    const std::vector<DruckerRomEintrag>& eintraege() const { return eintraege_; }

    /// Eintrag zu (Grundgeraet, Interface) per Schluessel; nullptr, wenn es ihn dort nicht gibt (anderes Geraet oder
    /// Interface, an dem der Abzug nicht laeuft).
    const DruckerRomEintrag* finde(const std::string& geraet, const std::string& interface, const std::string& schluessel) const;
    /// Vorgabe einer Kombination (genau eine, vom Leser erzwungen); nullptr nur ohne Katalog.
    const DruckerRomEintrag* vorgabe(const std::string& geraet, const std::string& interface) const;
    /// Die Eintraege einer Kombination in Dateireihenfolge (die Speicherkassetten, die zu Geraet UND Interface passen).
    std::vector<const DruckerRomEintrag*> fuerKombination(const std::string& geraet, const std::string& interface) const;

private:
    static DruckerRomKatalog ausKnoten(const yaml::Node& wurzel, const std::string& name);

    std::vector<DruckerRomEintrag> eintraege_;
    std::vector<long> groessen_;   ///< Feld `groesse` je Eintrag (nur Leser)
    std::string fehler_;
    std::string pfad_;
};
