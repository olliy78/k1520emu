#include "a5120.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include "core/filesystem/geometry_probe.h"
#include "core/logger.h"

namespace {
// ZVE1↔ZVE2 boot handshake: ZVE2 (DMA-CPU) writes [0x03F8]=3 once it has copied
// all boot sectors into RAM (boot ROM ZVE2_DONE at 0x026B). The machine watches
// this shared RAM flag to know when to release /BUSRQ back to ZVE1.
constexpr uint16_t kZve2DoneFlagAddr = 0x03F8;
constexpr uint8_t  kZve2DoneValue    = 0x03;

// ── SCPX 1526 Laufzeit-Read: Adressen fuer den os-gated „gehaltenen Bus" ──────
// (doc/analyse_scpx_com_load.md §7/§9.4b).  ZVE1 erreicht den CONIN-Wartepunkt
// E079, sobald der interaktive A>-Prompt bereit ist (= „OS laeuft").  Der Laufzeit-
// BIOS-Read poist eine ZVE2-Lese-Koroutine, setzt [EC0B]=E8B5 und wartet an der
// Poll-Schleife E8B5; ZVE2 signalisiert das Read-Ende, indem es [EC0B] auf einen
// Fortsetzungs-Vektor != E8B5 schreibt (ZVE1 macht dann JP (HL)).
constexpr uint16_t kScpxPromptPC     = 0xE079;  // interaktiver Prompt erreicht → os_running_
constexpr uint16_t kScpxPollWaitPC   = 0xE8B5;  // ZVE1-Poll-Wait auf [EC0B]
constexpr uint16_t kScpxContVecAddr  = 0xEC0B;  // ZVE2→ZVE1 Fortsetzungs-Vektor (16-Bit)
constexpr uint16_t kScpxPollWaitArm  = 0xE8B5;  // [EC0B]-Wert waehrend des Wartens (== PollWaitPC)
// No-Progress-Watchdog: findet ZVE2 sein IDAM nicht (z. B. FM/MFM-Erkennung einer nicht
// passenden Diskette), re-armt der Matcher (E9C8) endlos und signalisiert nie [EC0B]≠E8B5.
// Nach so vielen gehaltenen Takten ohne Fortschritt geben wir den Bus frei, damit ZVE1 laeuft
// und der Index-Interrupt (Record-not-found → [EC0B]=E998, FM/MFM-Retry) greift — wie beim Boot.
// ~3 Umdrehungen (Index-Periode ≈490000 Takte); ein erfolgreicher Sektor-Read (inkl. IDAM-Suche
// ueber max. 1 Umdrehung + 1024-B-Streaming) liegt deutlich darunter → Watchdog trifft nur Fehler.
constexpr long long kHeldReadWatchdogCycles = 1'500'000;
}  // namespace

// Baut das DriveProfile-Array der 4 K5122-Slots aus den Profilnamen der Config.
// Unbekannte Namen liefert builtinDriveProfile als Default-Profil (K5601).
static std::array<DriveProfile, 4> profilesFromConfig(const A5120Machine::Config& cfg) {
    return { builtinDriveProfile(cfg.drive_profiles[0]),
             builtinDriveProfile(cfg.drive_profiles[1]),
             builtinDriveProfile(cfg.drive_profiles[2]),
             builtinDriveProfile(cfg.drive_profiles[3]) };
}

// K2526-Bruecken aus der Bildschirmkarte (Entwurf 33 N1, §3.5): nur Port 0AH Bit 6
// (BS-PIO B6 = config_bridges Bit 1) ist massgeblich — gesetzt = BAB1 (K7023, 16×64 ab FC00H),
// offen = BAB2 (K7024).  CP/A 25.09.89 waehlt danach beim Kaltstart (doc/a5120_alt/k7023.md).
// Bit 5/7 bleiben unveraendert, K7024 allein = 00H wie bisher (bitgleich).  Bei `Beide`
// liefert der Umschalter die Bruecke zur Laufzeit (K2526::setBrueckenQuelle, Konstruktor).
static K2526::A5120Config zreKonfig(const A5120Machine::Config& cfg) {
    K2526::A5120Config z;
    if (cfg.bildschirm == A5120Machine::Config::Bildschirm::K7023)
        z.config_bridges = 0x02;
    z.laderom = cfg.laderom;   // AP A7: Lade-ROM-Fassung (Vorgabe V0.9_2 = zre.rom)
    return z;
}

// Default-Konstruktor delegiert an die Config-Variante (Default = 4× K5601).
A5120Machine::A5120Machine() : A5120Machine(Config{}) {}

namespace {
constexpr uint32_t kTaktNenn = 2457600;        ///< Maschinentakt (K5126: FDC- und Indexzeiten)
constexpr uint8_t  kKennungK5126 = 0x26;       ///< Kennbyte des K5126-Blocks im Zustand
}  // namespace

A5120Machine::A5120Machine(const Config& cfg)
    : zre_(bus_, zreKonfig(cfg))
    , ops_()
    , screen_(bus_, cfg.bildschirm == Config::Bildschirm::DSY5 ? K7024::A5120Config::forDsy5()
                                                             : K7024::A5120Config{})
    , ass_(bus_)
    // Laufwerksbestueckung aus der Config; Default = A5120-Standard-Buerokonfiguration
    // (4× K5601, 5,25"-MFM). Per C-API/GUI/Config-Datei ueberschreibbar.
    , afs_(bus_, profilesFromConfig(cfg), 2450000,
           K5122::Config{cfg.afs == Config::Afs::K5120 ? K5122::Bauart::K5120
                                                       : K5122::Bauart::K5122})
    // Laufwerksverwaltung + Formatkatalog (wirft, wenn data/formats.yaml fehlt).
    , lw_(afs_, profilesFromConfig(cfg))
{
    using R = Config::Ram;
    using B = Config::Bildschirm;
    ausf_       = cfg.ausfuehrung;   // nur Huelle (C-ABI-Abfrage); entschieden wird unten
    ram_        = cfg.ram;
    bildschirm_ = cfg.bildschirm;
    if (ausf_ == Config::Ausfuehrung::Acht)
        throw std::invalid_argument("A5120 8 Zoll (K5602) ist noch nicht umgesetzt");
    if (bildschirm_ == B::BWS) {
        BwsPoppe::Config bc;
        bc.start64 = cfg.bws_start64;
        bws_ = std::make_unique<BwsPoppe>(bc);
    }
    if (bildschirm_ == B::Beide) {
        if (cfg.bildschirm_schalter != B::K7024 && cfg.bildschirm_schalter != B::K7023)
            throw std::invalid_argument("Umschalter K7024/K7023: Stellung muss K7024 oder K7023 sein");
        schalter_.store(cfg.bildschirm_schalter == B::K7023 ? kSchalterK7023 : kSchalterK7024);
        // Wickelbruecke B6 folgt dem Schalter (Modellentscheidung §3.3/§3.5): bei jedem IN 0AH.
        zre_.setBrueckenQuelle([this]() -> uint8_t {
            return schalter_.load(std::memory_order_relaxed) == kSchalterK7023 ? 0x02 : 0x00;
        });
    }
    if (cfg.em != Config::Em::none && ram_ != R::K3526)
        throw std::invalid_argument("Ein Erweiterungsmodul braucht die K3526 (64 KB) als RAM");

    // RAM (Entwurf 33 §3a Regel 4): K3525-Karten ab 0000H im 4000H-Raster, sonst die K3526.
    const int k3525_anzahl = ram_ == R::K3525_1x ? 1 : ram_ == R::K3525_2x ? 2
                           : ram_ == R::K3525_4x ? 4 : 0;
    for (int i = 0; i < k3525_anzahl; ++i) {
        K3525::Config rc;
        rc.base_addr = static_cast<uint16_t>(i * K3525::kGroesse);
        k3525_[i] = std::make_unique<K3525>(rc);
    }
    // K3521.30 (Option, Entwurf 33 N10b): akkugepuffertes 4-KB-RAM an wahlbarer 4-KB-Adresse.
    if (cfg.k3521_basis < 0 && !cfg.k3521_weitere.empty())
        throw std::invalid_argument("K3521: weitere Karten setzen die erste (k3521_basis) voraus");
    if (cfg.k3521_basis >= 0) {
        if (cfg.k3521_weitere.size() > 3)
            throw std::invalid_argument("K3521: hoechstens 4 Karten");
        std::vector<std::pair<int, std::string>> alle{{cfg.k3521_basis, cfg.k3521_datei}};
        for (const auto& w : cfg.k3521_weitere) alle.emplace_back(w.basis, w.datei);
        for (size_t n = 0; n < alle.size(); ++n) {
            const int b = alle[n].first;
            if (b < 0 || b > 0xF000 || b % K3521::kRaster != 0)
                throw std::invalid_argument("K3521: Basisadresse muss im 4-KB-Raster 0000H..F000H liegen");
            for (size_t m = 0; m < n; ++m)
                if (alle[m].first == b)   // 4-KB-Raster: gleiche Basis = Ueberdeckung
                    throw std::invalid_argument("K3521: Karten ueberdecken sich (gleiche Basisadresse)");
            K3521::Config kc;
            kc.base_addr = static_cast<uint16_t>(b);
            kc.memdi     = cfg.k3521_memdi;
            k3521_.push_back(std::make_unique<K3521>(kc));
            if (!alle[n].second.empty()) {
                std::string fehler;
                if (!k3521_.back()->dateiBinden(alle[n].second, fehler)) throw std::runtime_error(fehler);
            }
        }
    }
    // Bildschirm: K7023.01 bei FC00H statt der K7024 (die bleibt als Objekt, ungesteckt),
    // bei `Beide` zusaetzlich zur K7024.
    if (bildschirm_ == B::K7023 || bildschirm_ == B::Beide) {
        K7023::Config vc;
        vc.variante_01 = true;
        k7023_ = std::make_unique<K7023>(bus_, vc);
    }
    // Tastatur (Regel 5): K7636 am U-Bus der K2526 (vor powerOn anschliessen, sie wird dort
    // eingeschaltet), sonst die K7637 an der K8025 (Vorgabe, bitgleich).  Frei kombinierbar.
    if (cfg.tastatur == Config::Tastatur::K7636) {
        k7636_ = std::make_unique<K7636>();
        zre_.setUBusGeraet(k7636_.get());
    }
    // Sicherheitsstecker (Kaltstart-Vorgabe): nur merken, die K7637 meldet es beim Einschalten.
    if (cfg.sicherheitsstecker != 0) {
        if (cfg.sicherheitsstecker < 0 || cfg.sicherheitsstecker > 6)
            throw std::invalid_argument("Sicherheitsstecker: Kennung 0..6 erwartet");
        if (k7636_) k7636_->setSicherheitsstecker(cfg.sicherheitsstecker, cfg.sicherheitsstecker_geraet_passt);
        else        kbd_.setSicherheitsstecker(cfg.sicherheitsstecker, cfg.sicherheitsstecker_geraet_passt);
        bedien_stand_.store(cfg.sicherheitsstecker | (cfg.sicherheitsstecker_geraet_passt ? 0 : 0x100));
    }

    // Erweiterungsmodul (A5120.16) — nur auf ausdruecklichen Wunsch.
    if (cfg.em != Config::Em::none) {
        EM::Config ec;
        ec.variante = cfg.em == Config::Em::em064  ? EM::Variante::EM064
                    : cfg.em == Config::Em::em1024 ? EM::Variante::EM1024 : EM::Variante::EM256;
        ec.lesart   = cfg.em_a22_lesart;
        ec.mapper   = cfg.em_mapper && cfg.em == Config::Em::em1024;
        ec.ram4m    = cfg.em_ram4m && ec.mapper;
        ec.einschalt_saat = cfg.em_zufall;
        ec.takt_u8001_hz = cfg.em_mhz * 1'000'000;
        em_ = std::make_unique<EM>(bus_, ec);
    }

    // K5126 (Entwurf 55 K10): eigene Karte auf den Laufwerken der K5122.
    if (cfg.afs == Config::Afs::K5126)
        k5126_ = std::make_unique<k1520::K5126>(
            bus_, std::array<FloppyDriveV2*, 4>{&afs_.drive(0), &afs_.drive(1), &afs_.drive(2), &afs_.drive(3)},
            kTaktNenn);

    // ZVE1 (Haupt-CPU) lebt jetzt auf der K2526-Karte.
    // Verdrahtung mit dem Bus erfolgt im K2526-Konstruktor.
    wireBackplane();

    // Kassette (Option): die K5020 fest gesteckt (30H–37H, zwei K5200).  Ein spaeteres
    // installK5020() lehnt dann wegen „bereits gesteckt“ ab — kein doppeltes Stecken.
    if (cfg.kassette && !installK5020())
        throw std::runtime_error("K5020 (Kassette): " + k5020Fehler());
    // AUP (Option, Entwurf 33 N10c): Tastaturteil auf 40H-43H.
    if (cfg.aup_sonder && !cfg.aup)
        throw std::runtime_error("AUP: aup_sonder nur mit aup");
    if (cfg.aup && !installAup(cfg.aup_alpha, cfg.aup_sonder))
        throw std::runtime_error("AUP: " + aup_fehler_);
}

