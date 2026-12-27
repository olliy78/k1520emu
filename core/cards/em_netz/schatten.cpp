#include "schatten.h"

#include <cstdio>
#include <iterator>
#include <cstring>
#include <sstream>

#include "em1024_netz.gen.h"

namespace emnetz {
namespace {
constexpr size_t kMeldungen = 10;
std::string hex(uint32_t v, int n = 4) {
    char b[16];
    std::snprintf(b, sizeof b, "%0*X", n, v);
    return b;
}
}  // namespace

std::string Befunde::bericht() const {
    std::ostringstream s;
    s << "Netzschatten: zyklen=" << zyklen << " abweichungen=" << abweichungen << " konflikte=" << konflikte
      << " schwingt=" << schwingt << "\n";
    if (!abgebrochen.empty()) s << "  abgebrochen: " << abgebrochen << " (danach nicht verglichen: " << danach << " Zyklen)\n";
    if (gide) s << "  GIDE/Uhr: " << gide << " Torzugriffe, " << ide << " Zyklen am IDE-Stecker\n";
    if (fenster) s << "  ohne Datenvergleich: " << fenster << " Lesezyklen im Tabellenfenster an einer Karte ohne Mapper\n";
    for (const auto& [ort, n] : unbestimmt)
        s << "  unbestimmt " << ort << ": " << n << " (erstes: " << erstesUnbestimmt.at(ort) << ")\n";
    for (const auto& m : meldungen) s << m << "\n";
    if (!zeit.empty()) {
        s << "  Zeiten " << zeit << ": " << zeitzyklen << " Zyklen mit Zeiten, " << verstoesse.size() << " Orte mit Verletzung\n";
        const auto ns = [](int64_t t) {
            char b[24];
            std::snprintf(b, sizeof b, "%.1f ns", double(t) / TICKS_JE_NS);
            return std::string(b);
        };
        for (const auto& [ort, v] : verstoesse)
            s << "  VERLETZT " << ort << ": " << v.anzahl << "x, schlimmste " << ns(v.schlimmste) << "; erster (Zyklus " << v.zyklus
              << "): " << v.erster << "\n";
        for (const auto& [ort, anzahl] : erwartet) s << "  erwartet " << ort << ": " << anzahl << "x\n";
        for (const auto& [netz, u] : ueberlappungen)
            s << "  Ueberlappung " << netz << ": " << u.anzahl << "x, laengste " << ns(int64_t(u.dauer)) << " bei" << u.treiber << "\n";
        for (const auto& [ort, n] : spitzen) s << "  Spitze moeglich " << ort << ": " << n << "\n";
        for (const auto& [name, r] : reserven) s << "  Reserve " << name << ": " << ns(r.wert) << " (" << r.anzahl << " Messungen)\n";
    }
    return s.str();
}

bool Schatten::passt(const EM& em) {
    return em.config().variante != EM::Variante::EM064 && em.config().modadr == 0xA8 &&
           em.config().lesart == EM::A22Lesart::ZyklusAdresse && em.config().a53_vorlast == 11;   // Vorlast fest im GAL MODE
}

Schatten::Schatten(EM& em, const Zeitoption& zeit) : em_(em), zeit_(zeit) {
    bestuecke();
    em.setSpiegel(this);
}

// --- Zeiten ------------------------------------------------------------------

bool Schatten::zeitFaellig() const {
    if (!zeit_.an || b_.zyklen < zeit_.ab) return false;
    return !zeit_.fensterP || (b_.zyklen - zeit_.ab) % zeit_.fensterP < zeit_.fensterW;
}

void Schatten::schalte() {
    if (!zeit_.an) return;
    const bool soll = zeitFaellig();
    if (soll != a_.mitZeiten()) {
        flush();
        if (!soll) sammle();
        Zeitoption o = zeit_;
        o.an = soll;
        o.saat = zeit_.saat + wuerfe_;
        a_.stelleZeit(o);
        konflikte_ = a_.platine().netz.anzahlKonflikte();
        seitWurf_ = 0;
    } else if (soll && zeit_.neu && seitWurf_ >= zeit_.neu) {
        flush();
        a_.wuerfle(zeit_.saat + ++wuerfe_);
        seitWurf_ = 0;
    }
}

void Schatten::sammle() {
    if (!zeit_.an) return;
    Netzwerk& n = a_.platine().netz;
    const auto dazu = [this](std::map<std::string, Zeitverstoss>& m, const std::string& ort, uint64_t anzahl, int64_t reserve,
                             const std::string& erster) {
        Zeitverstoss& v = m[ort];
        if (!v.anzahl) v.erster = erster, v.zyklus = b_.zyklen, v.schlimmste = reserve;
        v.anzahl += anzahl;
        v.schlimmste = std::min(v.schlimmste, reserve);
    };
    for (const auto& o : n.verstoesse()) {
        const Verstoss& e = o.erster;
        const std::string ort = e.teil + " " + e.pin + " " + text(e.art);
        const std::string was = "Netz " + e.netz + ", Soll " + std::to_string(e.soll / TICKS_JE_NS) + " ns, t=" + std::to_string(e.zeit);
        dazu(b_.verstoesse, ort, o.anzahl, int64_t(o.kleinstes) - int64_t(e.soll), was);
    }
    for (const auto& [name, v] : a_.randverstoesse()) dazu(b_.verstoesse, "Rand " + name, v.anzahl, v.schlimmste, v.erster);
    for (const auto& [ort, anzahl] : n.erwartet()) b_.erwartet[ort] += anzahl;
    for (const auto& u : n.ueberlappungen()) {
        Ueberlappung& m = b_.ueberlappungen[u.netz];
        const uint64_t anzahl = m.anzahl + u.anzahl;
        if (u.dauer > m.dauer) m = u;
        m.anzahl = anzahl;
    }
    for (const auto& s : n.spitzen()) b_.spitzen[s.teil + " " + s.pin + " " + s.netz] += s.anzahl;
    for (const auto& [name, r] : a_.reserven()) {
        Reserve& m = b_.reserven[name];
        if (!m.anzahl || r.wert < m.wert) m.wert = r.wert, m.zeit = r.zeit;
        m.anzahl += r.anzahl;
    }
    n.loescheBefunde();
    a_.loescheRandbefunde();
}

// ─── Speicher ────────────────────────────────────────────────────────────────

/// Adress- und Datenpins nach den Netznamen ("MA12" -> Bit 12): die Platine vertauscht Leitungen am selben RAM.
Schatten::Ram Schatten::ram(const char* ref, const char* const* vorsilben) const {
    Ram r;
    Platine& p = const_cast<Adapter&>(a_).platine();
    r.s = p.teil<Sram>(ref);
    if (!r.s) return r;
    const int adressbits = r.s->anzahlPins() - 11;
    const auto nummer = [&](int pin) -> int {
        const int n = r.s->netzVon(pin);
        if (n < 0) return -1;
        const std::string name = p.netz.netzName(n);
        // RAM-Platine (voll4m): MA20 und MA21 heissen im Schaltplan PD3 und PD4 (Leitungen der Schutztabelle).
        if (!std::strcmp(vorsilben[0], "MA") && !vorsilben[1]) {
            if (name == "PD3") return 20;
            if (name == "PD4") return 21;
        }
        for (int i = 0; vorsilben[i]; ++i) {
            const size_t l = std::strlen(vorsilben[i]);
            if (name.compare(0, l, vorsilben[i]) == 0 && name.size() > l && name[l] >= '0' && name[l] <= '9')
                return i * 100 + std::stoi(name.substr(l));
        }
        return -1;
    };
    const int plus = p.netz.netz(em1024::N_P5V);
    for (int i = 0; i < adressbits; ++i) {
        r.adrbit.push_back(nummer(i));
        const int n = r.s->netzVon(i);
        if (n >= 0 && p.netz.netz(n) == plus) r.fest |= 1u << i;
    }
    for (int i = 0; i < 8; ++i) r.datbit[i] = nummer(adressbits + 3 + i);
    return r;
}

uint32_t Schatten::Ram::adresse(uint32_t logisch) const {
    uint32_t a = fest;
    for (size_t i = 0; i < adrbit.size(); ++i)
        if (adrbit[i] >= 0 && (logisch >> adrbit[i] & 1)) a |= 1u << i;
    return a;
}

namespace {
const char* const kHaupt[] = {"MA", nullptr};
const char* const kHauptD[] = {"BD", nullptr};
// Tabellenindex = Kontext(4) | I/D(1) | Segment(4) | Seite(4); Nummer = Vorsilbe*100 + Ziffer
const char* const kTab[] = {"CTX", "SG", "LA", "IDX", nullptr};

uint32_t tabAdresse(const std::vector<int>& adrbit, unsigned idx) {
    uint32_t a = 0;
    for (size_t i = 0; i < adrbit.size(); ++i) {
        const int n = adrbit[i];
        if (n < 0) continue;
        int bit = -1;
        if (n < 100) bit = 9 + n;                       // CTX0..3
        else if (n < 200) bit = 4 + (n - 100);          // SG0..3
        else if (n < 300) bit = (n - 200) - 12;         // LA12..15
        else bit = 8;                                   // IDX8
        if (bit >= 0 && (idx >> bit & 1)) a |= 1u << i;
    }
    return a;
}
}  // namespace

void Schatten::fuelle() {
    // Haupt- und Tabellenspeicher sind auf der Platine nach Netz-Ein unbestimmt; beide Seiten starten gleich.
    Platine& p = a_.platine();
    Ram haupt[2] = {ram("U302", kHaupt), ram("U303", kHaupt)};          // hohes, niedriges Byte
    for (int chip = 0; chip < 2; ++chip) {
        Ram& r = haupt[chip];
        Ram d = r;
        const char* const* v = kHauptD;
        const Ram dd = ram(chip ? "U303" : "U302", v);
        std::memcpy(d.datbit, dd.datbit, sizeof d.datbit);
        for (uint32_t zelle = chip; zelle < em_.size(); zelle += 2) {
            const uint8_t w = em_.peek(zelle);
            uint8_t q = 0;
            for (int i = 0; i < 8; ++i)
                if (d.datbit[i] >= 0 && (w >> (d.datbit[i] % 8) & 1)) q |= uint8_t(1u << i);
            r.s->schreibe(r.adresse(zelle), q);
        }
    }
    tabellen([](Sram& s, uint32_t a, uint8_t q) { s.schreibe(a, q); });
}

template <class F>
void Schatten::tabellen(F f) {
    if (!em_.mapperPresent()) return;
    Platine& p = a_.platine();
    Sram* seite = p.teil<Sram>("U505");
    Sram* schutz = p.teil<Sram>("U506");
    const char* const seitenD[] = {"MA", nullptr};
    const Ram sa = ram("U505", kTab), sd = ram("U505", seitenD), pa = ram("U506", kTab);
    // U506: DQ-Pins nach Netznamen, PV, PW, PX = Bit 0..2, PD3..7 = Bit 3..7
    int pbit[8];
    const int adressbits = schutz->anzahlPins() - 11;
    for (int i = 0; i < 8; ++i) {
        const std::string n = p.netz.netzName(schutz->netzVon(adressbits + 3 + i));
        pbit[i] = n == "PV" ? 0 : n == "PW" ? 1 : n == "PX" ? 2 : n.compare(0, 2, "PD") == 0 ? n[2] - '0' : -1;
    }
    for (unsigned idx = 0; idx < 8192; ++idx) {
        uint8_t q = 0, s = 0;
        for (int i = 0; i < 8; ++i) {
            if (sd.datbit[i] >= 0 && (em_.mapperEntry(idx) >> (sd.datbit[i] - 12) & 1)) q |= uint8_t(1u << i);
            if (pbit[i] >= 0 && (em_.mapperProt(idx) >> pbit[i] & 1)) s |= uint8_t(1u << i);
        }
        f(*seite, tabAdresse(sa.adrbit, idx) | sa.fest, q);
        f(*schutz, tabAdresse(pa.adrbit, idx) | pa.fest, s);
    }
}

void Schatten::pruefeSpeicher() {
    if (!laeuft_) return;
    flush();
    a_.nachlauf();
    const char* const* v = kHauptD;
    for (int chip = 0; chip < 2; ++chip) {
        const Ram r = ram(chip ? "U303" : "U302", kHaupt), d = ram(chip ? "U303" : "U302", v);
        uint64_t n = 0;
        uint32_t erste = 0;
        uint8_t netz = 0;
        for (uint32_t zelle = chip; zelle < em_.size(); zelle += 2) {
            const uint32_t a = r.adresse(zelle);
            const uint8_t q = r.s->lese(a);
            uint8_t w = 0;
            for (int i = 0; i < 8; ++i)
                if (d.datbit[i] >= 0 && (q >> i & 1)) w |= uint8_t(1u << (d.datbit[i] % 8));
            if (w != em_.peek(zelle) && !n++) erste = zelle, netz = w;
        }
        if (n) abweichung("Hauptspeicher: " + std::to_string(n) + " Zellen verschieden, erste " + hex(erste, 5) + ": EM " + hex(em_.peek(erste), 2) +
                                 ", Netz " + hex(netz, 2) + (r.s->bekannt(r.adresse(erste)) ? "" : " (unbestimmt)"));
    }
    uint64_t n = 0;
    tabellen([&n](Sram& s, uint32_t a, uint8_t q) { n += !s.bekannt(a) || s.lese(a) != q; });
    if (n) abweichung("Mapper-Tabellen: " + std::to_string(n) + " Zellen verschieden");
    // Attributspeicher: gespeichert wird hinter dem invertierenden Treiber U204 (PEN, WEA, A148, A158 = !D0..D3).
    const char* const seiten[] = {"ATA", nullptr};
    const Ram at = ram("U203", seiten);
    const int adressbits = at.s->anzahlPins() - 11;
    for (unsigned seite = 0; seite < 16; ++seite) {
        const uint32_t a = at.adresse(seite) | at.fest;
        uint8_t w = 0;
        for (int i = 0; i < 8; ++i) {
            const int netzNr = at.s->netzVon(adressbits + 3 + i);
            const std::string name = netzNr < 0 ? "" : a_.platine().netz.netzName(netzNr);
            const int bit = name == "PEN" ? 0 : name == "WEA" ? 1 : name == "A148" ? 2 : name == "A158" ? 3 : -1;
            if (bit >= 0 && !(at.s->lese(a) >> i & 1)) w |= uint8_t(1u << bit);
        }
        if (w != em_.attribute(int(seite)))
            abweichung("Attribut Seite " + std::to_string(seite) + ": EM " + hex(em_.attribute(int(seite)), 1) + ", Netz " + hex(w, 1));
    }
}

// ─── Vergleich ───────────────────────────────────────────────────────────────

void Schatten::abweichung(const std::string& was) {
    ++b_.abweichungen;
    if (b_.meldungen.size() >= kMeldungen) return;
    std::ostringstream s;
    s << "  Zyklus " << b_.zyklen << ": " << was << "\n    davor:";
    const uint64_t von = spurn_ > 8 ? spurn_ - 8 : 0;
    for (uint64_t i = von; i < spurn_; ++i) {
        const Zyklus& z = spur_[i % spur_.size()];
        s << " [" << z.art << " " << hex(z.adr) << "=" << hex(z.wert);
        if (z.st) s << " st" << int(z.st);
        s << "]";
    }
    b_.meldungen.push_back(s.str());
}

void Schatten::vergleiche(const char* ort, uint16_t em, const Wert& netz, uint16_t maske) {
    const uint16_t falsch = uint16_t((em ^ netz.daten) & netz.bekannt & maske);
    if (falsch) abweichung(std::string(ort) + ": EM " + hex(em) + ", Netz " + hex(netz.daten) + " (bekannt " + hex(netz.bekannt) + ")");
    // Offene Bits, die EM als 1 kennt, sind der unbetriebene Bus; die anderen muss jemand beurteilen.
    const uint16_t offen = uint16_t(~netz.bekannt & maske & ~em);
    if (offen && !b_.unbestimmt[ort]++) {
        const Zyklus& z = spur_[(spurn_ - 1) % spur_.size()];
        b_.erstesUnbestimmt[ort] = std::string(z.art) + " " + hex(z.adr) + " EM " + hex(em) + " offen " + hex(offen);
    }
}

void Schatten::angleichen(bool reset16) {
    // /RESET16 erreicht den U8001 erst ueber das Flipflop U404 im CPU-Takt.
    if (reset16_ != reset16) a_.takte(3);
    reset16_ = reset16;
}

Schatten::Soll Schatten::soll() const {
    Soll s;
    s.iei = em_.pio().debugState().iei;
    s.reset16 = em_.reset16();
    const bool low[] = {em_.pio().hasInterrupt(), em_.getIEO(), em_.viPending(), em_.nviLine(), em_.segtPending(),
                        em_.reset16(), em_.stop16(), em_.busRq16(), em_.trq8()};
    static_assert(sizeof low == sizeof s.low);
    std::memcpy(s.low, low, sizeof low);
    return s;
}

void Schatten::pegelVergleich(const Soll& sl) {
    a_.iei(sl.iei);          // die Kette stellt IEI auch ohne Meldung (Ruecksetzen)
    angleichen(sl.reset16);
    // Laeuft nach jedem Zyklus: Pins nur einmal nachschlagen, danach gelten die Netznummern.
    static constexpr struct { const char *name, *ref, *pin; } kPegel[] = {
        {"/INT", "X1", "C23"}, {"/IEO", "X1", "A10"},      // am Bus negiert
        {"/VI", "U401", "12"}, {"/NVI", "U401", "13"}, {"/SEGT", "U401", "14"}, {"/RESET16", "U401", "16"},
        {"/STOP", "U401", "7"}, {"/BUSREQ", "U401", "27"}, {"/MI", "U401", "8"}};
    static_assert(std::size(kPegel) == std::size(decltype(sl.low){}));
    const bool* const low = sl.low;
    if (pegelnetz_.empty())
        for (const auto& p : kPegel) pegelnetz_.push_back(a_.netz(p.ref, p.pin));
    for (size_t i = 0; i < std::size(kPegel); ++i) {
        const Pegel ist = pegelnetz_[i] < 0 ? Pegel::U : a_.platine().netz.pegel(pegelnetz_[i]);
        const Pegel s = emnetz::pegel(!low[i]);
        if (ist != s && !(ist == Pegel::U && !low[i]))
            abweichung(std::string(kPegel[i].name) + ": EM " + zeichen(s) + ", Netz " + zeichen(ist));
    }
}

void Schatten::nach(const char* art, uint32_t adr, uint16_t wert, uint8_t st) {
    ++b_.zyklen;
    if (a_.mitZeiten()) ++b_.zeitzyklen, ++seitWurf_;
    spur_[spurn_++ % spur_.size()] = {art, adr, wert, st};
    if (a_.schwingt()) b_.schwingt = true;
    const int k = a_.platine().netz.anzahlKonflikte();
    // Mit Zeiten ist eine gerade laufende Uebergabe kein Konflikt: sie steht mit ihrer Dauer unter den Ueberlappungen.
    if (a_.mitZeiten()) konflikte_ = k;
    else if (k != konflikte_) {
        if (k > konflikte_) {
            b_.konflikte += uint64_t(k - konflikte_);
            if (b_.meldungen.size() < kMeldungen)
                for (const auto& t : a_.platine().netz.konflikte()) b_.meldungen.push_back("  Zyklus " + std::to_string(b_.zyklen) + " Konflikt " + t);
        }
        konflikte_ = k;
    }
}

// ─── Zyklen ──────────────────────────────────────────────────────────────────

void Schatten::netzEin() {
    haelt_ = false;
    b_ = {};
    if (zeit_.an) b_.zeit = zeit_.text();
    seitWurf_ = wuerfe_ = 0;
    mo_ = busack_ = false;
    Zeitoption o = zeit_;
    o.an = zeitFaellig();
    a_.stelleZeit(Zeitoption{});                 // die alte Platine verfaellt
    if (o.an) {
        a_.netzEin();                             // erst die Bestueckung (JP401), dann die Zeiten dazu
        a_.stelleZeit(o);                         // netzEin() faehrt ohne Zeiten hoch und schaltet dann um
    }
    a_.netzEin();
    lhNachReset_ = true;                          // beim Hochlaufen sieht das GAL Taktflanken mit beliebiger Adresse
    lhnetz_ = a_.netz("U601", "19");
    konflikte_ = a_.platine().netz.anzahlKonflikte();
    spurn_ = 0;
    reset16_ = true;
    a_.iei(em_.pio().debugState().iei);
    a_.takte(3);
    fuelle();
    // Attributspeicher ueber die Platine selbst beschreiben (ihre Datenleitungen kennt nur sie).
    for (int seite = 0; seite < 16; ++seite) a_.u880(true, true, uint16_t(seite << 12 | 0xAF), em_.attribute(seite));
    laeuft_ = true;
}

void Schatten::reset() {
    if (!laeuft_) return;
    flush();
    schalte();
    a_.reset();
    lhNachReset_ = true;
    nach("reset", 0, 0);
}

void Schatten::speicher(uint16_t adr, bool schreiben, uint8_t data, bool em_treibt) {
    if (!laeuft_) { b_.danach += !b_.abgebrochen.empty(); return; }
    flush();
    schalte();
    const Abtastung a = a_.u880(false, schreiben, adr, data);
    nach(schreiben ? "MW" : "MR", adr, data);
    const bool memdi = a.memdi == Pegel::L;
    if (memdi != em_treibt) abweichung(std::string("/MEMDI bei ") + hex(adr) + ": EM " + (em_treibt ? "0" : "1") + ", Netz " + zeichen(a.memdi));
    if ((a.rdy == Pegel::L) != em_treibt) abweichung(std::string("/RDY (Speicher) bei ") + hex(adr) + ": Netz " + zeichen(a.rdy));
    if (!schreiben) {
        if (em_treibt) vergleiche("U880 Speicher", data, a.wert, 0xFF);
        else if (a.wert.bekannt) abweichung("Karte treibt fremden Speicherzyklus " + hex(adr));
    }
    pegelVergleich();
}

void Schatten::ea(uint16_t adr, bool schreiben, uint8_t data) {
    if (!laeuft_) { b_.danach += !b_.abgebrochen.empty(); return; }
    flush();
    schalte();
    const Abtastung a = a_.u880(true, schreiben, adr, data);
    a_.nachlauf();                                // Wirkungen an den Pegeln kommen nach dem Zyklus an
    nach(schreiben ? "OUT" : "IN", adr, data);
    const uint8_t tor = uint8_t(adr);
    if (a.rdy != Pegel::L) abweichung("/RDY (E/A) an Tor " + hex(tor, 2) + ": Netz " + zeichen(a.rdy));
    if (!schreiben) {
        // B0H Bit 2 (/WAIT der Diagnosefassung) und Bit 3 (/SEGT) kennt EM nicht und liest 1.
        // Tor A der PIO vor der Programmierung (Mode 1, /ASTB fest an +5 V): das Eingaberegister ist nie geladen.  EM reicht
        // dann trotzdem die Pins durch, das Netzmodell nicht (Datenblatt U855: uebernommen wird nur mit /STROBE).
        const bool roh = tor == em_.config().modadr && em_.pio().debugState().port[0].mode == 1;
        // Bit 5 (N/S), solange der U8001 den Bus abgegeben hat: der Pin ist hochohmig (Handbuch Kap. 8.9), auf der Platine zieht
        // RN703 ihn auf L; EM liefert den letzten Betriebszustand.  MUTOS wertet das Bit nicht aus.
        const bool nsOffen = tor == em_.config().modadr && em_.busAck16();
        const uint16_t maske = roh ? 0x00 : nsOffen ? 0xDF : tor == 0xB0 ? 0xF3 : 0xFF;
        const std::string ort = "U880 IN " + hex(tor, 2);
        vergleiche(ort.c_str(), data, a.wert, maske);
    }
    pegelVergleich();
}

void Schatten::gide(uint16_t adr, bool schreiben, uint8_t data, const k1520::GideZugriff& z, bool lh) {
    if (!laeuft_) { b_.danach += !b_.abgebrochen.empty(); return; }
    using Art = k1520::GideZugriff::Art;
    auto* ide = a_.platine().teil<IdeAttrappe>("X3");
    auto* uhr = a_.platine().teil<Rtc72421>("U604");
    const unsigned tor = adr & 0x0F, reg = adr >> 8 & 0x0F;
    const bool uhrtor = tor == 5;
    flush();
    schalte();
    a_.nachlauf();
    ide = a_.platine().teil<IdeAttrappe>("X3");
    ide->erwarte(z.cs1, z.reg, z.wert);
    // Alle anderen Register der Uhr tragen das Gegenteil: ein falsch adressiertes faellt damit auf.
    if (uhrtor)
        for (unsigned r = 0; r < 16; ++r) uhr->schreibe(r, uint8_t(r == reg && !schreiben ? data : ~data));
    const unsigned uhrVorher = uhr->schreibzyklen();
    const Abtastung a = a_.u880(true, schreiben, adr, data);
    a_.nachlauf();
    nach(schreiben ? "GOUT" : "GIN", adr, data);
    ++b_.gide;
    const std::string ort = (schreiben ? "GIDE OUT " : "GIDE IN ") + hex(adr & 0xFF, 2);

    // Am IDE-Stecker genau der Zyklus der GIDE, sonst keiner
    const auto& ist = ide->zyklen();
    b_.ide += ist.size();
    if (ist.size() != (z.art == Art::Keiner ? 0u : 1u))
        abweichung(ort + ": " + std::to_string(ist.size()) + " Zyklen am IDE-Stecker" + (z.art == Art::Keiner ? ", erwartet keiner" : ", erwartet einer"));
    else if (!ist.empty()) {
        const auto& i = ist[0];
        const uint16_t maske = z.reg == 0 && !z.cs1 ? 0xFFFF : 0x00FF;
        if (!i.gueltig || i.schreiben != (z.art == Art::Schreiben) || i.cs != unsigned(z.cs1) || i.reg != z.reg)
            abweichung(ort + ": IDE-Zyklus " + (i.schreiben ? "W" : "R") + " /CS" + std::to_string(i.cs) + " Reg " + std::to_string(i.reg) +
                       (i.gueltig ? "" : " (unklar)") + ", erwartet /CS" + std::to_string(int(z.cs1)) + " Reg " + std::to_string(z.reg));
        else if (i.schreiben && (((i.wert ^ z.wert) | i.unbekannt) & maske))
            abweichung(ort + ": IDE-Daten " + hex(i.wert) + " (offen " + hex(i.unbekannt) + "), erwartet " + hex(z.wert));
    }

    if (uhr->schreibzyklen() - uhrVorher != unsigned(uhrtor && schreiben)) abweichung(ort + ": Schreibzyklen der Uhr");
    if (uhrtor && schreiben)
        for (unsigned r = 0; r < 16; ++r)
            if (uhr->wert(r) != ((r == reg ? data : ~data) & 0x0F)) abweichung(ort + ": Uhrenregister " + hex(r, 1) + " = " + hex(uhr->wert(r), 1));

    // Kein /RDY an den GIDE-Toren (entschieden 2026-12-23, mutos8k em1024mmu/doc/offen.md), kein /MEMDI
    if (a.rdy == Pegel::L) abweichung(ort + ": /RDY aktiv");
    if (a.memdi == Pegel::L) abweichung(ort + ": /MEMDI aktiv");
    if (!schreiben) {
        if (tor == 4) { if (a.wert.bekannt) abweichung(ort + ": die Platine treibt ein fremdes Tor"); }
        else {
            // Die Uhr hat nur D0..D3; die oberen Bits sind auf der Platine offen, die Karte GIDE liefert dort 0.
            if (~a.wert.bekannt & (uhrtor ? 0x0F : 0xFF)) abweichung(ort + ": Daten unbestimmt, bekannt " + hex(a.wert.bekannt, 2));
            vergleiche(ort.c_str(), data, a.wert, uhrtor ? 0x0F : 0xFF);
        }
    }
    const Pegel l = lhnetz_ < 0 ? Pegel::U : a_.platine().netz.pegel(lhnetz_);
    if (l == emnetz::pegel(lh)) lhNachReset_ = false;
    else if (!lhNachReset_) abweichung(ort + ": LH der GIDE " + (lh ? "1" : "0") + ", Netz " + zeichen(l));
    pegelVergleich();
}

void Schatten::m1() {
    if (!laeuft_) return;
    flush();
    schalte();
    a_.m1();
    nach("M1", 0, 0);
    pegelVergleich();
}

void Schatten::reti() {
    if (!laeuft_) return;
    flush();
    schalte();
    a_.reti();
    a_.nachlauf();
    nach("RETI", 0, 0);
    pegelVergleich();
}

void Schatten::quittung(uint8_t vektor) {
    if (!laeuft_) return;
    flush();
    schalte();
    const Wert w = a_.quittung();
    a_.nachlauf();
    nach("INTA", 0, vektor);
    vergleiche("Vektor PIO", vektor, w, 0xFF);
    pegelVergleich();
}

void Schatten::iei(bool iei) {
    if (!laeuft_) return;
    flush();
    a_.iei(iei);                   // vor dem folgenden Zyklus
}

void Schatten::z8k(const Z8kBusCycle& c, bool schreiben, uint16_t wert) {
    if (!laeuft_) { b_.danach += !b_.abgebrochen.empty(); return; }
    // Refresh und interne Zyklen bedient auf der Platine niemand (SRAM); sie entfallen.  Sie trennen aber zwei Zyklen.
    if (c.st == Z8kStatus::Refresh || c.st == Z8kStatus::Internal) return flush();
    // Die volle Platine hat den Mapper immer; eine Karte ohne ihn uebergeht diese Zyklen.  Die Bestueckung em256 hat
    // ihn nicht: sie verhaelt sich wie die Karte und wird in allen Zyklen verglichen (auch Segmentspiegelung).  Lesen im Tabellenfenster aendert
    // nichts und wird nur nicht verglichen (der MUTOS-Lader laesst den U8001 kurz mit leerem Resetvektor an, PC = 7F:FFFF).
    const bool ohneMapper = !em_.mapperPresent() && !zeit_.em256;
    const bool fenster = ohneMapper && c.isMemory() && c.system && (c.seg & 0x40);
    if (schreiben && (fenster || (ohneMapper && c.st == Z8kStatus::SpecialIo))) {
        flush();
        char was[96];
        std::snprintf(was, sizeof was, "Mapper-Zyklus an einer Karte ohne Mapper: %s %02X:%04X = %04X",
                      fenster ? "Speicher" : "SOUT", c.seg, c.addr, wert);
        return abweg(was);
    }
    if (fenster) ++b_.fenster;
    if (em_.config().variante == EM::Variante::EM256 && !zeit_.em256 && c.isMemory() && em_.segMode() == 2 && !fenster && (c.seg & 0x0C))
        return abweg("EM256 spiegelt Segment 4..15, die Platine hat 1 MB");
    const Offen o{c, schreiben, fenster, wert, soll()};
    if (haelt_) {                                  // der Vorgaenger sieht die SN dieses Zyklus schon in seinem T3
        haelt_ = false;
        const Offen vor = offen_;
        fahreZ8k(vor, c.isMemory() ? &o.c : nullptr);
    }
    schalte();
    if (a_.mitZeiten() && c.isMemory()) {
        offen_ = o;
        haelt_ = true;
    } else
        fahreZ8k(o, nullptr);
}

void Schatten::flush() {
    if (!haelt_) return;
    haelt_ = false;
    fahreZ8k(offen_, nullptr);
}

void Schatten::fahreZ8k(const Offen& o, const Z8kBusCycle* naechster) {
    const Z8kBusCycle& c = o.c;
    const bool schreiben = o.schreiben, fenster = o.fenster;
    const uint16_t wert = o.wert;
    const Abtastung a = a_.z8k(c, schreiben, wert, naechster);
    if (!c.isMemory()) a_.nachlauf();              // Register des Mappers, A33, Vektor: Wirkung nach dem Zyklus
    nach(schreiben ? "ZW" : "ZR", uint32_t(c.seg) << 16 | c.addr, wert, uint8_t(c.st));
    if (a.wait == Pegel::L) abweichung("/WAIT verlangt");
    if (!schreiben) {
        // Byte-Zyklen: nur die gelesene Haelfte zaehlt (gerade Adresse = AD8..15).
        uint16_t maske = 0xFFFF;
        if (!c.word && c.isMemory()) maske = (c.addr & 1) ? 0x00FF : 0xFF00;
        if (c.st == Z8kStatus::Io && (c.addr & 0x80)) maske = 0xFF00;   // die andere Haelfte treibt niemand
        if (c.st == Z8kStatus::NviAck || c.st == Z8kStatus::NmiAck || c.st == Z8kStatus::SegTrapAck) maske = 0;
        if (c.st == Z8kStatus::Io && !(c.addr & 0x80)) maske = 0;       // nicht dekodiert
        if (fenster) maske = 0;
        const std::string ort = "U8001 st" + std::to_string(int(c.st));
        vergleiche(ort.c_str(), wert, a.wert, maske);
    }
    pegelVergleich(o.soll);
}

void Schatten::cpuPins(bool mo, bool busack, bool normal) {
    if (!laeuft_) return;
    if (mo != mo_ || busack != busack_) flush();
    mo_ = mo;
    busack_ = busack;
    a_.cpuPins(mo, busack, normal);
}

void Schatten::poke(uint32_t zelle, uint8_t v) {
    if (!laeuft_) return;
    flush();
    const Ram r = ram((zelle & 1) ? "U303" : "U302", kHaupt), d = ram((zelle & 1) ? "U303" : "U302", kHauptD);
    uint8_t q = 0;
    for (int i = 0; i < 8; ++i)
        if (d.datbit[i] >= 0 && (v >> (d.datbit[i] % 8) & 1)) q |= uint8_t(1u << i);
    r.s->schreibe(r.adresse(zelle), q);
}

void Schatten::abbruch(const char* grund) {
    if (!laeuft_) return;
    pruefeSpeicher();
    sammle();
    laeuft_ = false;
    b_.abgebrochen = grund;
}

// Kein Speichervergleich: der Zyklus selbst hat EM schon veraendert.
void Schatten::abweg(const char* grund) {
    if (!laeuft_) return;
    flush();
    sammle();
    laeuft_ = false;
    b_.abgebrochen = grund;
}

void Schatten::ende() {
    pruefeSpeicher();
    if (laeuft_) sammle();
    laeuft_ = false;
    em_.setSpiegel(nullptr);
    if (beimEnde) beimEnde(b_);
}

}  // namespace emnetz
