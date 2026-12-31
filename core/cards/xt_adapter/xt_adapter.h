/**
 * @file xt_adapter.h
 * @brief XT-Festplattenadapter: PC/XT-Controller WD1002S-WX2 / OMTI am K1520-Bus (Entwurf 55 K9).
 *
 * Vier Tore 40H-43H (am PC 320H-323H):
 * @code
 *   40H  lesen: Daten, Sense, Ergebnisbyte        schreiben: Kommando, Daten
 *   41H  lesen: Status                            schreiben: Reset (Datenbyte ohne Bedeutung)
 *   42H  lesen: Konfigurationsstecker (FFH) [?]   schreiben: Auswahl (setzt BUSY, Datenbyte beliebig)
 *   43H  lesen: FFH                               schreiben: DMA-/Interruptmaske (ohne Wirkung)
 * @endcode
 * Status: Bit 0 REQ, 1 I/O (1 = Karte -> Rechner), 2 C/D (1 = Kommando/Ergebnis), 3 BUSY;
 * DRQ (4) und IRQ (5) immer 0 (kein DMA, kein Interrupt).
 *
 * Belegt durch die Treiber (bioshd.mac, bioshdc.mac, HDFORMAT.PAS, OMTI-Treiber im Forum 12047)
 * und das Handbuch WD1002S-WX2 (Juli 1985): Tore, Kommandoblock, Kommandos, Fehlercodes.
 * C/D = 1 fuer Kommando/Status folgt den TREIBERN; das Handbuch nennt es an einer Stelle
 * umgekehrt.
 *
 * Kommandos: 00 bereit?, 01 Spur 0, 03 Sense (4 Byte), 04 Laufwerk formatieren, 05 pruefen,
 * 06 Spur formatieren, 07 schlechte Spur formatieren, 08 lesen, 0A schreiben, 0B positionieren,
 * 0C Laufwerksdaten (8 Byte), 0D ECC-Burstlaenge (1 Byte 00), 0E/0F Sektorpuffer lesen/schreiben.
 * Alles andere (auch die Diagnosen E0..E6): Fehler 20H.
 *
 * Zeit: sofort bereit (die Treiber fragen ab).  Einzige Zwischenphase: nach jedem geschriebenen
 * Sektor meldet EIN Statuslesen "BUSY ohne REQ, ohne I/O" — bioshd.mac prueft unmittelbar nach dem
 * OTIR auf genau diesen Zustand (Maske 3AH = 08H), sonst "Laengenfehler".
 *
 * Platte: Rohabbild Zylinder x Koepfe x 17 Sektoren x 512 Byte (`.img`/`.img.gz`), gefuehrt vom
 * Abbildteil der ATA-Platte (Sperrdatei, verzoegertes Zurueckschreiben).  "Unformatiert" je Spur
 * steht nur im Speicher: ein Abbild, das beim Einlegen DURCHGEHEND 00H ist (frisch angelegt), gilt
 * als unformatiert, jedes andere als formatiert.  Folge: formatiert jemand mit 00H-Puffer und
 * schreibt nichts, gilt die Platte nach dem Wiederoeffnen wieder als unformatiert — sie enthaelt
 * dann auch nichts.
 */
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/bus/k1520_bus.h"
#include "core/peripherals/ata/ata_geraet.h"

namespace k1520 {

class XtAdapter : public BusDevice {
public:
    static constexpr uint8_t  kBasis = 0x40;
    static constexpr uint8_t  SEKTOREN = 17;          ///< je Spur (MFM)
    static constexpr uint32_t SEKTORBYTES = 512;
    static constexpr uint16_t ZYLINDER_VORGABE = 612; ///< HDPARAM.DAT: 612/4/17
    static constexpr uint8_t  KOEPFE_VORGABE = 4;     ///< CP/A verlangt genau 4
    static constexpr uint16_t ZYLINDER_MAX = 1024;

    // Statusbits
    static constexpr uint8_t ST_REQ = 0x01, ST_IO = 0x02, ST_CD = 0x04, ST_BUSY = 0x08;
    // Fehlercodes (Sense Byte 0, Bits 0..5)
    static constexpr uint8_t FC_OK = 0x00, FC_SCHREIBFEHLER = 0x03, FC_NICHT_BEREIT = 0x04, FC_SUCHFEHLER = 0x15,
                             FC_SPUR_DEFEKT = 0x19, FC_KOMMANDO = 0x20, FC_ADRESSE = 0x21;

    enum class Phase : uint8_t { Leerlauf, Kommando, DatenVomGast, DatenZumGast, Arbeitet, Ergebnis };

    /// Plattengeometrie (Laufwerk am Controller).
    struct Geometrie {
        uint16_t zylinder;            ///< 0 = aus der Abbildgroesse
        uint8_t  koepfe;
        Geometrie(uint16_t z = 0, uint8_t k = KOEPFE_VORGABE) : zylinder(z), koepfe(k) {}
        uint64_t sektoren() const { return uint64_t(zylinder) * koepfe * SEKTOREN; }
    };

