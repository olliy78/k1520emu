/**
 * @file k2526.h
 * @brief K2526 ZRE – Zentrale Recheneinheit (CPU card) emulation.
 *
 * Emulates the K2526 CPU card for the Robotron K1520/A5120 system.
 * The physical card contains two Z80 CPUs (ZVE1 main, ZVE2 DMA), a 1 KB
 * boot EPROM, a Z80 PIO (BS-PIO, Q301), a Z80 CTC (Q302), U-Bus keyboard/
 * lamp interface logic, and the Q240 Speicher-/E/A-Schutz (memory/IO
 * protection logic).
 *
 * ZVE1 is owned by this class (cpu_ member) and exposed via
 * cpuStep()/cpuReset()/cpuInterrupt() etc.  ZVE2 is a fully emulated Z80
 * DMA-CPU (zve2_ member) that shares the K1520 bus with ZVE1.  While
 * /BUSRQ is asserted and ZVE2 is not in reset, the run loop calls
 * zve2Step() to execute DMA transfer code.
 *
 * I/O port assignment (AB7–AB4 = 0, base 0x00, range 0x00–0x0F):
 * @code
 *   00H W  /INT-BS trigger: asserting OS-level-change interrupt via BS-PIO B1
 *   01H R  /UCS2: keyboard valid flag (U-Bus)
 *   02H W  /RES-SPA: memory-protect violation reset (clears SPS-Ind / NMI)
 *   03H W  /UCS4: error lamp control (U-Bus)
 *   04H W  /RES-ZVE2: DMA-CPU reset (bit0=0 → reset; bit0=1 → run from PC=0)
 *   05H W  /UCS3: status lamp control (U-Bus)
 *   06H R  /UCS1: keyboard scan code (U-Bus)
 *   07H —  reserved
 *   08H R/W  BS-PIO Port A data
 *   09H R/W  BS-PIO Port A control
 *   0AH R/W  BS-PIO Port B data
 *   0BH R/W  BS-PIO Port B control
 *   0CH R/W  CTC channel 0
 *   0DH R/W  CTC channel 1
 *   0EH R/W  CTC channel 2
 *   0FH R/W  CTC channel 3
 * @endcode
 *
 * BS-PIO (Q301) port directions (Mode 3 – Bit Control):
 * @code
 *   Port A direction 0x7F: bit7 = output (MEMDI1/2), bits 6–0 = inputs
 *     A0 /M1      – single-step trigger (input)
 *     A1 /SUE     – supply voltage monitor (input)
 *     A2 /NMI     – NMI source (input, driven by Q240 on violation)
 *     A3 SPS-Ind  – memory-protect violation indicator (input, from Q240)
 *     A4 /EBF     – single-step end (input)
 *     A5 /WR      – memory test WR signal (input, Strobe: nur waehrend eines
 *                   ZVE1-Schreibzyklus aktiv-LOW → pulseWriteStrobe())
 *     A6 /RDY     – memory/peripheral ready (input)
 *     A7 MEMDI1/2 – memory-disable output (active high) auf die Rueckverdrahtung
 *                   (Koppelbus MEMDI1/2), NICHT auf Bus-/MEMDI → onMemdi12()
 *   Port B (mixed):
 *     B0 /LD-ROM    – boot ROM control (output): 1=ROM active, 0=ROM disabled
 *     B1 /INT-BS    – OS-level change request (input from external latch)
 *     B2 /SPS-ESR   – memory-protect table write enable (output to Q240)
 *     B3 /WAIT-ZVE2 – WAIT signal for ZVE2 DMA-CPU (output, active low)
 *     B4 /SA        – Sonderausgang: system power-off request (output)
 *     B5–B7 Config  – hardware bridge readout (input)
 * @endcode
 *
 * /LD-ROM polarity:
 *   B0 = 1 (pull-up at power-on) → ROM mapped at 0x0000–0x03FF (read-only)
 *   B0 = 0 (BIOS writes this)   → ROM unmapped; 0x0000 accessible as RAM
 *
 * Q240 Memory Protection:
 *   The Q240 chip divides the 64 KB address space into 1024 segments of
 *   64 bytes each.  Each segment has independent read-protect (bit 1) and
 *   write-protect (bit 0) flags stored in the Q240's internal 1 KB SRAM.
 *   When /SPS-ESR (B2) is asserted (active low), CPU memory writes go to
 *   the protection table instead of actual memory; when inactive, normal
 *   accesses are checked against the table.  A violation sets SPS-Ind
 *   (BS-PIO A3) and triggers NMI.  /RES-SPA (port 02H) clears the indicator.
 *
 * Interrupt priority within the K2526 card (combined into one chain):
 *   External IEI → CTC (higher priority) → BS-PIO → External IEO
 *
 * @see doc/design/03_k2526_zre.md
 * @author Olaf Krieger
 * @date 2024–2025
 * @license MIT License
 */