void A5120Machine::wireBackplane() {
    // Register all cards on K1520 bus in slot order
    // Reihenfolge (K1520Bus::registerMem: Lesen = zuletzt registrierte Karte, Schreiben an
    // alle): zuerst das RAM, darueber der Bildspeicher, danach das Lade-ROM der K2526
    // (doc/design/32 §3, A1/A2; doc/merkposten/a5120_alt.md Nr. 2/4).
    // Slot 1: OPS — K3526 (64 KB) oder K3525-Karten (je 16 KB), niedrigste Prioritaet.
    if (ram_ == Config::Ram::K3526)
        ops_.attachToBus(bus_);
    else
        for (auto& k : k3525_) if (k) k->attachToBus(bus_);

    // K3521.30 (Option): direkt ueber dem RAM, aber unter Bildspeicher und Lade-ROM.
    for (auto& k : k3521_) k->attachToBus(bus_);

    // Slot 5: ABS — K7024 (VRAM F800H-FFFFH) oder K7023 (FC00H-FFFFH), ueberdeckt das RAM.
    if (bildschirm_ == Config::Bildschirm::Beide) {
        // Beide Karten (Entwurf 33 §3.2): ihre Konstruktoren haben sich schon VOR dem RAM
        // angemeldet — abmelden und in der Reihenfolge K7024, K7023 neu anmelden.  Folge der
        // Bus-Regel (Lesen = zuletzt registriert, Schreiben an alle): FC00–FFFFH liest die
        // K7023, F800–FBFFH die K7024, jeder Schreibzugriff trifft beide (Waechter
        // A5120Bildschirm.Ueberlappung*).  Nur je EINE Anmeldung, damit die Seitentabelle des
        // Busses gueltig bleibt (hoechstens kMaxWriteFanout Schreiber je Seite).
        bus_.unregisterMem(&screen_);
        bus_.unregisterMem(k7023_.get());
        screen_.attachToBus(bus_);
        k7023_->attachToBus(bus_);
    } else if (bws_) {
        // Farb-BWS statt der K7024 (die bleibt als Objekt, ungesteckt).  Sie ist nachrangiger
        // Vorrangspeicher: das EM und die RAM-Floppys gewinnen (bws_poppe.h).
        bus_.unregisterMem(&screen_);
        bws_->attachToBus(bus_);
    } else if (k7023_) {
        k7023_->attachToBus(bus_);
    } else {
        screen_.attachToBus(bus_);
    }

    // Slot 4: ZRE (K2526) — I/O ports 00H-0FH, boot ROM 0000H-03FFH
    zre_.attachToBus(bus_);

    // Slot 3: ASS (K8025) — I/O ports 50H-5FH
    bus_.registerIO(&ass_, 0x50, 16);

    // Slot 2: AFS — K5122/K5120 auf 10H-18H (9 Tore), die K5126 auf 10H-17H und 60H-6FH.
    if (k5126_) k5126_->attachToBus();
    else        bus_.registerIO(&afs_, 0x10, 9);
    InterruptSlave* afs_int = k5126_ ? static_cast<InterruptSlave*>(&k5126_->pio())
                                     : static_cast<InterruptSlave*>(&afs_);

    // Interrupt chain (physical slot order: AFS→ASS→ZRE→ABS, OPS has no IRQ)
    // ZRE BS-PIO is on the second chain via Koppelbus (lowest priority)
    if (em_) {
        // A5120.16: E/A-Tore A8H–AFH + Vorrangspeicher (/MEMDI je Zugriff).  Die PIO
        // A32 steht in der IEI/IEO-Kette; empfohlene Steckplaetze (Handbuch §1.1):
        // ASS · ZRE16 · EM064/256 · ZRE — also zwischen ASS und ZRE.  Die Kette selbst
        // wird laut Handbuch nach Montagevorschrift gewickelt (liegt nicht vor).
        em_->attachToBus();
        bus_.setInterruptChain({afs_int, &ass_, em_.get(), &zre_});
    } else {
        bus_.setInterruptChain({afs_int, &ass_, &zre_});
    }

    // MEMDI1/2 der Rueckverdrahtung (BS-PIO A7).  KoppelbusSignal fuehrt den
    // elektrischen Pegel der aktiv-LOW-Leitung (true = H = inaktiv).  Darauf hoert nur
    // eine K3526-Gruppe, die dorthin gebrueckt ist (memdi_source = true) — am A5120
    // keine; Bus-/MEMDI (K1520Bus::memdiActive) ist davon getrennt.
    zre_.onMemdi12([this](bool asserted) {
        koppel_.memdi1.drive(!asserted);
        koppel_.memdi2.drive(!asserted);
    });
    for (auto& k : k3521_) {
        if (k->config().memdi == K3521::Memdi::Bus) continue;
        auto& leitung = k->config().memdi == K3521::Memdi::Memdi1 ? koppel_.memdi1 : koppel_.memdi2;
        K3521* kp = k.get();
        leitung.connect([kp](bool level) { kp->setMemDI(!level); });
    }
    for (int g = 0; g < 4; ++g)
        if (ops_.config().groups[g].memdi_source)
            koppel_.memdi1.connect([this, g](bool level) { ops_.setMemDI(g, !level); });

    // Break-before-execute fuer Debugger (s. Z80::abortBeforeExecute): fordert ein
    // Trace-Callback mitten in der Instruktionsvorbereitung einen Halt an (stop()),
    // wird die Instruktion NICHT mehr ausgefuehrt — PC/Register/Speicher bleiben genau
    // auf dem Stand, den der Callback gemeldet hat. Ohne das lief die Instruktion noch
    // zu Ende und jede Abfrage nach dem Halt sah den Folgezustand.
    // Die Rueckfrage kostet nur etwas, wenn ueberhaupt ein traceCallback installiert ist
    // (also nur unter Debugger/Tracer, nie im GUI-/Produktivlauf).
    auto abort_on_stop = [this]{ return stop_.load(std::memory_order_relaxed); };
    zre_.cpu().abortBeforeExecute  = abort_on_stop;
    zre_.zve2().abortBeforeExecute = abort_on_stop;

    // Koppelbus wiring:
    // ZRE CTC ZC/TO outputs → Koppelbus zc_to[0..2] signals.
    // zc_to[2] is also "fest verdrahtet" back to ZRE CTC CLK/TRG[3] (channel cascade).
    // zc_to[0] feeds K8025 CTC A34 as external baud-rate clock source (W1:7 bridge).
    zre_.ctc().setZCTOCallback([this](int ch, bool lvl) {
        if (ch >= 0 && ch < 3)
            koppel_.zc_to[ch].drive(lvl);
    }, 0x07);   // Koppelbus kennt nur ZC/TO0..2; K3 hat keinen Abnehmer

    // ZRE CTC ZC/TO[2] → ZRE CTC CLK/TRG[3] (hardwired on K2526 via Koppelbus)
    koppel_.zc_to[2].connect([this](bool lvl) {
        zre_.ctc().clkTrg(3, lvl);
    });

    // ZRE CTC ZC/TO[0] → K8025 CTC A34 external clock input (W1:7 "gezeichnete Stellung")
    koppel_.zc_to[0].connect([this](bool lvl) {
        for (int i = 0; i < 4; ++i)
            ass_.ctcA34().clkTrg(i, lvl);
    });

    // K7637 an der K8025 SIO A32, Kanal A — immer, wenn keine K7636 am U-Bus steckt,
    // unabhaengig von RAM und Bildschirm (Entwurf 33 §3a Regel 5).
    if (!k7636_) kbd_.connect(ass_.sioA32(), 0);

    // Schnittstellen nach aussen (Entwurf 19 §3.1, AP-S5).  Taktquelle der Bruecken W1:7
    // und X7–X8 („gezeichnet"): ZRE-CTC K0 — derselbe ZC/TO0, der oben ueber den
    // Koppelbus an die CTC A34 geht.
    ass_.setzeZreTakt([this] { return zre_.ctc().teilerTakte(0); });
    for (int i = 0; i < K8025::SchnittstellenAnzahl; ++i)
        hub_.registriere(ass_.anschluss(static_cast<K8025::Schnittstelle>(i)));
    // Mit der K7636 am U-Bus ist der Stecker X4 (SIO A32 Kanal A) frei: MicroDOS' Zusatzkanal
    // "IFSS" (MSYSG20) sendet dort auf E/A 5CH.  Mit der K7637 haengt die Tastatur am Kanal.
    if (k7636_) {
        ass_.benenne(K8025::ZifssA32A, "IFSS Zusatzkanal", "X4");
        hub_.registriere(ass_.anschluss(K8025::ZifssA32A));
    }
}

