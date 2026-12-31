/**
 * @file em.cpp
 * @brief Erweiterungsmodul EM064/EM256 — U880-Seite (S1) und U8001-Seite (S4).
 *
 * Belege: doc/design/17_a5120_16.md §7 (Scans 062-9005/9000), hier in S1 ergaenzt um
 * die Quelle von /MEMDI (MEN) und die Leseadresse von A22 (em.h).
 */
#include "em.h"
#include <algorithm>
#include <cstring>
#include <random>
#include "core/logger.h"

namespace {
// Mapper: 13 Bit Index = 8192 Eintraege je SRAM.  Anfangsmuster nach Netz-Ein (die echten SRAMs
// sind undefiniert; bei MAPEN = 0 liest sie niemand): Seite 0xFF (letzte 4 KB) und Schutz 0
// (V = 0) -- ein vergessener Eintrag faellt bei PROTEN als Verstoss auf, statt still zu treffen.
constexpr unsigned kMapEntries  = 8192;
constexpr uint8_t  kMapPowerOn  = 0xFF;
constexpr uint8_t  kProtPowerOn = 0x00;
// PIO A32 Port A (alles Eingaenge)
constexpr uint8_t kPaNVi   = 1u << 3;   ///< /VI  ← A34 INT
constexpr uint8_t kPaInt16 = 1u << 4;   ///< INT-16 ← A33 Bit 4
constexpr uint8_t kPaNS    = 1u << 5;   ///< N/S des U8001
constexpr uint8_t kPaM816  = 1u << 6;   ///< 8/16 (A29 Q)
constexpr uint8_t kPaTren  = 1u << 7;   ///< TREN = ¬µ0
// PIO A32 Port B
constexpr uint8_t kPbNRamen = 1u << 2;  ///< /RAMEN (Pull-up R4:1)
constexpr uint8_t kPbNStop  = 1u << 3;  ///< /STOP (direkt an U8001 STOP)
constexpr uint8_t kPbReset  = 1u << 4;  ///< RESET16 (Pull-up R4:2)
constexpr uint8_t kPbNTrq8  = 1u << 5;  ///< /TRQ8 (ohne Pull-up; offener TTL-Eingang = H)
constexpr uint8_t kPbPr     = 1u << 6;  ///< PR (Pull-up R4:4)
constexpr uint8_t kPbNPe    = 1u << 7;  ///< /PE (Eingang)
// Attributspeicher, gespeicherte Bits (Ausgaenge F0..F3 des 74189 sind invertiert)
constexpr uint8_t kAttrNPen = 1u << 0;  ///< 0 = Seite frei (PEN = 1)
constexpr uint8_t kAttrNWe  = 1u << 1;  ///< 0 = beschreibbar (WE = 1)
constexpr uint8_t kAttrNA14 = 1u << 2;  ///< /A14-8
constexpr uint8_t kAttrNA15 = 1u << 3;  ///< /A15-8
}  // namespace

namespace {
/// Funktionslokal: ein statischer Aufrufer in einer anderen Uebersetzungseinheit darf ihn frueh setzen.
std::function<void(EM&)>& neuHaken() {
    static std::function<void(EM&)> f;
    return f;
}
}
void EM::setNeuHaken(std::function<void(EM&)> f) { neuHaken() = std::move(f); }

EM::EM(K1520Bus& bus) : EM(bus, Config{}) {}

/// Vorlast von A53: A3 fest H (9005/1), A0..A2 ueber X12.
static uint8_t a53Vorlast(const EM::Config& cfg) { return uint8_t((cfg.a53_vorlast & 0x0F) | 0x08); }

static Z8kConfig z8kConfigFor(const EM::Config& cfg) {
    Z8kConfig z;
    // EM256: U8001 (segmentiert); EM064: U8002 (Handbuch §1.2, Plan §6).
    z.model = cfg.variante != EM::Variante::EM064 ? Z8kModel::Z8001 : Z8kModel::Z8002;
    return z;
}

EM::EM(K1520Bus& bus, const Config& cfg)
    : bus_(bus), cfg_(cfg),
      dram_(cfg.variante == Variante::EM1024 ? (cfg.ram4m && cfg.mapper ? 4u : 1u) * 1024u * 1024u
            : cfg.variante == Variante::EM256 ? 256u * 1024u : 64u * 1024u, 0xFF),
      u8k_(z8kConfigFor(cfg))
{
    attr_.fill(0x0F);
    a53_ = a53Vorlast(cfg_);
    map_present_ = cfg_.mapper && cfg_.variante == Variante::EM1024;
    if (map_present_) { map_sram_.assign(kMapEntries, kMapPowerOn); prot_sram_.assign(kMapEntries, kProtPowerOn); }
    u8k_.read     = [this](const Z8kBusCycle& c) {
        if (diag_in_step_) return diagRead(c);
        const uint16_t v = read16(c);
        if (spiegel_) spiegel_->z8k(c, false, v);
        return v;
    };
    u8k_.write    = [this](const Z8kBusCycle& c, uint16_t v) {
        if (diag_in_step_) { diagWrite(c, v); return; }
        write16(c, v);
        if (spiegel_) spiegel_->z8k(c, true, v);
    };
    u8k_.onMO     = [this](bool) { if (!standing_.valid || !diag_in_step_) updateMode(); };
    u8k_.onBusAck = [this](bool) { if (!standing_.valid || !diag_in_step_) updateMode(); };
    reset();
    if (neuHaken()) neuHaken()(*this);
}

void EM::attachToBus() {
    bus_.registerIO(this, cfg_.modadr, 8);
    if (cfg_.variante == Variante::EM1024)
        bus_.registerIO(this, uint8_t(cfg_.modadr + kRegSegX), 1);   // Zusatzlatch SG2P/SG3P
    bus_.addMemdiDriver(this);
    LOG_INFO("EM", "%s an MODADR %02XH-%02XH",
             cfg_.variante == Variante::EM1024 ? (dram_.size() > 0x100000u ? "EM1024 mit 4 MB (Neuentwicklung)" : "EM1024 (Neuentwicklung)")
             : cfg_.variante == Variante::EM256 ? "EM256" : "EM064",
             cfg_.modadr, cfg_.modadr + 7);
}

void EM::powerOn() {
    // DRAM wie der K3526 als 0xFF (unbestimmt).  A22 nach Netz-Ein ebenfalls
    // unbestimmt — 1111 heisst „Seite gesperrt, schreibgeschuetzt"; das ist nur
    // bequem, nicht belegt: bei /RAMEN = 1 (Pull-up) blendet ohnehin keine Seite ein.
    std::fill(dram_.begin(), dram_.end(), 0xFF);
    attr_.fill(0x0F);
    status16_ = 0;
    // A53/A54 nach Netz-Ein unbestimmt.  Gewaehlt: geladen und gehalten — so zeigt es
    // die Messung (em16abl 2026-09-29: ohne A33 Bit 3 kein NVI, danach Vorlast 11).
    a53_ = a53Vorlast(cfg_);
    a54_zaehlt_ = false;
    u8k_.setNVI(nviLine());
    if (map_present_) {
        std::fill(map_sram_.begin(), map_sram_.end(), kMapPowerOn);
        std::fill(prot_sram_.begin(), prot_sram_.end(), kProtPowerOn);
        flt_word_ = 0;
    }
    if (cfg_.einschalt_saat) einschaltZufall();
    reset();
    if (spiegel_) spiegel_->netzEin();
}