#pragma once
#include "core/cards/k2526/ubus_geraet.h"
#include "core/bus/k1520_bus.h"
#include "core/primitives/z80.h"
#include "core/primitives/z80_pio.h"
#include "core/primitives/z80_ctc.h"
#include "core/primitives/eprom_device.h"
#include "core/cards/k2526/rom_data.h"
#include "core/cards/k2526/laderom_v06_data.h"
#include "core/cards/k2526/laderom_v09_1_data.h"
#include "core/cards/k2526/laderom_ul4_data.h"
#include "core/cards/k2526/laderom_bc25_lr3_data.h"
#include "core/cards/k2526/laderom_bc25_lr1_data.h"
#include <array>
#include <cstdint>
#include <functional>

/**
 * @class MemIOProtect
 * @brief Q240 Speicher-/E/A-Schutz der K2526 (Originalschaltung Abschn. 6.11, Bauelement A19).
 *
 * Das Schutz-RAM A19 hat 1024 x 1 Bit: ein Bit je 64-Byte-Segment des 64-KB-Raums
 * (Index = Adresse >> 6).  "1" = Bereich 1 (Betriebssystem, geschuetzt),
 * "0" = Bereich 2 (Anwender).
 *
 * Zwei Zustaende, gewaehlt durch BS-PIO B2 = /SPS-ESR:
 * @code
 *   B2 = 1 (Einschalt-/Reset-Zustand, "Schreiben"):
 *     Schutzfunktionen unwirksam, der Speicher arbeitet normal.  Bei JEDEM
 *     ZVE1-Speicherzugriff (Lesen, Schreiben, Opcode-/Operandabruf) wird das
 *     Schutz-RAM an Index (A >> 6) mit AB0 beschrieben (/CS ist low).
 *   B2 = 0 ("scharf"):
 *     Das FF "Befehlsaufruf" haelt den Bereich des laufenden Befehls (gesetzt mit
 *     dem M1 des Befehls aus dem Schutz-RAM).  Lesen wird nie beeinflusst.
 *     - Schreiben eines Anwender-Befehls (Bereich 2) in ein Bereich-1-Segment:
 *       /MEMDI = 0, der Schreibzugriff findet nicht statt, FF "SPS-Indikator"
 *       wird gesetzt (BS-PIO A3, aktiv LOW).
 *     - Jeder E/A-Befehl eines Anwender-Befehls: NMI (BS-PIO A2 bleibt high).
 * @endcode
 *
 * Zugriffe der ZVE2 (DMA, /BAO) und Refresh sind von der Schaltung ausgenommen und
 * laufen gar nicht durch diese Klasse.  /RESET loescht die FFs und stellt B2 = 1 ein,
 * das Schutz-RAM behaelt seinen Inhalt (reset()).
 *
 * @see K2526::handleSPSViolation(), doc/merkposten/a5120_alt.md (Q240)
 */
class MemIOProtect {
public:
    /// Anzahl der 64-Byte-Segmente im 64-KB-Raum.
    static constexpr int SEGMENTS = 1024;

    /// B2 = /SPS-ESR: true = B2 high = Schutz-RAM beschreibbar, Schutz unwirksam.
    void setProgrammieren(bool b2_high) { programmieren_ = b2_high; }
    bool programmieren() const { return programmieren_; }
    /// B2 low: Speicher- und E/A-Schutz scharf.
    bool scharf() const { return !programmieren_; }

    /// Schutz-RAM beschreiben: Index (addr >> 6) := AB0 (nur bei B2 = 1 aufzurufen).
    void programmiere(uint16_t addr) { tab_[addr >> 6] = addr & 1; }

    /// Schutz-RAM-Bit des Segments von @p addr: true = Bereich 1 (Betriebssystem).
    bool bereich1(uint16_t addr) const { return tab_[addr >> 6] != 0; }

    /// FF "Befehlsaufruf": Bereich des laufenden Befehls (M1-Adresse), true = Bereich 1.
    void befehlsaufruf(uint16_t m1_addr) { befehl_bereich1_ = bereich1(m1_addr); }
    void setBefehlBereich1(bool b) { befehl_bereich1_ = b; }
    bool befehlBereich1() const { return befehl_bereich1_; }

    /// Wuerde /MEMDI = 0 gebildet (Schreibzyklus nach @p addr)?  Nur bei scharf, Befehl
    /// aus Bereich 2, Ziel Bereich 1 und solange das SPS-Indikator-FF nicht steht
    /// (Rueckkopplung A34/9 -> A33/9 hebt /MEMDI = 0 nach der ersten Verletzung auf).
    bool schreibenGesperrt(uint16_t addr) const {
        return !programmieren_ && !befehl_bereich1_ && !sps_ind_ && bereich1(addr);
    }

    /// E/A-Befehl aus Bereich 2 bei scharfem Schutz = unerlaubt (-> NMI).
    bool eaUnerlaubt() const { return !programmieren_ && !befehl_bereich1_; }

