/**
 * @file k2526.cpp
 * @brief K2526 ZRE – Zentrale Recheneinheit (CPU card) implementation.
 *
 * Implements the K2526 CPU card emulation for the Robotron K1520/A5120 system.
 * This file provides the full run-time behaviour of:
 *
 *  - ZVE1 (Haupt-CPU, Z80 cpu_): main processor with Q240 protection filtering on
 *    every memory access; I/O accesses pass unfiltered (I/O protection not implemented).
 *  - ZVE2 (DMA-CPU, Z80 zve2_): second Z80 sharing the bus; runs DMA programs
 *    while /BUSRQ is asserted; bypasses Q240 (privileged DMA context).
 *  - BS-PIO (Q301): all four output bits (B0–B4) are decoded:
 *      B0 /LD-ROM    → boot ROM enable/disable
 *      B2 /SPS-ESR   → Q240 protection table write mode
 *      B3 /WAIT-ZVE2 → ZVE2 stall (zve2Step returns 0)
 *      B4 /SA        → system power-off request
 *    Port A input bit A3 (SPS-Ind) is driven back by the Q240 on violation.
 *    Port B input bit B1 (/INT-BS) is driven by the port-00H write trigger.
 *  - CTC (Q302): clock-tick driven; supplies baud rates and timer interrupts.
 *  - Q240 (MemIOProtect spa_): 1024-segment protection table, violation raises NMI.
 *  - U-Bus registers: keyboard scan code/valid and lamp outputs.
 *
 * @note ZVE2 memory accesses bypass Q240 because the DMA program runs under OS
 *       control and always accesses memory with appropriate privileges.
 *
 * @see k2526.h for full class documentation.
 * @see doc/design/03_k2526_zre.md for hardware design reference.
 * @author Olaf Krieger
 * @date 2024–2025
 * @license MIT License
 */

#include "core/cards/k2526/k2526.h"
#include "core/logger.h"

// ─── Construction ────────────────────────────────────────────────────────────

/**
 * @brief Delegate constructor: use default A5120 configuration.
 */
K2526::K2526(K1520Bus& bus)
    : K2526(bus, A5120Config{}) {}

/**
 * @brief Main constructor: wire ZVE1, ZVE2, and BS-PIO callbacks.
 *
 * Connects both CPUs to the K1520 bus.  ZVE1's readByte and writeByte
 * callbacks route through the Q240 protection table (spa_) before reaching
 * the bus; ZVE2's callbacks bypass protection.  Port A/B output callbacks
 * of the BS-PIO are registered so that hardware signal changes propagate
 * immediately when the OS programs the BS-PIO.
 *
 * @param bus K1520 system bus (must outlive this object)
 * @param cfg Hardware bridge configuration
 */
