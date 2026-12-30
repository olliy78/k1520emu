/**
 * @file oss.h
 * @brief OSS 062-8471, 48 KB Speichererweiterung, nur CP/A-Umfang als RAM-Floppy (Entwurf 55 §3.4).
 *
 * Belegt durch das Handbuch (Betriebsdokumentation K3525/K3521.30/OSS ab Abschn. 15) und den
 * CP/A-Treiber (biosros.mac, biosrosc.mac):
 *   - Zentrale Steuerung: Ausgabe auf EEH oder EFH (AB0 nicht dekodiert, Abb. 5); /RESET
 *     loescht das Steuerregister (Karte aus).
 *   - 00H Karte aus; 3CH "Betriebssystemspeicher laden": die 48 KB (RAM oberhalb 16 K) sind
 *     zugeschaltet, /MEMDI sperrt den Arbeitsspeicher; gelesen (auch Befehlsholen) und
 *     geschrieben wird auf der Karte (Abschn. 15.5.1).
 *
 * NICHT gebaut (nur SIOS): Seitensteuerung samt Interruptzaehler (3AH), Speicher- und
 * E/A-Schutz, NMI-Ruecksetzen (78H).  Jedes andere Steuerwort als 00H/3CH schaltet die Karte
 * hier AUS und wird einmal je Wert im Log gemeldet.  [?] Am Geraet schriebe 3AH in den
 * Seitensteuerspeicher, nicht in die Daten.
 *
 * Der Inhalt ist nach Netz-Ein und /RESET undefiniert (Handbuch nur fuer Netz-Aus, Treiber
 * auch fuer RESET): hier reproduzierbar kFuellung, keine Stand-by-Ablage.
 *
 * [?] Laut Handbuch (Abschn. 15.3.1 Nr. 5) stoert die damalige Bildspeicherkarte den
 * Parallelbetrieb oberhalb F800H; im Emulator folgt sie /MEMDI und bleibt unveraendert.  Der
 * CP/A-Treiber benutzt ohnehin nur 4000H-F7FFH.
 */

#pragma once
#include "core/cards/ramfloppy/ramfloppy.h"
#include <bitset>

class OssKarte : public RamFloppyKarte {
public:
    static constexpr uint8_t  kBasis = 0xEE;            ///< EEH und EFH
    static constexpr uint16_t kAnfang = 0x4000;
    static constexpr uint32_t kGroesse = 48 * 1024;     ///< 4000H-FFFFH
    static constexpr uint8_t  kFuellung = 0xA5;         ///< Inhalt "undefiniert"

    OssKarte() : RamFloppyKarte("oss", kGroesse) { mem_.assign(kGroesse, kFuellung); }

    const char* deviceName() const override { return "OSS 062-8471"; }
    uint8_t basis() const override { return kBasis; }
    bool standbyFaehig() const override { return false; }

    void powerOn() override;
    void reset() override { powerOn(); }                // Inhalt nach /RESET undefiniert

    void ioWrite(uint8_t port, uint8_t d) override;

    bool drivesMemdi(uint16_t addr, Zyklus) override { return ein_ && addr >= kAnfang; }
    uint8_t memRead(uint16_t addr) override { return mem_[addr - kAnfang]; }
    void    memWrite(uint16_t addr, uint8_t data) override { mem_[addr - kAnfang] = data; }

    std::string latchText() const override;

protected:
    std::vector<std::pair<uint8_t, uint8_t>> tore() const override { return {{kBasis, 2}}; }
    void latchesAus() override { ein_ = false; wort_ = 0x00; }
    void latchesSichern(std::vector<uint8_t>& out) const override { out.push_back(wort_); }
    size_t latchLaenge() const override { return 1; }
    void latchesLaden(const uint8_t* p) override { wort_ = p[0]; ein_ = wort_ == 0x3C; }

private:
    bool             ein_ = false;
    uint8_t          wort_ = 0x00;      ///< letztes Steuerwort
    std::bitset<256> gemeldet_;         ///< schon gewarnte Steuerwoerter
};