    /// FF "SPS-Indikator" (Merkmal unerlaubter Speicherzugriff), loeschbar mit /RES-SPA.
    void setViolation() { sps_ind_ = true; }
    void resetViolation() { sps_ind_ = false; }
    bool isSPSViolation() const { return sps_ind_; }

    /// /RESET: FFs loeschen, B2 = 1; der RAM-Inhalt (tab_) bleibt.
    void reset() {
        sps_ind_         = false;
        programmieren_   = true;
        befehl_bereich1_ = false;
    }

    /// Schutz-RAM loeschen (nur Tests; Hardware: Inhalt nach Netz-Ein undefiniert).
    void loescheTabelle() { tab_.fill(0); }

private:
    std::array<uint8_t, SEGMENTS> tab_{};  ///< A19: je Segment 0/1
    bool programmieren_   = true;   ///< B2 = 1
    bool befehl_bereich1_ = false;  ///< FF Befehlsaufruf
    bool sps_ind_         = false;  ///< FF SPS-Indikator
};

/**
 * @class K2526
 * @brief Emulation of the K2526 ZRE (Zentrale Recheneinheit) CPU card.
 *
 * Features:
 * - Boot EPROM (1 KB, 0x0000–0x03FF), disabled by BS-PIO Port B bit 0 (/LD-ROM)
 * - BS-PIO (Q301): controls MEMDI1/2 (Port A bit 7), /INT-BS (B1 input),
 *   /SPS-ESR (B2 output), /WAIT-ZVE2 (B3 output), /SA (B4 output), and
 *   hardware-bridge readout (B5–B7 inputs)
 * - CTC (Q302): 4-channel timer, baud-rate source; ZC/TO2 feeds CLK/TRG3
 * - ZVE1: main Z80 CPU; accesses memory via Q240 protection check
 * - ZVE2: second Z80 DMA-CPU, shares the K1520 bus with ZVE1; stalled by
 *   /WAIT-ZVE2 (B3) and held in reset by port 0x04 bit0=0
 * - Q240 (MemIOProtect): 1024 x 1 bit protection RAM (B2=1 programs via AB0, B2=0 arms); violation sets SPS-Ind
 *   SPS-Ind (BS-PIO A3) and asserts NMI; /RES-SPA (port 02H) clears it
 * - U-Bus registers: keyboard scan-code / valid-flag inputs, lamp outputs
 * - InterruptSlave: combined CTC → BS-PIO daisy-chain for the K1520 interrupt system
 *
 * ZVE2 DMA protocol:
 *   Port 0x04 (/RES-ZVE2, active-low): writing bit0=0 holds ZVE2 in reset,
 *   writing bit0=1 releases ZVE2 (starts/resumes from PC=0).
 *   BS-PIO B3 (/WAIT-ZVE2, active-low): writing B3=0 stalls ZVE2 (zve2Step()
 *   returns 0), B3=1 resumes ZVE2.
 *   While bus_.isBUSRQ() is true and ZVE2 is not in reset and not waiting,
 *   the A5120Machine run loop calls zve2Step() instead of afs_.dmaUpdate().
 *   ZVE2 shares all memory and I/O with ZVE1 (same bus_ callbacks).
 *
 * Q240 protection (MemIOProtect spa_), s. dort: B2=1 programmiert das Schutz-RAM
 *   ueber AB0 jedes ZVE1-Speicherzugriffs, B2=0 schaltet den Schutz scharf.  ZVE2
 *   (DMA) ist ausgenommen.
 *
 * Typical usage:
 * @code
 *   K1520Bus bus;
 *   K2526 zre(bus);
 *   zre.attachToBus(bus);   // register I/O ports 0x00–0x0F
 *   zre.powerOn();           // map boot ROM at 0x0000–0x03FF
 *   // in run loop:
 *   zre.clockTick();         // advance CTC
 * @endcode
 */
class K2526 : public BusDevice, public InterruptSlave {
public:
    /** @brief Hardware configuration (bridge settings, fixed I/O base). */
    /**
     * @brief Gesteckte Lade-ROM-Fassung (doc/a5120_alt/laderom.md, AP A0/A7).
     *
     * - `V09_2` — `doc/EPROMS/zre.rom` (Vorgabe, bitgleich zu bisher): liest Zylinder 0,
     *             4×128 B, Einsprung 0437H — CP/A, UDOS, SCPX.
     * - `V09_1` — `doc/EPROMS/K2526/laderom_v09_1.bin`: wie V0.9_2, nur kuerzere
     *             Zeitgrenze (5 statt 16 Indexpulse) und 8 statt 9 Schrittschleifen.
     * - `V06`   — `doc/EPROMS/K2526/laderom_v06.bin`: anderes Programm — liest
     *             **Zylinder 1**, 6×128 B, Einsprung 042EH; startet die BCU-880-Disketten
     *             „SYL auf Spur 1“ (AP A7).
     * - `UL4`   — `doc/EPROMS/K2526/laderom_ul4_gide.bin` (K2526UL4, Klaus Wilfling 2018): Diskette
     *             wie V0.9_2, danach **GIDE** (Basis D0H, Systemspuren des ersten Laufwerks), sonst `BOOT > X`;
     *             Kassettenboot entfernt, Initialisierung der Farb-BWS (Heiko Poppe).
     */
    enum class Laderom { V09_2 = 0, V09_1 = 1, V06 = 2, UL4 = 3,
                         BC25_LR3 = 4,     ///< BC25, K5126, 5,25" (doc/EPROMS/K5126/)
                         BC25_LR1 = 5 };   ///< BC25, K5126, 8"