K2526::K2526(K1520Bus& bus, const A5120Config& cfg)
    : bus_(bus), cfg_(cfg)
{
    // ── ZVE1 (Haupt-CPU) mit K1520-Bus und Q240-Schutz verdrahten ───────────
    // Alle Zugriffe von ZVE1 laufen durch die Q240-Schutzlogik (spa_, Abschn. 6.11):
    //  - B2 = 1 (Reset-Zustand): Speicher arbeitet normal; JEDER Speicherzugriff
    //    (auch Opcode-/Operandabruf — der /CS des Schutz-RAMs liegt an jedem
    //    Speicherzyklus) beschreibt Schutz-RAM[A>>6] := AB0.  Beleg: SIOS 1526
    //    legt vor dem Scharfschalten ein NOP ein (0B03H), damit das letzte Byte des
    //    Befehlsstroms (OUT-Operand 0B05H) eine UNGERADE Adresse hat und das eigene
    //    Segment "1" (Betriebssystem) bleibt.
    //  - B2 = 0 (scharf): Lesen und Opcode-Abruf werden NIE beeinflusst; ein Schreiben
    //    eines Anwender-Befehls in ein Betriebssystem-Segment entfaellt (/MEMDI = 0) und
    //    setzt den SPS-Indikator; E/A-Befehle des Anwenderbereichs loesen NMI aus.
    // ZVE2 (DMA, /BAO) und Refresh sind ausgenommen (eigene Callbacks unten).
    cpu_.readByte = [this](uint16_t a) -> uint8_t {
        if (spa_.programmieren()) spa_.programmiere(a);
        return bus_.memRead(a, cpu_.m1);
    };
    cpu_.writeByte = [this](uint16_t a, uint8_t d) {
        if (spa_.programmieren()) {
            spa_.programmiere(a);
        } else if (spa_.schreibenGesperrt(a)) {
            handleSPSViolation();
            return;                            // /MEMDI = 0: Schreiben findet nicht statt
        }
        bus_.memWrite(a, d);
        // /WR-Strobe (Port A A5) NACH dem Schreiben pulsen: die Speicher-Ausbau-
        // messung des Lade-ROMs und HARDYs RDY-Test loesen ihren Interrupt genau
        // hierueber aus und pruefen in der ISR, ob das Byte angekommen ist.
        pulseWriteStrobe();
    };
    // Volle E/A-Adresse auf den Bus: AB8–15 wertet der Attributspeicher des EM256 aus.
    // E/A-Schutz: ein E/A-Befehl aus dem Anwenderbereich bei scharfem Schutz ist
    // unerlaubt: NMI (fluechtig, BS-PIO A2 bleibt high), der Zugriff wird abgebrochen
    // (IN liefert FFH, OUT bleibt ohne Wirkung).  Die Doku nennt "abgebrochen"
    // (6.11.1) und /MEMDI = 0 (6.11.3); ob das Geraet den Zyklus noch sieht, ist offen [?].
    cpu_.readPort     = [this](uint16_t p) -> uint8_t {
        if (spa_.eaUnerlaubt()) { handleEAVerletzung(); return 0xFF; }
        return bus_.ioRead(p);
    };
    cpu_.writePort    = [this](uint16_t p, uint8_t d) {
        if (spa_.eaUnerlaubt()) { handleEAVerletzung(); return; }
        bus_.ioWrite(p, d);
    };
    cpu_.retiCallback = [this]()                     { bus_.signalRETI(); };

    // ── ZVE2 (DMA-CPU) mit K1520-Bus verdrahten (ohne Q240-Schutz) ──────────
    // ZVE2 teilt denselben Bus mit ZVE1.  Der DMA-Code laeuft unter OS-Kontrolle
    // und darf auf alle Speicherbereiche zugreifen (kein Q240-Filter).
    // Kein retiCallback: ZVE2 fuehrt keine Interrupt-Service-Routinen aus.
    zve2_.readByte  = [this](uint16_t a)           { return bus_.memRead(a, zve2_.m1); };
    zve2_.writeByte = [this](uint16_t a, uint8_t d){ bus_.memWrite(a, d); };
    zve2_.readPort  = [this](uint16_t p)           { return bus_.ioRead(p); };
    zve2_.writePort = [this](uint16_t p, uint8_t d){ bus_.ioWrite(p, d); };

    // ── BS-PIO Port-A-Ausgangs-Callback: A7 = MEMDI1/2 der Rueckverdrahtung ──
    // NICHT Bus-/MEMDI (X1 C09): das zieht je Zugriff ein Vorrangspeicher (EM),
    // s. K1520Bus::memRead.  Auf MEMDI1/2 hoert am A5120 keine Gruppe — deshalb
    // laeuft HARDYs MEMDI-Test (A7 setzen, weiterrechnen) durch.
    bs_pio_.setPortAOutputCallback([this](uint8_t data) {
        memdi12_ = (data >> 7) & 1;
        if (memdi12_cb_) memdi12_cb_(memdi12_);
        LOG_DEBUG("K2526", "BS-PIO PortA out=0x%02X -> MEMDI1/2=%d", data, (int)memdi12_);
    });

    // ── BS-PIO Port-B-Ausgangs-Callback: alle Ausgangsbits dekodieren ────────
    bs_pio_.setPortBOutputCallback([this](uint8_t data) {
        onBSPIOPortBOut(data);
    });
}

// ─── Lifecycle ───────────────────────────────────────────────────────────────

/**
 * @brief Register this card's I/O ports on the bus (ports 00H–0FH).
 *
 * Must be called once before powerOn().  After this, the bus dispatches all
 * accesses to ports 0x00–0x0F to this card's ioRead()/ioWrite() handlers.
 *
 * @param bus K1520 bus to register on
 */
void K2526::attachToBus(K1520Bus& bus)
{
    bus.registerIO(this, cfg_.io_base, 16);
    LOG_DEBUG("K2526", "attachToBus: I/O 00H-0FH registriert");
}

