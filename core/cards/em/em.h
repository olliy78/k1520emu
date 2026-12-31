/**
 * @file em.h
 * @brief Erweiterungsmodul EM064/EM256 des A5120.16 — die 8-Bit-Seite (ohne U8001).
 *
 * Das EM besteht aus zwei K1520-Steckeinheiten: der **Steuerkarte** (062-9005:
 * U8001, PIO A32, Register A33–A36, Attributspeicher A22, Betriebsartensteuerung)
 * und der **Speicherkarte** (062-9000 EM256 = 256 KB, 062-9001 EM064 = 64 KB).
 * Diese Klasse bildet alles ab, was der **U880** davon sieht:
 *
 * - E/A-Decoder A14: 8 Tore ab MODADR (Vorgabe A8H, Bruecken X10/X11).  AB8–15 werden
 *   vom Decoder NICHT ausgewertet — wohl aber vom Attributspeicher (AB12–15).
 * - PIO A32 (U855) in der IEI/IEO-Kette, Tore A8H..ABH (A-Daten, B-Daten, A-Steuer,
 *   B-Steuer).
 * - Status-8 A36 (ACH, schreiben), Vektor-8 A34 (ADH, schreiben → /VI an PIO A3),
 *   Status-16 A35 (AEH, lesen), Attributspeicher A22 (AFH, schreiben / negiert lesen).
 * - Seitenabbildung: 16 Seiten × 4 KB; je Seite PEN, WE, A14-8, A15-8.  Uebernimmt
 *   die Karte einen Zugriff, zieht sie Bus-/MEMDI (MemdiDriver) — der K1520-RAM
 *   bleibt still.
 * - Betriebsartensteuerung: RESET16, FF A29 (8/16), TRQ8, TREN, BUSRQ/BUSAK.
 *
 * Seit S4 sitzt der **U8001** (bzw. U8002 beim EM064) auf der Karte (@ref u8001):
 * - Segmentweiche A42 (drei Modi aus A33 Bit 5–7) + Umschalter A41 ⇒ Zelle des
 *   U8001-Zugriffs (@ref cellFor16); dieselbe Zelle wie beim U880 (big-endian, §7.5).
 * - A33/A35 ueber Standard-E/A (nur AD7 dekodiert, Schreiben = beide Register),
 *   Status-8 beim E/A-Lesen auf AD8–15, VI-Quittung = Vektor A34 (low) + Status-8
 *   (high) und loescht /VI, NVI-Quittung laedt den Einzelbefehlszaehler A53 und haelt
 *   ihn geladen (Selbsthaltekreis A54), bis A33 Bit 3 ihn freigibt.
 * - µI = /TRQ8, TREN = ¬µ0, /BUSRQ = ¬(TREN ∧ TRQ8), BUSAK → FF A29, STOP = PIO B3.
 * - A29 wird mit dem M1 des U880 getaktet (@ref onU880M1).
 * - Zeit: @ref advance zieht den U8001 befehlsweise auf die Maschinenzeit nach
 *   (U880-Takte × f16/f8; beide Takte in @ref Config).
 *
 * Belegt aus den Schaltplaenen, Stand und Quellen: doc/design/17_a5120_16.md §7;
 * die beiden in S1 geklaerten Fragen (MEMDI-Quelle, Leseadresse A22) stehen bei
 * @ref EM::drivesMemdi bzw. @ref EM::A22Lesart.
 *
 * **Der U880 laeuft im 16-Bit-Mode weiter** (Handbuch §1.7.3: „Der U 880 arbeitet in
 * seinem Systemspeicher weiter, kann aber nicht auf den RAM des EM zugreifen").
 * BUSRQ/BUSAK ist ein Handschlag zwischen Karte und U8001, nicht mit dem U880.
 */
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "core/bus/k1520_bus.h"
#include "core/cards/em/em_spiegel.h"
#include "core/primitives/z80_pio.h"
#include "core/primitives/z8000.h"

class EM : public MemdiDriver, public BusDevice, public InterruptSlave {
public:
    /// Bestueckung der Speicherkarte.
    enum class Variante : uint8_t {
        EM064,   ///< 062-9001: 64 KB, SG0/SG1 gehen nicht in die Matrix ⇒ 4× gespiegelt
        EM256,   ///< 062-9000: 256 KB, Zelle = SG1·128K + SG0·64K + Adresse
        /// **Neuentwicklung, nicht historisch** (kein Robotron-Vorbild bekannt): 1 MB DRAM,
        /// 16 Segmente.  Zelle = SN3..SN0·64K + Adresse; das U880-Fenster bekommt
        /// SG2P/SG3P ueber das Zusatzlatch MODADR+8 (@ref kRegSegX).  Entwurf 42.
        EM1024
    };
    /// Offset des Zusatzregisters SG2P/SG3P (nur EM1024): MODADR+8, Bit 0 = SG2P, Bit 1 = SG3P.
    /// Diagnose (EM1024): Bit 2 schreiben = DGO, Bit 7 = LED TEST; lesen Bit 2 = /WAIT, Bit 3 = /SEGT.
    static constexpr uint8_t kRegSegX = 8;