    /// ROM-Inhalt einer Fassung (eingebettete Abzuege, `tools/eprom_to_h.py`).
    static const uint8_t (&laderomDaten(Laderom l))[1024] {
        switch (l) {
            case Laderom::V09_1: return ZRE_LADEROM_V09_1;
            case Laderom::V06:   return ZRE_LADEROM_V06;
            case Laderom::UL4:   return ZRE_LADEROM_UL4;
            case Laderom::BC25_LR3: return ZRE_LADEROM_BC25_LR3;
            case Laderom::BC25_LR1: return ZRE_LADEROM_BC25_LR1;
            case Laderom::V09_2: break;
        }
        return ZRE_BOOT_ROM;
    }

    struct A5120Config {
        uint8_t io_base        = 0x00;   ///< I/O base address (fixed 0x00 in A5120)
        uint8_t config_bridges = 0x00;   ///< BS-PIO B5–B7 hardware bridge encoding
        Laderom laderom        = Laderom::V09_2;  ///< gestecktes Lade-ROM (Vorgabe zre.rom)
    };

    /// Gesteckte Lade-ROM-Fassung (A5120Config::laderom).
    Laderom laderom() const { return cfg_.laderom; }

    /**
     * @brief Construct a K2526 with default A5120 configuration.
     * @param bus K1520 system bus reference (must outlive this object)
     */
    explicit K2526(K1520Bus& bus);

    /**
     * @brief Construct a K2526 with explicit configuration.
     * @param bus K1520 system bus reference
     * @param cfg Hardware bridge/base configuration
     */
    K2526(K1520Bus& bus, const A5120Config& cfg);

    // ─── BusDevice interface (I/O ports 0x00–0x0F) ────────────────────────

    /**
     * @brief Handle an IN instruction to a K2526 I/O port.
     *
     * Dispatches to U-Bus registers (0x00–0x07), BS-PIO (0x08–0x0B),
     * or CTC (0x0C–0x0F).
     *
     * @param port Relative port number (0x00–0x0F)
     * @return Data byte read from the selected sub-device
     */
    uint8_t     ioRead(uint8_t port) override;

    /**
     * @brief Handle an OUT instruction to a K2526 I/O port.
     *
     * Dispatches to U-Bus registers (0x00–0x07), BS-PIO (0x08–0x0B),
     * or CTC (0x0C–0x0F).  Writing to BS-PIO Port B (0x0A) updates
     * the ROM enable state and MEMDI signal.
     *
     * @param port Relative port number (0x00–0x0F)
     * @param data Byte written by CPU
     */
    void        ioWrite(uint8_t port, uint8_t data) override;

    /**
     * @brief Return the device name.
     * @return "K2526"
     */
    const char* deviceName() const override { return "K2526"; }

    // ─── InterruptSlave interface (CTC → BS-PIO daisy-chain) ──────────────

    /**
     * @brief Set /IEI from the upstream interrupt chain.
     *
     * Propagates the IEI signal through the internal CTC → BS-PIO chain.
     *
     * @param iei true when this card is enabled by the upstream device
     */
    void    setIEI(bool iei) override;

    /**
     * @brief Get /IEO to pass to the downstream device.
     *
     * Returns false (blocking) if CTC or BS-PIO has a pending interrupt
     * that is currently being serviced; otherwise passes through.
     *
     * @return true to pass interrupt downstream, false to block chain
     */
    bool    getIEO() const override;

    /**
     * @brief Check whether this card has a pending interrupt.
     * @return true if CTC or BS-PIO has an un-acknowledged interrupt
     */
    bool    hasInterrupt() const override;

    /**
     * @brief Return the active interrupt vector (Z80 Mode 2).
     * @return Interrupt vector from the highest-priority pending source
     */
    uint8_t getVector() const override;

    /**
     * @brief Propagate RETI to the internal interrupt chain.
     *
     * Clears the Interrupt Under Service (IUS) flag in CTC or BS-PIO
     * so that the next lower-priority interrupt can be acknowledged.
     */
    void    onRETI() override;
    bool    inService() const override { return ctc_.inBedienung() || bs_pio_.inBedienung(); }

