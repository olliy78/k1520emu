/**
 * @file drucker_zeichen.h
 * @brief Wo der Zeichengenerator im ROM liegt und welche Zelle welches Zeichen ist - fuer das Textprotokoll (Entwurf 49 §16).
 *
 * Lage wie in den Orakeln der Tests (`tests/support/*_orakel.h`), aus dem ROM abgeleitet, nicht je Katalogeintrag gepflegt:
 * SD 1157 ZG1 bei 3000H (8 Byte, ab 20H), K6316 2400H + 8 * (Code & 7FH), K6311 2280H (10 KiB) bzw. 1D00H (8 KiB) + 8 * (Code - 20H),
 * K6313/K6314 ueber die Zelle von 'A' (Schritt 10 oder 12).  Zellen 20H..7EH sind ASCII; ausserhalb gilt eine Zelle nur, wenn ihr
 * Bild bekannt ist (EPSON-Ausland 00H..1FH der K6313-/K6314-Abzuege), sonst U+FFFD.  Kyrillisch und Grafikzeichen sind noch
 * nicht zugeordnet [offen].
 */
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/peripherals/druckwerk/textprotokoll.h"

namespace drucker_zeichen {

enum class Familie { Sd1157, K6316, K6311, K6313 };   ///< K6313 auch fuer K6314

struct Satz {
    std::vector<Textprotokoll::Tabelle> tabellen;
    std::map<uint16_t, std::string> zeichen;   ///< Code -> UTF-8 ausserhalb ASCII (und ersetzte ASCII-Zellen)
};

/// Tabellen und Zuordnung fuer @p rom (beim SD 1157 der eingebettete ZG1, @p rom wird nicht gebraucht).  Leer, wenn die Lage
/// nicht gefunden wird (das Protokoll bleibt dann aus, der Drucker druckt unveraendert).
Satz fuer(Familie f, const std::vector<uint8_t>& rom);

}  // namespace drucker_zeichen
