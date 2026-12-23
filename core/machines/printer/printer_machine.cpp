/**
 * @file printer_machine.cpp
 * @brief Drucker — Aufbau, Lebenslauf, Laufschleife (WP1, Entwurf 49).
 * @see printer_machine.h, doc/design/49_k1520printer.md
 */

#include "core/machines/printer/printer_machine.h"
#include "core/machines/printer/drucker_zeichen.h"
#include "core/logger.h"

const char* PrinterMachine::typName(Config::Typ t)
{
    switch (t) {
        case Config::Typ::Sd1157_264: return "SD 1157/264";
        case Config::Typ::K6316_Ifss: return "K6316 (IFSS)";
        case Config::Typ::K6316_V24:  return "K6316 (V.24)";
        case Config::Typ::K6313_V24:  return "K6313 (V.24)";
        case Config::Typ::K6311_V24:  return "K6311 (V.24)";
        case Config::Typ::K6313_Ifss: return "K6313 (IFSS)";
        case Config::Typ::K6311_Ifss: return "K6311 (IFSS)";
        case Config::Typ::K6314_V24:  return "K6314 (V.24)";
        case Config::Typ::K6314_Ifss: return "K6314 (IFSS)";
    }
    return "Drucker ?";
}

const char* PrinterMachine::katalogGeraet(Config::Typ t)
{
    switch (t) {
        case Config::Typ::Sd1157_264: return "sd1157";
        case Config::Typ::K6316_Ifss:
        case Config::Typ::K6316_V24:  return "k6316";
        case Config::Typ::K6313_V24:
        case Config::Typ::K6313_Ifss: return "k6313";
        case Config::Typ::K6311_V24:
        case Config::Typ::K6311_Ifss: return "k6311";
        case Config::Typ::K6314_V24:
        case Config::Typ::K6314_Ifss: return "k6314";
    }
    return "";
}

const char* PrinterMachine::katalogInterface(const Config& cfg)
{
    switch (cfg.typ) {
        case Config::Typ::Sd1157_264:
            return cfg.sd1157.schnittstelle == Sd1157Steuerung::Config::Schnittstelle::V24 ? "v24" : "ifss";
        case Config::Typ::K6316_Ifss:
        case Config::Typ::K6313_Ifss:
        case Config::Typ::K6311_Ifss:
        case Config::Typ::K6314_Ifss: return "ifss";
        default: return "v24";
    }
}

bool PrinterMachine::typAus(const std::string& geraet, const std::string& interface, Config::Typ& typ, std::string& fehler)
{
    using T = Config::Typ;
    if (interface != "v24" && interface != "ifss") {
        fehler = "Drucker: interface = " + interface + " unbekannt (v24 | ifss)";
        return false;
    }
    const bool ifss = interface == "ifss";
    if (geraet == "sd1157") typ = T::Sd1157_264;   // die Interface-Wahl ist dort der Schalterblock (PrinterMachine::Config::sd1157.schnittstelle)
    else if (geraet == "k6316") typ = ifss ? T::K6316_Ifss : T::K6316_V24;
    else if (geraet == "k6313") typ = ifss ? T::K6313_Ifss : T::K6313_V24;
    else if (geraet == "k6314") typ = ifss ? T::K6314_Ifss : T::K6314_V24;
    else if (geraet == "k6311") typ = ifss ? T::K6311_Ifss : T::K6311_V24;
    else {
        fehler = "Drucker: geraet = " + geraet + " unbekannt (sd1157 | k6316 | k6313 | k6314 | k6311)";
        return false;
    }
    return true;
}