    /**
     * @brief Welche Seite adressiert A22 beim LESEN an MODADR+7?
     *
     * **Belegt (9005/2):** A13 ist ein DL075 (≙ 7475, *transparenter* 4-Bit-Latch —
     * Anschluesse D1=2, D2=3, C12=13, D3=6, D4=7, C34=4; benutzt die /Q-Ausgaenge 1,
     * 14, 11, 8), Freigabe C = A23/02 = ¬A18/03 = /MREQ ∧ /Q(A19); A19 (7474, D=/S=H)
     * wird mit A18/03 getaktet und von ¬TAKT (A210/10 ← X1 A21) zurueckgesetzt.  Der
     * Latch ist also offen, solange kein Speicherzyklus laeuft, und haelt die Seite nur
     * WAEHREND eines Speicherzyklus.  Das „bis zum naechsten Speicherzugriff" des
     * Handbuchs (§1.5) meint das Festhalten waehrend des Zyklus — im E/A-Zyklus liegt
     * AB12–15 des E/A-Zyklus an (bei `IN A,(C)` also Register B).
     *
     * Messung am Geraet steht noch aus (G1, `em256adr.com`) — deshalb bleibt die
     * woertliche Handbuchlesart als Gegenprobe waehlbar.
     */
    enum class A22Lesart : uint8_t {
        ZyklusAdresse,          ///< AB12–15 des E/A-Zyklus (belegt, Vorgabe)
        LetzterSpeicherzugriff  ///< Seite des letzten U880-Speicherzugriffs (Handbuch woertlich)
    };

    /**
     * @brief Bruecken und Bestueckung (Compile-Time-Konfiguration der Karte).
     */
    struct Config {
        Variante  variante = Variante::EM256;
        uint8_t   modadr   = 0xA8;   ///< X10: 1–2, 3–6, 4–5; X11: 3–9 (Handbuch §1.7.1)
        A22Lesart lesart   = A22Lesart::ZyklusAdresse;
        /// N/S des U8001 ist im Reset laut Zilog §9.7 *undefiniert*.  **Am Geraet
        /// gemessen (2026-09-29, `em256adr`/`em256tst`: PIO A = 48H): L** — der Pin
        /// zeigt im Reset den Systemmodus.  Vorgabe daher L.
        bool      ns_im_reset = false;
        /// Takt des U880 (Maschinentakt des A5120 im Emulator, app/takt.py) und des U8001
        /// (A55 DS8127: 16-MHz-Quarz / 4).  Nur das Verhaeltnis zaehlt.
        uint32_t  takt_u880_hz  = 2'450'000;
        uint32_t  takt_u8001_hz = 4'000'000;
        /// Vorlast des Einzelbefehlszaehlers A53 (74193, rueckwaerts, QD → NVI).  **Nur A3
        /// ist fest H**; A0, A1 **und A2** gehen an das Brueckenfeld X12 (9005/1: X12/1,
        /// 2, 3 an A0..A2, X12/4 = H, X12/5 = L; Handbuch Abb. 8).  QD faellt nach
        /// (Vorlast − 7) Stapelzugriffen.  Zweck laut Handbuch §1.12: „nach dem letzten
        /// STACK-Zugriff“ des Ruecksprungs aus dem Debugger — `IRET` des U8001
        /// (segmentiert) holt 4 Worte vom Stapel ⇒ Vorlast 11 (A2 = L, A0 = A1 = H).
        /// **Am Geraet gemessen (2026-09-29, `em16abl` G3): 4 Stapelzugriffe ⇒ 11.**
        /// Werte unter 8 sind nicht beschaltbar (A3 = H) und werden zu 8 angehoben.
        uint8_t   a53_vorlast = 11;
        /// **Mapper** (Entwurf 52, Option der EM1024; bei EM064/EM256 ohne Wirkung): Abbildungs-SRAM
        /// mit 4-KB-Seiten und optionalem Schutz im U8001-Pfad.  Aus (Vorgabe) ist die Karte
        /// bitgleich der EM1024 ohne Mapper.
        bool      mapper = false;
        /// **4 MB Haupt-RAM** (RAM-Platine 2 x 2M x 8 mit GAL MAPCTL `voll4m`, mutos8k em1024mmu/doc/ram4m.md); nur EM1024
        /// mit Mapper, sonst ohne Wirkung.  Seitennummer 10 Bit (Bit 8/9 = Schutzbyte Bit 3/4), MA20/MA21 aller nicht
        /// abgebildeten Zyklen (U880-Fenster, U8001 ohne Abbildung) aus B0H Bit 3/4.  Aus (Vorgabe): 1 MB, beide Bits
        /// wirkungslos (Spiegelung).
        bool      ram4m = false;
        /// Startzahl fuer den Einschaltzustand: 0 (Vorgabe) = festes Muster; sonst fuellt powerOn() alles, was am
        /// Geraet nach Netz-Ein unbestimmt ist (Hauptspeicher, A22, A35, Mapper-SRAMs, Fehlerlatch), mit
        /// Zufallswerten.  Gleiche Zahl = gleiche Werte.  Ein Reset aendert sie nicht.
        uint32_t  einschalt_saat = 0;
    };

    explicit EM(K1520Bus& bus);
    EM(K1520Bus& bus, const Config& cfg);
    ~EM() { if (spiegel_) spiegel_->ende(); }

    /// Netzmodell als Schatten anhaengen (vor powerOn()); nullptr loest ihn.  Die Karte besitzt ihn nicht.
    void setSpiegel(EmSpiegel* s) { spiegel_ = s; }
    /// Wird mit jeder neu gebauten Karte aufgerufen (nur der Schattenlauf der Tests setzt ihn).
    static void setNeuHaken(std::function<void(EM&)> f);