/**
 * @brief Perform power-on initialisation.
 *
 * Maps the 1 KB boot EPROM at 0x0000–0x03FF, initialises the BS-PIO in
 * Mode 3 (Bit Control) with the hardware-defined direction masks, and resets
 * the Q240 protection table.
 *
 * BS-PIO direction masks (Originalschaltung Abschn. 6.10.2):
 *   Port A: 0x7F → A7 = output (MEMDI), A6–A0 = inputs
 *   Port B: 0xE2 → B0/B2/B3/B4 = outputs; B1/B5–B7 = inputs
 *
 * After reset the pull-up on /LD-ROM holds B0=1 → ROM active.
 * The Q240 protection table is cleared so all segments are unprotected.
 */
void K2526::powerOn()
{
    // ── Lade-ROM aktivieren ───────────────────────────────────────────────
    rom_enabled_ = true;
    bus_.registerMem(&rom_, 0x0000, 1024);
    LOG_INFO("K2526", "Power-on: Lade-ROM aktiv (0000H-03FFH)");

    // ── Periphere Bausteine der Karte auf /RESET-Zustand ───────────────────
    // Der System-CTC (Q302) muss mit: sonst zaehlt er nach einem Reset aus dem
    // laufenden Betrieb mit der IM2-Vektorbasis des alten OS weiter und der erste
    // Timer-Interrupt nach dem `EI` des Lade-ROMs springt ins Leere.
    ctc_.reset();
    if (ubus_geraet_) ubus_geraet_->ubusReset();   // Tastatur K7636 wird mit eingeschaltet
    bs_pio_.reset();   // wird direkt darunter neu programmiert (Mode 3 + Richtungen)

    // ── Q240 Schutztabelle zuruecksetzen ────────────────────────────────────
    spa_.reset();          // FFs aus, B2 = 1; das Schutz-RAM behaelt seinen Inhalt (/RESET)
    sps_ind_      = false;
    // Port-A-Eingaenge: pull-high, ABER die dynamischen Bus-Strobes /M1 (A0) und
    // /RDY (A6) liegen im laufenden System praktisch dauernd aktiv (aktiv-LOW):
    // /M1 pulst bei jedem Opcode-Fetch, /RDY bei jeder Speicherantwort. Der PIO
    // tastet sie pegelbasiert ab; damit HARDYs PIO-Selbsttest (Maske FEH: A0
    // aktiv-LOW → Interrupt) ausloest, werden sie als aktiv (0) modelliert.
    // /WR (A5) ist dagegen ein echter STROBE und bleibt hier inaktiv (high) — er
    // wird pro ZVE1-Schreibzyklus gepulst (pulseWriteStrobe()). Nur so loest die
    // Ausbaumessung des Lade-ROMs bzw. HARDYs MEMDI-RDY-Test (Maske 9FH: A5&A6
    // aktiv-LOW → Interrupt) DURCH den Schreibbefehl aus statt schon beim EI davor.
    // Die Bits sind ausschliesslich Interruptquellen — HARDY liest Port A sonst nur
    // in seiner MEMDI-Toggle-Routine, wo dank Richtungsmaske (0x7F) nur Bit7 zaehlt.
    port_a_inputs_= 0xFF & ~0x41u;   // A0=/M1, A6=/RDY aktiv-LOW; A5=/WR ruhend high
    int_bs_active_= false;
    zve2_wait_    = false;
    zve2_reset_   = true;    // ZVE2 (DMA-CPU) am Power-on in Reset halten (Port 04H
                            //   bit0=0) — sonst wuerde ein Neustart aus einem bereits
                            //   gebooteten Zustand die alte ZVE2 stehen lassen und der
                            //   Boot-DMA-Handshake nicht neu anlaufen (Kaltstart-Fix).
    shutdown_req_ = false;
    LOG_INFO("K2526", "Q240: Reset - B2=1 (Schutz unwirksam), FFs geloescht");

    // ── BS-PIO im Bitmode (Mode 3) initialisieren ─────────────────────────
    // Port A (08H Data, 09H Ctrl): Richtungsmaske 0x7F
    //   A7=MEMDI1/2 = Ausgang(0), A6-A0 = Eingaenge(1) → 0111 1111 = 0x7F
    bs_pio_.ioWrite(1, 0xCF);  // Port A: Mode 3 (11xx1111)
    bs_pio_.ioWrite(1, 0x7F);  // Port A: Richtungsmaske

    // Port B (0AH Data, 0BH Ctrl): Richtungsmaske 0xE2
    //   B0=/LD-ROM     Ausgang(0), B1=/INT-BS    Eingang(1)
    //   B2=/SPS-ESR    Ausgang(0), B3=/WAIT-ZVE2 Ausgang(0)
    //   B4=/SA         Ausgang(0), B5-B7 Config  Eingaenge(1)
    //   → 1110 0010 = 0xE2
    bs_pio_.ioWrite(3, 0xCF);  // Port B: Mode 3
    bs_pio_.ioWrite(3, 0xE2);  // Port B: Richtungsmaske

    // Konfigurationsbruecken (B5-B7) und /INT-BS (B1, inaktiv=1) einspeisen
    bs_pio_.portBWrite(buildPortBInputs());

    LOG_INFO("K2526", "BS-PIO Mode 3 init: PortA-dir=0x7F, PortB-dir=0xE2");
}