// Ausgelagert, damit die heisse Laufschleife nur den Vergleich traegt (Laufzeit, AP-S5).
void A5120Machine::serielleSchnittstellen() {
    serial_naechst_ = hub_.takt(total_cycles_);
    if (ass_.nimmSeriellGeaendert()) bus_.markIntDirty();
    if (aup_sonder_ && aup_->nimmSeriellGeaendert()) bus_.markIntDirty();
}

std::vector<k1520::serial::SerialAnschluss*> A5120Machine::serielleAnschluesse() {
    std::vector<k1520::serial::SerialAnschluss*> v;
    for (int i = 0; i < K8025::SchnittstellenAnzahl; ++i)
        v.push_back(&ass_.anschluss(static_cast<K8025::Schnittstelle>(i)));
    if (k7636_) v.push_back(&ass_.anschluss(K8025::ZifssA32A));   // Index 3, nur mit K7636
    if (aup_sonder_) v.push_back(aup_->anschluss());   // Index 3, mit K7636 Index 4 (N10d)
    return v;
}

// Systemweiter /RESET des K1520-Backplane: ZVE1 + ALLE peripheren Bausteine.
//
// Nur die CPU zurueckzusetzen genuegt nicht.  Ein Reset aus dem laufenden Betrieb
// liess sonst den System-CTC mit den IM2-Vektoren des alten OS weiterzaehlen
// (`vecBase=F8`, Interrupts frei): sobald das Lade-ROM `IM 2`/`LD I,0` setzt und
// `EI` gibt, landet der erste Timer-Interrupt auf einem Fantasie-Vektor aus der
// ROM-Seite 0 → die Boot-Kette entgleist.  Dasselbe gilt fuer die SIOs (halb
// gesendete Tastaturbytes, IUS in der Daisy-Chain) und den K5122 (offener
// Lesetransfer + gehaltenes /BUSRQ).  Auf echter Hardware raeumt die /RESET-
// Leitung des Backplane genau das ab.
bool A5120Machine::installAup(AUP::Alpha alpha, bool sonder) {
    aup_fehler_.clear();
    if (!bestueckbar()) { aup_fehler_ = "AUP nur vor dem ersten Lauf/Reset steckbar"; return false; }
    if (aup_)           { aup_fehler_ = "Es steckt bereits eine AUP"; return false; }
    for (int p = AUP::kBasis; p < AUP::kBasis + 4; ++p) {   // erst pruefen, dann anmelden
        if (const BusDevice* d = bus_.ioOwner(static_cast<uint8_t>(p))) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
            aup_fehler_ = buf;
            return false;
        }
    }
    if (sonder) {
        for (int p = AUP::kBasisSonder; p < AUP::kBasisSonder + 8; ++p) {
            if (const BusDevice* d = bus_.ioOwner(static_cast<uint8_t>(p))) {
                char buf[96];
                std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
                aup_fehler_ = buf;
                return false;
            }
        }
    }
    AUP::Config c;
    c.sonder = sonder;
    c.uhr = &total_cycles_;
    c.takt_hz = 2'457'600;   // ZRE-Takt (wie k6022TaktHz)
    c.alpha = alpha;
    aup_ = std::make_unique<AUP>(c);
    aup_->attachToBus(bus_);
    if (sonder) {
        // [A10] Kette: hinter der K8025.  Takt im Laufweg nur ab hier (aup_sonder_).
        bus_.insertInterruptChainAfter(&ass_, aup_.get());
        hub_.registriere(*aup_->anschluss());
        aup_sonder_ = true;
        bus_.markIntDirty();
    }
    return true;
}

void A5120Machine::resetHardware() {
    stop_.store(false);
    // Ausstehende Disketten-Aenderungen zuerst wegschreiben: der /RESET raeumt den
    // Controller ab, aber das interne Abbild ueberlebt — die gebundene Datei soll
    // ihm auch ueber einen Reset/Power-Cycle hinweg entsprechen.
    afs_.flushDisks();
    zre_.powerOn();     // K2526: Lade-ROM mappen, BS-PIO/CTC/Q240 zuruecksetzen
    zre_.cpuReset();
    afs_.reset();       // K5122: Transfer abbrechen, /BUSRQ frei, PIOs zurueck
    if (k5126_) k5126_->reset();   // K5126: PIO, DMA und FDC; die Koepfe bleiben stehen
    ass_.reset();       // K8025: Baud-CTC + beide SIOs
    hub_.gastZurueckgesetzt();   // XOFF-/RTS-Halt des alten Gastes gilt nicht weiter
    serial_naechst_ = 0;
    kbd_.reset();       // K7637: Tastenwiederholung/LEDs/serielle Warteschlange
    if (em_) em_->reset();  // EM: PIO hochohmig ⇒ RESET16/Pull-ups; DRAM + A22 bleiben
    for (auto& k : k3521_) k->reset();   // K3521: nur der /SUE-Merker faellt, der Inhalt bleibt
    if (aup_) aup_->reset();       // AUP: wie Kommando FFH (Annahme A6), gehaltene Tasten bleiben
    rafReset();             // RAF (gesteckt?): nur das Latch sperrt, der Inhalt bleibt
    ramFloppyReset();       // RAM-Floppy (gesteckt?): Speicher aus, der Inhalt bleibt
    k6022Reset();           // K6022 (gesteckt?): PIOs zurueck, Band und Stanzband bleiben
    k5020Reset();             // K5020 (gesteckt?): PIOs zurueck, Baender bleiben liegen
    gideReset();             // GIDE (gesteckt?): LH, Platte; Medium bleibt
    xtReset();               // XT-Adapter (gesteckt?): Controller im Leerlauf; Platte bleibt
    gunUsbReset();           // GUN-USB (gesteckt?): PIO, VDIP1; Stick bleibt
    gunNetReset();           // KCNet (gesteckt?): PIO, Automat, W5100
    soundReset();             // SOUND-Karte (gesteckt?): AY und CTC
    bus_.clearNMI();
    bus_.releaseINT();
    bus_.releaseWAIT();
    bus_.markIntDirty();   // Daisy-Chain nach dem Reset neu bewerten

    // Run-Loop-Koppelzustand ZVE1↔ZVE2 auf Kaltstart bringen, sonst haengt ein
    // Neustart aus laufendem Betrieb im halb offenen DMA-Handshake fest.
    busrq_active_     = false;
    dma_saw_progress_ = false;
    prev_floppy_int_  = false;
    bus_master_zve2_  = false;
    os_running_       = false;   // (SCPX) os-gated Laufzeit-Read-Gate zuruecksetzen
    held_read_active_ = false;
    held_read_cycles_   = 0;
    held_read_watchdog_ = false;
    screen_.clearScreen();   // Bildschirm sichtbar loeschen
    if (k7023_) k7023_->clearScreen();
    if (bws_) bws_->reset();   // nur das Register; die RAMs behalten ihren Inhalt
    boot_trace_count_ = 0;
}

void A5120Machine::powerOn() {
    // Echter Netz-Aus/Ein: das DRAM verliert seinen Inhalt (K3526 modelliert den
    // unbestimmten Einschaltzustand als 0xFF, s. K3526-Konstruktor). Ohne dieses
    // Loeschen liefe ein Power-Cycle aus dem laufenden Betrieb auf altem RAM-Inhalt
    // weiter — inklusive der Reste des vorherigen OS.
    ops_.fill(0xFF);
    for (auto& k : k3525_) if (k) k->fill(0xFF);
    if (em_) em_->powerOn();
    if (bws_) bws_->powerOn();
    // K3521 (Akkupufferung): Inhalt bleibt auch ueber Netz-Aus/Ein; /SUE faellt im resetHardware().
    rafPowerOn();       // RAF ohne Stand-by-Pufferung: Inhalt weg (Entwurf 22 §3.4)
    ramFloppyPowerOn();
    gidePowerOn();
    xtPowerOn();
    gunUsbPowerOn();
    gunNetPowerOn();
    soundPowerOn();
    resetHardware();
    LOG_INFO("A5120", "Power on: ZVE1 Reset, Lade-ROM aktiv");

#if LOG_LEVEL >= 5
    zre_.cpu().traceCallback = [](const Z80& z) {
        LOG_TRACE("ZVE1",
            "PC=%04X SP=%04X AF=%04X BC=%04X DE=%04X HL=%04X IX=%04X IY=%04X",
            z.PC, z.SP, z.AF, z.BC, z.DE, z.HL, z.IX, z.IY);
    };
#endif
}

void A5120Machine::reset() {
    // Reset-Taste: wie /RESET auf echter Hardware — CPU + alle Bausteine, aber
    // der RAM-Inhalt bleibt stehen (nur Netz-Aus verliert ihn, s. powerOn()).
    bestueckungAbschliessen();
    resetHardware();
    LOG_INFO("A5120", "Reset: ZVE1 Reset, Lade-ROM reaktiviert");
}