void EM::einschaltZufall() {
    // mt19937 ist im Standard Bit fuer Bit festgelegt: dieselbe Saat gibt ueberall dieselben Werte.
    std::mt19937 z(cfg_.einschalt_saat);
    const auto byte = [&z] { return uint8_t(z() >> 24); };
    for (auto& b : dram_) b = byte();
    for (auto& a : attr_) a = byte() & 0x0F;
    status16_ = byte();
    for (auto& b : map_sram_) b = byte();
    for (auto& b : prot_sram_) b = byte();
    // Fehlerlatch: Bit 8 ist fest 1, Bit 14/15 fest 0 (wie in mapResolve).
    if (map_present_) flt_word_ = uint16_t(((byte() << 8 | byte()) & 0x3FFF) | 0x0100);
    LOG_INFO("EM", "Einschaltzustand zufaellig, Saat %u", unsigned(cfg_.einschalt_saat));
}

void EM::reset() {
    pio_.reset();          // beide Tore Eingabe ⇒ Ausgaenge hochohmig
    pio_a_in_ = pio_b_in_ = 0xFF;
    per_ff_ = false;
    guthaben_ = 0;
    segx_ = 0;             // Zusatzlatch SG2P/SG3P: /RESET loescht, Vorgabe = bisheriges Verhalten
    mb_ = 0;               // MA20/MA21 ebenso
    led_test_ = false;
    dgo_ = false;
    diag_wait_ = false;
    updateFromPio();
    if (spiegel_) spiegel_->reset();
}

// ─── E/A-Decoder ─────────────────────────────────────────────────────────────
// MODADR+0 A-Daten, +1 B-Daten, +2 A-Steuer, +3 B-Steuer (Handbuch §1.7.1; B/A = AB0,
// C/D = AB1) — Z80PIO zaehlt 0 A-Daten, 1 A-Steuer, 2 B-Daten, 3 B-Steuer.
static inline uint8_t pioIndex(uint8_t rel) { return uint8_t(((rel & 1) << 1) | ((rel >> 1) & 1)); }

uint8_t EM::ioRead(uint8_t port) {
    const uint8_t rel = uint8_t(port - cfg_.modadr);
    uint8_t v = 0xFF;                      // ACH/ADH sind nur beschreibbar
    switch (rel) {
        case 0: case 1: case 2: case 3:
            v = pio_.ioRead(pioIndex(rel));
            emit(Ereignis::PioLesen, rel, v, false);
            break;
        case 6:                            // A35 ueber Treiber A11
            v = uint8_t(status16_ & flt_.a35_and);
            emit(Ereignis::Status16Lesen, port, v, false);
            break;
        case kRegSegX:                     // nur EM1024 angemeldet
            // Bit 2 = /WAIT (ohne Diagnose-GAL 1), Bit 3 = /SEGT, Bit 4..7 offen (RN706)
            v = uint8_t(0xF0 | segx_ | (diag_ && dgo_ == ph_ ? 0 : 0x04) | (segt_pending_ ? 0 : 0x08));
            v ^= flt_.b0h_xor;
            break;
        case 7:
            v = readA22();
            emit(Ereignis::A22Lesen, uint16_t((bus_.ioAddress() >> 12) & 0x0F), v, false);
            break;
        default:
            break;
    }
    if (spiegel_) spiegel_->ea(uint16_t((bus_.ioAddress() & 0xFF00) | port), false, v);
    return v;
}

void EM::ioWrite(uint8_t port, uint8_t data) {
    schreibeTor(port, data);
    if (spiegel_) spiegel_->ea(uint16_t((bus_.ioAddress() & 0xFF00) | port), true, data);
}

void EM::schreibeTor(uint8_t port, uint8_t data) {
    const uint8_t rel = uint8_t(port - cfg_.modadr);
    switch (rel) {
        case 0: case 1: case 2: case 3:
            emit(Ereignis::PioSchreiben, rel, data, false);
            pio_.ioWrite(pioIndex(rel), data);
            updateFromPio();
            break;
        case 4:                            // STB STATUS-8 'AC' → A36
            status8_ = data;
            emit(Ereignis::Status8, port, data, false);
            break;
        case 5:                            // STB VEKTOR 'AD' → A34, INT → U8001 VI + PIO A3
            // A34 (8212) haengt mit A33 an X15/RESET OUT: solange RESET16 anliegt, ist
            // das Register geloescht und die Anforderung abgeschaltet.
            emit(Ereignis::Vektor8, port, data, false);
            if (!reset16_) {
                vector8_    = data;
                vi_pending_ = true;
                u8k_.setVI(true);              // Netz 28 → VI (pegelgetriggert)
                updatePioInputs();
            }
            break;
        case kRegSegX:                     // nur EM1024 angemeldet
            segx_ = data & 0x03;
            if (dram_.size() > 0x100000u) mb_ = data >> 3 & 3;   // mit 1 MB haben die Bits keine Leitung zum RAM
            led_test_ = (data & 0x80) != 0;
            if (dgo_ != ((data & 0x04) != 0)) { dgo_ = !dgo_; diag_wait_ = false; }
            rebuildMap();
            break;
        case 7:
            writeA22(data);
            break;
        default:                           // AEH: nur lesbar
            break;
    }
}

// ─── Attributspeicher A22 ────────────────────────────────────────────────────
void EM::writeA22(uint8_t data) {
    // Adresse = AB12–15 des E/A-Zyklus (A13 offen, weil kein /MREQ).  WAECHTER:
    // `OUT (n),A` legt A auf AB8–15 — dann ist die Seite A>>4, nicht irgendein B.
    const uint8_t page = uint8_t((bus_.ioAddress() >> 12) & 0x0F);
    attr_[page] = data & 0x0F;
    rebuildMap();
    emit(Ereignis::A22Schreiben, page, uint16_t(data & 0x0F), false);
    LOG_DEBUG("EM", "A22[%X] <- %X (PEN=%d WE=%d A15/A14-8=%d%d)", page, data & 0x0F,
              !(data & kAttrNPen), !(data & kAttrNWe), !(data & kAttrNA15), !(data & kAttrNA14));
}