    /// @brief Anfordernder Baustein (Debugger): System-CTC oder BS-PIO.
    const char* intDeviceName() const override {
        if (ctc_.hasInterrupt())    return "K2526 CTC";
        if (bs_pio_.hasInterrupt()) return "K2526 BS-PIO";
        return "K2526";
    }

    // ─── Lifecycle ─────────────────────────────────────────────────────────

    /**
     * @brief Register this card's I/O ports on the bus.
     *
     * Registers 16 ports (0x00–0x0F) on the provided bus.
     * Sets up the BS-PIO Port A and Port B output callbacks.
     * Must be called before powerOn().
     *
     * @param bus K1520 system bus to register on
     */
    void attachToBus(K1520Bus& bus);

    /**
     * @brief Perform power-on initialisation (enable boot ROM).
     *
     * Maps the 1 KB EPROM at 0x0000–0x03FF on the bus.
     * Sets rom_enabled_ = true.  Call this at system power-on and again
     * on every system reset to re-enable the boot ROM.
     */
    void powerOn();

    /**
     * @brief Advance CTC timers by @p ticks system clock cycles.
     *
     * Call once per CPU step with the number of T-states the instruction took,
     * so the prescaler counts real clock cycles (not instructions).
     * Drives the CTC channels for baud-rate generation and timer interrupts.
     *
     * @param ticks Number of system clock cycles to advance (default 1).
     */
    /// @return true, wenn der CTC in diesem Fenster eine ZC/TO-Flanke erzeugte
    ///         (→ Aufrufer markiert die Interrupt-Chain dirty).
    bool clockTick(int ticks = 1);

    // ─── State queries ─────────────────────────────────────────────────────

    /**
     * @brief Query whether the boot ROM is currently mapped.
     *
     * true  → EPROM is registered on the bus at 0x0000–0x03FF.
     * false → EPROM is unmapped; reads from 0x0000 reach the K3526 RAM.
     *
     * @return Current /LD-ROM enable state
     */
    bool isRomEnabled() const { return rom_enabled_; }

    /**
     * @brief Force the boot-ROM mapping on/off directly (idempotent).
     *
     * Normally driven by BS-PIO Port B bit0 (/LD-ROM). Exposed so a snapshot
     * RESTORE (A5120Machine::restoreState) can reproduce the ROM-mapping state —
     * essential for resuming a saved state into a freshly powered machine where
     * the ROM is still mapped.
     */
    void setRomMapped(bool mapped) {
        if (mapped == rom_enabled_) return;
        rom_enabled_ = mapped;
        if (mapped) bus_.registerMem(&rom_, 0x0000, 1024);
        else        bus_.unregisterMem(&rom_);
    }

    // ─── Sub-chip accessors ─────────────────────────────────────────────────

    /**
     * @brief Return a reference to the main CPU (ZVE1 / U880D).
     *
     * The Z80 (ZVE1) is physically on the K2526 card.  Exposed for:
     *   - A5120Machine run loop (step, interrupt delivery)
     *   - Unit tests that inspect CPU register state
     *   - Trace callbacks (cpu().traceCallback = ...)
     *
     * @return Reference to the internal Z80 instance
     */
    Z80&       cpu()       { return cpu_; }
    const Z80& cpu() const { return cpu_; }

    /**
     * @brief Execute one Z80 instruction (ZVE1 step).
     * @return Number of T-cycles consumed by the instruction
     */
    int      cpuStep()                { spa_.befehlsaufruf(cpu_.PC); return cpu_.step(); }  // M1: FF "Befehlsaufruf"

    /**
     * @brief Reset ZVE1 to address 0x0000.
     *
     * Called on /RESET or at power-on (after powerOn() enables the boot ROM).
     */
    void     cpuReset()               { cpu_.reset(); }

    /**
     * @brief Deliver a maskable interrupt (INT) to ZVE1.
     * @param vec Interrupt vector byte (combined with I register in Mode 2)
     */
    void     cpuInterrupt(uint8_t v)  { cpu_.interrupt(v); }

    /**
     * @brief Deliver a non-maskable interrupt (NMI) to ZVE1.
     */
    void     cpuNMI()                 { cpu_.nmi(); }

    /**
     * @brief Read ZVE1's interrupt-enable flag 1 (IFF1).
     * @return true when ZVE1 will accept a maskable interrupt
     */
    bool     cpuIFF1()  const         { return cpu_.IFF1; }
    /// IFF1 und nicht unmittelbar nach `EI` (Z80::ei_schatten).
    bool     cpuInterruptAnnehmbar() const { return cpu_.interruptAnnehmbar(); }

    /**
     * @brief Read ZVE1's current program counter (for diagnostics).
     * @return Current PC value
     */
    uint16_t cpuPC()    const         { return cpu_.PC; }
    uint16_t cpuSP()    const         { return cpu_.SP; }

