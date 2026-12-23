/**
 * @file textprotokoll.h
 * @brief Was der Drucker als TEXT gedruckt hat - abgegriffen am Zeichengenerator, nicht aus dem Punktraster (Entwurf 49 §16).
 *
 * Die Firmware holt jedes Zeichen, das sie druckt, aus ihrem Zeichengenerator im ROM: eine Zelle je Zeichen (K6311: vor
 * jeder Zeile alle Zellen der Zeile in Druckrichtung, Leerzeichen eingeschlossen, gemessen am ROM 12128062).  Das Protokoll
 * merkt sich die gelesenen Zellen und ordnet sie dem naechsten Nadelanschlag zu; die folgenden Anschlaege bestimmen die
 * Lage auf dem Blatt.  So entsteht je Druckvorgang ein Textstueck (Text + Rechteck), aus dem die Oberflaeche die
 * Textschicht des PDF baut.  Erkennung aus dem Raster (OCR) war unzuverlaessig: dieselbe Glyphe liegt je Zeile um
 * Bruchteile eines Punkts anders (Wagenlauf, Druckrichtung).
 *
 * **Neue Zelle** = andere Zelle ODER erneutes Lesen eines Bytes derselben Zelle, das in dieser Zelle schon gelesen wurde
 * (zweimal dasselbe Zeichen hintereinander, "LL").  **Nur CPU-Lesezugriffe** zaehlen (der Aufrufer meldet sie aus dem
 * Lesepfad der CPU, nicht aus dem Bus - der Debugger liest sonst mit).
 *
 * Ein Textstueck beginnt mit dem ersten Anschlag nach neu gelesenen Zellen und waechst mit jedem weiteren Anschlag, bis
 * wieder Zellen gelesen werden.  Seine Zeichen stehen in Leserichtung = Druckrichtung; `text()` liefert sie in
 * Leserichtung des Menschen (Rueckwaertszeilen umgedreht).
 */
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class Textprotokoll {
public:
    /// Ein Zeichengenerator im Adressraum der Steuerung: Zelle i (Code `erster + i`) liegt bei `basis + i * schritt`.
    struct Tabelle {
        uint16_t basis = 0;
        uint16_t schritt = 8;
        uint16_t erster = 0x20;
        uint16_t anzahl = 0;
    };

    struct Stueck {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;   ///< Rechteck der Anschlaege in Blattpixeln (x1/y1 ausschliesslich)
        int richtung = 1;                      ///< Druckrichtung beim ersten Anschlag (+1 nach rechts, -1 nach links)
        std::vector<uint16_t> codes;           ///< Codes (Zellen) in Druckrichtung
        std::string text;                      ///< UTF-8 in Leserichtung (links nach rechts)
    };

    /// Tabellen setzen; Zeichen, die nicht ASCII 20H..7EH sind, bilden auf `zeichen` ab (Code -> UTF-8), sonst U+FFFD.
    void einrichten(std::vector<Tabelle> tabellen, std::map<uint16_t, std::string> zeichen = {});
    bool aktiv() const { return !tabellen_.empty(); }

    /// Lesezugriff der CPU (billig, wenn die Adresse ausserhalb aller Tabellen liegt).
    void gelesen(uint16_t a)
    {
        if (a < lo_ || a >= hi_) return;
        gelesenTabelle(a);
    }
    /// Ein Nadelanschlag: Rechteck in Blattpixeln, Druckrichtung.
    void anschlag(int x0, int y0, int x1, int y1, int richtung);

    /// Blatt geleert: alle Stuecke weg (auch Zellen, die noch auf ihren Anschlag warten).
    void leeren();
    const std::vector<Stueck>& stuecke() const { return stuecke_; }
    /// UTF-8 eines Codes (ASCII, `zeichen` oder U+FFFD).
    std::string utf8(uint16_t code) const;

private:
    void gelesenTabelle(uint16_t a);
    void textSetzen(Stueck& s) const;

    std::vector<Tabelle> tabellen_;
    std::map<uint16_t, std::string> zeichen_;
    uint16_t lo_ = 0xFFFF, hi_ = 0;
    std::vector<uint16_t> wartend_;             ///< gelesen, noch ohne Anschlag
    int zelle_ = -1;                            ///< zuletzt gelesene Zelle (Code)
    std::vector<bool> gelesen_in_zelle_;        ///< Bytes der aktuellen Zelle, die schon gelesen wurden
    bool offen_ = false;                        ///< ein Stueck waechst noch
    std::vector<Stueck> stuecke_;
};