uint8_t EM::readA22() const {
    const uint8_t page = cfg_.lesart == A22Lesart::ZyklusAdresse
                             ? uint8_t((bus_.ioAddress() >> 12) & 0x0F)
                             : last_mem_page_;
    // F0..F3 des 74189 sind die invertierten gespeicherten Bits; A12 (8216) legt sie
    // nicht invertierend auf DB0–3.  DB4–7 treibt niemand (offener Bus = H).
    return uint8_t(0xF0 | ((~attr_[page] & 0x0F) ^ flt_.att_xor));
}

// ─── Speicherzugriff des U880 ────────────────────────────────────────────────
void EM::spiegeln(uint16_t addr, bool write, uint8_t data) {
    if ((men_mask_ >> (addr >> 12)) & 1) spiegel_->speicher(addr, write, data, true);
    else spiegel_->abweg("memRead/memWrite ohne MEN (am Bus vorbei, Testhaken)");
}

bool EM::drivesMemdi(uint16_t addr, Zyklus) {
    last_mem_page_ = uint8_t(addr >> 12);
    const bool men = (men_mask_ >> (addr >> 12)) & 1;
    if (!men && spiegel_) spiegel_->speicher(addr, false, 0xFF, false);
    return men;
}

uint8_t EM::memRead(uint16_t addr) {
    const uint8_t v = uint8_t(dram_[dramCell(cellFor(addr))] & (cellFor(addr) & 1 ? flt_.data_and : flt_.data_and >> 8));
    if (on_access_) {
        Zugriff z; z.cell = cellFor(addr); z.value = v; z.read = true; z.addr8 = addr;
        meldeZugriff(z);
    }
    if (spiegel_) spiegeln(addr, false, v);
    return v;
}

void EM::memWrite(uint16_t addr, uint8_t data) {
    // WE = 0 unterdrueckt nur WRI (A26/06); der Zyklus selbst gehoert trotzdem der Karte
    // (MEMDI), der K1520-RAM wird also auch nicht beschrieben.
    const bool we = (we_mask_ >> (addr >> 12)) & 1;
    if (we) dram_[dramCell(cellFor(addr))] = data;
    if (on_access_) {
        Zugriff z; z.cell = cellFor(addr); z.value = data; z.read = false; z.addr8 = addr;
        z.wirksam = we;
        meldeZugriff(z);
    }
    if (spiegel_) spiegeln(addr, true, data);
}

void EM::rebuildMap() {
    const bool on = mode8_ && ramen_;          // MEN = ¬(8/16 ∧ RAMEN ∧ PEN)
    men_mask_ = 0;
    we_mask_  = 0;
    for (int p = 0; p < 16; ++p) {
        const uint8_t a = attr_[p];
        uint32_t base = (a & kAttrNA15 ? 0u : 0x8000u) | (a & kAttrNA14 ? 0u : 0x4000u);
        if (cfg_.variante == Variante::EM256)
            base |= uint32_t(seg_) << 16;      // SG1·128K + SG0·64K
        else if (cfg_.variante == Variante::EM1024)
            base |= uint32_t(seg_ | (segx_ << 2)) << 16;   // SG3..SG0 · 64K
        page_base_[p] = base | (uint32_t(mb_) << 20);
        if (on && !(a & kAttrNPen)) men_mask_ |= uint16_t(1u << p);
        if (!(a & kAttrNWe))        we_mask_  |= uint16_t(1u << p);
    }
}

// ─── PIO-Ausgaenge → Betriebsartensteuerung ───────────────────────────────────
void EM::pinsFromPio() {
    const auto st = pio_.debugState().port[1];
    const uint8_t drive = st.mode == 0 ? 0xFF : st.mode == 3 ? uint8_t(~st.dir) : 0x00;
    // Wo die PIO nicht treibt: Pull-ups R4 bzw. offene TTL-Eingaenge ⇒ H.
    const uint8_t pins = uint8_t((st.out & drive) | ~drive);
    seg_     = pins & 0x03;
    ramen_   = !(pins & kPbNRamen);
    stop_    = !(pins & kPbNStop);
    reset16_ = (pins & kPbReset) != 0;
    trq8_    = !(pins & kPbNTrq8);
    pr_      = (pins & kPbPr) != 0;
    if (pr_) per_ff_ = false;                  // PR haelt das Paritaets-FF zurueckgesetzt
}

void EM::pinsToCpu() {
    u8k_.setResetLine(reset16_);               // /RES = ¬RESET16 (A31, A55)
    u8k_.setMI(trq8_);                         // µI = /TRQ8 (Q12), aktiv = L
    u8k_.setStop(stop_);                       // STOP = PIO B3
}

void EM::updateFromPio() {
    pinsFromPio();
    pinsToCpu();
    updateMode();
}

void EM::updateMode() {
    if (reset16_) {
        // X15: RESET OUT loescht A33 und A34; U8001 im Reset ⇒ µ0 = H (Zilog §9.7).
        a33_ = 0;
        if (map_present_) {                      // Mapper-Register (74HCT273 /MR) und SEGT-Latch ebenso
            if (!flt_.mreg_stuck) map_reg_ = 0;
            segt_pending_ = false;
            u8k_.setSEGT(false);
        }
        vector8_ = 0;
        vi_pending_ = false;
        u8k_.setVI(false);
        // Schrittbetrieb: der Befehl ist abgebrochen; /DS geht mit dem Reset hoch und taktet PH.
        if (!diag_log_.empty() || standing_.valid) ph_ = dgo_;
        diag_log_.clear();
        standing_ = Standing{};
        diag_wait_ = false;
        steps_done_ = 0;
        // A53 (CLR an Masse) und A54 haengen NICHT an RESET16 (9005/1, Abb. 8): Zaehler-
        // stand und Selbsthaltung ueberstehen ihn; nur A33 Bit 3 faellt mit A33.
    }
    // TREN = ¬µ0 (A38): µ0 ist aktiv (L) nur nach MSET/MREQ des U8001; im Reset H.
    tren_  = !reset16_ && !u8k_.inReset() && u8k_.moActive();
    busak_ = !reset16_ && u8k_.busAck();
    u8k_.setBusReq(tren_ && trq8_);            // /BUSRQ = ¬(TREN ∧ TRQ8), A212/11 → Q11
    // FF A29 (§7.4): /S = ¬RESET16, /R = ¬(¬(TREN ∧ BUSAK' ∧ TRQ8) ∧ ¬RESET16),
    // D = H, C = M1 des U880 (onU880M1).
    const bool s_n = !reset16_;
    const bool r_n = !(!(tren_ && busak_ && trq8_) && !reset16_);
    if (!s_n)      mode8_ = true;              // /S hat bei /S = /R = 0 beim 7474 Q = H
    else if (!r_n) mode8_ = false;
    m1_setzt_a29_ = s_n && r_n;
    rebuildMap();
    updatePioInputs();
}