    /**
     * @brief Return a reference to the BS-PIO (Q301).
     *
     * Used by A5120Machine to wire the CTC ZC/TO2 → CLK/TRG3 connection
     * and by unit tests to inspect internal PIO state.
     *
     * @return Reference to the internal Z80PIO instance
     */
    Z80PIO& bsPio() { return bs_pio_; }
    /** @brief const overload (snapshot serialisation from a const machine). */
    const Z80PIO& bsPio() const { return bs_pio_; }

    /**
     * @brief Return a reference to the CTC (Q302).
     *
     * Used by A5120Machine to wire the Koppelbus ZC/TO signal and by
     * unit tests to inspect CTC timer state.
     *
     * @return Reference to the internal Z80CTC instance
     */
    Z80CTC& ctc()   { return ctc_; }
    /** @brief const overload (snapshot serialisation from a const machine). */
    const Z80CTC& ctc() const { return ctc_; }

    // ─── ZVE2 DMA-CPU interface ────────────────────────────────────────────

    /**
     * @brief Execute one ZVE2 instruction (DMA-CPU step).
     *
     * Called by the A5120Machine run loop while /BUSRQ is asserted and
     * ZVE2 is not in reset and not waiting (/WAIT-ZVE2 inactive).
     * Returns 0 without executing if /WAIT-ZVE2 is active (BS-PIO B3=0).
     * ZVE2 shares the K1520 bus with ZVE1.
     *
     * @return Number of T-cycles consumed, or 0 if ZVE2 is in WAIT state
     */
    int  zve2Step() { return zve2_wait_ ? 0 : zve2_.step(); }

    /**
     * @brief Start ZVE2 from PC=0000H out of the reset state.
     *
     * Used when /BUSRQ is asserted while ZVE2 is still reset (OUT(04) bit0=0).
     * The loaded OS-loader's data-area read path poises ZVE2 by writing its DMA
     * routine entry to [0x0000] and resetting ZVE2 (bit0=0), then triggers /STR;
     * the resulting /BUSRQ is what makes ZVE2 run from PC=0 (fetching the
     * *current* [0x0000]) — there is no separate bit0=1 start in that path.
     * Resets PC to 0, clears the reset latch and any /WAIT-ZVE2 so the run loop
     * begins stepping ZVE2 immediately.
     */
    void zve2StartFromReset() { zve2_.reset(); zve2_reset_ = false; zve2_wait_ = false; }

    /**
     * @brief Check whether ZVE2 is held in reset.
     *
     * @return true if ZVE2 is in reset (port 0x04 bit0 = 0)
     */
    bool isZVE2InReset() const { return zve2_reset_; }

    /**
     * @brief Ausgang MEMDI1/2 (BS-PIO Port A Bit7) — Rueckverdrahtung, nicht Bus-/MEMDI.
     *
     * Die Maschine verdrahtet ihn mit Koppelbus `memdi1/2`; darauf hoeren nur
     * K3526-Gruppen, die dorthin gebrueckt sind (`memdi_source = true`).  Frueher trieb
     * A7 faelschlich die Bus-Leitung /MEMDI (doc/design/17_a5120_16.md §3 S1).
     * @param cb wird bei jeder Ausgabe an Port A mit dem Pegel von A7 gerufen
     *           (true = MEMDI1/2 aktiv)
     */
    void onMemdi12(std::function<void(bool)> cb) { memdi12_cb_ = std::move(cb); }
    /** @brief Aktueller Zustand von MEMDI1/2 (BS-PIO A7). */
    bool memdi12() const { return memdi12_; }

    /**
     * @brief Check whether ZVE2 is stalled by /WAIT-ZVE2.
     *
     * BS-PIO B3=0 (/WAIT-ZVE2 asserted) prevents ZVE2 from executing
     * instructions.  The OS uses this to synchronize bus access with ZVE2.
     *
     * @return true if /WAIT-ZVE2 is asserted (ZVE2 stalled)
     */
    bool isZVE2Waiting() const { return zve2_wait_; }

    /**
     * @brief Direct access to ZVE2 for unit tests.
     * @return Reference to the ZVE2 Z80 instance
     */
    Z80& zve2() { return zve2_; }

    /**
     * @brief Const access to ZVE2 (diagnostics / boot tracing).
     * @return Const reference to the ZVE2 Z80 instance
     */
    const Z80& zve2() const { return zve2_; }

    /**
     * @brief Current program counter of the ZVE2 DMA-CPU.
     * @return ZVE2 PC value
     */
    uint16_t zve2PC() const { return zve2_.PC; }

    /**
     * @brief Install a per-instruction trace callback on ZVE2.
     *
     * Fires for every ZVE2 instruction executed by zve2Step().  Used by the
     * boot-trace tool to follow the DMA program (which is otherwise invisible
     * because it runs only while /BUSRQ is asserted).
     *
     * @param cb Callback invoked with the ZVE2 Z80 state before each step
     */
    void setZVE2TraceCallback(std::function<void(const Z80&)> cb) {
        zve2_.traceCallback = std::move(cb);
    }