/**
 * @brief Advance the CTC by one system clock tick.
 *
 * Must be called once per CPU step from the machine run loop.  Drives all
 * four CTC channels for baud-rate generation and timer interrupts.
 */
bool K2526::clockTick(int ticks)
{
    // Advance the CTC by the number of CPU T-states the last instruction took
    // (not once per instruction): the CTC prescaler divides the *system clock*,
    // so ticking per-instruction ran every timer ~6x too slow.  clockTick(ticks)
    // ist semantik-identisch zur Pro-Takt-Schleife, ueberspringt aber die teure
    // Iteration, wenn im Fenster keine ZC/TO-Flanke faellt (s. Z80CTC).
    return ctc_.clockTick(ticks);
}

// ─── I/O-Dispatch (Originalschaltung Abschn. 6.9.2) ─────────────────────────
//
// Adressbelegung (AB7-AB4=0, AB3-AB0 unterscheiden):
//   00H–07H  U-Bus    (bidirektionale Treiber A40/41, Tastatur X5)
//   08H–0BH  BS-PIO   (Q301, AB3=1 AB2=0)
//   0CH–0FH  CTC      (Q302, AB3=1 AB2=1)

/**
 * @brief Handle an IN instruction to a K2526 I/O port (00H–0FH).
 *
 * Dispatches to U-Bus registers (00H–07H), BS-PIO (08H–0BH), or CTC (0CH–0FH).
 * U-Bus reads: port 01H returns keyboard valid flag, port 06H returns scan code.
 * All other U-Bus reads return 0xFF (open drain, no device connected).
 *
 * @param port Relative port number (0x00–0x0F, absolute = port because base=0x00)
 * @return Data byte from the selected sub-device or register
 */
uint8_t K2526::ioRead(uint8_t port)
{
    if (port <= 0x07) {
        // ── U-Bus ──────────────────────────────────────────────────────────
        uint8_t result = 0xFF;
        if (ubus_geraet_ && ubus_geraet_->ubusRead(port, result))
            return result;
        switch (port) {
            case 0x01:  // /UCS2: Tastengueltigkeitsabfrage
                result = ubus_kbd_valid_;
                LOG_DEBUG("K2526", "U-Bus IN 01H (/UCS2 Kbd-Valid) => 0x%02X", result);
                break;
            case 0x06:  // /UCS1: Tastencode lesen
                result = ubus_kbd_code_;
                LOG_DEBUG("K2526", "U-Bus IN 06H (/UCS1 Kbd-Code)  => 0x%02X", result);
                break;
            default:
                LOG_DEBUG("K2526", "U-Bus IN port=0x%02X => 0xFF (n.i.)", port);
                break;
        }
        return result;
    } else if (port <= 0x0B) {
        // ── BS-PIO (Ports 08H–0BH) ─────────────────────────────────────────
        // Laufzeitbruecken (Umschalter K7024/K7023, Entwurf 33 N2): bei jedem Lesen von
        // Port B den aktuellen Bruecken-Pegel anlegen, eingespeist nur bei Aenderung.
        if (port == 0x0A && bruecken_quelle_) {
            const uint8_t v = buildPortBInputs();
            if (v != bs_pio_.portBEingang()) bs_pio_.portBWrite(v);
        }
        uint8_t result = bs_pio_.ioRead(port);
        LOG_DEBUG("K2526", "BS-PIO IN  port=0x%02X (sub=%u) => 0x%02X",
                  port, port & 0x03u, result);
        return result;
    } else if (port <= 0x0F) {
        // ── CTC (Ports 0CH–0FH) ────────────────────────────────────────────
        uint8_t result = ctc_.ioRead(port);
        LOG_DEBUG("K2526", "CTC    IN  port=0x%02X (ch=%u)  => 0x%02X",
                  port, port & 0x03u, result);
        return result;
    }
    return 0xFF;
}

