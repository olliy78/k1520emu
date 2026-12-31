/**
 * @file wd1010.h
 * @brief WD1010-05 Winchester-Controller (auch U82062) - Baustein (Entwurf 55a, AP K12)
 *
 * Nachgebildet nach dem Datenblatt Western Digital WD1010-05: Task File (Register 1..7),
 * Status-/Fehlerregister, SDH (Sektorgroesse, Laufwerk, Kopf, ECC-Bit), alle sechs Kommandos
 * (Restore, Seek, Read Sector, Write Sector - jeweils einfach und mehrfach, Scan ID, Write
 * Format), Schrittraten, INTRQ, BDRQ/BCR/BRDY, Zylinder der Vorkompensation.
 *
 * Die Platte steht NICHT im Baustein: er sieht sie durch @ref Laufwerk (Kamm, gewaehlter Kopf,
 * Kennfelder der Spur).  Kopf und Laufwerk waehlt beim echten Geraet ein externes Latch - der
 * Baustein vergleicht nur den Kopf im Kennfeld mit dem SDH-Register.
 *
 * Zeit: absolute Maschinentakte ueber @ref takt.  Die Spur dreht sich mit @ref Config::upm;
 * ein Sektor i von n liegt bei i/n des Umlaufs.
 *
 * Vereinfachungen (benannt):
 *  - Wiederholungen: ein nicht gefundenes Kennfeld wird nach 10 (T = 1: 2) Umlaeufen
 *    gemeldet; die automatische Restore/Seek-Zwischenrunde des Bausteins fehlt.
 *  - CRC-Fehler im Datenfeld wird gemeldet, nicht wiederholt (das Medium aendert sich nicht).
 *  - Das ECC-Bit (SDH Bit 7) verlaengert das Datenfeld nur zeitlich (+7 Byte); ECC selbst
 *    rechnet der Wirt, hier also niemand.
 *  - Der interne Sektorpuffer liegt auf echten Karten im Kartenspeicher mit eigenem Zaehler;
 *    hier haelt ihn der Baustein (BRDY = Zaehler am Ende).
 */
#pragma once
#include <cstdint>
#include <vector>

namespace k1520 {

class Wd1010 {
public:
    // Status-Bits
    static constexpr uint8_t ST_BSY = 0x80, ST_RDY = 0x40, ST_WF = 0x20, ST_SC = 0x10, ST_DRQ = 0x08,
                             ST_CIP = 0x02, ST_ERR = 0x01;
    // Fehlerregister
    static constexpr uint8_t ER_BB = 0x80, ER_CRC = 0x40, ER_ID = 0x10, ER_AC = 0x04, ER_TK0 = 0x02,
                             ER_DM = 0x01;
    static constexpr int PUFFER_MAX = 1024;

    /// Kennfeld einer Spur.
    struct IdFeld {
        uint16_t zylinder = 0;
        uint8_t  kopf = 0;
        uint8_t  sektor = 0;
        uint8_t  groesse = 1;        ///< Code wie SDH Bit 5-6: 0 = 256, 1 = 512, 2 = 1024, 3 = 128
        bool     defekt = false;     ///< Bad-Block-Marke
    };
    static int sektorBytes(uint8_t code) { return code == 0 ? 256 : code == 1 ? 512 : code == 2 ? 1024 : 128; }

    enum class DatenErgebnis { Ok, CrcFehler, KeineMarke };

    /// Laufwerk samt Medium, wie der Baustein es sieht (Kopfwahl macht das Latch der Karte).
    class Laufwerk {
    public:
        virtual ~Laufwerk() = default;
        virtual bool bereit() const = 0;
        virtual bool schreibfehler() const { return false; }
        virtual bool spur0() const = 0;
        virtual bool seekFertig(uint64_t t) const = 0;
        virtual void schritt(bool einwaerts, uint64_t t) = 0;
        /// Kennfelder unter dem gewaehlten Kopf in Umlaufreihenfolge; leer = unformatiert.
        virtual std::vector<IdFeld> kennfelder() const = 0;
        virtual DatenErgebnis datenLesen(const IdFeld& id, uint8_t* daten, int n) = 0;
        /// false = Schreibfehler (WF).
        virtual bool datenSchreiben(const IdFeld& id, const uint8_t* daten, int n) = 0;
        /// Ganze Spur neu (Kennfelder wie uebergeben, Daten FFH).  false = Schreibfehler.
        virtual bool formatieren(const std::vector<IdFeld>& spur) = 0;
    };