    // ─── Q240 Memory Protection interface ─────────────────────────────────

    /**
     * @brief Check whether a Q240 memory-protection violation is pending.
     *
     * Returns true after any ZVE1 memory access was blocked by the protection
     * table.  Cleared by writing port 02H (/RES-SPA).
     *
     * @return true if a violation occurred and has not been reset
     */
    bool isSPSViolation() const { return sps_ind_; }

    /**
     * @brief Direct access to the Q240 protection table for unit tests.
     *
     * Tests use this to pre-program protection entries without going through
     * the full /SPS-ESR write cycle.
     *
     * @return Reference to the MemIOProtect instance
     */
    MemIOProtect& spa() { return spa_; }

    // ─── /SA power-off interface ────────────────────────────────────────────

    /**
     * @brief Check whether the OS has requested a system power-off.
     *
     * When BS-PIO B4=0 (/SA asserted), the OS is requesting a power-off.
     * The host application queries this flag and terminates the emulation loop.
     *
     * @return true if /SA was asserted by the OS via BS-PIO B4
     */
    bool isShutdownRequested() const { return shutdown_req_; }

    // ─── U-Bus interface (keyboard input from outside) ─────────────────────

    /**
     * @brief Inject a keyboard scan code into the U-Bus register (/UCS1).
     *
     * The CPU reads this value via IN port 0x06.
     *
     * @param code Keyboard scan code byte
     */
    void setKbdCode(uint8_t code)  { ubus_kbd_code_  = code; }

    /**
     * @brief Set the keyboard valid flag in the U-Bus register (/UCS2).
     *
     * The CPU reads this value via IN port 0x01 to check whether a
     * new key code is available.
     *
     * @param val Valid flag byte (non-zero = key available)
     */
    void setKbdValid(uint8_t val)  { ubus_kbd_valid_ = val;  }

    /**
     * @brief Ein Geraet an den U-Bus (Stecker X1) schalten — zuschaltbare Konfiguration.
     *
     * Vorgabe nullptr: U-Bus wie bisher (K7637-Verdrahtung des A5120 unveraendert).
     * Mit Geraet bedient dieses die Ports 00H–07H selbst (Lesen) bzw. sieht alle
     * Schreibzugriffe.  Das Geraet gehoert dem Aufrufer.  Vor @ref powerOn anschliessen.
     */
    void setUBusGeraet(UBusGeraet* g) { ubus_geraet_ = g; }
    UBusGeraet* ubusGeraet() const    { return ubus_geraet_; }

    /**
     * @brief Wickelbruecken B5–B7 der BS-PIO zur Laufzeit liefern (Entwurf 33 N2, §3.3/§3.5).
     *
     * Vorgabe leer: es gilt das feste @ref A5120Config::config_bridges (bitgleich zu bisher).
     * Mit Quelle wird ihr Wert (Kodierung wie `config_bridges`, Bit 0–2 → B5–B7) bei JEDEM
     * `IN 0AH` gelesen und — nur bei einer Aenderung — in die BS-PIO eingespeist; die
     * Hardware kennt keinen Zwischenspeicher.  Die Quelle wird aus dem Rechenfaden gerufen
     * und muss ohne Sperre auskommen (z. B. ein `std::atomic` lesen).  Vor @ref powerOn setzen.
     */
    void setBrueckenQuelle(std::function<uint8_t()> q) { bruecken_quelle_ = std::move(q); }

private:
    /**
     * @brief BS-PIO Port B output callback – decodes all output signals.
     *
     * Called whenever the CPU writes to BS-PIO Port B (port 0x0A).
     * Handles all output bits of Port B:
     *   - B0 /LD-ROM:    1 → ROM mapped,  0 → ROM unmapped
     *   - B2 /SPS-ESR:   0 → Q240 table-write mode active
     *   - B3 /WAIT-ZVE2: 0 → ZVE2 stalled, 1 → ZVE2 running
     *   - B4 /SA:        0 → system power-off requested
     *
     * @param data Byte written to BS-PIO Port B output register
     */
    void onBSPIOPortBOut(uint8_t data);

    /**
     * @brief Handle a ZVE1 memory-protection violation (Q240 logic).
     *
     * Sets the SPS-Ind violation flag, updates the BS-PIO Port A input
     * (A3=0, aktiv low); the BS-PIO port A interrupt (if enabled) reports it.
     * Called from the ZVE1 readByte/writeByte callbacks when a protected
     * segment is accessed.
     */
    void handleSPSViolation();

    /// Unerlaubter E/A-Befehl aus dem Anwenderbereich: NMI (nicht der SPS-Indikator).
    void handleEAVerletzung();

