/**
 * @file hdc8767.h
 * @brief Festplattencontroller 045-8767 des K8915 (Entwurf 55a, AP K12): WD1010, Z80-DMA, Z80-CTC
 *        und zwei Ausgabelatches, Tore 70H-7FH, ST506-Platte K5504.
 *
 * Kein Schaltplan bekannt.  Alles hier stammt aus den beiden Gastprogrammen - BIOS SCPX 8915 8.3
 * und INTE12.COM ("Initialisierungs- und Testprogramm K5504 V1.2"), Fundstellen in
 * doc/design/55a_k8915_festplatte.md §2.  [S] = Schluss aus dem Code, [?] = offen.
 *
 * @code
 *   70H  Sektorpuffer (CPU-Zugriff mit Zaehler)                              [S]
 *   71H  Latch: Bit 0-2 = 2 [?], Bit 3-5 Abgleich des Oszillators, Bit 6 "Abgleich fertig" [S]
 *   72H  Latch: Bit 0-2 Kopf, Bit 3-4 Laufwerk (externes SDH-Latch),
 *        Bit 5 steigende Flanke = BRDY [S], Bit 7 DMA-Richtung: 1 = Puffer -> Speicher [S]
 *   73H  Z80-DMA (Flyby: sie liest nur eine Speicheradresse, Bit 7 von 72H dreht den Zyklus)
 *   74H-77H  Z80-CTC: K0 = INTRQ des WD1010, K2 Zeitgeber, K3 = Schreibtakt / 4096 [S]
 *   78H  hochohmig   79H-7FH  WD1010 Register 1..7
 * @endcode
 *
 * Platte: Rohabbild Zylinder x Koepfe x 17 Sektoren x 512 Byte (`.img`/`.img.gz`), gefuehrt vom
 * Abbildteil der ATA-Platte (Sperrdatei, verzoegertes Zurueckschreiben) - wie beim XT-Adapter.
 * "Unformatiert", die Sektorfolge und Bad-Block-Marken einer Spur stehen nur im Speicher: ein
 * Abbild, das beim Einlegen DURCHGEHEND 00H ist, gilt als unformatiert, jedes andere als mit den
 * Sektoren 0..16 formatiert.  Nicht im Save-State.
 */
#pragma once
#include "core/bus/k1520_bus.h"
#include "core/peripherals/ata/ata_geraet.h"
#include "core/primitives/wd1010.h"
#include "core/primitives/z80_ctc.h"
#include "core/primitives/z80_dma.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace k1520 {

class Hdc8767 : public BusDevice, private Wd1010::Laufwerk {
public:
    static constexpr uint8_t  kBasis = 0x70;
    static constexpr int      kTore = 16;
    static constexpr uint8_t  SEKTOREN = 17;                 ///< je Spur, Nummern 0..16
    static constexpr uint32_t SEKTORBYTES = 512;
    static constexpr uint8_t  KOEPFE = 5;                    ///< das BIOS teilt die Spuren durch 5
    static constexpr uint16_t ZYLINDER_VORGABE = 1024;       ///< K5504.50: 8 Laufwerke F:..M:
    static constexpr uint16_t ZYLINDER_MAX = 1024;

    explicit Hdc8767(uint32_t takt_hz = 2'457'600);

    // ---- BusDevice (ABSOLUTE Portnummer) ----
    uint8_t ioRead(uint8_t port) override;
    void    ioWrite(uint8_t port, uint8_t d) override;
    const char* deviceName() const override { return "HDC 045-8767"; }

    /// "" wenn 70H-7FH frei, sonst Text ("E/A-Tor 70H belegt (...)").
    std::string belegtGrund(const K1520Bus& bus) const;
    void attachToBus(K1520Bus& bus);
    /// Buszugriffe der DMA (Sicht des Speichers der Maschine).
    void setzeSpeicher(std::function<uint8_t(uint16_t)> lesen, std::function<void(uint16_t, uint8_t)> schreiben) {
        mem_read_ = std::move(lesen);
        mem_write_ = std::move(schreiben);
    }
    /// Interrupt-Bausteine der Karte in Ketten-Reihenfolge.
    Z80CTC& ctc() { return ctc_; }
    Z80Dma& dma() { return dma_; }
    Wd1010& wd() { return wd_; }
    const Z80CTC& ctc() const { return ctc_; }
    const Z80Dma& dma() const { return dma_; }
    const Wd1010& wd() const { return wd_; }