void EM::updatePioInputs() {
    uint8_t a = uint8_t(a33_ & 0x07);
    if (!vi_pending_)   a |= kPaNVi;
    if (a33_ & 0x10)    a |= kPaInt16;
    // N/S = H im Normalmodus.  Im Reset ist der Pin laut Zilog §9.7 undefiniert.
    const bool normal = u8k_.inReset() ? cfg_.ns_im_reset : !u8k_.systemMode();
    if (normal)         a |= kPaNS;
    if (mode8_)         a |= kPaM816;
    if (tren_)          a |= kPaTren;
    a = uint8_t((a & flt_.pa_and) | flt_.pa_or);
    const uint8_t b = uint8_t(0x7F | (per_ff_ ? 0 : kPbNPe));
    // Pinpegel: im Reset sind µ0 und /BUSAK inaktiv; das Primitiv raeumt seine Merker erst beim Wiederanlauf.
    if (spiegel_) spiegel_->cpuPins(tren_, busak_, normal);
    if (a != pio_a_in_) { pio_a_in_ = a; pio_.portAWrite(a); bus_.markIntDirty(); }
    if (b != pio_b_in_) { pio_b_in_ = b; pio_.portBWrite(b); bus_.markIntDirty(); }
    if (on_event_) pegelMelden();
}

// ─── Debug: Pegelwechsel ─────────────────────────────────────────────────────
uint8_t EM::pegelSignatur() const {
    return uint8_t((mode8_ ? 0x01 : 0) | ((a33_ & 0x10) ? 0x02 : 0) | (tren_ ? 0x04 : 0) |
                   (busRq16() ? 0x08 : 0) | (busak_ ? 0x10 : 0) | (reset16_ ? 0x20 : 0) |
                   (nviLine() ? 0x40 : 0) | (stop_ ? 0x80 : 0));
}

void EM::pegelMelden() {
    const uint8_t neu = pegelSignatur();
    const uint8_t diff = uint8_t(neu ^ dbg_prev_);
    if (!diff) return;
    dbg_prev_ = neu;
    static const Ereignis k[8] = {Ereignis::Modus, Ereignis::Int16, Ereignis::Tren,
                                  Ereignis::BusRq, Ereignis::BusAk, Ereignis::Reset16,
                                  Ereignis::Nvi,   Ereignis::Stop};
    for (int i = 0; i < 8; ++i)
        if (diff & (1u << i)) emit(k[i], 0, (neu >> i) & 1u, false);
}

const char* EM::ereignisName(Ereignis e) {
    switch (e) {
        case Ereignis::PioSchreiben:  return "PIO-OUT";
        case Ereignis::PioLesen:      return "PIO-IN";
        case Ereignis::Status8:       return "A36-Status8";
        case Ereignis::Vektor8:       return "A34-Vektor8";
        case Ereignis::Status16Lesen: return "A35-Status16-IN";
        case Ereignis::A22Schreiben:  return "A22-OUT";
        case Ereignis::A22Lesen:      return "A22-IN";
        case Ereignis::A33A35:        return "U8001-OUT-A33/A35";
        case Ereignis::Status8Lesen:  return "U8001-IN-Status8";
        case Ereignis::ViQuittung:    return "VI-Quittung";
        case Ereignis::NviQuittung:   return "NVI-Quittung";
        case Ereignis::NmiQuittung:   return "NMI-Quittung";
        case Ereignis::Modus:         return "Moduswechsel";
        case Ereignis::Int16:         return "INT-16";
        case Ereignis::Tren:          return "TREN";
        case Ereignis::BusRq:         return "BUSRQ16";
        case Ereignis::BusAk:         return "BUSAK16";
        case Ereignis::Reset16:       return "RESET16";
        case Ereignis::Nvi:           return "NVI";
        case Ereignis::Stop:          return "STOP16";
        case Ereignis::MapperReg:     return "U8001-OUT-Mapper";
        case Ereignis::MapperFehler:  return "Mapper-SEGT";
    }
    return "?";
}

// ─── U8001: Zeit ─────────────────────────────────────────────────────────────
void EM::advance(int u880Takte) {
    guthaben_ += int64_t(u880Takte) * cfg_.takt_u8001_hz;
    const int64_t f8 = cfg_.takt_u880_hz;
    while (guthaben_ > 0) {
        // Geparkt: im Reset, Bus abgegeben (BUSAK bei anliegendem BUSRQ) oder im Stop.
        // Bis der U880 an der Karte etwas aendert, geschieht dort nichts — die Zeit
        // wird nur verbucht, statt sie in 1-Takt-Schritten abzuzaehlen.
        if (reset16_ || (u8k_.busAck() && tren_ && trq8_) || (u8k_.stopped() && stop_)) {
            const int64_t c = (guthaben_ + f8 - 1) / f8;
            u8k_.cycles += uint64_t(c);
            guthaben_ -= c * f8;
            break;
        }
        if (diag_ && diag_wait_) {               // steht im WAIT: nur die Zeit vergeht
            const int64_t c = (guthaben_ + f8 - 1) / f8;
            u8k_.cycles += uint64_t(c);
            guthaben_ -= c * f8;
            break;
        }
        if (on_step_ && on_step_(u8k_)) break;   // Debugger: Halt VOR dem Schritt
        im_schritt16_ = true;                    // Ereignisse jetzt: vom U8001 ausgeloest
        int c = diag_ ? stepDiag() : u8k_.step();
        im_schritt16_ = false;
        if (diag_ && diag_wait_) continue;
        if (c <= 0) c = 1;
        guthaben_ -= int64_t(c) * f8;
    }
    updatePioInputs();                         // N/S kann sich geaendert haben
}

// ─── Schrittbetrieb (mode_diag.pld) ─────────────────────────────────────────
namespace {
struct CpuSnap {
    uint16_t rg[16], r14[2], r15[2], fcw, pc, psapSeg, psapOff, refresh;
    uint8_t  pcSeg;
    uint64_t cycles;
    Z8kRunState rs;
};
CpuSnap snap(const Z8000& z) {
    CpuSnap s;
    std::copy(std::begin(z.Rg), std::end(z.Rg), s.rg);
    s.r14[0] = z.R14[0]; s.r14[1] = z.R14[1]; s.r15[0] = z.R15[0]; s.r15[1] = z.R15[1];
    s.fcw = z.fcw; s.pc = z.pc; s.pcSeg = uint8_t(z.pcSeg);
    s.psapSeg = z.psapSeg; s.psapOff = z.psapOff; s.refresh = z.refresh; s.cycles = z.cycles;
    s.rs = z.runState();
    return s;
}
void restore(Z8000& z, const CpuSnap& s) {
    std::copy(std::begin(s.rg), std::end(s.rg), std::begin(z.Rg));
    z.R14[0] = s.r14[0]; z.R14[1] = s.r14[1]; z.R15[0] = s.r15[0]; z.R15[1] = s.r15[1];
    z.fcw = s.fcw; z.pc = s.pc; z.pcSeg = s.pcSeg;
    z.psapSeg = s.psapSeg; z.psapOff = s.psapOff; z.refresh = s.refresh; z.cycles = s.cycles;
    z.setRunState(s.rs);
}
bool hasDs(const Z8kBusCycle& c) { return c.st != Z8kStatus::Internal && c.st != Z8kStatus::Refresh; }
}  // namespace