/**
 * @brief Handle an OUT instruction to a K2526 I/O port (00H–0FH).
 *
 * Dispatches to U-Bus registers (00H–07H), BS-PIO (08H–0BH), or CTC (0CH–0FH).
 *
 * Special U-Bus write handlers:
 *   - 00H /INT-BS: pulse BS-PIO B1 low to request an OS-level change interrupt
 *   - 02H /RES-SPA: reset the Q240 protection violation indicator (SPS-Ind)
 *   - 04H /RES-ZVE2: bit0=0 → assert ZVE2 reset; bit0=1 → release ZVE2
 *
 * @param port Relative port number (0x00–0x0F)
 * @param data Byte written by CPU
 */
void K2526::ioWrite(uint8_t port, uint8_t data)
{
    if (port <= 0x07) {
        // ── U-Bus ──────────────────────────────────────────────────────────
        if (ubus_geraet_) ubus_geraet_->ubusWrite(port, data);
        switch (port) {
            case 0x00:
                // /INT-BS: OS-Ebenen-Wechsel anfordern.  Der Decoder A27 liefert nur
                // einen IMPULS waehrend des E/A-Zyklus (kein Zustand): B1 ist aktiv LOW
                // (Ruhepegel HIGH, Abschn. 6.10.2) und faellt kurz auf 0.  SIOS
                // programmiert BS-PIO B im Bitmodus ODER/aktiv HIGH (Steuerwort B7H,
                // Maske FDH) - die Bedingung tritt also an der RUECKflanke des Impulses
                // ein, bei jedem OUT 00H erneut.  Ein dauernd gehaltener Pegel loeste
                // nur einmal aus - SIOS wartete dann in 1CD4H ewig auf seine ISR.
                int_bs_active_ = true;
                bs_pio_.portBWrite(buildPortBInputs());
                int_bs_active_ = false;
                bs_pio_.portBWrite(buildPortBInputs());
                LOG_INFO("K2526", "U-Bus OUT 00H (/INT-BS): OS-Ebenen-Wechsel angefordert");
                break;

            case 0x02:
                // /RES-SPA: Speicherschutz-Verletzungsindikator zuruecksetzen.
                // Loescht SPS-Ind (A3) und die NMI-Anforderung des Q240.
                // Wird vom OS-NMI-Handler aufgerufen, um die Verletzung zu quittieren.
                spa_.resetViolation();
                sps_ind_       = false;
                int_bs_active_ = false;     // /INT-BS-Latch mit zuruecksetzen
                updatePortAInputs();
                bus_.clearNMI();
                bs_pio_.portBWrite(buildPortBInputs());
                LOG_INFO("K2526", "U-Bus OUT 02H (/RES-SPA): SPS-Indikator zurueckgesetzt");
                break;

            case 0x03:  // /UCS4: Fehlerlampe / INS-MODE-Anzeige
                ubus_error_lamp_ = data;
                LOG_DEBUG("K2526", "U-Bus OUT 03H (/UCS4 ErrLamp) data=0x%02X", data);
                break;

            case 0x04:
                // /RES-ZVE2: DMA-CPU reset/start strobe (Port 04H, /CST2).
                //   bit0=0 → /RES-ZVE2 assertiert → ZVE2 in Reset.
                //   bit0=1 → ZVE2 (neu) starten bei PC=0000H.
                // Wichtig: Der Boot-ROM ruft CALL 0194 (mit OUT 04H, bit0=1) VOR
                // JEDER DMA-Runde auf. ZVE2 muss daher bei bit0=1 IMMER neu von
                // PC=0000H starten (→ JP 01DD laedt cyl/sector aus [03F3]/[03F5]
                // frisch), nicht nur beim Uebergang Reset→Lauf. Sonst liefe die
                // zweite Runde mit veralteten IDAM-Registern (cyl der Vorrunde)
                // und die IDAM-Suche faende nie einen Treffer. ZVE2 fuehrt erst
                // aus, sobald /BUSRQ assertiert ist (BUSAK-Freigabe, HW Abschn. 6.4).
                if (!(data & 0x01)) {
                    if (!zve2_reset_) {
                        zve2_reset_ = true;
                        LOG_INFO("K2526", "ZVE2 in Reset versetzt (OUT 04H=0x%02X)", data);
                    }
                } else {
                    zve2_reset_ = false;
                    zve2_wait_  = false;  // Start hebt auch /WAIT-ZVE2 auf
                    zve2_.reset();        // Neustart bei PC=0000H (jede DMA-Runde)
                    LOG_INFO("K2526", "ZVE2 (neu)gestartet: PC=0000H (OUT 04H=0x%02X)", data);
                }
                break;

            case 0x05:  // /UCS3: Lampenansteuerung (Selektoren)
                ubus_lamp_ = data;
                LOG_DEBUG("K2526", "U-Bus OUT 05H (/UCS3 Lamps)  data=0x%02X", data);
                break;

            default:
                LOG_DEBUG("K2526", "U-Bus OUT port=0x%02X data=0x%02X (n.i.)", port, data);
                break;
        }
    } else if (port <= 0x0B) {
        // ── BS-PIO (Ports 08H–0BH) ─────────────────────────────────────────
        LOG_DEBUG("K2526", "BS-PIO OUT port=0x%02X (sub=%u) data=0x%02X",
                  port, port & 0x03u, data);
        bs_pio_.ioWrite(port, data);
    } else if (port <= 0x0F) {
        // ── CTC (Ports 0CH–0FH) ────────────────────────────────────────────
        LOG_DEBUG("K2526", "CTC    OUT port=0x%02X (ch=%u)  data=0x%02X",
                  port, port & 0x03u, data);
        ctc_.ioWrite(port, data);
    }
}