    struct Config {
        uint32_t takt_hz = 2'457'600;      ///< Maschinentakt, in dem @ref takt zaehlt
        uint32_t upm = 3600;               ///< Drehzahl
        uint32_t bitrate = 5'000'000;      ///< MFM-Datenrate (Dauer eines Datenfelds)
        int      puffergroesse = 512;      ///< Sektorpuffer der Karte (Ende bei Write Format)
    };

    Wd1010();
    explicit Wd1010(const Config& cfg);
    void setzeLaufwerk(Laufwerk* lw) { lw_ = lw; }

    // ─── Registerschnittstelle (A2..A0 = 0..7; 0 ist hochohmig) ──────────────
    uint8_t lesen(uint8_t reg);                  ///< reg 7: loescht INTRQ
    void    schreiben(uint8_t reg, uint8_t v);

    // ─── Puffer und Leitungen ────────────────────────────────────────────────
    bool    bdrq() const { return bdrq_; }
    bool    intrq() const { return intrq_; }
    uint8_t pufferLesen();                       ///< Byte am Zaehler, Zaehler + 1 (ggf. BRDY)
    void    pufferSchreiben(uint8_t v);
    void    brdy();                              ///< BRDY von aussen (Puffer gilt als voll/leer)
    /// Master Reset: Kommando abgebrochen, Leitungen zurueck; die Task-File-Register bleiben.
    void    reset();
    void    takt(uint64_t maschinentakte);

    // ─── Zustand (Debugger/Tests, ohne Nebenwirkung) ─────────────────────────
    struct Sicht {
        uint8_t  fehler, vorkomp, anzahl, sektor, sdh, status, befehl;
        uint16_t zylinder, position;             ///< Zielzylinder, interner Positionszaehler
        int      puffer;                         ///< Pufferzaehler
        bool     bdrq, intrq;
    };
    Sicht sicht() const;
    uint8_t status() const;
    const Config& config() const { return cfg_; }

private:
    enum class Phase : uint8_t {
        Leerlauf, Schritte, SeekWarten, IdSuche, PufferLesen, PufferSchreiben, IndexWarten, Formatieren
    };

    void befehl(uint8_t cmd);
    void abbrechen(uint8_t fehlerbit);           ///< Kommando mit Fehler beenden
    void beenden();                              ///< Kommando beenden, INTRQ
    void schrittImpuls();
    void schrittFertig();                        ///< nach dem letzten Schritt
    void nachSeek();                             ///< Implied Seek erledigt: eigentliches Kommando
    void suchen();                               ///< Kennfeld der laufenden Adresse suchen
    void gefunden();                             ///< Datenfeld zu Ende (Lesen/Schreiben)
    void pufferBereit();                         ///< BRDY
    void pufferAnfordern(Phase p, int grenze);
    void formatSchreiben();
    uint64_t umlauf() const { return uint64_t(cfg_.takt_hz) * 60u / cfg_.upm; }
    uint64_t dauer(int bytes) const { return uint64_t(bytes) * 8u * cfg_.takt_hz / cfg_.bitrate; }
    uint64_t schrittDauer() const;
    bool istLesen() const { return (befehl_ & 0xF0) == 0x20; }
    bool istSchreiben() const { return (befehl_ & 0xF0) == 0x30; }
    bool istFormat() const { return (befehl_ & 0xF0) == 0x50; }
    bool mehrfach() const { return befehl_ & 0x04; }
    bool intAmEnde() const { return befehl_ & 0x08; }

    Config    cfg_;
    Laufwerk* lw_ = nullptr;

    // Task File
    uint8_t  fehler_ = 0, vorkomp_ = 0, anzahl_ = 0, sektor_ = 0, sdh_ = 0, befehl_ = 0;
    uint16_t zyl_ = 0;
    uint16_t pos_ = 0;                           ///< interner Positionszaehler
    uint8_t  rate_ = 0;                          ///< gespeicherte Schrittrate R3-R0

    Phase    phase_ = Phase::Leerlauf;
    bool     busy_ = false, cip_ = false, errbit_ = false, intrq_ = false, bdrq_ = false;
    uint64_t jetzt_ = 0, bis_ = 0;
    // Schritte
    int      schritte_ = 0;
    bool     einwaerts_ = false;
    // Uebertragung
    IdFeld   ziel_{};
    bool     id_da_ = false;
    uint8_t  puffer_[PUFFER_MAX] = {};
    int      zaehler_ = 0, grenze_ = 512;
};

}  // namespace k1520