    /// E/A-Tore MODADR..MODADR+7 und den Vorrangspeicher am Bus anmelden.
    void attachToBus();

    EM(const EM&) = delete;
    EM& operator=(const EM&) = delete;

    /// Netz-Ein: DRAM und Attributspeicher unbestimmt, danach /RESET.
    void powerOn();
    /// System-/RESET: PIO hochohmig ⇒ Pull-ups ⇒ RESET16 = 1, /RAMEN = 1.
    /// DRAM und A22 behalten ihren Inhalt (die RAM-Floppy M: ueberlebt die Reset-Taste).
    void reset();

    // ─── BusDevice (E/A-Decoder A14) ────────────────────────────────────────
    uint8_t     ioRead(uint8_t port) override;
    void        ioWrite(uint8_t port, uint8_t data) override;
    const char* deviceName() const override { return "EM"; }

    // ─── MemdiDriver (Speicherzugriff des U880) ─────────────────────────────
    /**
     * @brief MEN fuer @p addr: zieht die Karte /MEMDI und uebernimmt den Zyklus?
     *
     * **Belegt (9005/2):** MEN = A310/12 = ¬(8/16 ∧ RAMEN ∧ PEN) (7410, Eingaenge 1 =
     * 8/16 = A29/09, 2 = RAMEN = A31/10, 13 = PEN = A22 F0).  Dieses Netz geht
     * (Abzweig bei x≈1990/y≈1473 des Scans) an A210/12 (RDY) und an A112/12; A112
     * (7400) verknuepft es mit /MDI (X2 C17, Pull-up R5), A311/10 = /MDO (X2 A17),
     * A17/11 (7403) = /MEMDI (X1 C09).  Mit offenem /MDI gilt /MEMDI = /MDO = MEN.
     * **Bus-/MEMDI haengt also an MEN, nicht an PEN allein** — das „bei PEN = 1 werden MDO
     * und MEMDI aktiv" des Handbuchs §1.5 laesst RAMEN und 8/16 nur weg.
     */
    bool    drivesMemdi(uint16_t addr, Zyklus zyklus) override;   ///< Zyklusart ohne Wirkung
    uint8_t memRead(uint16_t addr) override;
    void    memWrite(uint16_t addr, uint8_t data) override;

    // ─── InterruptSlave (PIO A32 in der IEI/IEO-Kette) ──────────────────────
    const char* intDeviceName() const override { return "EM PIO-A32"; }
    void    setIEI(bool iei) override      { pio_.setIEI(iei); if (spiegel_) spiegel_->iei(iei); }
    bool    getIEO() const override        { return pio_.getIEO(); }
    bool    hasInterrupt() const override  { return pio_.hasInterrupt(); }
    uint8_t getVector() const override {
        const uint8_t v = pio_.getVector();
        if (spiegel_) spiegel_->quittung(v);
        return v;
    }
    void    onRETI() override              { pio_.onRETI(); if (spiegel_) spiegel_->reti(); }
    bool    inService() const override     { return pio_.inBedienung(); }

    // ─── 16-Bit-Seite: U8001 und Maschinenzeit ──────────────────────────────
    /**
     * @brief Maschinenzeit ist um @p u880Takte Takte des U880 vorgerueckt: den U8001
     *        befehlsweise nachziehen (Rest wird als Guthaben/Schuld mitgefuehrt).
     *
     * Solange der U8001 im Reset steht oder den Bus abgegeben hat (BUSAK bei
     * anliegendem BUSRQ), wird nicht Schritt fuer Schritt gerechnet — dort aendert sich
     * nichts, bis der U880 an der Karte etwas tut.
     */
    void advance(int u880Takte);
    /// M1-Zyklus des U880: Takt des FF A29 (A16 = NAND(/M1, /RST) = M1 ∨ RST, 9005/2).
    void onU880M1() {
        if (!mode8_ && m1_setzt_a29_) {
            im_m1_ = true;                     // Ereignisse jetzt: ausgeloest vom M1 (Debugger)
            mode8_ = true; updateMode();
            im_m1_ = false;
        }
        if (spiegel_) spiegel_->m1();
    }
    Z8000&       u8001()       { return u8k_; }
    const Z8000& u8001() const { return u8k_; }
    /// Segmentweiche A42: 0 = Segment aus A33 Bit 5/6, 1 = INSTR × N/S, 2 = SN0/SN1.
    uint8_t  segMode() const   { return (a33_ & 0x80) ? ((a33_ & 0x40) ? 2 : 1) : 0; }
    /// DRAM-Zelle eines U8001-Speicherzyklus (Segmentweiche + Umschalter A41, §7.3/§7.5),
    /// mit Mapper: abgebildete Zyklen (@ref mapTranslates) hinter der Abbildung (ohne Schutz, ohne Nebenwirkung).
    uint32_t cellFor16(const Z8kBusCycle& c) const;
    /// Wie cellFor16, aber nur Segmentweiche + A41 (ohne Mapper).
    uint32_t cellForSeg16(const Z8kBusCycle& c) const;
    uint8_t  a53() const       { return a53_; }       ///< Einzelbefehlszaehler A53
    /// NVI am U8001 = ¬QD von A53 (Pegel, Handbuch Abb. 8: A53/07 direkt an NVI).
    bool     nviLine() const   { return !(a53_ & 0x08); }
    /// Selbsthaltekreis A54 (Q an A54/10 → A53 LOAD): true = Zaehler freigegeben.
    bool     a54Freigabe() const { return a54_zaehlt_; }
    bool     busRq16() const   { return tren_ && trq8_; }   ///< BUSRQ am U8001
    bool     busAck16() const  { return busak_; }
    bool     stop16() const    { return stop_; }      ///< STOP am U8001 (PIO B3 = 0)