// ─── BS-PIO Port-B-Ausgangs-Handler ──────────────────────────────────────────
//
// Dekodiert alle Ausgangsbits von Port B nach dem folgenden Schema:
//   B0 /LD-ROM    (active low):  1=ROM aktiv,  0=ROM aus
//   B2 /SPS-ESR   (active low):  0=Q240 Schreibmodus, 1=normale Pruefung
//   B3 /WAIT-ZVE2 (active low):  0=ZVE2 wartet, 1=ZVE2 laeuft
//   B4 /SA        (active low):  0=Netzausschaltung angefordert

/**
 * @brief BS-PIO Port B output callback – decode all output signals.
 *
 * This callback is invoked by the BS-PIO whenever the CPU writes to Port B
 * (port 0x0A, sub-port 2).  All output bits (B0, B2, B3, B4) are decoded
 * and the corresponding hardware state is updated.
 *
 * @param data Byte written to BS-PIO Port B output register (output bits only
 *             are meaningful; input bits B1/B5–B7 are ignored here)
 */
void K2526::onBSPIOPortBOut(uint8_t data)
{
    // ── B0: /LD-ROM – Lade-ROM ein-/ausblenden ────────────────────────────
    // /LD-ROM ist active-low: B0=1 → ROM aktiv, B0=0 → ROM abgeschaltet.
    // Idempotent implementiert: zweiter Write mit gleichem Zustand ist No-Op.
    bool rom_should_be_disabled = !(data & 0x01);
    if (rom_should_be_disabled && rom_enabled_) {
        rom_enabled_ = false;
        bus_.unregisterMem(&rom_);
        LOG_INFO("K2526", "Lade-ROM DEAKTIVIERT: BS-PIO B0=/LD-ROM=0 (PortB=0x%02X)", data);
    } else if (!rom_should_be_disabled && !rom_enabled_) {
        rom_enabled_ = true;
        bus_.registerMem(&rom_, 0x0000, 1024);
        LOG_INFO("K2526", "Lade-ROM REAKTIVIERT: BS-PIO B0=/LD-ROM=1 (PortB=0x%02X)", data);
    }

    // ── B2: /SPS-ESR – Q240 ─────────────────────────────────────────────
    // B2=1: Schutz-RAM beschreibbar (ueber AB0 der Speicherzugriffe), Schutz
    // unwirksam.  B2=0: Speicher- und E/A-Schutz scharf (Abschn. 6.10.2, 6.11).
    // Ist B2 als EINGANG programmiert, treibt die PIO die Leitung nicht: sie bleibt high
    // [Schluss, wie /LD-ROM nach Netz-Ein].  Das Lade-ROM 3 des BC25 (Entwurf 55 K10)
    // programmiert nur B0 als Ausgang und schreibt 10H - ohne das waere der Schutz scharf.
    // pinsB beachtet die Betriebsart (die Richtungsmaske gilt nur in Modus 3).
    const bool b2_high = (bs_pio_.pinsB(0xFF) & 0x04) != 0;
    if (spa_.programmieren() != b2_high) {
        spa_.setProgrammieren(b2_high);
        LOG_INFO("K2526", "Q240 /SPS-ESR=%d: Schutz %s (PortB=0x%02X)",
                 (int)b2_high, b2_high ? "unwirksam (Schutz-RAM programmierbar)" : "SCHARF", data);
    }

    // ── B3: /WAIT-ZVE2 – ZVE2 anhalten/freigeben ─────────────────────────
    // B3=0 (active low): zve2Step() gibt 0 zurueck (keine Ausfuehrung).
    // B3=1: ZVE2 laeuft normal.
    bool new_wait = !(data & 0x08);
    if (new_wait != zve2_wait_) {
        zve2_wait_ = new_wait;
        LOG_INFO("K2526", "ZVE2 /WAIT-ZVE2=%d: ZVE2 %s (PortB=0x%02X)",
                 (int)!new_wait, new_wait ? "angehalten" : "freigegeben", data);
    }

    // ── B4: /SA – Netzausschaltung ───────────────────────────────────────
    // B4=0 (active low): OS fordert Systemabschaltung an.
    if (!(data & 0x10) && !shutdown_req_) {
        shutdown_req_ = true;
        LOG_WARN("K2526", "BS-PIO B4=/SA aktiv (0x%02X) - Netzausschaltung!", data);
    }
}