// ─── Interrupt-Diagnose (Debugger `ivt`) ─────────────────────────────────────
// Die Daisy-Chain wird hier baustein-fein aufgefaltet (Karte → Chip → Port/Kanal),
// in genau der Prioritaetsreihenfolge, in der interruptAcknowledge() sie ablaeuft:
//   K5122 (ctrl-PIO → data-PIO) → K8025 (SIO A33 → SIO A32 → CTC A34)
//   → K2526 (CTC → BS-PIO).
// Vektoren: PIO je Port programmiert, CTC = Basisvektor | (Kanal<<1), SIO = WR2
// des Kanals B als Basis (die Subtyp-Bits variieren je Anlass → exact=false).
std::vector<A5120Machine::IntSource> A5120Machine::interruptSources() const {
    std::vector<IntSource> out;
    int pos = 0;
    auto addPio = [&](const Z80PIO& pio, const char* name){
        auto st = pio.debugState();
        for (int p = 0; p < 2; ++p) {
            IntSource s;
            s.device  = std::string(name) + " " + (p ? "B" : "A");
            s.vector  = st.port[p].vector;
            s.ie      = st.port[p].ie;
            s.pending = st.port[p].pending;
            s.ius     = st.port[p].ius;
            s.iei     = st.port[p].iei;
            s.chain   = pos++;
            out.push_back(std::move(s));
        }
    };
    auto addCtc = [&](const Z80CTC& ctc, const char* name){
        auto st = ctc.debugState();
        for (int c = 0; c < 4; ++c) {
            IntSource s;
            s.device  = std::string(name) + " ch" + char('0' + c);
            s.vector  = (uint8_t)(st.vecBase | (c << 1));   // wie Z80CTC::getVector()
            s.ie      = st.ch[c].intEn;
            s.pending = st.ch[c].intPending;
            s.ius     = st.ch[c].ius;
            s.iei     = st.ch[c].iei;
            s.chain   = pos++;
            out.push_back(std::move(s));
        }
    };
    auto addSio = [&](const Z80SIO& sio, const char* name){
        auto st = sio.debugState();
        for (int c = 0; c < 2; ++c) {
            IntSource s;
            s.device  = std::string(name) + " " + (c ? "B" : "A");
            s.vector  = st.ch[1].wr2;          // Basisvektor steht in WR2 des Kanals B
            s.exact   = false;                 // + Subtyp-Bits (Rx/Tx/Ext) je Anlass
            s.ie      = (st.ch[c].wr1 & 0x1F) != 0;
            s.pending = st.ch[c].irqRx || st.ch[c].irqTx || st.ch[c].irqExt;
            s.ius     = st.ch[c].ius;
            s.iei     = st.ch[c].iei;
            s.chain   = pos++;
            out.push_back(std::move(s));
        }
    };
    if (k5126_) {
        addPio(k5126_->pio(), "K5126 PIO");
    } else {
        addPio(afs_.ctrlPio(), "K5122 ctrl-PIO");
        addPio(afs_.dataPio(), "K5122 data-PIO");
    }
    addSio(ass_.sioA33(),  "K8025 SIO-A33 (DFUE)");
    addSio(ass_.sioA32(),  "K8025 SIO-A32 (Tastatur)");
    addCtc(ass_.ctcA34(),  "K8025 CTC-A34");
    if (aup_sonder_) {
        addSio(*aup_->sio(), "AUP SIO-A13 (Sonderschnittstelle)");
        addCtc(*aup_->ctc(), "AUP CTC-A12");
    }
    if (em_) addPio(em_->pio(), "EM PIO-A32");
    addCtc(zre_.ctc(),     "K2526 CTC");
    addPio(zre_.bsPio(),   "K2526 BS-PIO");
    return out;
}

// ─── Snapshot / reverse-debugging support ────────────────────────────────────
// Capture/restore is exact for CPU + 64 KB RAM (see MachineSnapshot doc in a5120.h).
// Z80 register pairs are unions, so copying the 16-bit views restores all sub-bytes.
static void saveZ80(const Z80& z, A5120Machine::MachineSnapshot::Z80Regs& r) {
    r.AF=z.AF; r.BC=z.BC; r.DE=z.DE; r.HL=z.HL; r.IX=z.IX; r.IY=z.IY;
    r.PC=z.PC; r.SP=z.SP; r.AF_=z.AF_; r.BC_=z.BC_; r.DE_=z.DE_; r.HL_=z.HL_;
    r.I=z.I; r.R=z.R; r.IM=z.IM; r.IFF1=z.IFF1; r.IFF2=z.IFF2;
    r.halted=z.halted; r.cycles=z.cycles;
}
static void loadZ80(Z80& z, const A5120Machine::MachineSnapshot::Z80Regs& r) {
    z.AF=r.AF; z.BC=r.BC; z.DE=r.DE; z.HL=r.HL; z.IX=r.IX; z.IY=r.IY;
    z.PC=r.PC; z.SP=r.SP; z.AF_=r.AF_; z.BC_=r.BC_; z.DE_=r.DE_; z.HL_=r.HL_;
    z.I=r.I; z.R=r.R; z.IM=r.IM; z.IFF1=r.IFF1; z.IFF2=r.IFF2;
    z.halted=r.halted; z.cycles=r.cycles;
}

void A5120Machine::captureState(MachineSnapshot& s, bool raf_inhalt) const {
    if (ram_ == Config::Ram::K3526) {
        std::memcpy(s.ram.data(), ops_.rawPtr(), s.ram.size());
    } else {
        // K3525: nur die gesteckten Karten; unbelegte Bereiche wie der offene Bus (FFH).
        s.ram.fill(0xFF);
        for (const auto& k : k3525_)
            if (k) std::memcpy(s.ram.data() + k->config().base_addr, k->rawPtr(), K3525::kGroesse);
    }
    saveZ80(zre_.cpu(),  s.zve1);
    saveZ80(zre_.zve2(), s.zve2);
    s.rom_enabled     = zre_.isRomEnabled();
    s.busrq_active    = busrq_active_;
    s.dma_progress    = dma_saw_progress_;
    s.bus_master_zve2 = bus_master_zve2_;
    s.total_cycles    = total_cycles_;
    // Device-internal state needed for a working keyboard after a loadstate.
    // A working keyboard needs more than the keyboard SIO itself: the OS scans
    // the keyboard from its timer ISR, so the system CTC (Q302) and its BS-PIO,
    // plus the SIO's baud CTC (A34), must resume in phase too — otherwise the
    // timer-scan vs serial-latency race re-appears and keystrokes are dropped.
    // The serialise order here MUST match the deserialise order in restoreState().
    s.device_state.clear();
    zre_.ctc().serialize(s.device_state);        // K2526 Q302 system timer
    zre_.bsPio().serialize(s.device_state);      // K2526 BS-PIO
    ass_.ctcA34().serialize(s.device_state);     // K8025 baud CTC
    ass_.sioA32().serialize(s.device_state);     // K8025 keyboard/printer SIO
    kbd_.serialize(s.device_state);              // K7637 keyboard peripheral
    // Floppy controller: both PIOs, the latched control signals and — the point
    // of this — the mechanical head position (cylinder) of each drive, so disk
    // access (dir, file reads/writes) resumes with the head on the right track.
    afs_.serialize(s.device_state);              // K5122 floppy controller
    screen_.serialize(s.device_state);           // K7024 VRAM (v4: screen survives loadstate)
    // v7: Erweiterungsmodul (A5120.16) — Kennbyte 0 = keins, 1 = EM-Block folgt
    // (DRAM, Attributspeicher, PIO, Register, U8001 mit Ablaufzustand).
    s.device_state.push_back(em_ ? 1 : 0);
    if (em_) em_->serialize(s.device_state);
    // Bildschirm::K7023: Kennbyte 1 + Bildspeicher der K7023 (die K7636 ist nicht im Stand).
    // v9, Bildschirm::Beide: Kennbyte 2 + Bildspeicher der K7023 + Schalterstellung (0 = K7024,
    // 1 = K7023); der Bildspeicher der K7024 steht schon oben.  Mit der K7024 allein fehlt das
    // Byte ganz — dieser Stand bleibt bitgleich.
    if (k7023_) {
        const bool beide = bildschirm_ == Config::Bildschirm::Beide;
        s.device_state.push_back(beide ? 2 : 1);
        k7023_->serialize(s.device_state);
        if (beide) s.device_state.push_back(schalter_.load(std::memory_order_relaxed));
    }
    // K5126 (nur mit der Karte): Kennbyte 26H + FDC, DMA, PIO am Ende des Geraeteteils.  Die
    // Kopfpositionen stehen schon im K5122-Block (dieselben Laufwerke).
    if (k5126_) {
        s.device_state.push_back(kKennungK5126);
        k5126_->serialize(s.device_state);
    }
    // v8: RAF — eigenes Feld, s. MachineSnapshot::raf_state.
    s.raf_state.assign(1, raf_ ? 1 : 0);
    if (raf_) raf_->saveState(s.raf_state, raf_inhalt);
    // Entwurf 55: Block nur mit gesteckter Karte (ohne sie bleibt die Datei bitgleich).
    s.ramfloppy_state.clear();
    if (ram_floppy_) ram_floppy_->saveState(s.ramfloppy_state, raf_inhalt);
    s.bws_state.clear();
    if (bws_) bws_->serialize(s.bws_state);
}

namespace {
const char* rafName(uint8_t typ) {
    switch (static_cast<RAF::Typ>(typ)) {
        case RAF::Typ::RAF128: return "RAF 128";
        case RAF::Typ::RAF512: return "RAF 512";
        case RAF::Typ::RAF2M:  return "RAF-2M";
    }
    return "RAF unbekannter Bauart";
}
}  // namespace

bool A5120Machine::rafZustandLaden(const std::vector<uint8_t>& st) {
    // Leer: Stand aelter als v8 — die RAF bleibt, wie sie ist.  Kennbyte 0: der Stand
    // kennt keine RAF; eine gesteckte behaelt ihren Inhalt (wie ein aelterer Stand).
    if (st.empty() || st[0] == 0) return true;
    // Aufbau des Blocks: Kennbyte, dann RAF::saveState (Version, Typ, Latch, Laenge, Inhalt).
    if (st.size() < 3) { state_error_ = "Zustand: RAF-Block beschaedigt"; return false; }
    if (!raf_) {
        state_error_ = std::string("Zustand enthaelt eine ") + rafName(st[2]) +
                       ", die Maschine hat keine RAF gesteckt";
        return false;
    }
    if (st[2] != static_cast<uint8_t>(raf_->config().typ)) {
        state_error_ = std::string("Zustand enthaelt eine ") + rafName(st[2]) +
                       ", gesteckt ist eine " + rafName(static_cast<uint8_t>(raf_->config().typ));
        return false;
    }
    const uint8_t* p = st.data() + 1;
    if (!raf_->loadState(p, st.data() + st.size())) {
        state_error_ = "Zustand: RAF-Block beschaedigt";
        return false;
    }
    return true;
}