void EM::setStepMode(bool on) {
    diag_ = on && cfg_.variante == Variante::EM1024;
    diag_log_.clear();
    standing_ = Standing{};
    diag_wait_ = false;
    ph_ = false;
}

int EM::stepDiag() {
    const CpuSnap before = snap(u8k_);
    diag_pos_ = 0;
    standing_ = Standing{};
    diag_in_step_ = true;
    const int c = u8k_.step();
    diag_in_step_ = false;
    const bool stands = standing_.valid;
    if (stands) {
        restore(u8k_, before);
        diag_wait_ = true;
    } else {
        diag_log_.clear();
    }
    // Die Leitungen der Karte neu anlegen: die Wiederholung darf sie nicht zurueckdrehen.
    u8k_.setVI(vi_pending_);
    if (map_present_) u8k_.setSEGT(segt_pending_);
    pinsToCpu();
    updateMode();
    return stands ? 0 : c;
}

uint16_t EM::peek16(const Z8kBusCycle& c) const {
    if (c.isMemory()) {
        if (mapWindow(c)) return mapWinRead(c);
        const uint32_t z = dramCell(cellFor16(c)) & ~1u;
        if (mapTranslates(c) && (map_reg_ & kMapProt) && !(prot_sram_[mapIndex(c)] & kProtV)) return 0xFFFF;
        return uint16_t(((dram_[z] << 8) | dram_[z + 1]) & flt_.data_and);
    }
    if (c.st == Z8kStatus::Io) return (c.addr & 0x80) ? uint16_t((status8_ << 8) | (c.addr & 0xFF)) : c.addr;
    if (c.st == Z8kStatus::SpecialIo) return map_present_ ? flt_word_ : c.addr;
    if (c.st == Z8kStatus::ViAck) return uint16_t((status8_ << 8) | vector8_);
    return 0xFFFF;
}

uint16_t EM::diagRead(const Z8kBusCycle& c) {
    if (!hasDs(c)) return 0xFFFF;
    if (standing_.valid) return peek16(c);
    if (diag_pos_ < diag_log_.size()) return diag_log_[diag_pos_++];
    if (dgo_ != ph_) {                                   // dieser Zyklus ist frei
        const uint16_t v = read16(c);
        diag_log_.push_back(v);
        ++diag_pos_;
        ++steps_done_;
        ph_ = dgo_;
        return v;
    }
    standing_ = Standing{true, c, peek16(c)};
    uint32_t cell;                                       // /SEGT und Fehlerlatch setzen schon im WAIT
    if (c.isMemory() && !mapWindow(c) && mapTranslates(c)) mapResolve(c, false, cell);
    return standing_.data;
}

void EM::diagWrite(const Z8kBusCycle& c, uint16_t v) {
    if (!hasDs(c) || standing_.valid) return;
    if (diag_pos_ < diag_log_.size()) { ++diag_pos_; return; }
    if (dgo_ != ph_) {
        write16(c, v);
        diag_log_.push_back(v);
        ++diag_pos_;
        ++steps_done_;
        ph_ = dgo_;
        return;
    }
    standing_ = Standing{true, c, v};
    uint32_t cell;
    if (c.isMemory() && !mapWindow(c) && mapTranslates(c)) mapResolve(c, true, cell);
}

bool EM::setFault(const std::string& name, uint32_t v) {
    if      (name == "dbit")  flt_.data_and &= uint16_t(~(1u << (v & 15)));
    else if (name == "abit")  flt_.cell_and &= ~(1u << (v & 15));
    else if (name == "sg")    flt_.cell_and &= ~(1u << (16 + (v & 3)));
    else if (name == "att")   flt_.att_xor |= uint8_t(1u << (v & 3));
    else if (name == "b0h")   flt_.b0h_xor |= uint8_t(v);
    else if (name == "pioa0") flt_.pa_and &= uint8_t(~v);
    else if (name == "pioa1") flt_.pa_or |= uint8_t(v);
    else if (name == "map")   flt_.map_and &= uint8_t(~(1u << (v & 7)));
    else if (name == "prot")  flt_.prot_and &= uint8_t(~(1u << (v & 7)));
    else if (name == "segtoff") flt_.segt_off = true;
    else if (name == "flt")   flt_.flt_xor |= uint16_t(v);
    else if (name == "a33")   flt_.a33_and &= uint8_t(~v);
    else if (name == "a35")   flt_.a35_and &= uint8_t(~v);
    else if (name == "st8")   flt_.st8_and &= uint8_t(~v);
    else if (name == "mreg")  flt_.mreg_stuck = true;
    else if (name == "mapsys") flt_.map_sys = int(v & 3);
    else return false;
    updateMode();
    return true;
}

// ─── U8001: Segmentweiche A42 + Umschalter A41 ───────────────────────────────
uint32_t EM::segment16(const Z8kBusCycle& c) const {
    uint32_t sg = 0;
    switch (segMode()) {
        case 0:  sg = (a33_ >> 5) & 3u;                              // SG0 = AD5*, SG1 = AD6*
                 break;
        case 1:  sg = (c.isInstructionFetch() ? 1u : 0u)              // SG0 = INSTR (Status 12/13)
                    | (c.system ? 0u : 2u);                           // SG1 = N/S (H = Normal)
                 break;
        default: sg = c.seg & (cfg_.variante == Variante::EM1024 ? 15u : 3u);
                 break;                                              // SG0..SG3 = SN0..SN3 (EM256: nur SN0/SN1, Rest gespiegelt)
    }
    return sg;
}

uint32_t EM::cellForSeg16(const Z8kBusCycle& c) const {
    // Modus 0/1 liefern nur 2 Bit (A33 Bit 5/6 bzw. INSTR/N-S): auch am EM1024 nur Segment 0..3.
    // EM064: SG0/SG1 gehen nicht in die Matrix => Modulo 64 KB spiegelt.
    // MA20/MA21: die Schutztabelle schweigt, es gilt das Latch B0H (ohne 4 MB ist mb_ = 0).
    return ((uint32_t(mb_) << 20) | (segment16(c) << 16) | c.addr) % uint32_t(dram_.size());
}

uint32_t EM::cellFor16(const Z8kBusCycle& c) const {
    if (mapTranslates(c)) return mappedCell(map_sram_[mapIndex(c)], prot_sram_[mapIndex(c)], c.addr);
    return cellForSeg16(c);
}