    // ─── Save-State ─────────────────────────────────────────────────────────
    /// Ganzer Kartenzustand inkl. DRAM, PIO, U8001 (Register + Ablaufzustand).
    void serialize(std::vector<uint8_t>& out) const;
    /// Gegenstueck; false bei zu kurzem/falschem Block (dann ist nichts veraendert).
    bool deserialize(const uint8_t*& p, const uint8_t* end);

    // ─── Debug-Anschluss (S5: k1520dbg, boot_trace) ─────────────────────────
    /// Kommunikationstransaktionen und Pegelwechsel der Karte, wie sie ein Debugger
    /// oder Trace sehen will.  `by16` = vom U8001 ausgeloest (sonst U880).
    enum class Ereignis : uint8_t {
        PioSchreiben,   ///< U880 OUT an die PIO A32 (addr = Tor 0..3 relativ, value = Byte)
        PioLesen,       ///< U880 IN von der PIO A32
        Status8,        ///< U880 OUT ACH → A36
        Vektor8,        ///< U880 OUT ADH → A34 (value = Vektor; loest VI aus)
        Status16Lesen,  ///< U880 IN AEH ← A35
        A22Schreiben,   ///< U880 OUT AFH (addr = Seite, value = Attribut)
        A22Lesen,       ///< U880 IN AFH
        A33A35,         ///< U8001 OUT (addr = Port, value = A35:A33)
        Status8Lesen,   ///< U8001 IN (value = Status-8 auf AD8–15)
        ViQuittung,     ///< U8001 VI-Quittung (value = Kennung)
        NviQuittung,    ///< U8001 NVI-Quittung (A53 neu geladen, A54 haelt die Ladung)
        NmiQuittung,
        Modus,          ///< FF A29 gekippt (value 1 = 8-Bit-Mode, 0 = 16-Bit-Mode)
        Int16,          ///< A33 Bit 4 (value = neuer Pegel)
        Tren,           ///< TREN (value = neuer Pegel)
        BusRq,          ///< BUSRQ am U8001 (value = neuer Pegel)
        BusAk,          ///< BUSAK vom U8001 (value = neuer Pegel)
        Reset16,        ///< RESET16 (value = neuer Pegel)
        Nvi,            ///< NVI-Anforderung aus A53 (value = neuer Pegel)
        Stop,           ///< STOP (PIO B3, value = neuer Pegel)
        MapperReg,      ///< U8001 OUT ins Mapper-Register (addr = Port, value = Byte)
        MapperFehler,   ///< Mapper: Verstoss, SEGT gesetzt (addr = Offset, value = SRAM-Index)
    };
    /**
     * @brief Ein Ereignis und wer es ausgeloest hat.
     *
     * `by16`: im Buszyklus/Schritt des U8001 entstanden (auch Pegelwechsel wie
     * Moduswechsel durch BUSAK oder INT-16 durch `OUT`).  `m1`: vom M1 des U880
     * (Takt des FF A29) — der Befehl dahinter ist dann noch nicht gelaufen.
     * Sonst: von einem E/A-Zugriff des U880 (waehrend seines Befehls).
     */
    struct EreignisInfo {
        Ereignis kind;
        uint16_t addr  = 0;
        uint16_t value = 0;
        bool     by16  = false;
        bool     m1    = false;
    };
    static const char* ereignisName(Ereignis e);
    /// Ereignis-Rueckruf; ohne ihn kostet jede Stelle nur einen Test.
    void setEventHook(std::function<void(const EreignisInfo&)> f) {
        on_event_ = std::move(f);
        dbg_prev_ = pegelSignatur();
    }
    /**
     * @brief Rueckruf VOR jedem Schritt des U8001 (nicht im Reset/BUSAK/STOP geparkt).
     *
     * Liefert er true, wird der Schritt NICHT ausgefuehrt und @ref advance kehrt sofort
     * zurueck; die Zeit bleibt als Guthaben stehen (Debugger: Halt vor dem Befehl).
     */
    void setStepHook(std::function<bool(const Z8000&)> f) { on_step_ = std::move(f); }
    /**
     * @brief Ein Zugriff auf den Speicher des EM oder ein E/A-Zyklus des U8001
     *        (Debugger: Watchpoints auf `<<seg>>off`, `em:ZELLE` und U8001-Ports).
     *
     * - U8001-Speicher (`by16`, `io` = false): `cycle` wie an den Pins (Status, N/S,
     *   SN, Offset), `cell` = DRAM-Zelle hinter der Segmentweiche.  Wort: `cell`
     *   gerade, `value` = Wort (gerade Zelle = oberes Byte).  Byte: `cell` = die Zelle
     *   des Bytes, `value` = das Byte.
     * - U8001-E/A (`by16`, `io`): `cycle.addr` = Port, `value` = AD0..15 (Wort) bzw. das Byte.
     * - U880 ueber das Fenster (`by16` = false): `addr8` = U880-Adresse, `cell`, Byte.
     *   `wirksam` = false: Schreiben auf eine Seite ohne WE (der Zyklus gehoert der
     *   Karte, geschrieben wird nichts).
     */
    struct Zugriff {
        uint32_t    cell = 0;
        uint16_t    value = 0;
        bool        read = true;
        bool        word = false;
        bool        by16 = false;
        bool        io = false;
        bool        wirksam = true;
        Z8kBusCycle cycle{};
        uint16_t    addr8 = 0;
    };
    /// Zugriffs-Rueckruf; ohne ihn kostet jeder Zugriff nur einen Test.
    void setAccessHook(std::function<void(const Zugriff&)> f) { on_access_ = std::move(f); }
    /// Zeitguthaben des U8001 in U8001-Takten (negativ = Vorlauf).
    double guthabenTakte16() const {
        return double(guthaben_) / double(cfg_.takt_u880_hz);
    }