bool A5120Machine::ramFloppyZustandPruefen(const std::vector<uint8_t>& block) {
    // Leer: Stand ohne Angabe (ohne Karte oder aelter) -- die Karte behaelt ihren Inhalt.
    if (block.empty()) return true;
    if (!ram_floppy_) {
        state_error_ = "Zustand enthaelt eine RAM-Floppy " + RamFloppyKarte::blockTyp(block) +
                       ", die Maschine hat keine gesteckt";
        return false;
    }
    return ram_floppy_->pruefeState(block, state_error_);
}

bool A5120Machine::restoreState(const MachineSnapshot& s) {
    state_error_.clear();
    // Die Farb-BWS haelt Bild und Register selbst: ein Stand passt nur zu derselben Bestueckung.
    if (s.bws_state.empty() == (bws_ != nullptr) ||
        (bws_ && s.bws_state.size() != BwsPoppe::kZustandBytes)) {
        state_error_ = bws_ ? "Zustand stammt von einer Maschine ohne Farb-BWS"
                            : "Zustand stammt von einer Maschine mit Farb-BWS";
        LOG_WARN("A5120", "Zustand abgelehnt: %s", state_error_.c_str());
        return false;
    }
    // Beide Karten-Bloecke pruefen, BEVOR irgendetwas uebernommen wird.
    if (!ramFloppyZustandPruefen(s.ramfloppy_state)) {
        LOG_WARN("A5120", "Zustand abgelehnt: %s", state_error_.c_str());
        return false;
    }
    // Zuerst die RAF: passt sie nicht zur Bestueckung, wird NICHTS uebernommen
    // (RAF::loadState aendert bei false auch an der Karte nichts).
    if (!rafZustandLaden(s.raf_state)) {
        LOG_WARN("A5120", "Zustand abgelehnt: %s", state_error_.c_str());
        return false;
    }
    if (bws_) bws_->deserialize(s.bws_state);   // Laenge oben geprueft
    if (ram_floppy_) {
        if (s.ramfloppy_state.empty()) ram_floppy_->reset();   // Stand ohne Karte: Speicher aus
        else ram_floppy_->loadState(s.ramfloppy_state, state_error_);   // oben geprueft
    }
    if (ram_ == Config::Ram::K3526) {
        ops_.restore(s.ram.data());
    } else {
        for (auto& k : k3525_) if (k) k->restore(s.ram.data() + k->config().base_addr);
    }
    loadZ80(zre_.cpu(),  s.zve1);
    loadZ80(zre_.zve2(), s.zve2);
    busrq_active_    = s.busrq_active;
    dma_saw_progress_= s.dma_progress;
    bus_master_zve2_ = s.bus_master_zve2;
    total_cycles_    = s.total_cycles;
    // Reproduce the boot-ROM mapping too, so a state saved post-ROM resumes correctly
    // even into a freshly powered machine (where the ROM is still mapped at 0x0000).
    zre_.setRomMapped(s.rom_enabled);
    // Restore the keyboard subsystem (system CTC + BS-PIO + baud CTC + keyboard
    // SIO + K7637) so input works after the load. Empty for legacy (v1)
    // snapshots → the devices keep their current state. Order matches captureState().
    if (!s.device_state.empty()) {
        const uint8_t* p   = s.device_state.data();
        const uint8_t* end = p + s.device_state.size();
        zre_.ctc().deserialize(p, end);
        zre_.bsPio().deserialize(p, end);
        ass_.ctcA34().deserialize(p, end);
        ass_.sioA32().deserialize(p, end);
        kbd_.deserialize(p, end);
        afs_.deserialize(p, end);
        // v4+: K7024 VRAM. Fehlt bei v2/v3-Snapshots (p==end) → Bildschirm bleibt
        // wie er ist; deserialize prueft die Laenge selbst.
        if (p < end) screen_.deserialize(p, end);
        // v7+: EM.  Fehlt bei aelteren Staenden (p==end) → das EM behaelt seinen Zustand.
        // Ein EM-Block fuer eine Maschine ohne EM (oder umgekehrt) wird uebergangen.
        if (p < end) {
            const uint8_t mit_em = *p++;
            if (mit_em && em_) em_->deserialize(p, end);
        }
        // K7023 (Kennbyte 1) bzw. beide Karten mit Umschalter (Kennbyte 2, v9).  Ein Stand
        // der anderen Bestueckung uebernimmt nur, was die Maschine hat; ohne K7023 entfaellt
        // der Block (wie bisher), die Schalterstellung gilt nur bei `Beide`.
        if (p < end && (*p == 1 || *p == 2) && k7023_) {
            const bool mit_schalter = *p++ == 2;
            k7023_->deserialize(p, end);
            if (mit_schalter && p < end) {
                const uint8_t st = *p++;
                if (bildschirm_ == Config::Bildschirm::Beide)
                    setBildschirmSchalter(st == kSchalterK7023 ? Config::Bildschirm::K7023
                                                               : Config::Bildschirm::K7024);
            }
        }
        // K5126: passt der Stand nicht dazu (ohne Block), beginnt die Karte im Grundzustand.
        if (k5126_) {
            bool geladen = false;
            if (p < end && *p == kKennungK5126) { ++p; geladen = k5126_->deserialize(p, end); }
            if (!geladen) k5126_->reset();
        }
    }
    return true;
}

// On-disk state format: magic "K1520SS" + version, a regs-size guard, then the raw
// MachineSnapshot fields. Written/read by the same build → POD memcpy is sufficient.
// A length-prefixed device_state blob holds the serialised device-internal state.
// It is parsed sequentially per chip with bounds checks, so a shorter (older) blob
// loads fine — trailing chips simply keep their current state. Versions:
//   1 = no device state, 2 = + keyboard subsystem, 3 = + K5122 floppy controller,
//   4 = + K7024 VRAM (2 KB), so `screen`/framebuffer survive a loadstate,
//   5 = K7637-Block umgebaut (LED-Maske + Flankenzaehler statt der erfundenen
//       Caps/Scroll/Num-Rasten).  Der Blob traegt keine Laengen je Chip, also
//       verschoebe ein v4-Block alles dahinter — ein aelterer Stand wird deshalb
//       OHNE Geraeteteil geladen (Geraete behalten ihren Zustand, wie bei v1).
//   6 = (Zweig K8915) Z80SIO-Kanal um Break-Eingang und Ext/Status-Latch erweitert
//       (AP-S3, doc/design/19 §6.4) — bzw. (Zweig a5120.16) + Erweiterungsmodul.
//       Beide Zweige haben unabhaengig v6 vergeben, die Staende sind nicht unterscheidbar.
//   7 = beides zusammen: neuer SIO-Block UND Kennbyte + EM-Block am Ende des
//       Geraeteteils (A5120.16, doc/design/17_a5120_16.md S4).  Aeltere Staende (≤ v6)
//       werden ohne Geraeteteil geladen.
//   8 = + RAF-Block (doc/design/22_raf512.md §5.2) als eigener laengenpraefixierter Teil
//       HINTER dem Geraeteteil (MachineSnapshot::raf_state, immer mit Inhalt).  Ein
//       v7-Stand laedt ohne RAF-Angabe (die RAF bleibt); ein Stand mit RAF in eine
//       Maschine ohne bzw. mit anderer RAF wird abgelehnt (stateError()).
//   9 = Bildschirm::Beide (Entwurf 33 N2): am Ende des Geraeteteils Kennbyte 2 + K7023-
//       Bildspeicher + Schalterstellung (Kennbyte 1 = K7023 allein wie bisher).  Fuer
//       K7024 allein bzw. K7023 allein ist der Inhalt gleich v8; ein v8-Stand laedt
//       unveraendert (doc/merkposten/a5130_k8924.md Nr. 2).
namespace {
const char    kStateMagicPrefix[7] = {'K','1','5','2','0','S','S'};
constexpr uint8_t kStateVersion    = 9;
//  10 = 9 + RAM-Floppy-Block (Entwurf 55) als letzter laengenpraefixierter Teil.  Wird NUR
//       mit gesteckter Karte geschrieben; ohne sie bleibt es bei 9.
constexpr uint8_t kStateVersionRamFloppy = 10;
//  11 = 10 + Block der Farb-BWS (Register + beide RAMs); der RAM-Floppy-Teil davor darf die
//       Laenge 0 haben.  Wird NUR mit dieser Karte geschrieben.
constexpr uint8_t kStateVersionBws = 11;
}

uint8_t A5120Machine::keyboardLeds() const {
    if (k7636_) {
        // K7636: Bit 0–3 Wahllampen A58…D58, Bit 4 INS MODE (E15), Bit 5 Fehlerlampe,
        // Bit 6 SHIFT/LOCK (C99), Bit 7 akustisches Signal.
        uint8_t m = 0;
        for (int n = 0; n < 4; ++n) if (k7636_->wahlLampe(n)) m |= uint8_t(1u << n);
        if (k7636_->insModeLampe()) m |= 0x10;
        if (k7636_->fehlerLampe())  m |= 0x20;
        if (k7636_->shiftLampe())   m |= 0x40;
        if (k7636_->signalAktiv())  m |= 0x80;
        return m;
    }
    uint8_t mask = kbd_.leds();
    if (kbd_.beeping()) mask |= 0x80;
    return mask;
}