namespace {
static_assert(Sd1157Steuerung::CPU_HZ == K6316Steuerung::CPU_HZ && Sd1157Steuerung::CPU_HZ == K6313Ccb::CPU_HZ,
              "alle Drucker laufen mit 2,4576 MHz");

/// Fuellt ein leeres ROM-Feld der Karte aus dem Katalog: SD 1157 je `rom_repariert` (Vorgabe repariert), sonst die Vorgabe des Typs.
/// Ein bereits gesetztes `rom_extern` (Aufrufer hat eine Fassung gewaehlt, `rom=` der C-ABI, Tests) bleibt unberuehrt.
/// Fehlt der Katalog oder ist er fehlerhaft: klare Ausnahme (die C-ABI meldet sie ueber k1520_last_init_error), kein Rueckfall.
PrinterMachine::Config mitRom(PrinterMachine::Config cfg)
{
    using Typ = PrinterMachine::Config::Typ;
    std::vector<uint8_t>* slot = nullptr;
    switch (cfg.typ) {
        case Typ::Sd1157_264: slot = &cfg.sd1157.rom_extern; break;
        case Typ::K6316_Ifss:
        case Typ::K6316_V24:  slot = &cfg.k6316.rom_extern; break;
        default:              slot = &cfg.k6313.rom_extern; break;
    }
    if (!slot->empty()) return cfg;
    const auto kat = DruckerRomKatalog::gemeinsam();
    if (!kat->ok()) throw std::runtime_error(kat->fehler());
    const std::string geraet = PrinterMachine::katalogGeraet(cfg.typ), interface = PrinterMachine::katalogInterface(cfg);
    const DruckerRomEintrag* e = cfg.typ == Typ::Sd1157_264 ? kat->finde(geraet, interface, cfg.sd1157.rom_repariert ? "sd1157-repariert" : "sd1157-original")
                                                            : kat->vorgabe(geraet, interface);
    if (!e || !e->daten) throw std::runtime_error("Drucker-ROM-Katalog: kein ROM-Eintrag fuer " + geraet + " / " + interface);
    *slot = *e->daten;
    return cfg;
}

std::unique_ptr<DruckerSteuerung> neueSteuerung(const PrinterMachine::Config& cfg, K1520Bus& bus)
{
    switch (cfg.typ) {
        case PrinterMachine::Config::Typ::Sd1157_264:
            return std::make_unique<Sd1157Steuerung>(bus, cfg.sd1157);
        case PrinterMachine::Config::Typ::K6316_Ifss:
        case PrinterMachine::Config::Typ::K6316_V24: {
            K6316Steuerung::Config c = cfg.k6316;
            c.schnittstelle = cfg.typ == PrinterMachine::Config::Typ::K6316_V24 ? K6316Steuerung::Config::Schnittstelle::V24
                                                                               : K6316Steuerung::Config::Schnittstelle::Ifss;
            return std::make_unique<K6316Steuerung>(bus, c);
        }
        case PrinterMachine::Config::Typ::K6313_V24:
            return std::make_unique<K6313Ccb>(bus, cfg.k6313);
        case PrinterMachine::Config::Typ::K6313_Ifss: {
            K6313Ccb::Config c = cfg.k6313;
            c.ifss = true;   // IFSS-Kassette (WP8g); das ROM waehlt der Aufrufer
            return std::make_unique<K6313Ccb>(bus, c);
        }
        case PrinterMachine::Config::Typ::K6314_V24:
        case PrinterMachine::Config::Typ::K6314_Ifss: {
            K6313Ccb::Config c = cfg.k6313;
            c.alsK6314();   // dieselbe Platine, breiterer Wagenweg und breiteres Blatt (WP11)
            c.ifss = cfg.typ == PrinterMachine::Config::Typ::K6314_Ifss;
            return std::make_unique<K6313Ccb>(bus, c);
        }
        case PrinterMachine::Config::Typ::K6311_V24:
        case PrinterMachine::Config::Typ::K6311_Ifss: {
            K6313Ccb::Config c = cfg.k6313;
            c.alsK6311();   // dieselbe Karte, Hardware aus dem ROM erschlossen [?]
            c.ifss = cfg.typ == PrinterMachine::Config::Typ::K6311_Ifss;
            // Abzug 13325212 (IFSS) schaltet je Papiereinheit 8 statt 4 Motorschritte (ROM 0F14H/0F8FH/1037H: LD (IX+13),08H gegen 04H im
            // 12128062) bei gleichem Zeilenabstand (1/6", Seitenlaenge 144 halbe Zeilen = 12"): Papierschritt dieses Abzugs = 1/96" (Merkposten Nr. 43).
            if (c.ifss) c.druck.pv_schritt_nenner = 2;
            return std::make_unique<K6313Ccb>(bus, c);
        }
    }
    throw std::invalid_argument("unbekannter Druckertyp");
}
}  // namespace