    // ---- Lebenslauf ----
    void reset();                    ///< /RESET: WD1010, DMA, CTC, Latches; Medium bleibt
    void powerOn();                  ///< reset() + Puffer und Zaehler leer
    /// Laufweg: @p takte verbraucht, @p jetzt absolut.  true = Interruptzustand evtl. geaendert.
    bool takt(int takte, uint64_t jetzt);
    /// Bus-Arbitrierung: true = die DMA hat den Bus, die CPU steht.
    bool dmaBusAnforderung() const { return dma_.busRequest(); }
    /// Ein Byte bewegen; Rueckgabe: verbrauchte Takte.
    int  dmaSchritt();
    void cpuZyklus() { dma_.cpuZyklus(); }

    // ---- Medium ----
    bool abbildOeffnen(const std::string& pfad, std::string* fehler = nullptr);
    /// Neues Abbild; @p formatiert = false: durchgehend 00H (INTE12 formatiert), sonst E5H.
    static bool abbildAnlegen(const std::string& pfad, uint16_t zylinder, bool formatiert,
                              std::string* fehler = nullptr);
    void auswerfen();
    bool flush() { return platte_.flush(); }
    bool mediumVorhanden() const { return platte_.mediumVorhanden(); }
    const std::string& pfad() const { return platte_.pfad(); }
    uint16_t zylinder() const { return zylinder_; }
    void setSchreibschutz(bool an) { schreibschutz_ = an; }
    bool schreibschutz() const { return schreibschutz_; }

    // ---- Zustand fuer Tests/Debugger (ohne Nebenwirkung) ----
    uint8_t latch71() const { return l71_; }
    uint8_t latch72() const { return l72_; }
    uint16_t kamm() const { return kamm_; }
    bool spurFormatiert(uint16_t zyl, uint8_t kopf) const;
    struct Zaehler {
        uint64_t kommandos = 0, sektoren_gelesen = 0, sektoren_geschrieben = 0, spuren_formatiert = 0,
                 dma_bytes = 0, fehler = 0;
    };
    const Zaehler& zaehler() const { return zaehler_; }

private:
    // ---- Wd1010::Laufwerk ----
    bool bereit() const override { return platte_.mediumVorhanden() && ((l72_ >> 3) & 3) == 0; }
    bool spur0() const override { return kamm_ == 0; }
    bool seekFertig(uint64_t t) const override { return t >= seek_ende_; }
    void schritt(bool einwaerts, uint64_t t) override;
    std::vector<Wd1010::IdFeld> kennfelder() const override;
    Wd1010::DatenErgebnis datenLesen(const Wd1010::IdFeld& id, uint8_t* daten, int n) override;
    bool datenSchreiben(const Wd1010::IdFeld& id, const uint8_t* daten, int n) override;
    bool formatieren(const std::vector<Wd1010::IdFeld>& spur) override;

    uint64_t lba(uint16_t zyl, uint8_t kopf, uint8_t sektor) const {
        return (uint64_t(zyl) * KOEPFE + kopf) * SEKTOREN + sektor;
    }
    int kopf() const { return l72_ & 7; }
    void leitungen();                ///< INTRQ -> CTC K0, BDRQ -> DMA-RDY
    void latch72Schreiben(uint8_t v);

    AtaGeraet platte_;
    Wd1010    wd_;
    Z80Dma    dma_{"HDC-DMA"};
    Z80CTC    ctc_{"HDC-CTC"};
    uint32_t  takt_hz_;
    std::function<uint8_t(uint16_t)>       mem_read_;
    std::function<void(uint16_t, uint8_t)> mem_write_;

    uint8_t  l71_ = 0, l72_ = 0;
    uint16_t zylinder_ = 0, kamm_ = 0;
    uint64_t jetzt_ = 0, seek_ende_ = 0;
    bool     intrq_alt_ = false, int_geaendert_ = false;
    bool     leer_ = false;          ///< Abbild war beim Einlegen durchgehend 00H
    bool     schreibschutz_ = false;
    /// Spuren, die in dieser Sitzung formatiert wurden (Sektorfolge, Bad-Block).
    std::map<int, std::vector<Wd1010::IdFeld>> spuren_;
    Zaehler  zaehler_;
};

}  // namespace k1520