bool A5120Machine::saveState(const std::string& path) const {
    MachineSnapshot s; captureState(s);
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    uint32_t regsize = (uint32_t)sizeof(MachineSnapshot::Z80Regs);
    f.write(kStateMagicPrefix, sizeof kStateMagicPrefix);
    const uint8_t version = !s.bws_state.empty()      ? kStateVersionBws
                          : s.ramfloppy_state.empty() ? kStateVersion : kStateVersionRamFloppy;
    f.write(reinterpret_cast<const char*>(&version), 1);
    f.write(reinterpret_cast<const char*>(&regsize), sizeof regsize);
    f.write(reinterpret_cast<const char*>(s.ram.data()), s.ram.size());
    f.write(reinterpret_cast<const char*>(&s.zve1), sizeof s.zve1);
    f.write(reinterpret_cast<const char*>(&s.zve2), sizeof s.zve2);
    uint8_t flags[4] = { (uint8_t)s.rom_enabled, (uint8_t)s.busrq_active,
                         (uint8_t)s.dma_progress, (uint8_t)s.bus_master_zve2 };
    f.write(reinterpret_cast<const char*>(flags), 4);
    f.write(reinterpret_cast<const char*>(&s.total_cycles), sizeof s.total_cycles);
    // v2 tail: length-prefixed device-state blob (keyboard SIO + K7637).
    uint32_t dev_len = (uint32_t)s.device_state.size();
    f.write(reinterpret_cast<const char*>(&dev_len), sizeof dev_len);
    if (dev_len) f.write(reinterpret_cast<const char*>(s.device_state.data()), dev_len);
    // v8 tail: RAF-Block (Kennbyte + RAF::saveState samt Inhalt).
    uint32_t raf_len = (uint32_t)s.raf_state.size();
    f.write(reinterpret_cast<const char*>(&raf_len), sizeof raf_len);
    if (raf_len) f.write(reinterpret_cast<const char*>(s.raf_state.data()), raf_len);
    if (version >= kStateVersionRamFloppy) {
        const uint32_t n = (uint32_t)s.ramfloppy_state.size();
        f.write(reinterpret_cast<const char*>(&n), sizeof n);
        if (n) f.write(reinterpret_cast<const char*>(s.ramfloppy_state.data()), n);
    }
    if (version >= kStateVersionBws) {
        const uint32_t n = (uint32_t)s.bws_state.size();
        f.write(reinterpret_cast<const char*>(&n), sizeof n);
        f.write(reinterpret_cast<const char*>(s.bws_state.data()), n);
    }
    return (bool)f;
}

bool A5120Machine::loadState(const std::string& path) {
    state_error_.clear();
    std::ifstream f(path, std::ios::binary);
    if (!f) { state_error_ = "Zustandsdatei nicht lesbar: " + path; return false; }
    char magic[7]; f.read(magic, sizeof magic);
    if (!f || std::memcmp(magic, kStateMagicPrefix, sizeof magic) != 0) return false;
    uint8_t version = 0; f.read(reinterpret_cast<char*>(&version), 1);
    if (!f || version < 1 || version > kStateVersionBws) return false;
    uint32_t regsize = 0; f.read(reinterpret_cast<char*>(&regsize), sizeof regsize);
    if (!f || regsize != (uint32_t)sizeof(MachineSnapshot::Z80Regs)) return false;
    MachineSnapshot s;
    f.read(reinterpret_cast<char*>(s.ram.data()), s.ram.size());
    f.read(reinterpret_cast<char*>(&s.zve1), sizeof s.zve1);
    f.read(reinterpret_cast<char*>(&s.zve2), sizeof s.zve2);
    uint8_t flags[4]; f.read(reinterpret_cast<char*>(flags), 4);
    f.read(reinterpret_cast<char*>(&s.total_cycles), sizeof s.total_cycles);
    if (!f) return false;
    if (version >= 2) {
        uint32_t dev_len = 0; f.read(reinterpret_cast<char*>(&dev_len), sizeof dev_len);
        if (!f) return false;
        s.device_state.resize(dev_len);
        if (dev_len) f.read(reinterpret_cast<char*>(s.device_state.data()), dev_len);
        if (!f) return false;
        // Vor v5 hat der K7637-Block, vor v7 der SIO-Block ein anderes Format
        // (ein v6 kann beides sein, s. o.); sequentiell gelesen verschoebe das jeden
        // folgenden Chip.  Lieber ohne Geraeteteil laden.
        if (version < 7) s.device_state.clear();
    }
    if (version >= 8) {
        uint32_t raf_len = 0; f.read(reinterpret_cast<char*>(&raf_len), sizeof raf_len);
        if (!f) return false;
        s.raf_state.resize(raf_len);
        if (raf_len) f.read(reinterpret_cast<char*>(s.raf_state.data()), raf_len);
        if (!f) { state_error_ = "Zustandsdatei: RAF-Teil unvollstaendig"; return false; }
    }
    if (version >= kStateVersionRamFloppy) {
        uint32_t n = 0; f.read(reinterpret_cast<char*>(&n), sizeof n);
        if (!f || n > 8u * 1024 * 1024) { state_error_ = "Zustandsdatei: RAM-Floppy-Teil unvollstaendig"; return false; }
        s.ramfloppy_state.resize(n);
        if (n) f.read(reinterpret_cast<char*>(s.ramfloppy_state.data()), n);
        if (!f) { state_error_ = "Zustandsdatei: RAM-Floppy-Teil unvollstaendig"; return false; }
    }
    if (version >= kStateVersionBws) {
        uint32_t n = 0; f.read(reinterpret_cast<char*>(&n), sizeof n);
        if (!f || n > BwsPoppe::kZustandBytes) { state_error_ = "Zustandsdatei: Farb-BWS-Teil unvollstaendig"; return false; }
        s.bws_state.resize(n);
        if (n) f.read(reinterpret_cast<char*>(s.bws_state.data()), n);
        if (!f) { state_error_ = "Zustandsdatei: Farb-BWS-Teil unvollstaendig"; return false; }
    }
    s.rom_enabled=flags[0]; s.busrq_active=flags[1]; s.dma_progress=flags[2]; s.bus_master_zve2=flags[3];
    return restoreState(s);
}

bool A5120Machine::setSicherheitsstecker(int kennung, bool geraet_passt) {
    if (kennung < 0 || kennung > 6) return false;
    const int st = kennung | (geraet_passt ? 0 : 0x100);
    bedien_stand_.store(st, std::memory_order_relaxed);
    bedien_neu_.store(st, std::memory_order_release);
    return true;
}