PrinterMachine::PrinterMachine(const Config& cfg)
    : cfg_(mitRom(cfg)), steuerung_(neueSteuerung(cfg_, bus_))
{
    sd1157_ = dynamic_cast<Sd1157Steuerung*>(steuerung_.get());
    k6316_  = dynamic_cast<K6316Steuerung*>(steuerung_.get());
    k6313_  = dynamic_cast<K6313Ccb*>(steuerung_.get());
    steuerung_->attachToBus(bus_);
    // Kette mit der Steuerung als einziger Karte (CTC, PIO, SIO stehen in ihr, Reihenfolge dort).
    bus_.setInterruptChain({&steuerung_->unterbrechung()});
    // Textprotokoll (Entwurf 49 §16): Lage des Zeichengenerators im ROM dieser Steuerung
    {
        using drucker_zeichen::Familie;
        Familie f = Familie::K6313;
        const std::vector<uint8_t>* rom = &cfg_.k6313.rom_extern;
        if (sd1157_) { f = Familie::Sd1157; rom = &cfg_.sd1157.rom_extern; }
        else if (k6316_) { f = Familie::K6316; rom = &cfg_.k6316.rom_extern; }
        else if (cfg_.typ == Config::Typ::K6311_V24 || cfg_.typ == Config::Typ::K6311_Ifss) f = Familie::K6311;
        auto satz = drucker_zeichen::fuer(f, *rom);
        steuerung_->druck().text().einrichten(std::move(satz.tabellen), std::move(satz.zeichen));
    }
    // Schnittstellen nach aussen (Entwurf 19 §3, 49 §4.4): Reihenfolge = Hub-Index = C-ABI-Index: IFSS (B), V.24 (A).
    steuerung_->setzeHubAktiv(true);
    hub_.registriere(steuerung_->serialAnschluss(false));
    hub_.registriere(steuerung_->serialAnschluss(true));
    tonAusgabeAnlegen();                 // Summer (Entwurf 49 §17): eigene Tonstrecke, keine SOUND-Karte
    powerOn();
}

PrinterMachine::~PrinterMachine() = default;

const FormatCatalog& PrinterMachine::formatCatalog() const
{
    static const FormatCatalog leer;
    return leer;
}

std::vector<k1520::serial::SerialAnschluss*> PrinterMachine::serielleAnschluesse()
{
    return {&steuerung_->serialAnschluss(false), &steuerung_->serialAnschluss(true)};
}

void PrinterMachine::powerOn()
{
    steuerung_->powerOn();
    total_cycles_ = 0;
    resetHardware();
    LOG_INFO("PRINTER", "%s: Netz ein", typName(cfg_.typ));
}

void PrinterMachine::reset()
{
    bestueckungAbschliessen();
    resetHardware();
}

void PrinterMachine::resetHardware()
{
    steuerung_->reset();
    hub_.gastZurueckgesetzt();   // XOFF-/RTS-Halt des alten Gastes gilt nicht weiter
    serial_naechst_ = 0;
    bus_.clearNMI();
    bus_.releaseINT();
    bus_.markIntDirty();
}