    /**
     * @brief Update BS-PIO Port A input bits from current internal state.
     *
     * BS-PIO Port A bits 0–6 are inputs driven by external hardware.
     * A3 (SPS-Ind) is driven by the Q240; this method latches the current
     * SPS violation state into the PIO so the CPU can read it via IN 08H.
     * Call whenever sps_ind_ or port_a_inputs_ changes.
     */
    void updatePortAInputs();

    /**
     * @brief /WR-Strobe (BS-PIO Port A, A5) fuer einen ZVE1-Schreibzyklus pulsen.
     *
     * A5 ist auf der ZRE der **Schreib-Strobe** — er liegt nur WAEHREND eines
     * Speicher-Schreibzyklus aktiv (LOW), nicht dauernd.  Genau darauf beruht die
     * Speicher-Ausbaumessung des Lade-ROMs (0040H–005AH) und HARDYs MEMDI-RDY-Test:
     * beide schaerfen Port A mit Maske 9FH (A5 /WR AND A6 /RDY, aktiv-LOW), geben
     * `EI` und loesen den Interrupt **durch den nachfolgenden Schreibbefehl** aus;
     * die ISR prueft dann, ob das Testbyte im Speicher gelandet ist.
     *
     * Modellierte man A5 als dauerhaft aktiv, kaeme der Interrupt schon beim `EI`
     * — also VOR dem Schreibzugriff — und die ISR saehe den alten Speicherinhalt.
     * Bei frisch eingeschaltetem DRAM (0xFF) faellt das nicht auf, nach einem Reset
     * aus dem laufenden Betrieb (echte Daten im RAM) meldet die Messung dagegen
     * „kein Speicher" und der Neustart scheitert.
     */
    void pulseWriteStrobe();

    /**
     * @brief Build the current BS-PIO Port B input byte.
     *
     * Assembles the value for Port B input bits (B1, B5–B7) from the
     * current internal state (int_bs_active_, cfg_.config_bridges).
     * Port B output bits (B0, B2, B3, B4) are handled separately by the
     * PIO's output latch.
     *
     * @return Byte suitable for bs_pio_.portBWrite()
     */
    uint8_t buildPortBInputs() const;

    K1520Bus&   bus_;           ///< K1520 system bus reference
    A5120Config cfg_;           ///< Hardware configuration (bridge bits, I/O base)

    Z80    cpu_;                            ///< ZVE1: Haupt-Z80-CPU (U880D, 2.4576 MHz)
    Z80    zve2_;                           ///< ZVE2: DMA-CPU (second Z80, shares bus_)
    Z80PIO bs_pio_{"K2526-BS-PIO"};        ///< Q301: BS-PIO (Betriebssystem-PIO), ports 08H-0BH
    Z80CTC ctc_   {"K2526-CTC"};           ///< Q302: CTC (Zaehler/Zeitgeber),       ports 0CH-0FH

    EPROMDevice<1024> rom_{laderomDaten(cfg_.laderom)};  ///< 1 KB boot EPROM at 0x0000–0x03FF

    MemIOProtect spa_{};         ///< Q240: Speicher-/E/A-Schutz (1024 segments × 64 bytes)

    bool    rom_enabled_ = true;    ///< true while EPROM is registered on the bus
    bool    iei_in_      = false;   ///< Last IEI value received from upstream chain
    bool    zve2_reset_  = true;    ///< true = ZVE2 held in reset (port 0x04 bit0=0)
    bool    zve2_wait_   = false;   ///< true = ZVE2 stalled (/WAIT-ZVE2 B3=0)
    bool    sps_ind_     = false;   ///< true = Q240 violation occurred (SPS-Ind, A3)
    bool    shutdown_req_= false;   ///< true = /SA asserted (B4=0, power-off request)
    bool    int_bs_active_= false;  ///< true = /INT-BS active (B1=0 input to BS-PIO)
    bool    memdi12_     = false;   ///< BS-PIO A7 → MEMDI1/2 der Rueckverdrahtung
    std::function<void(bool)> memdi12_cb_;  ///< Koppelbus-Anschluss (Maschine)

    uint8_t port_a_inputs_ = 0xFF;  ///< Current Port A input values (bits 0–6)

    // U-Bus registers (keyboard/lamp interface, connector X5)
    uint8_t ubus_kbd_code_   = 0xFF;  ///< Port 06H IN:  keyboard scan code (/UCS1)
    uint8_t ubus_kbd_valid_  = 0x00;  ///< Port 01H IN:  key valid flag      (/UCS2)
    uint8_t ubus_lamp_       = 0x00;  ///< Port 05H OUT: status lamp output  (/UCS3)
    uint8_t ubus_error_lamp_ = 0x00;  ///< Port 03H OUT: error  lamp output  (/UCS4)
    UBusGeraet* ubus_geraet_ = nullptr; ///< optionales Geraet an X1 (K7636); nullptr = Standard
    std::function<uint8_t()> bruecken_quelle_;  ///< Laufzeitbruecken (leer = config_bridges)
};