// ─── Mapper (Entwurf 52) ─────────────────────────────────────────────────────
bool EM::mapResolve(const Z8kBusCycle& c, bool write, uint32_t& cell) {
    const unsigned idx = mapIndex(c);
    cell = mappedCell(map_sram_[idx] & flt_.map_and, prot_sram_[idx] & flt_.prot_and, c.addr);
    if (!(map_reg_ & kMapProt)) return true;
    const uint8_t pr = prot_sram_[idx] & flt_.prot_and;
    const bool block = !(pr & kProtV) || (write && !(pr & kProtW));
    // Ausloeser = BAD | (PX & !SEGT_ansteht): eine reine X-Warnung laedt das Latch nur, wenn noch keine
    // SEGT ansteht; ein gesperrter Zugriff laedt es immer (der letzte gesperrte gewinnt).
    if (!block && (!(pr & kProtX) || segt_pending_)) return true;
    // Fehlerlatch (2 x 574 auf der Platine): der LETZTE Verstoss vor der Quittung steht darin.
    flt_word_ = uint16_t(((idx >> 4) & 15u) << 4 | (c.addr >> 12)            // Segment, A15..A12
                       | 0x0100u | (write ? 0 : 0x0200u)                      // Bit 8 = 1, Bit 9 = R/W (1 = Lesen)
                       | (c.isInstructionFetch() ? 0x0400u : 0)               // Bit 10 = I
                       | ((pr & kProtV) ? 0x0800u : 0) | ((pr & kProtW) ? 0x1000u : 0)
                       | ((pr & kProtX) ? 0x2000u : 0));                      // Bit 11..13 = PV, PW, PX
    segt_pending_ = !flt_.segt_off;
    u8k_.setSEGT(segt_pending_);
    emit(Ereignis::MapperFehler, c.addr, uint16_t(idx), true);
    LOG_DEBUG("EM", "Mapper: SEGT idx=%04X off=%04X word=%04X", idx, c.addr, flt_word_);
    return !block;
}

// Tabellenfenster: Index = Kontext (Register) | I/D (Offsetbit A11) | s = SN0..3 | A15..A12.  SN4/SN5 werden
// ignoriert (Segment 64 + 16k + s zeigt dasselbe Fenster), unabhaengig von der Segmentweichen-Betriebsart.
uint16_t EM::mapWinRead(const Z8kBusCycle& c) const {
    const unsigned idx = mapperIndex(map_reg_ & kMapCtx, (c.addr & 0x0800) != 0, c.seg & 15u, c.addr);
    return uint16_t(((map_sram_[idx] & flt_.map_and) << 8) | (prot_sram_[idx] & flt_.prot_and));   // gerade Haelfte AD8-15 = Seite, ungerade AD0-7 = Schutz
}

void EM::mapWinWrite(const Z8kBusCycle& c, uint16_t v) {
    const unsigned idx = mapperIndex(map_reg_ & kMapCtx, (c.addr & 0x0800) != 0, c.seg & 15u, c.addr);
    if (c.word) { map_sram_[idx] = uint8_t(v >> 8); prot_sram_[idx] = uint8_t(v); }
    else if (c.addr & 1) prot_sram_[idx] = uint8_t(v);
    else                 map_sram_[idx] = uint8_t(v >> 8);
}

uint16_t EM::mapperRead(const Z8kBusCycle&) {
    return uint16_t(flt_word_ ^ flt_.flt_xor);   // SIN, jede Portadresse: nur das Fehlerwort
}

void EM::mapperWrite(const Z8kBusCycle& c, uint16_t v) {
    (void)c;
    map_reg_ = uint8_t(v & kMapMask);             // AD0-7; Bit 5 und 7 reserviert
    emit(Ereignis::MapperReg, c.addr, map_reg_, true);
    LOG_DEBUG("EM", "Mapper-Register <- %02X", map_reg_);
}

void EM::stapelZyklus() {
    // A53 (74193) zaehlt rueckwaerts an T2 = ¬(DS · STATUS 9) — jeden Stapelzugriff,
    // Lesen wie Schreiben (Handbuch Abb. 8).  Gesperrt ist er nur ueber LOAD (A54/10):
    // nach einer NVI-Quittung bleibt er geladen, bis A33 Bit 3 A54 umlegt.
    if (!a54_zaehlt_) return;
    a53_ = uint8_t((a53_ - 1) & 0x0F);
    // NVI = ¬QD als Pegel: faellt QD (Stand 7), liegt NVI an; zaehlt der Zaehler bis
    // 0 → 15 weiter (NVI gesperrt), laesst er es von selbst wieder los.
    u8k_.setNVI(nviLine());
    if (on_event_) pegelMelden();              // NVI-Flanke dem ausloesenden Zyklus zuordnen
}

// ─── U8001: Buszyklen ────────────────────────────────────────────────────────
uint16_t EM::read16(const Z8kBusCycle& c) {
    if (c.isMemory()) {
        if (c.st == Z8kStatus::MemStack && !diag_) stapelZyklus();
        if (mapWindow(c)) return mapWinRead(c);   // Tabellenfenster statt Speicher
        uint32_t cell;
        const bool ok = mapTranslates(c) ? mapResolve(c, false, cell) : (cell = cellForSeg16(c), true);
        const uint32_t z = dramCell(cell) & ~1u;                   // gerade Adresse = oberes Byte
        // Unterdrueckter Lesezugriff (V = 0): der Speicher treibt nichts, der Bus bleibt H = FFFFH.
        const uint16_t w = ok ? uint16_t(((dram_[z] << 8) | dram_[z + 1]) & flt_.data_and) : uint16_t(0xFFFF);
        if (on_access_) {
            Zugriff a; a.by16 = true; a.read = true; a.cycle = c; a.word = c.word;
            a.cell  = c.word ? z : z + (c.addr & 1u);
            a.value = c.word ? w : uint16_t((c.addr & 1u) ? (w & 0xFF) : (w >> 8));
            a.wirksam = ok;
            meldeZugriff(a);
        }
        return w;
    }
    if (on_access_ && (c.st == Z8kStatus::Io || c.st == Z8kStatus::SpecialIo)) {
        const uint16_t v = read16Io(c);
        Zugriff a; a.by16 = true; a.io = true; a.read = true; a.cycle = c; a.word = c.word;
        a.value = c.word ? v : uint16_t((c.addr & 1u) ? (v & 0xFF) : (v >> 8));
        meldeZugriff(a);
        return v;
    }
    return read16Io(c);
}