int PrinterMachine::run(int max_cycles)
{
    bestueckungAbschliessen();
    if (nmi_taster_.exchange(false, std::memory_order_relaxed)) bus_.assertNMI();
    Z80& cpu = steuerung_->cpu();
    int remaining = max_cycles;
    while (remaining > 0 && !stop_.load(std::memory_order_relaxed)) {
        k1520::logging::Logger::instance().update(total_cycles_, cpu.PC, 0);
        bus_.updateInterruptChain();
        // Nach `EI` erst nach dem folgenden Befehl (Z80::ei_schatten, Fund A8).
        if (bus_.isINT() && cpu.interruptAnnehmbar()) cpu.interrupt(bus_.interruptAcknowledge());
        if (bus_.isNMI()) {
            cpu.nmi();
            bus_.clearNMI();
        }
        const int used = cpu.step();
        if (used == 0 && stop_.load(std::memory_order_relaxed)) break;   // Debugger-Halt
        remaining     -= used;
        total_cycles_ += static_cast<uint64_t>(used);
        bool dirty = steuerung_->clockTick(used);
        // Schnittstellen nach aussen (Entwurf 19 §6): der Wandler arbeitet nur alle 1/16 Zeichenzeit.
        if (total_cycles_ >= serial_naechst_) {
            serial_naechst_ = hub_.takt(total_cycles_);
            dirty |= steuerung_->nimmSeriellGeaendert();
        }
        if (dirty) bus_.markIntDirty();
        if (tonSenke()) summerAbtasten(used);
    }
    return max_cycles - remaining;
}

void PrinterMachine::summerAbtasten(int takte)
{
    k1520::audio::TonSenke* senke = tonSenke();
    // Abtastabstand in Maschinentakten: CPU_HZ / 48000 je Abtastwert bei Echtzeit; bei Tempo f laeuft die Maschine f-mal
    // schneller, ein Wirts-Abtastwert umfasst dann f-mal so viele Takte (der Ton wird hoeher, der Puffer laeuft nicht ueber).
    const double abstand = static_cast<double>(CPU_HZ) * tonTempo() / k1520::audio::kAbtastrate;
    summer_rest_ += takte;
    const float x = steuerung_->summerPegel() ? 1.0f : -1.0f;
    // Klang eines kleinen Piezo-Summers (Anwenderwunsch 2026-12-21: leiser, "quaekiger"): Hochpass ~1 kHz nimmt dem
    // 600-Hz-Rechteck den Grundton, ein Bandpass bei 3 kHz (Q 4, RBJ) bildet die Resonanz der Piezoscheibe nach.
    // Feste Koeffizienten fuer 48 kHz Wirtsabtastrate.
    constexpr float HP = 0.88f;                                   // einpoliger Hochpass, Eckfrequenz ~1 kHz
    constexpr float B0 = 0.04565f, A1 = -1.76341f, A2 = 0.90870f;  // Bandpass 3000 Hz, Q 4 (b1 = 0, b2 = -b0), normiert
    constexpr float PEGEL = 0.12f;                                // Gesamtlautstaerke (vorher 0,25 Rechteck: zu laut)
    while (summer_rest_ >= abstand) {
        summer_rest_ -= abstand;
        const float hp = x - summer_x_ + HP * summer_y_;
        summer_x_ = x;
        summer_y_ = hp;
        const float bp = B0 * (hp - bp_x2_) - A1 * bp_y1_ - A2 * bp_y2_;
        bp_x2_ = bp_x1_; bp_x1_ = hp; bp_y2_ = bp_y1_; bp_y1_ = bp;
        const float aus = PEGEL * (0.35f * hp + 1.6f * bp);
        summer_puffer_[2 * summer_n_] = summer_puffer_[2 * summer_n_ + 1] = aus;
        if (++summer_n_ == SUMMER_BLOCK) {
            senke->schreibe(summer_puffer_, summer_n_);
            summer_n_ = 0;
        }
    }
}