    // ─── Testhaken ──────────────────────────────────────────────────────────
    /**
     * @brief Paritaetsfehler ausloesen (FF auf der Speicherkarte → /PE = PIO B7 = 0).
     *
     * Paritaetsbits werden nicht nachgebildet; ein Fehler entsteht nur ueber diesen
     * Haken.  Das FF A46 (9000/1) ist ein **bleibender Merker**: sein Takt A43/03 =
     * NAND(RDI, Q) sperrt sich, sobald Q = 0 (Fehler) — erst /PR (Setzeingang) loescht
     * ihn, und /PR = ¬PR · /NMI-ACK (9005/1).  Solange PR (PIO B6) = 1 anliegt, bleibt
     * das FF zurueckgesetzt; eine NMI-Quittung des U8001 loescht es ebenfalls.
     * RDI = NAND(/MRD-16, /MRD-8) (9005/2 A112/08), /MRD-8 nur mit MREQ-8 und damit
     * MEN — Lesezugriffe des U880 ausserhalb des EM takten A46 nicht (G5).
     */
    void injectParityError();

    /**
     * @brief Testhaken: A33 Bit 4 (INT-16) setzen/loeschen, als haette der U8001 es mit
     *        einem OUT geschrieben (A33 Bit 4 -> PIO A32 Port A Bit 4 -> Interrupt des U880).
     *
     * Der Rest von A33 (Ebene Bit 0-2, Segmentwahl, Freigabe A53) und A35 bleiben
     * unveraendert; das Ereignis `A33A35` wird gemeldet (`by16` = falsch).  Dient dem
     * Debugger (`emmsg`), um dem U880-Programm eine Anforderung zu stellen, ohne dass der
     * Kernel auf dem U8001 laeuft.  Das Verhalten der Karte bei U8001-Zugriffen aendert
     * sich nicht.
     */
    void setInt16(bool level);

    // ─── Diagnose (EM1024, em1024mmu/gal/mode_diag.pld) ─────────────────────
    /// Inbetriebnahme-GAL im Sockel MODE: die U8001 steht in jedem Buszyklus mit /DS im WAIT; genau ein
    /// Zyklus wird frei, wenn DGO (B0H Bit 2) sich vom Flip-Flop PH unterscheidet (PH := DGO mit /DS).
    /// Ohne NVI-Zaehler (A53).  Nachgebildet durch Wiederholen des laufenden Befehls vom Anfang: freie
    /// Zyklen liefern beim Wiederholen die gemerkten Daten ohne Nebenwirkung.
    void setStepMode(bool on);
    bool stepMode() const { return diag_; }
    bool ledTest() const  { return led_test_; }
    /// Der Zyklus, in dem die U8001 im Schrittbetrieb steht (valid = sie steht).
    struct Standing {
        bool        valid = false;
        Z8kBusCycle cycle{};
        uint16_t    data = 0;      ///< AD0..15 in der Datenphase (Lesen: was Speicher/Baustein treibt)
    };
    const Standing& standing() const { return standing_; }
    uint32_t        stepCount() const { return steps_done_; }   ///< freigegebene Zyklen seit Reset

    // ─── Fehlereinbau (Testhaken fuer Diagnoseprogramme) ────────────────────
    /// Ein Defekt, wie ihn ein Aufbaufehler erzeugt; die Wirkung bleibt bis clearFaults().
    /// `dbit` n: Datenbit n (0..15, 8..15 = gerade Adresse) klemmt auf 0; `abit` n: Adressleitung n der
    /// Zelle klemmt auf 0; `sg` n: Segmentleitung n klemmt auf 0; `att` n: Attributbit n liest falsch;
    /// `b0h` m: Bits m von B0H lesen invertiert; `pioa0`/`pioa1` m: Bits m von PIO A klemmen; `map`/`prot` n:
    /// Bit n des Mapper-RAM klemmt auf 0; `segtoff`: Verstoesse setzen SEGT nicht; `flt` m: Bits m des
    /// Fehlerworts invertiert; `a33`/`a35`/`st8` m: Bits m klemmen auf 0; `mreg`: RESET16 loescht das
    /// Mapperregister nicht; `mapsys` n: anderer Systemterm in SEGSEL, 0 = keiner (GAL vor 2026-12-23), 1 = nur Befehle
    /// in Segment 0 (Plan 61, GAL bis 2026-12-24), 2 = nur Befehle, 3 = nur Segment 0.  false = unbekannter Name.
    bool setFault(const std::string& name, uint32_t value);
    void clearFaults() { flt_ = Faults{}; }