    XtAdapter() = default;

    // ---- BusDevice (ABSOLUTE Portnummer) ----
    uint8_t ioRead(uint8_t port) override;
    void ioWrite(uint8_t port, uint8_t d) override;
    const char* deviceName() const override { return "XT-Festplattenadapter"; }

    /// "" wenn 40H-43H frei, sonst Text ("E/A-Tor 40H belegt (AUP)").
    std::string belegtGrund(const K1520Bus& bus) const;
    void attachToBus(K1520Bus& bus);

    // ---- Lebenslauf ----
    void reset();                        ///< wie Schreiben auf 41H; Medium und Sektorpuffer bleiben
    void powerOn();                      ///< reset() + Puffer und Zaehler leer
    void takt(uint64_t maschinentakte) { platte_.takt(maschinentakte); }

    // ---- Medium ----
    /// Abbild einlegen; die Groesse muss zu @p g passen (Zylinder 0 = ableiten).
    bool abbildOeffnen(const std::string& pfad, Geometrie g, std::string* fehler = nullptr);
    bool abbildOeffnen(const std::string& pfad, std::string* fehler = nullptr) {
        return abbildOeffnen(pfad, Geometrie(), fehler);
    }
    /// Leere (unformatierte) Platte anlegen; eine vorhandene Datei wird nicht ueberschrieben.
    static bool abbildAnlegen(const std::string& pfad, Geometrie g, std::string* fehler = nullptr);
    void auswerfen();                    ///< schreibt ausstehende Aenderungen sofort zurueck
    bool flush() { return platte_.flush(); }
    bool mediumVorhanden() const { return platte_.mediumVorhanden(); }
    const std::string& pfad() const { return platte_.pfad(); }
    Geometrie geometrie() const { return geo_; }
    void setSchreibschutz(bool an) { schreibschutz_ = an; }
    bool schreibschutz() const { return schreibschutz_; }

    // ---- Zustand fuer Tests/Debugger (ohne Nebenwirkung) ----
    Phase phase() const { return phase_; }
    uint8_t status() const;                                    ///< Statusbyte, OHNE die Phase fortzuschalten
    const std::array<uint8_t, 6>& letztesKommando() const { return kommando_; }
    uint8_t fehlercode() const { return fehler_; }
    bool spurFormatiert(uint16_t zyl, uint8_t kopf) const;
    struct Zaehler { uint64_t kommandos = 0, sektoren_gelesen = 0, sektoren_geschrieben = 0, fehler = 0; };
    const Zaehler& zaehler() const { return zaehler_; }

private:
    enum Spur : uint8_t { UNFORMATIERT = 0, FORMATIERT = 1, DEFEKT = 2 };

    uint8_t datenLesen();
    void datenSchreiben(uint8_t d);
    void ausfuehren();
    void blockEmpfangen();               ///< Datenphase Gast -> Karte vollstaendig
    void blockGeliefert();               ///< Datenphase Karte -> Gast vollstaendig
    void sektorBereitstellen();          ///< naechsten Lesesektor in den Puffer bzw. Fehler
    bool adressePruefen();               ///< false = beendet mit Fehler
    bool zugriffPruefen();               ///< Adresse + Spur formatiert
    void weiter();                       ///< Sektoradresse + 1 (Kopf, Zylinder)
    void formatieren(uint16_t zyl, uint8_t kopf, Spur s);
    void beenden(uint8_t fehlercode);    ///< Ergebnisphase
    void datenPhase(Phase p, size_t n);

    AtaGeraet platte_;
    Geometrie geo_;                      ///< Laufwerk (physisch)
    uint16_t char_zyl_ = 0;              ///< Laufwerksdaten des Kommandos 0CH
    uint8_t  char_koepfe_ = 0;
    std::vector<uint8_t> spuren_;        ///< Spur je (Zylinder, Kopf)
    bool schreibschutz_ = false;

    Phase phase_ = Phase::Leerlauf;
    Phase nach_arbeit_ = Phase::Ergebnis;
    std::array<uint8_t, 6> kommando_{};
    unsigned kommando_n_ = 0;
    std::array<uint8_t, SEKTORBYTES> puffer_{};   ///< Sektorpuffer des Controllers
    std::array<uint8_t, 8> kurz_{};               ///< Sense, Laufwerksdaten, ECC-Laenge
    uint8_t* daten_ = nullptr;                    ///< Ziel/Quelle der laufenden Datenphase
    size_t daten_pos_ = 0, daten_n_ = 0;

    uint8_t laufwerk_ = 0;
    uint16_t zyl_ = 0;
    uint8_t kopf_ = 0, sektor_ = 0;
    unsigned rest_ = 0;                  ///< noch zu uebertragende Sektoren

    uint8_t fehler_ = FC_OK;              ///< Sense
    bool sense_adresse_ = false;
    bool ergebnis_fehler_ = false;
    Zaehler zaehler_;
};

}  // namespace k1520