// ─── Q240 Protection: Violation Handler ──────────────────────────────────────

/**
 * @brief Handle a ZVE1 memory-protection violation (Q240 logic).
 *
 * Called from the ZVE1 readByte/writeByte callbacks when a protected segment
 * is written.  Sets the SPS-Indikator FF (BS-PIO A3 input, aktiv low); it is
 * cleared by /RES-SPA (port 02H).
 */
void K2526::handleSPSViolation()
{
    if (!sps_ind_) {
        sps_ind_ = true;
        spa_.setViolation();
        updatePortAInputs();   // A3 low -> BS-PIO-A-Interrupt (kein NMI: das gilt nur fuer E/A)
        LOG_WARN("K2526", "Q240 SPS-Verletzung! SPS-Indikator gesetzt (A3 low)");
    }
}

/**
 * @brief Unerlaubter E/A-Befehl (Anwenderbereich, Schutz scharf): NMI.
 *
 * Fluechtig (Abschn. 6.10.2 A2): der SPS-Indikator wird nicht gesetzt, A2 bleibt high;
 * /MEMDI = 0 wird mit dem /NMI-Quittungs-M1 aufgehoben (run loop: clearNMI).
 */
void K2526::handleEAVerletzung()
{
    bus_.assertNMI();
    LOG_WARN("K2526", "Q240: unerlaubter E/A-Befehl aus dem Anwenderbereich - NMI");
}

/**
 * @brief Update BS-PIO Port A input bits from current internal state.
 *
 * BS-PIO Port A bits 0–6 are inputs latched by external hardware.
 * A3 (SPS-Ind) reflects the current Q240 violation state; all other input
 * bits are held high (pull-up, no hardware connected in the emulator).
 * Call this whenever sps_ind_ changes.
 */
void K2526::updatePortAInputs()
{
    // A3 = SPS-Indikator ist AKTIV LOW (Abschn. 6.10.2): Ruhepegel high, Verletzung low.
    // SIOS programmiert Steuerwort 97H (aktiv low) + Maske F7H; ein Ruhepegel low
    // loeste dort dauernd den Interrupt aus.
    if (sps_ind_)
        port_a_inputs_ &= ~0x08u;  // A3=0: Verletzung
    else
        port_a_inputs_ |= 0x08;    // A3=1: Ruhe
    bs_pio_.portAWrite(port_a_inputs_);
}

/**
 * @brief /WR-Strobe (Port A A5) fuer einen ZVE1-Schreibzyklus pulsen.
 *
 * LOW waehrend des Zyklus, danach wieder HIGH. Der PIO latcht im Bitmodus eine
 * einmal erfuellte Interruptbedingung (`pending`), das kurze Fenster genuegt also.
 */
void K2526::pulseWriteStrobe()
{
    // Heisser Pfad (jeder ZVE1-Schreibzugriff): nur arbeiten, wenn Port A ueberhaupt
    // scharf ist. Im Normalbetrieb ist die Port-A-Interruptquelle abgeschaltet.
    if (!bs_pio_.portAIntEnabled()) return;

    const bool int_before = bs_pio_.hasInterrupt();
    port_a_inputs_ &= ~0x20u;              // /WR aktiv (LOW) — Schreibzyklus laeuft
    bs_pio_.portAWrite(port_a_inputs_);
    port_a_inputs_ |= 0x20u;               // /WR wieder inaktiv (HIGH)
    bs_pio_.portAWrite(port_a_inputs_);
    // Der Strobe entsteht ausserhalb eines I/O-Zugriffs; die Interrupt-Chain der
    // Run-Loop wuerde ihn im Schnellpfad ueberspringen (vgl. K5122-Index-IRQ).
    if (!int_before && bs_pio_.hasInterrupt())
        bus_.markIntDirty();
}