int A5120Machine::run(int max_cycles) {
    bestueckungAbschliessen();
    {
        const int st = bedien_neu_.exchange(-1, std::memory_order_acquire);
        if (st >= 0) {
            if (k7636_) k7636_->setSicherheitsstecker(st & 0xFF, (st & 0x100) == 0);
            else        kbd_.setSicherheitsstecker(st & 0xFF, (st & 0x100) == 0);
        }
    }
    // Drain key queue
    {
        std::lock_guard<std::mutex> lk(key_mutex_);
        while (!key_queue_.empty()) {
            auto& ev = key_queue_.front();
            if (k7636_) {
                if (ev.is_press) k7636_->keyPress(ev.keycode, ev.shift, ev.ctrl);
                else             k7636_->keyRelease(ev.keycode);
            } else if (ev.is_press)
                kbd_.keyPress(ev.keycode, ev.shift, ev.ctrl);
            else
                kbd_.keyRelease(ev.keycode);
            key_queue_.pop_front();
        }
    }

    int remaining = max_cycles;
    while (remaining > 0 && !stop_.load(std::memory_order_relaxed)) {
        // Evaluate dynamic log gates for this instruction (PC range / cycle
        // window). Cheap early-out when no gates are registered. Feed both CPU
        // PCs so a PC gate can match either ZVE1 or ZVE2.
        k1520::logging::Logger::instance().update(
            total_cycles_, zre_.cpuPC(), zre_.zve2PC());

        // Zeitgetriebene Floppy-Interrupt-Flanke (K5122-Index-IRQ) erkennen: sie
        // entsteht ausserhalb von I/O innerhalb von afs_.update() und muss die
        // Interrupt-Chain dirty markieren (sonst wuerde updateInterruptChain sie
        // im Schnellpfad ueberspringen). Der Read ist billig (zwei PIO-Flags).
        {
            const bool fi = afs_.hasInterrupt();
            if (fi != prev_floppy_int_) { bus_.markIntDirty(); prev_floppy_int_ = fi; }
        }

        // Update interrupt chain (Schnellpfad: no-op solange nicht dirty)
        bus_.updateInterruptChain();

        if (bus_.isWAIT()) {
            remaining--;
            total_cycles_++;
            if (em_) em_->advance(1);
            continue;
        }

        if (bus_.isRESET()) {
            LOG_INFO("A5120", "RESET-Leitung gesetzt, ZVE1 wird zurueckgesetzt");
            zre_.cpuReset();
            bus_.markIntDirty();
        }

        // ── Os-gated „gehaltener Bus" fuer den SCPX-Laufzeit-Read (§9.4b) ──────────
        // Der Boot nutzt die Per-Byte-Drossel (getunt, s. project_per_byte_busrq_model);
        // Laufzeit-.COM-Reads scheitern aber daran, weil ZVE1 in den Byte-Luecken mitlaeuft
        // (Kopf-Divergenz, Matcher-INT-Korruption, verfruehter [0x0000]-Restore — analyse §4/5/9).
        // Sobald der interaktive Prompt (ZVE1 @E079) einmal erreicht ist, fahren wir den
        // Laufzeit-Read wie echte HW: /BUSRQ ueber den GANZEN Transfer halten (nur ZVE2 liest).
        // Waehrend des Boots (os_running_==false) ist dieser Block komplett inert → keine Regression.
        if (!os_running_ && zre_.cpuPC() == kScpxPromptPC) {
            os_running_ = true;
            LOG_INFO("A5120", "SCPX: Prompt E079 erreicht -> gehaltener Bus fuer Laufzeit-Reads aktiv");
        }
        if (os_running_) {
            const uint16_t contVec = (uint16_t)(memReadDebug(kScpxContVecAddr) |
                                     (memReadDebug((uint16_t)(kScpxContVecAddr + 1)) << 8));
            // Fortschritt ([EC0B]≠E8B5) hebt eine etwaige Watchdog-Sperre wieder auf.
            if (contVec != kScpxPollWaitArm) held_read_watchdog_ = false;
            if (held_read_active_) {
                if (contVec != kScpxPollWaitArm) {
                    // ZVE2 hat das Read-Ende signalisiert ([EC0B]!=E8B5) → Bus freigeben;
                    // ZVE1 faehrt mit JP (HL) fort und verarbeitet die gelesenen Daten.
                    held_read_active_ = false;
    held_read_cycles_   = 0;
    held_read_watchdog_ = false;
                    afs_.releaseHeldRead();
                    LOG_DEBUG("A5120", "SCPX gehaltener Read fertig ([EC0B]=%04X): ZVE1 faehrt fort", contVec);
                } else if (held_read_cycles_ > kHeldReadWatchdogCycles) {
                    // No-Progress-Watchdog: ZVE2 findet sein IDAM nicht (Endlos-Re-Arm im
                    // Matcher E9C8, z. B. FM-Probe auf MFM-Spur).  Bus freigeben und Re-Engage
                    // sperren, bis ZVE1 fortschreitet — so nimmt ZVE1 seinen Index-Interrupt
                    // (Record-not-found → [EC0B]=E998 → FM/MFM-Retry) und der Read terminiert
                    // statt einzufrieren.  Trifft nur fehlschlagende Reads (Erfolg << Schwelle).
                    held_read_active_   = false;
                    held_read_watchdog_ = true;
                    afs_.releaseHeldRead();
                    LOG_INFO("A5120", "SCPX gehaltener Read: kein Fortschritt nach %lld Takten "
                             "-> Bus frei, ZVE1 nimmt Index-Timeout (FM/MFM-Retry)", held_read_cycles_);
                } else {
                    bus_.assertBUSRQ();   // Bus gehalten → ZVE1 bleibt eingefroren (nur ZVE2)
                }
            } else if (!held_read_watchdog_ &&
                       zre_.cpuPC() == kScpxPollWaitPC &&
                       contVec == kScpxPollWaitArm &&
                       afs_.isReadTransferActive()) {
                // ZVE1 parkt read-eindeutig am Poll-Wait (Setup fertig, [EC0B]=E8B5) und ein
                // Lese-Transfer laeuft → ab hier den Bus halten (nur ZVE2 bis zur Completion).
                held_read_active_ = true;
                held_read_cycles_ = 0;   // Watchdog-Fenster neu starten
                bus_.assertBUSRQ();
                // Der Verify-Read hat engagiert → das Post-Write-Gnadenfenster hat seinen
                // Zweck erfuellt und wird sofort geschlossen, damit es nicht in einen
                // spaeteren normalen Read leckt (sonst hinge dort transferring_ faelschlich).
                afs_.endPostWriteGrace();
                LOG_DEBUG("A5120", "SCPX gehaltener Read: ZVE1@E8B5 eingefroren, ZVE2 liest");
            }
        }

        // BUSRQ: Bus-Verriegelung ZVE1↔ZVE2 (hardware-echt, K5122-Doku §5.6.1).
        //
        // /BUSRQ entsteht in der K5122 PRO BYTE aus dem RDY des Daten-PIO: ZVE2
        // erhaelt den Bus, wenn ein Byte bereitliegt, holt es ab (Port 0x16) und
        // verliert den Bus wieder, bis das naechste Byte ~1 Byteperiode spaeter
        // bereitliegt.  Waehrend /BUSRQ aktiv ist, laeuft AUSSCHLIESSLICH ZVE2; in
        // den Byte-Luecken (BUSRQ frei) laeuft ZVE1.  ZVE2 verliert den Bus damit
        // automatisch, sobald es aufhoert zu lesen (fertig/idle) bzw. /STR=1 zieht —
        // es braucht KEINE programm-/groessenspezifische Completion-Erkennung mehr
        // ([0x03F8]=3-Watch und OUT(13H)-Hack sind entfernt).
        //
        // Ist ZVE2 in Reset oder /WAIT (Legacy-ZVE1-Byte-Poll), gibt es keine
        // zweite CPU; dmaUpdate() gibt den Bus direkt frei.
        if (bus_.isBUSRQ()) {
            if (!busrq_active_) {            // neue DMA-Runde beginnt
                busrq_active_     = true;
                dma_saw_progress_ = false;   // ein altes [0x03F8]=3 der Vorrunde ignorieren,
            }                                // bis ZVE1 es loescht (CALL 0194, 0x01B3)
            // /BUSRQ assertiert waehrend ZVE2 noch in Reset: der 3.-Stufen-Lader
            // (0x1F36) poist ZVE2 via [0x0000]=JP-Routine + OUT(04)=0 und loest /STR
            // aus — das /BUSRQ startet ZVE2 ab PC=0 (holt das aktuelle [0x0000]),
            // bevor ZVE1 [0x0000] restauriert.
            if (zre_.isZVE2InReset()) {   // also clears any /WAIT-ZVE2
                LOG_DEBUG("A5120", "ZVE2-Start aus Reset bei /BUSRQ: PC=0 -> [0x0000]");
                zre_.zve2StartFromReset();
            }
            if (!zre_.isZVE2InReset() && !zre_.isZVE2Waiting()) {
                bus_master_zve2_ = true;
                bus_.setBusMasterZVE2(true);
                int used2 = zre_.zve2Step();
                bus_master_zve2_ = false;
                bus_.setBusMasterZVE2(false);
                // Debugger-Halt VOR der Instruktion (abortBeforeExecute): nichts
                // ausgefuehrt, nichts zu verbuchen — Lauf hier beenden.
                if (used2 == 0 && stop_.load(std::memory_order_relaxed)) break;
                if (used2 <= 0) used2 = 1;   // Sicherung gegen Endlosschleife
                remaining     -= used2;
                total_cycles_ += used2;
                if (em_) em_->advance(used2);   // A5120.16: U8001 auf Maschinenzeit nachziehen
                if (held_read_active_) held_read_cycles_ += used2;   // No-Progress-Watchdog
                afs_.update(used2);          // Floppy-Timer (Byte-Bereitschaft, /STR-Abtastung)
                // ZVE2-Completion-Handshake [0x03F8]=3 (Boot-ROM 0x026B; Sekundaer- und
                // 3.-Stufen-Lader nutzen denselben Flag).  Dies ist KEIN sektorgroessen-
                // abhaengiges Signal mehr (der OUT(13H)-Hack ist entfernt), sondern der
                // programmweite „DMA fertig"-Handshake.  Noetig, weil der Chained Loader
                // (round 2) die DMA per ZEITSCHLEIFE (0x0441 DEC C;JR NZ) abwartet; unter
                // der Per-Byte-Verschraenkung verschiebt sich das ZVE1:ZVE2-Tempo, sodass
                // ZVE1s Zeitschleife vor ZVE2s DMA-Ende ablaeuft → /STR=1 zu frueh → Retry.
                // Der Flag-Watcher gibt den Bus exakt bei ZVE2-Completion frei (Transition
                // 0→3 innerhalb der Runde; das Level allein traefe ein altes =3).
                // Der SCPX-Laufzeit-Read („gehaltener Bus") signalisiert sein Ende ueber [EC0B],
                // nicht ueber [0x03F8]; der Boot-ROM/CP-A-Watcher darf ihm nicht dazwischenfunken.
                uint8_t df = held_read_active_ ? kZve2DoneValue
                                               : memReadDebug(kZve2DoneFlagAddr);
                if (held_read_active_) {
                    // Watcher inaktiv waehrend des gehaltenen Reads (Completion via [EC0B] oben).
                } else if (df != kZve2DoneValue) {
                    dma_saw_progress_ = true;
                } else if (dma_saw_progress_) {
                    afs_.endDmaTransfer();
                    LOG_DEBUG("A5120", "ZVE2 DMA fertig ([0x03F8]=3): BUSRQ frei, ZVE1.PC=%04X", zre_.cpuPC());
                }
                continue;                    // Verriegelung: ZVE1 laeuft NICHT waehrend /BUSRQ
            } else {
                afs_.dmaUpdate();
                remaining--;
                total_cycles_++;
                if (em_) em_->advance(1);
                continue;
            }
        } else {
            busrq_active_ = false;          // Bus frei → naechste Assertion ist neue Runde
        }

        // Deliver INT if CPU can accept.
        //
        // SCPX-Mini-Stack-Guard (doc/analyse_scpx_com_load.md §5/§11, „Schicht 2"): SCPX
        // ruft die IDAM-Matcher-Routine u.a. DIREKT auf ZVE1 auf (nicht nur ueber die
        // ZVE2-DMA-Koroutine) — z.B. aus PIP.COMs Kopier-Verify beim Laufwerkswechsel
        // Write B: → Read A:.  Deren Setup biegt SP auf den Mini-Stack `0xEC0D` und liest
        // von dort per POP den CRC-Sollwert.  Wird in diesem Fenster ein Interrupt
        // zugestellt, PUSHt der Z80 die Ruecksprungadresse auf `[0xEC0D/0E]` und ueberschreibt
        // genau diesen Sollwert → der CRC-Vergleich schlaegt ewig fehl → Endlos-Retry (Haenger).
        // Solange SP im Mini-Stack-Fenster liegt, wird die Zustellung daher verzoegert (der
        // Interrupt bleibt anstehend und kommt zu, sobald SP das Fenster verlaesst — kein
        // Verlust).  ZVE2 und der held-bus-Lesepfad sind unberuehrt (dort steht ZVE1 auf
        // seinem normalen BIOS-Stack, nie in `[0xEC00,0xEC10]`) → keine Regression.
        const uint16_t zve1_sp = zre_.cpuSP();
        const bool sp_in_scpx_mini_stack = (zve1_sp >= 0xEC00 && zve1_sp <= 0xEC10);
        // Nach `EI` erst nach dem folgenden Befehl (Z80::ei_schatten): sonst faellt ein
        // anstehender Interrupt zwischen `EI` und `RETI` — das RETI laeuft nie, der Baustein
        // bleibt in Bedienung und sperrt alle nachrangigen (Befund A8: BCU-KMBG verlor das
        // Kassettenecho, „7xWRITE“).
        if (bus_.isINT() && zre_.cpuInterruptAnnehmbar() && !sp_in_scpx_mini_stack) {
            uint8_t vec = bus_.interruptAcknowledge();
            LOG_DEBUG("A5120", "INT zugestellt: Vektor=0x%02X PC=%04X", vec, zre_.cpuPC());
            zre_.cpuInterrupt(vec);
        }

        if (bus_.isNMI()) {
            LOG_DEBUG("A5120", "NMI zugestellt: PC=%04X", zre_.cpuPC());
            zre_.cpuNMI();
            bus_.clearNMI();
        }

        const uint16_t pc_before = zre_.cpuPC();
        // A5120.16: jeder Befehl des U880 beginnt mit M1 — Takt des FF A29 (EM).
        if (em_) em_->onU880M1();
        int used = zre_.cpuStep();
        // Debugger-Halt VOR der Instruktion (abortBeforeExecute): die Instruktion ist
        // nicht gelaufen, also weder Takte noch Floppy-/CTC-/Tastatur-Zeit verbuchen.
        if (used == 0 && stop_.load(std::memory_order_relaxed)) break;
        remaining -= used;
        total_cycles_ += used;
        // A5120.16: der U8001 laeuft befehlsweise verschraenkt auf derselben Maschinenzeit
        // (U880 2,45 MHz, U8001 4 MHz; EM::advance rechnet um).  Ohne EM: nichts.
        if (em_) em_->advance(used);

        // Floppy: K5126 (FDC, DMA-Byteweg, Index) bzw. die K5122 (Index, Byte-Takt).
        if (k5126_) {
            const int gestohlen = k5126_->takt(used);   // DMA nimmt der CPU den Bus weg
            used += gestohlen;
            remaining -= gestohlen;
            total_cycles_ += gestohlen;
        } else {
            afs_.update(used);
        }

        if (boot_trace_count_ < 80) {
            LOG_DEBUG("BOOT", "step=%d PC=%04X used=%d", boot_trace_count_, pc_before, used);
            ++boot_trace_count_;
        }

        // Clock CTC on ZRE card and serial card.  Advance by the T-states the
        // instruction actually took — the CTC prescaler divides the system
        // clock, so ticking once per instruction (avg ~6 T-states) ran the
        // real-time clock and baud generators ~6x too slow.
        // clockTick meldet zurueck, ob ein CTC in diesem Fenster eine ZC/TO-Flanke
        // erzeugte (→ Interruptzustand kann sich geaendert haben). Nur dann muss die
        // Interrupt-Chain neu berechnet werden.
        bool ctc_fired = zre_.clockTick(used);
        ctc_fired      = ass_.clockTick(used) || ctc_fired;
        if (aup_sonder_) ctc_fired = aup_->clockTick(used) || ctc_fired;   // AUP-Sonderschnittstelle
        ctc_fired      = k6022Takt(used) || ctc_fired;   // Lochstreifen (gesteckt?)
        ctc_fired      = k5020Takt(used) || ctc_fired;   // Kassette (gesteckt?)
        gideTakt(total_cycles_);   // GIDE (gesteckt?): Platte und RTC in Maschinenzeit
        xtTakt(total_cycles_);     // XT-Platte (gesteckt?): verzoegertes Zurueckschreiben
        gunNetTakt(total_cycles_);   // KCNet (gesteckt?): Kommando 03 in Maschinenzeit
        ctc_fired = soundTakt(used, total_cycles_) || ctc_fired;   // SOUND-Karte (gesteckt?): CTC-Takt + AY-Zeit
        if (ctc_fired) bus_.markIntDirty();

        // Service the keyboard: advance the 9600-baud serial-transmit timing
        // (release any keyboard→host bytes whose transmission has completed) and
        // drain command bytes the BIOS sent to the K7637 (reset / LED control),
        // letting it return its type-code acknowledge.  The serial latency keeps
        // the type-code acks from appearing the same instant the command is sent
        // — otherwise the timer-ISR keyboard scan races the foreground LED
        // handshake for the ack and the loser reads an empty SIO (0xFF → CR),
        // which floods the keyboard buffer and drops real keystrokes at the CCP.
        // Tastatur-Service kann ein Empfangsbyte an den SIO zustellen (irq_rx) oder
        // ein Kommando verarbeiten (irq_tx) — beides aendert den Interruptzustand.
        // Tastatur::K7636: die K7636 am U-Bus (abgefragt, kein Interrupt).
        if (k7636_) k7636_->service(total_cycles_);
        else if (kbd_.service(total_cycles_)) bus_.markIntDirty();

        // Schnittstellen nach aussen (Entwurf 19 §6): der Wandler arbeitet nur alle
        // 1/16 Zeichenzeit — dazwischen kostet es nur diesen Vergleich.
        if (total_cycles_ >= serial_naechst_) serielleSchnittstellen();
    }

    // Verzoegertes Zurueckschreiben geaenderter Spuren (Laufwerksbaustein, §6.1 des
    // Floppy-Entwurfs; prueft nur alle 100 000 Takte).
    lw_.autoFlush(total_cycles_);
    k6022AutoFlush();   // Stanzdatei nach der Stanzpause (Entwurf 23 §5)
    k5020AutoFlush();   // Kassettendateien nach der Schreibpause
    for (auto& k : k3521_) k->autoFlush(total_cycles_);   // K3521-Datei nach der Schreibpause

    return max_cycles - remaining;
}