    // ─── Mapper (Entwurf 52) ────────────────────────────────────────────────
    /// Mapper-Register: Bit 0..3 Kontext, 4 MAPEN, 5 und 7 reserviert (lesen 0), 6 PROTEN.
    static constexpr uint8_t kMapCtx = 0x0F, kMapEn = 0x10, kMapProt = 0x40, kMapMask = 0x5F;
    /// Schutzbyte: Bit 0 V (gueltig), 1 W (beschreibbar), 2 X (Warnzone), 3..7 reserviert.
    static constexpr uint8_t kProtV = 0x01, kProtW = 0x02, kProtX = 0x04;
    bool    mapperPresent() const { return map_present_; }
    /// MA21:MA20 aus B0H Bit 4/3 (Megabyte der nicht abgebildeten Zyklen); ohne 4 MB immer 0.
    uint8_t megabyte() const      { return mb_; }
    /// Physische 4-KB-Seite eines Tabelleneintrags wie an den RAM-Adressen: 10 Bit mit 4 MB, sonst 8 Bit.
    unsigned mapperPage(unsigned index) const {
        const unsigned p = mapperEntry(index);
        return dram_.size() > 0x100000u ? p | (unsigned(mapperProt(index) >> 3 & 3u) << 8) : p;
    }
    uint8_t mapperReg() const     { return map_reg_; }
    bool    mapperEnabled() const { return map_present_ && (map_reg_ & kMapEn); }
    uint8_t mapperEntry(unsigned index) const { return map_sram_.empty() ? 0 : map_sram_[index & 0x1FFF]; }
    uint8_t mapperProt(unsigned index) const  { return prot_sram_.empty() ? 0 : prot_sram_[index & 0x1FFF]; }
    /// Fehlerwort (SIN, jede Portadresse): unteres Byte = Segment << 4 | A15..A12; oberes Byte: Bit 8 = 1,
    /// Bit 9 = R/W (1 = Lesen), Bit 10 = I (Programmraum), Bit 11..13 = PV, PW, PX der Eintrags, Bit 14/15 = 0.
    /// Der LETZTE Verstoss gewinnt; vor dem ersten nach Netz-Ein 0 (auf der Platine undefiniert).
    uint16_t mapperFaultWord() const   { return flt_word_; }
    bool     segtPending() const       { return segt_pending_; }
    /// Index des Abbildungs-SRAM: Kontext(4) | I/D(1) | Segment(4) | A15..A12.
    static unsigned mapperIndex(unsigned ctx, bool instr, unsigned seg, uint16_t off) {
        return ((ctx & 15u) << 9) | (instr ? 0x100u : 0u) | ((seg & 15u) << 4) | (off >> 12);
    }

    // ─── Zustand (Tests, Debugger, spaeter Oberflaeche) ───────────────────────
    const Config& config() const { return cfg_; }
    const Z80PIO& pio() const    { return pio_; }
    bool     mode8() const       { return mode8_; }       ///< 8/16 (A29 Q): 1 = 8-Bit-Mode
    bool     reset16() const     { return reset16_; }     ///< PIO B4 (Pull-up R4:2)
    bool     ramEnabled() const  { return ramen_; }       ///< RAMEN = ¬/RAMEN (PIO B2)
    bool     trq8() const        { return trq8_; }        ///< TRQ8 = ¬/TRQ8 (PIO B5)
    bool     tren() const        { return tren_; }        ///< TREN = ¬µ0 (µ0 nur nach MSET/MREQ aktiv)
    uint8_t  segment() const     { return seg_; }         ///< SG1P:SG0P (PIO B1:B0)
    uint8_t  segmentX() const    { return segx_; }        ///< SG3P:SG2P (nur EM1024, sonst 0)
    bool     parityError() const { return per_ff_; }   ///< FF A46 (Merker, /PE = PIO B7 = 0)
    bool     prLine() const      { return pr_; }       ///< PR (PIO B6): haelt A46 zurueckgesetzt
    /// Vorlast von A53 (A3 fest H, A0..A2 ueber X12).
    uint8_t  a53Ladewert() const { return uint8_t((cfg_.a53_vorlast & 0x0F) | 0x08); }
    bool     ledV1() const       { return ramen_; }       ///< V1 an A17/08 ← RAMEN (A31/10)
    bool     ledV2() const       { return mode8_; }       ///< V2 an A29 /Q: leuchtet im 8-Bit-Mode
    /// Gespeicherter (= geschriebener) Wert der Seite @p page; F0..F3 sind invertiert.
    uint8_t  attribute(int page) const { return attr_[page & 0x0F]; }
    uint8_t  status8() const     { return status8_; }     ///< A36 (→ U8001 AD8–15)
    uint8_t  vector8() const     { return vector8_; }     ///< A34 (→ U8001 AD0–7)
    bool     viPending() const   { return vi_pending_; }  ///< A34 INT aktiv (PIO A3 = 0)
    uint8_t  steuer16() const    { return a33_; }         ///< A33 (vom U8001, RESET16 loescht)
    uint8_t  status16() const    { return status16_; }    ///< A35 (vom U8001)
    /// MRDY: der U880-Zugriff auf @p addr wird von der Karte bestaetigt (= MEN).
    bool     memRdy(uint16_t addr) const { return (men_mask_ >> (addr >> 12)) & 1; }