/**
 * @brief Assemble the current BS-PIO Port B input byte.
 *
 * Port B input bits (direction mask bit = 1): B1 (/INT-BS), B5–B7 (Config).
 * B1 is driven low when the OS requests an OS-level change (port 00H write).
 * B5–B7 reflect the A5120 hardware bridge encoding in cfg_.config_bridges.
 *
 * @return Byte for bs_pio_.portBWrite(): B1 and B5–B7 set, B0/B2/B3/B4 = 0
 */
uint8_t K2526::buildPortBInputs() const
{
    const uint8_t bruecken = bruecken_quelle_ ? bruecken_quelle_() : cfg_.config_bridges;
    uint8_t val = static_cast<uint8_t>((bruecken & 0x07) << 5);
    if (!int_bs_active_)
        val |= 0x02;   // B1 = 1 (Ruhepegel); 0 nur waehrend des OUT-00H-Impulses
    return val;
}

// ─── InterruptSlave – Interne Daisy-Chain: IEI → CTC → BS-PIO → IEO ─────────
//
// Originalschaltung (Abb. 1):
//   CTC am Ende der 1. Prioritaetenkette (Systembus)    – hoehere Prio
//   BS-PIO am Ende der 2. Prioritaetenkette (Koppelbus) – niedrigere Prio
//
// Emulatorvereinfachung: eine zusammengefuehrte Kette (CTC vor BS-PIO).

/**
 * @brief Set /IEI from the upstream interrupt chain.
 *
 * Propagates IEI through the internal CTC → BS-PIO daisy-chain.
 * Must be called by the bus or machine run loop whenever upstream IEI changes.
 *
 * @param iei true when this card is enabled by the upstream device
 */
void K2526::setIEI(bool iei)
{
    iei_in_ = iei;
    ctc_.setIEI(iei);
    bs_pio_.setIEI(ctc_.getIEO());
    LOG_TRACE("K2526", "setIEI(%d): CTC.IEI=%d -> BS-PIO.IEI=%d",
              (int)iei, (int)iei, (int)ctc_.getIEO());
}

/**
 * @brief Get /IEO to pass to the downstream device in the interrupt chain.
 *
 * Returns false (blocking) if the BS-PIO (the lowest-priority device in the
 * internal chain) is currently servicing an interrupt; otherwise passes through.
 *
 * @return true to allow downstream devices to supply interrupts
 */
bool K2526::getIEO() const
{
    return bs_pio_.getIEO();
}

/**
 * @brief Check whether this card has a pending interrupt.
 *
 * @return true if CTC or BS-PIO has an un-acknowledged interrupt pending
 */
bool K2526::hasInterrupt() const
{
    bool ctc_int = ctc_.hasInterrupt();
    bool pio_int = bs_pio_.hasInterrupt();
    if (ctc_int || pio_int) {
        LOG_DEBUG("K2526", "hasInterrupt: CTC=%d BS-PIO=%d", (int)ctc_int, (int)pio_int);
    }
    return ctc_int || pio_int;
}

/**
 * @brief Return the active interrupt vector (Z80 Mode 2).
 *
 * CTC has higher priority; if it has a pending interrupt its vector is
 * returned.  Otherwise the BS-PIO vector is returned.
 *
 * @return 8-bit interrupt vector, or 0xFF if no interrupt pending
 */
uint8_t K2526::getVector() const
{
    if (ctc_.hasInterrupt()) {
        uint8_t v = ctc_.getVector();
        LOG_DEBUG("K2526", "getVector: CTC-Vektor=0x%02X", v);
        return v;
    }
    if (bs_pio_.hasInterrupt()) {
        uint8_t v = bs_pio_.getVector();
        LOG_DEBUG("K2526", "getVector: BS-PIO-Vektor=0x%02X", v);
        return v;
    }
    return 0xFF;
}

/**
 * @brief Propagate RETI to the internal interrupt chain.
 *
 * Clears the Interrupt Under Service (IUS) flag in CTC and BS-PIO so that
 * the next lower-priority interrupt can be acknowledged.
 */
void K2526::onRETI()
{
    // /IEO sperrt bis zum RETI: nur der erste Baustein in Bedienung (CTC vor BS-PIO) nimmt es an.
    if (ctc_.inBedienung())            ctc_.onRETI();
    else if (bs_pio_.inBedienung())    bs_pio_.onRETI();
    LOG_DEBUG("K2526", "RETI: weitergeleitet an CTC/BS-PIO (erster in Bedienung)");
}