// ─── Disketten: durchgereicht an den gemeinsamen Laufwerksbaustein ───────────
// (core/machines/laufwerke.h — bis AP-E3 stand der Code hier, unveraendert verschoben)
bool A5120Machine::mountDiskImage(int d, std::unique_ptr<DiskImage> img, bool wp) {
    return lw_.mountDiskImage(d, std::move(img), wp);
}
bool A5120Machine::mountDisk(int d, const std::string& path, const std::string& fmt, bool wp) {
    return lw_.mountDisk(d, path, fmt, wp);
}
bool A5120Machine::createDisk(int d, const std::string& path, const std::string& fmt, bool wp) {
    return lw_.createDisk(d, path, fmt, wp);
}
bool A5120Machine::saveDiskAs(int d, const std::string& path, const std::string& fmt) {
    return lw_.saveDiskAs(d, path, fmt);
}
bool A5120Machine::isDiskRawCompatible(int d) const { return lw_.isDiskRawCompatible(d); }
std::string A5120Machine::diskPath(int d) const      { return lw_.diskPath(d); }
std::string A5120Machine::diskContainer(int d) const { return lw_.diskContainer(d); }
std::string A5120Machine::diskNotice(int d) const    { return lw_.diskNotice(d); }
DiskGeometry A5120Machine::diskGeometry(int d) const { return lw_.diskGeometry(d); }
bool A5120Machine::isDiskFormatted(int d) const      { return lw_.isDiskFormatted(d); }
std::string A5120Machine::detectedFormatName(int d) const { return lw_.detectedFormatName(d); }
bool A5120Machine::flushDisks()                      { return lw_.flushDisks(); }
std::string A5120Machine::defaultFormatName(int d) const { return lw_.defaultFormatName(d); }
std::vector<std::string> A5120Machine::compatibleFormats(int d) const {
    return lw_.compatibleFormats(d);
}
std::string A5120Machine::formatDescription(const std::string& f) const {
    return lw_.formatDescription(f);
}
bool A5120Machine::unmountDisk(int d)                { return lw_.unmountDisk(d); }
bool A5120Machine::isDiskActive(int d) const         { return lw_.isDiskActive(d); }
bool A5120Machine::isDiskWriteProtected(int d) const { return lw_.isDiskWriteProtected(d); }
bool A5120Machine::isDiskLedOn(int d) const          { return k5126_ ? k5126_->ledAn(d) || k5126_->motorAn(d) : lw_.isDiskLedOn(d); }
bool A5120Machine::isMotorOn(int d) const            { return k5126_ ? k5126_->motorAn(d) : lw_.isMotorOn(d); }
bool A5120Machine::isHeadLoaded() const {
    if (!k5126_) return lw_.isHeadLoaded();
    for (int d = 0; d < 4; ++d)
        if (k5126_->ledAn(d)) return true;
    return false;
}
void A5120Machine::setDiskWriteProtect(int d, bool wp) { lw_.setDiskWriteProtect(d, wp); }

void A5120Machine::keyPress(uint32_t kc, bool shift, bool ctrl) {
    std::lock_guard<std::mutex> lk(key_mutex_);
    key_queue_.push_back({kc, shift, ctrl, true});
}

void A5120Machine::keyRelease(uint32_t kc) {
    std::lock_guard<std::mutex> lk(key_mutex_);
    key_queue_.push_back({kc, false, false, false});
}

int A5120Machine::fbPalette(uint32_t* rgb, int cap) const {
    if (!bws_) return 0;   // einfarbig
    const auto& p = BwsPoppe::palette();
    if (rgb && cap >= int(p.size())) std::copy(p.begin(), p.end(), rgb);
    return int(p.size());
}

const uint8_t* A5120Machine::framebuffer() const {
    if (bws_) return bws_->framebuffer();
    return zeigtK7023() ? k7023_->getFramebuffer() : screen_.getFramebuffer();
}

void A5120Machine::setBildschirmSchalter(Config::Bildschirm s) {
    if (bildschirm_ != Config::Bildschirm::Beide)
        throw std::logic_error("Umschalter K7024/K7023 gibt es nur mit beiden Bildschirmkarten");
    if (s != Config::Bildschirm::K7024 && s != Config::Bildschirm::K7023)
        throw std::invalid_argument("Umschalter K7024/K7023: Stellung muss K7024 oder K7023 sein");
    const uint8_t neu = s == Config::Bildschirm::K7023 ? kSchalterK7023 : kSchalterK7024;
    if (schalter_.exchange(neu) != neu)
        bild_gewechselt_.store(true, std::memory_order_relaxed);   // anderes Bild → neu zeichnen
}

A5120Machine::Config::Bildschirm A5120Machine::bildschirmSchalter() const {
    if (bildschirm_ != Config::Bildschirm::Beide) return bildschirm_;
    return schalter_.load(std::memory_order_relaxed) == kSchalterK7023
         ? Config::Bildschirm::K7023 : Config::Bildschirm::K7024;
}

bool A5120Machine::consolePoll(int& x, int& y, char& ch) {
    if (bildschirm_ == Config::Bildschirm::K7023 || bws_) return false;
    if (!zeigtK7023()) return screen_.pollTextChange(x, y, ch);
    // Beide, K7023 angezeigt: die Aenderungen der K7024 verwerfen, damit die Schlange nicht waechst.
    while (screen_.pollTextChange(x, y, ch)) {}
    return false;
}

void A5120Machine::setDFUECallback(SerialCb cb) {
    ass_.setAbnehmer(K8025::DfueV24, std::move(cb));
}

void A5120Machine::dfueSend(uint8_t byte) {
    ass_.einspeisen(K8025::DfueV24, byte);   // ins Leere, solange ein Transport anliegt
    bus_.markIntDirty();
}

void A5120Machine::setPrinterCallback(SerialCb cb) {
    ass_.setAbnehmer(K8025::Drucker, std::move(cb));
}

void A5120Machine::printerSend(uint8_t byte) {
    ass_.einspeisen(K8025::Drucker, byte);
    bus_.markIntDirty();
}