uint16_t EM::read16Io(const Z8kBusCycle& c) {
    switch (c.st) {
        case Z8kStatus::Io:
            // /READ STATUS (A48 · A47): nur AD7 dekodiert, Status-8 auf AD8–15.  Die
            // andere Haelfte treibt niemand, und Pull-ups hat AD auf 9005/1 nicht: sie
            // behaelt, was der U8001 in der Adressphase darauf legte (Buskapazitaet) —
            // die Portadresse.  Am Geraet 2026-09-29: `INB RL0,%0081` = 81H (G5).  Ohne
            // Bit 7 treibt keiner etwas, der Wert ist die ganze Adresse.
            if (c.addr & 0x80) {
                emit(Ereignis::Status8Lesen, c.addr, status8_, true);
                return uint16_t(((status8_ & flt_.st8_and) << 8) | (c.addr & 0x00FF));
            }
            return c.addr;
        case Z8kStatus::ViAck: {
            // READ VEKTOR: A34 auf AD0–7, Status-8 auf AD8–15; loescht INT von A34.
            const uint16_t id = uint16_t((status8_ << 8) | vector8_);
            vi_pending_ = false;
            u8k_.setVI(false);
            emit(Ereignis::ViQuittung, 0, id, true);
            updatePioInputs();
            return id;
        }
        case Z8kStatus::NviAck:
            // DS · R/W · Status 6 an A54/08 legt Q10 (= LOAD von A53) auf L: A53 laedt
            // die Vorlast (QD = H ⇒ NVI weg) und BLEIBT geladen.  Steht A33 Bit 3 noch
            // auf 1, haelt es A54/13 auf L und Q10 kehrt nach dem Impuls auf H zurueck —
            // der Zaehler laeuft weiter (Handbuch §1.12: Bit 3 vor dem RET ruecksetzen).
            a53_ = a53Vorlast(cfg_);
            a54_zaehlt_ = (a33_ & 0x08) != 0;
            u8k_.setNVI(nviLine());
            emit(Ereignis::NviQuittung, 0, a53_, true);
            if (on_event_) pegelMelden();
            return 0xFFFF;
        case Z8kStatus::NmiAck:
            // /PR = ¬PR · /NMI-ACK (9005/1: A45 Y5 → A38/08 → A212/06 → A48/04; A48/06
            // → X3 A13 → Setzeingang A46/10 auf 9000/1) — die Quittung loescht den
            // Paritaetsfehler wie PR (Handbuch §1.3, G5).  Kennung: niemand treibt AD,
            // und eine Adresse legt der U8001 dabei nicht an (Zilog §9.4.5) ⇒ FFFFH
            // bleibt eine Annahme.
            per_ff_ = false;
            emit(Ereignis::NmiQuittung, 0, 0, true);
            updatePioInputs();
            return 0xFFFF;
        case Z8kStatus::SegTrapAck:
            // Quittung loescht den SEGT-Latch des Mappers (ohne Mapper treibt SEGT nie).
            if (segt_pending_) {
                segt_pending_ = false;
                u8k_.setSEGT(false);
                emit(Ereignis::MapperFehler, 0, 0xFFFF, true);   // value = 0xFFFF: Quittung
            }
            return 0xFFFF;
        case Z8kStatus::SpecialIo:
            if (map_present_) return mapperRead(c);    // Spezial-E/A (Status 0011): Mapper (Lesewahl AD2..AD1)
            return c.addr;                             // nicht dekodiert: Adresse bleibt auf AD
        default:
            return 0xFFFF;
    }
}

void EM::write16(const Z8kBusCycle& c, uint16_t v) {
    if (c.isMemory()) {
        if (c.st == Z8kStatus::MemStack && !diag_) stapelZyklus();
        if (mapWindow(c)) { mapWinWrite(c, v); return; }   // Tabellenfenster statt Speicher
        uint32_t cell;
        const bool ok = mapTranslates(c) ? mapResolve(c, true, cell) : (cell = cellForSeg16(c), true);
        const uint32_t z = dramCell(cell) & ~1u;
        if (ok) {                                       // unterdrueckt (V = 0 / W = 0): /WE bleibt aus
            if (c.word) {
                dram_[z]     = uint8_t(v >> 8);
                dram_[z + 1] = uint8_t(v);
            } else if (c.addr & 1) {
                dram_[z + 1] = uint8_t(v);              // ungerade = AD0–7
            } else {
                dram_[z] = uint8_t(v >> 8);             // gerade = AD8–15
            }
        }
        if (on_access_) {
            Zugriff a; a.by16 = true; a.read = false; a.cycle = c; a.word = c.word;
            a.cell  = c.word ? z : z + (c.addr & 1u);
            a.value = c.word ? v : uint16_t((c.addr & 1u) ? (v & 0xFF) : (v >> 8));
            a.wirksam = ok;
            meldeZugriff(a);
        }
        return;
    }
    if (on_access_ && (c.st == Z8kStatus::Io || c.st == Z8kStatus::SpecialIo)) {
        Zugriff a; a.by16 = true; a.io = true; a.read = false; a.cycle = c; a.word = c.word;
        a.value = c.word ? v : uint16_t((c.addr & 1u) ? (v & 0xFF) : (v >> 8));
        meldeZugriff(a);
    }
    if (map_present_ && c.st == Z8kStatus::SpecialIo) {
        mapperWrite(c, v);                              // Spezial-E/A (SOUT/SOUTB, Status 0011), jede Portadresse
        return;
    }
    if (c.st == Z8kStatus::Io && (c.addr & 0x80)) {
        // STB A33 + A35 = Status 2 · DS · Schreiben · AD7 (X13 3–4): BEIDE Register.
        a33_      = uint8_t(v & flt_.a33_and);
        status16_ = uint8_t(v >> 8);
        // A33/10 (Bit 3) an A54/12: gibt A53 frei (Selbsthaltung bis zur NVI-Quittung).
        if (a33_ & 0x08) a54_zaehlt_ = true;
        LOG_DEBUG("EM", "U8001 OUT %04X: A33=%02X A35=%02X", c.addr, a33_, status16_);
        emit(Ereignis::A33A35, c.addr, uint16_t((status16_ << 8) | a33_), true);
        updatePioInputs();
    }
}

void EM::setInt16(bool level) {
    if (spiegel_) spiegel_->abbruch("setInt16 (Testhaken)");
    a33_ = uint8_t(level ? (a33_ | 0x10) : (a33_ & ~0x10));
    LOG_DEBUG("EM", "Host: INT-16 %d (A33=%02X)", level ? 1 : 0, a33_);
    emit(Ereignis::A33A35, 0, uint16_t((status16_ << 8) | a33_), false);
    updatePioInputs();
}

// ─── Save-State ──────────────────────────────────────────────────────────────
namespace {
constexpr uint8_t kEmStateVersion = 1;
template <class T> void put(std::vector<uint8_t>& o, const T& v) {
    const auto* b = reinterpret_cast<const uint8_t*>(&v);
    o.insert(o.end(), b, b + sizeof(T));
}
template <class T> bool get(const uint8_t*& p, const uint8_t* end, T& v) {
    if (size_t(end - p) < sizeof(T)) return false;
    std::memcpy(&v, p, sizeof(T));
    p += sizeof(T);
    return true;
}
}  // namespace