    /// Rohzugriff auf das DRAM (Zelle 0 .. size()-1), an Abbildung und Schutz vorbei.
    uint32_t size() const { return static_cast<uint32_t>(dram_.size()); }
    uint8_t  peek(uint32_t cell) const { return dram_[cell % dram_.size()]; }
    void     poke(uint32_t cell, uint8_t v) {
        dram_[cell % dram_.size()] = v;
        if (spiegel_) spiegel_->poke(uint32_t(cell % dram_.size()), v);
    }
    /// DRAM-Zelle, die ein U880-Zugriff auf @p addr mit dem jetzigen Zustand traefe.
    uint32_t cellFor(uint16_t addr) const {
        return page_base_[addr >> 12] | (addr & 0x3FFFu);
    }

private:
    void writeA22(uint8_t data);
    void schreibeTor(uint8_t port, uint8_t data);
    void spiegeln(uint16_t addr, bool write, uint8_t data);
    uint8_t readA22() const;
    /// PIO-Ausgaenge neu bewerten (nach jedem Zugriff auf die PIO und nach Reset):
    /// Pins = Ausgangslatch, wo die PIO treibt, sonst H (Pull-ups R4 / offene TTL-Eingaenge).
    void updateFromPio();
    /// Betriebsartensteuerung (§7.4) und PIO-Eingaenge nachziehen.
    void updateMode();
    void einschaltZufall();                      ///< Config::einschalt_saat
    void updatePioInputs();
    void rebuildMap();
    /// Pins aus dem PIO-Ausgang B ableiten (ohne Rueckwirkung auf die CPU).
    void pinsFromPio();
    /// RESET16/µI/STOP/BUSRQ an den U8001 legen.
    void pinsToCpu();
    // U8001-Busrueckrufe
    /// Segmentnummer, die die Segmentweiche A42 liefert (4 Bit; Modus 0/1 nur 0..3).
    uint32_t segment16(const Z8kBusCycle& c) const;
    /// Mapper: gehoert der Zyklus in den Abbildungspfad (Option, MAPEN, Speicherstatus 8..D)?  Normalbetrieb immer,
    /// Systembetrieb immer ausser im Tabellenfenster (SN6 = 1); SN4/SN5 gehen nicht ein (GAL SEGSEL: MAPACT,
    /// mutos8k em1024mmu/doc/segsel_systemdaten.md, 2026-12-24).
    bool mapTranslates(const Z8kBusCycle& c) const {
        if (!map_present_ || !(map_reg_ & kMapEn) || uint8_t(c.st) < 8 || uint8_t(c.st) > 0xD) return false;
        if (!c.system) return true;
        if (c.seg & 0x40) return false;
        if (flt_.map_sys < 0) return true;
        const bool seg0 = (c.seg & 0x0F) == 0, befehl = c.isInstructionFetch();
        return (flt_.map_sys == 1 && befehl && seg0) || (flt_.map_sys == 2 && befehl) || (flt_.map_sys == 3 && seg0);
    }
    /// Tabellenfenster: Systembetrieb, Speicherzyklus mit SN6 = 1 (Segment 64..127) -> SRAMs statt Speicher.
    bool mapWindow(const Z8kBusCycle& c) const {
        return map_present_ && c.system && (c.seg & 0x40) && uint8_t(c.st) >= 8 && uint8_t(c.st) <= 0xD;
    }
    unsigned mapIndex(const Z8kBusCycle& c) const {
        return mapperIndex(map_reg_ & kMapCtx, c.isInstructionFetch(), segment16(c), c.addr);
    }
    /// Zelle hinter der Abbildung.  MA20/MA21 = Schutzbyte Bit 3/4 (die Schutztabelle treibt nur in abgebildeten Zyklen);
    /// mit 1 MB fallen sie durch das Modulo weg.
    uint32_t mappedCell(uint8_t page, uint8_t prot, uint16_t addr) const {
        return ((uint32_t(prot >> 3 & 3u) << 20) | (uint32_t(page) << 12) | (addr & 0x0FFFu)) % uint32_t(dram_.size());
    }
    /// Zelle samt Schutzpruefung; false = Zugriff unterdrueckt.  Meldet Verstoesse (SEGT, Latch).
    bool mapResolve(const Z8kBusCycle& c, bool write, uint32_t& cell);
    uint16_t mapWinRead(const Z8kBusCycle& c) const;
    void     mapWinWrite(const Z8kBusCycle& c, uint16_t v);
    uint16_t mapperRead(const Z8kBusCycle& c);
    void     mapperWrite(const Z8kBusCycle& c, uint16_t v);
    uint16_t read16(const Z8kBusCycle& c);
    uint16_t read16Io(const Z8kBusCycle& c);   ///< alles ausser Speicher
    // Schrittbetrieb
    int      stepDiag();                                   ///< ein Befehl; 0 = die U8001 steht
    uint16_t diagRead(const Z8kBusCycle& c);
    void     diagWrite(const Z8kBusCycle& c, uint16_t v);
    uint16_t peek16(const Z8kBusCycle& c) const;           ///< Lesedaten ohne Nebenwirkung
    struct Faults {
        uint32_t cell_and = ~0u;                           ///< Adress-/Segmentleitungen
        uint16_t data_and = 0xFFFF, a33_and = 0xFF, a35_and = 0xFF, st8_and = 0xFF, flt_xor = 0;
        uint8_t  att_xor = 0, b0h_xor = 0, pa_and = 0xFF, pa_or = 0, map_and = 0xFF, prot_and = 0xFF;
        bool     segt_off = false, mreg_stuck = false;
        int      map_sys = -1;               ///< Systemterm von MAPACT: -1 = richtig, sonst siehe setFault
    } flt_;
    uint32_t dramCell(uint32_t cell) const { return cell & flt_.cell_and; }
    void     write16(const Z8kBusCycle& c, uint16_t v);
    void     stapelZyklus();
    // Debug
    void emit(Ereignis e, uint16_t addr, uint16_t value, bool by16) {
        if (on_event_) on_event_(EreignisInfo{e, addr, value, by16 || im_schritt16_, im_m1_});
    }
    void meldeZugriff(const Zugriff& z) { if (on_access_) on_access_(z); }
    uint8_t pegelSignatur() const;
    void    pegelMelden();
    std::function<void(const EreignisInfo&)> on_event_;
    std::function<bool(const Z8000&)>        on_step_;
    std::function<void(const Zugriff&)>      on_access_;
    uint8_t dbg_prev_ = 0;
    bool    im_schritt16_ = false;   ///< advance(): gerade im Schritt des U8001
    bool    im_m1_ = false;          ///< onU880M1(): FF A29 kippt vom M1
    EmSpiegel* spiegel_ = nullptr;   ///< Netzmodell im Schatten (Entwurf 53)