void EM::serialize(std::vector<uint8_t>& o) const {
    put(o, kEmStateVersion);
    // Bit 7 = Mapper bestueckt: so weist ein Block der jeweils anderen Bestueckung ab; ohne Mapper bleibt das Byte bitgleich.
    // Bit 6 = 4 MB; dann folgt hinter SG2P/SG3P das Latch MA20/MA21.
    put(o, uint8_t(uint8_t(cfg_.variante) | (map_present_ ? 0x80 : 0) | (dram_.size() > 0x100000u ? 0x40 : 0)));
    put(o, uint32_t(dram_.size()));
    o.insert(o.end(), dram_.begin(), dram_.end());
    o.insert(o.end(), attr_.begin(), attr_.end());
    pio_.serialize(o);
    const uint8_t f[] = {mode8_, a33_, status8_, vector8_, vi_pending_, status16_,
                         per_ff_, last_mem_page_, pio_a_in_, pio_b_in_, a53_, a54_zaehlt_};
    o.insert(o.end(), std::begin(f), std::end(f));
    put(o, guthaben_);
    // U8001: Register + Ablaufzustand (POD, derselbe Bau liest es wieder).
    for (uint16_t r : u8k_.Rg) put(o, r);
    put(o, u8k_.R14[0]); put(o, u8k_.R14[1]);
    put(o, u8k_.R15[0]); put(o, u8k_.R15[1]);
    put(o, u8k_.fcw); put(o, u8k_.pc); put(o, u8k_.pcSeg);
    put(o, u8k_.psapSeg); put(o, u8k_.psapOff); put(o, u8k_.refresh); put(o, u8k_.cycles);
    put(o, u8k_.runState());
    if (cfg_.variante == Variante::EM1024) put(o, segx_);   // nur die Neuentwicklung; EM064/256 bitgleich
    if (dram_.size() > 0x100000u) put(o, mb_);
    if (map_present_) {                                      // Mapper: Register, Latches, beide SRAMs
        put(o, map_reg_); put(o, uint8_t(segt_pending_)); put(o, flt_word_);
        o.insert(o.end(), map_sram_.begin(), map_sram_.end());
        o.insert(o.end(), prot_sram_.begin(), prot_sram_.end());
    }
}

bool EM::deserialize(const uint8_t*& p, const uint8_t* end) {
    const uint8_t* q = p;
    uint8_t ver = 0, var = 0;
    uint32_t n = 0;
    if (!get(q, end, ver) || ver != kEmStateVersion) return false;
    if (!get(q, end, var) || var != uint8_t(uint8_t(cfg_.variante) | (map_present_ ? 0x80 : 0) | (dram_.size() > 0x100000u ? 0x40 : 0))) return false;
    if (!get(q, end, n) || n != dram_.size() || size_t(end - q) < n + attr_.size()) return false;
    const uint8_t* dram = q;
    q += n;
    const uint8_t* attr = q;
    q += attr_.size();
    Z80PIO pio("tmp");
    if (!pio.deserialize(q, end)) return false;
    uint8_t f[12];
    if (size_t(end - q) < sizeof f) return false;
    std::memcpy(f, q, sizeof f);
    q += sizeof f;
    int64_t guthaben = 0;
    Z8000 z;                                     // Zwischenablage fuer die Register
    if (!get(q, end, guthaben)) return false;
    for (uint16_t& r : z.Rg) if (!get(q, end, r)) return false;
    Z8kRunState rs;
    if (!get(q, end, z.R14[0]) || !get(q, end, z.R14[1]) || !get(q, end, z.R15[0]) ||
        !get(q, end, z.R15[1]) || !get(q, end, z.fcw) || !get(q, end, z.pc) ||
        !get(q, end, z.pcSeg) || !get(q, end, z.psapSeg) || !get(q, end, z.psapOff) ||
        !get(q, end, z.refresh) || !get(q, end, z.cycles) || !get(q, end, rs))
        return false;
    uint8_t segx = 0;
    if (cfg_.variante == Variante::EM1024 && !get(q, end, segx)) return false;
    uint8_t mb = 0;
    if (dram_.size() > 0x100000u && !get(q, end, mb)) return false;
    uint8_t mreg = 0, mseg = 0;
    uint16_t mword = 0;
    const uint8_t *msram = nullptr, *mprot = nullptr;
    if (map_present_) {
        if (!get(q, end, mreg) || !get(q, end, mseg) || !get(q, end, mword) || size_t(end - q) < 2u * kMapEntries) return false;
        msram = q; q += kMapEntries;
        mprot = q; q += kMapEntries;
    }

    // Alles gelesen — jetzt uebernehmen.
    if (spiegel_) spiegel_->abbruch("Save-State geladen");
    std::memcpy(dram_.data(), dram, n);
    std::memcpy(attr_.data(), attr, attr_.size());
    const uint8_t* pp = p + 1 + 1 + 4 + n + attr_.size();
    pio_.deserialize(pp, end);
    mode8_ = f[0]; a33_ = f[1]; status8_ = f[2]; vector8_ = f[3]; vi_pending_ = f[4];
    status16_ = f[5]; per_ff_ = f[6]; last_mem_page_ = f[7]; pio_a_in_ = f[8];
    pio_b_in_ = f[9]; a53_ = f[10]; a54_zaehlt_ = f[11];
    guthaben_ = guthaben;
    segx_ = segx & 0x03;
    mb_ = mb & 0x03;
    if (map_present_) {
        map_reg_ = mreg & kMapMask; segt_pending_ = mseg != 0; flt_word_ = mword;
        std::memcpy(map_sram_.data(), msram, kMapEntries);
        std::memcpy(prot_sram_.data(), mprot, kMapEntries);
    }
    std::copy(std::begin(z.Rg), std::end(z.Rg), std::begin(u8k_.Rg));
    u8k_.R14[0] = z.R14[0]; u8k_.R14[1] = z.R14[1];
    u8k_.R15[0] = z.R15[0]; u8k_.R15[1] = z.R15[1];
    u8k_.fcw = z.fcw; u8k_.pc = z.pc; u8k_.pcSeg = z.pcSeg;
    u8k_.psapSeg = z.psapSeg; u8k_.psapOff = z.psapOff; u8k_.refresh = z.refresh;
    u8k_.cycles = z.cycles;
    u8k_.setRunState(rs);                        // Pins der CPU wie gesichert
    pinsFromPio();                               // abgeleitete Pins (ohne Rueckwirkung)
    // tren_/busak_/A29-Freigabe/Abbildung nachziehen; der Rest ist mit dem Gesicherten
    // gleich (unter RESET16 waren A33/A34 ohnehin geloescht).
    updateMode();
    if (map_present_) u8k_.setSEGT(segt_pending_);   // /SEGT-Pegel traegt Z8kRunState nicht: aus dem Latch
    dbg_prev_ = pegelSignatur();                 // ein Laden ist kein Pegelwechsel
    p = q;
    return true;
}

void EM::injectParityError() {
    if (spiegel_) spiegel_->abbruch("injectParityError (Testhaken)");
    if (pr_) return;
    per_ff_ = true;
    updatePioInputs();
}