    K1520Bus& bus_;
    Config    cfg_;
    Z80PIO    pio_{"EM PIO-A32"};
    std::vector<uint8_t> dram_;

    std::array<uint8_t, 16>  attr_{};        ///< A22, gespeicherte Werte (4 Bit)
    std::array<uint32_t, 16> page_base_{};   ///< DRAM-Basis je Seite (ohne AB13..0)
    uint16_t men_mask_  = 0;   ///< Bit n: Seite n uebernimmt (MEN)
    uint16_t we_mask_   = 0;   ///< Bit n: Seite n beschreibbar (WE)
    uint8_t  last_mem_page_ = 0;  ///< fuer A22Lesart::LetzterSpeicherzugriff

    // PIO B (Pins)
    uint8_t seg_      = 3;
    uint8_t segx_     = 0;      ///< SG3P:SG2P (EM1024, Zusatzlatch; System-/RESET loescht)
    uint8_t mb_       = 0;      ///< MA21:MA20 = B0H Bit 4:3 (nur mit 4 MB gesetzt; System-/RESET loescht)
    bool    ramen_    = false;
    bool    reset16_  = true;
    bool    trq8_     = false;
    bool    pr_       = true;
    bool    stop_     = false;  ///< STOP am U8001 (PIO B3 = /STOP = 0)
    // Betriebsartensteuerung
    bool    mode8_    = true;   ///< FF A29
    bool    tren_     = false;  ///< ¬µ0; µ0 setzt nur MSET des U8001
    bool    busak_    = false;  ///< BUSAK' vom U8001
    bool    m1_setzt_a29_ = false;  ///< /S und /R inaktiv ⇒ naechster M1 setzt A29
    // Register
    uint8_t a33_      = 0;
    uint8_t status8_  = 0;
    uint8_t vector8_  = 0;
    bool    vi_pending_ = false;
    uint8_t status16_ = 0;      ///< nach Netz-Ein unbestimmt
    bool    per_ff_   = false;

    uint8_t pio_a_in_ = 0xFF;
    uint8_t pio_b_in_ = 0xFF;

    // 16-Bit-Seite
    Z8000   u8k_;
    int64_t guthaben_ = 0;      ///< Zeitguthaben des U8001 in (U880-Takt × f16) − (U8001-Takt × f8)
    uint8_t a53_      = 11;     ///< Einzelbefehlszaehler
    /// Selbsthaltekreis A54 (zwei NOR 7402): A33 Bit 3 = 1 gibt frei (Q10 = H ⇒ LOAD
    /// inaktiv, A53 zaehlt jeden Stapelzugriff), die NVI-Quittung laedt A53 und haelt ihn
    /// geladen (Q10 = L), sofern Bit 3 dann 0 ist.  RESET16 wirkt auf beide nicht.
    bool    a54_zaehlt_ = false;

    // Mapper (nur EM1024 mit Config::mapper)
    bool    map_present_ = false;
    uint8_t map_reg_     = 0;                  ///< RESET16 loescht
    std::vector<uint8_t> map_sram_;            ///< 8192 Eintraege: physische 4-KB-Seite
    std::vector<uint8_t> prot_sram_;           ///< 8192 Eintraege: V/W/X
    bool     segt_pending_ = false;            ///< SEGT-Latch (bis zur Quittung Status 0100)
    uint16_t flt_word_  = 0;                   ///< Fehlerlatch (2 x 574)

    // Diagnose
    bool     led_test_ = false;
    bool     diag_     = false;
    bool     dgo_ = false, ph_ = false;
    bool     diag_wait_ = false;               ///< die U8001 steht; nichts zu rechnen
    std::vector<uint16_t> diag_log_;           ///< Daten der freien Zyklen des laufenden Befehls
    size_t   diag_pos_ = 0;
    bool     diag_in_step_ = false;
    Standing standing_{};
    uint32_t steps_done_ = 0;
};
