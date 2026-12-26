/// @file adapter_zeit.cpp
/// @brief Adapter mit Buszeiten (Entwurf 53 Abschnitt 7.1): Zyklen auf die Zeitachse legen und am Rand pruefen.
///
/// Regeln wie mutos8k tools/em1024/laufzeit.py pruefungen(): U8001 t = 0 an der steigenden CLK-Flanke von T1 am
/// Pin U401.35, U880 t = 0 an der steigenden Taktflanke von T1 (TGL 37271/01 Tabelle 10, 407 ns).
/// Ausgangszeiten der CPUs: groesste Zeit aus der Tabelle, kleinste 0 nach der Flanke (SN: 20 ns, Nr. 7), danach
/// auf die Abstaende des Datenblatts hinausgeschoben (Nr. n = Tabelle 10.1 in doc/trascripted/CPU_U8001_8002.md;
/// die Flanken von /DS nach dem Zilog-Datenbuch 1988, S. 159: Nr. 34 Ende, 37, 39, 42 Beginn beim Lesen, Schreiben, E/A).
/// Lang: Adresse, Status, Daten so spaet wie erlaubt, Strobes so frueh, wie die Abstaende es zulassen (statisch
/// schlechtester Fall der Setzzeiten).  Kurz: alles frueh.  Ecken/Zufall: je Signal gewuerfelt.
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include "adapter.h"
#include "em1024_zeiten.gen.h"

namespace emnetz {
namespace {

constexpr uint64_t TC8 = 4070;            // U880-Takt

uint64_t mische(uint64_t x) {
    x += 0x9E3779B97F4A7C15u;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9u;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBu;
    return x ^ (x >> 31);
}

/// Zeiten des U8001 aus der Busgruppe "u8001" der Zeittabelle (mutos8k laufzeiten.json, dort mit der Nummer des
/// Datenblatts): je Tempo eine andere (4 MHz, 8 MHz mit dem Prozessor der 10-MHz-Klasse).
#define U8001_ZEITEN(X) \
    X(tcc) X(tdC_SN) X(tdC_SNn) X(tdC_A) X(tdC_Az) X(tsDR) X(tdC_DW) X(tdC_MRf) X(tdC_MRr) X(tdC_ASf) X(tdC_ASr) X(tdC_DSr) \
    X(tdC_DSRf) X(tdC_DSWf) X(tdC_DSIf) X(tdC_DSAf) X(tdC_S) X(tsSEGT) X(tsWAIT) X(thWAIT) X(tdDS_A) X(tdDW_DS) X(tdA_MR) \
    X(tdMR_A) X(tdDW_DSW) X(tdA_AS) X(tdDS_AS) X(tWAS) X(tdAS_A) X(tdAS_DSR) X(tdDS_DW) X(tdA_DSR) X(tWDSR) X(tWDSW) \
    X(tWDS) X(tdAS_DSA) X(tdS_AS) X(tdDS_S)
struct U8001Zeit {
#define FELD(n) uint64_t n = 0;
    U8001_ZEITEN(FELD)
#undef FELD
    uint64_t teiler = 4;                                        ///< JP401: Oszillator / 4 oder / 2
    uint64_t osz(uint64_t j) const { return j * tcc / teiler; } ///< Beginn der j-ten Oszillatorperiode
    /// Bedingung an den Aufbau (am Messstift TP704 zu messen): laengste H-Phase des CLK; 0 = keine
    uint64_t twchMax = 0;
    U8001Zeit(const Zeittabelle& t, int teilerJp401) : teiler(uint64_t(teilerJp401)) {
        const auto wert = [&t](const char* name, bool pflicht = true) -> uint64_t {
            for (int i = 0; i < t.anzahlBus; ++i)
                if (!std::strcmp(t.bus[i].name, "u8001"))
                    for (int k = 0; k < t.bus[i].anzahl; ++k)
                        if (!std::strcmp(t.bus[i].werte[k].name, name)) return t.bus[i].werte[k].max;
            if (pflicht) throw std::runtime_error(std::string("Zeittabelle: u8001.") + name + " fehlt");
            return 0;
        };
#define HOLE(n) n = wert(#n);
        U8001_ZEITEN(HOLE)
#undef HOLE
        twchMax = wert("twchMax", false);
    }
};

}  // namespace

/// Ein gewaehltes Zeitmass je CPU-Ausgang; @c SPAET: in Lang die groesste Zeit, sonst die kleinste
#define CPU_ZEITEN(X) \
    X(sn, u.tdC_SNn, u.tdC_SN, SPAET) X(snu, u.tdC_SNn, u.tdC_SN, FRUEH) X(st, 0, u.tdC_S, SPAET) X(adr, 0, u.tdC_A, SPAET) \
    X(adrfrei, 0, u.tdC_Az, FRUEH) X(asf, 0, u.tdC_ASf, FRUEH) X(asr, 0, u.tdC_ASr, FRUEH) X(mrf, mreqMin, u.tdC_MRf, FRUEH) \
    X(mrr, 0, u.tdC_MRr, FRUEH) X(dsrf, 0, u.tdC_DSRf, FRUEH) X(dswf, 0, u.tdC_DSWf, FRUEH) X(dsif, 0, u.tdC_DSIf, FRUEH) \
    X(dsaf, 0, u.tdC_DSAf, FRUEH) X(dsr, 0, u.tdC_DSr, FRUEH) X(dw, 0, u.tdC_DW, SPAET) \
    X(dwlos, u.tdDS_DW, u.tdDS_DW + 500, FRUEH) \
    X(ab, 0, 2300, SPAET) X(m1f, 0, 1900, FRUEH) X(mreq, 0, 1600, FRUEH) X(rdm, 0, 1900, FRUEH) \
    X(ende, 0, 1800, FRUEH) X(iorq, 0, 1200, FRUEH) X(iorqi, 0, 1700, FRUEH) X(rdio, 0, 1200, FRUEH) \
    X(wrio, 0, 1400, FRUEH) X(wrm, 0, 1500, FRUEH) X(dm, 2035, 6005, SPAET) X(dio, 2035, 5270, SPAET) \
    X(dlos, 1200, 2000, FRUEH) X(dholen, 0, 1900, SPAET)

struct Adapter::Zeitlage {
    Zeitlage(const Zeittabelle& t, int teiler) : u(t, teiler) {}
    const U8001Zeit u;
#define FELD(n, lo, hi, r) uint64_t n = 0;
    CPU_ZEITEN(FELD)
#undef FELD
    // Oszillator: Gruppen zu 4 (JP401 auf 8 MHz: 2) Impulsen; CLK steigt am Impuls k0 jeder Gruppe, am Pin dr spaeter
    uint64_t gitter = 0;                   ///< Beginn der naechsten noch nicht vorgemerkten Gruppe
    uint64_t k0 = 0, dr = 0, df = 0;
    int clk = -1;
    uint64_t z8kEnde = 0;                  ///< T1 des Zyklus, der ohne Pause folgen wuerde
    uint64_t dsHoch = 0;                   ///< letztes Ende von /DS
    uint64_t rdEnde = 0;                   ///< letztes Ende von /RD bzw. /WR des U880
    uint64_t adLos = 0;                    ///< AD mit Schreibdaten bis hierher
    uint64_t snZahl = 0;                   ///< zaehlt die gewuerfelten "undefiniert"-Werte
    int pioce = -1, pioba = -1, piocd = -1, pioiorq = -1, piord = -1, segt = -1, violm = -1;
    uint64_t su_pioce = 0, su_pioiorq = 0, su_piord = 0, su_vt = 0;
};

Adapter::Adapter() { netzEin(); }   // hier, weil Zeitlage nur hier vollstaendig ist
Adapter::Adapter(const Optionen& bestueckung) : best_(bestueckung) { netzEin(); }
Adapter::~Adapter() = default;

void Adapter::zeitWeg() { z_.reset(); }
uint64_t Adapter::taktZ8k() const { return z_->u.tcc; }

bool Zeitoption::takt8() const { return em1024::teiler(mhz) == 2; }

bool Zeitoption::lies(const std::string& s, Zeitoption& o, std::string& fehler) {
    Zeitoption n;
    size_t von = 0;
    bool art = false, bestueckung = false, ram = false, gut = true;
    std::string w;
    while (gut && von <= s.size()) {
        const size_t bis = std::min(s.find(',', von), s.size());
        w = s.substr(von, bis - von);
        von = bis + 1;
        const size_t g = w.find('=');
        const std::string k = w.substr(0, g), v = g == std::string::npos ? "" : w.substr(g + 1);
        const auto zahl = [&](const std::string& t, uint64_t& z) {
            if (t.empty() || t.size() > 18 || t.find_first_not_of("0123456789") != std::string::npos) return false;
            z = std::stoull(t);
            return true;
        };
        if (k == "bestueckung") {
            gut = v == "voll" || v == "em256" || v == "voll4m";
            n.em256 = v == "em256";
            n.ram4m = v == "voll4m";
            bestueckung = true;
        } else if (k == "ram") {
            gut = v == "128" || v == "512";
            n.ram512 = v == "512";
            ram = true;
        } else if (!art) {                        // die Betriebsart steht vor allen Angaben zu den Zeiten
            gut = false;
            const char* const arten[] = {"lang", "kurz", "ecken", "zufall"};
            for (int i = 0; i < 4; ++i)
                if (w == arten[i]) n.art = static_cast<Betriebsart>(i), n.an = art = gut = true;
        } else if (k == "saat") gut = zahl(v, n.saat);
        else if (k == "neu") gut = zahl(v, n.neu);
        else if (k == "ab") gut = zahl(v, n.ab);
        else if (k == "fenster") {
            const size_t q = v.find('/');
            gut = q != std::string::npos && zahl(v.substr(0, q), n.fensterW) && zahl(v.substr(q + 1), n.fensterP) &&
                  n.fensterW && n.fensterW <= n.fensterP;
        } else if (w == "osz") gut = n.osz = true;
        else if (w == "taktfrei") gut = n.taktfrei = true;
        else if (k == "mhz") {
            uint64_t m = 0;
            gut = zahl(v, m) && m < 1000 && em1024::kenntTempo(static_cast<int>(m));
            n.mhz = static_cast<int>(m);
        }
        else if (k == "mreq") {
            uint64_t ns = 0;
            gut = zahl(v, ns) && ns <= 50;        // kleinster Hoechstwert aller Tempi
            n.mreq = static_cast<int>(ns);
        }
        else if (k == "gleichlauf") {
            uint64_t ns = 0;
            gut = zahl(v, ns) && ns <= 100;
            n.gleichlauf = static_cast<int>(ns);
        } else gut = false;
    }
    if (!gut || !(art || bestueckung) || (ram && !n.em256)) {
        fehler = "\"" + w + "\" in \"" + s + "\"; erwartet [bestueckung=voll|voll4m|em256[,ram=128|512],]"
                 "lang|kurz|ecken|zufall[,saat=N][,neu=N][,ab=N][,fenster=W/P][,osz][,gleichlauf=NS][,mreq=NS][,mhz=4|7|8[,taktfrei]]";
        return false;
    }
    o = n;
    return true;
}

Zeitoption Zeitoption::ausUmgebung() {
    Zeitoption o;
    std::string f;
    const char* e = std::getenv("EM_NETZ_ZEIT");
    if (e && *e && !lies(e, o, f)) {
        std::fprintf(stderr, "EM_NETZ_ZEIT: %s\n", f.c_str());
        std::exit(2);
    }
    return o;
}

std::string Zeitoption::text() const {
    static const char* const arten[] = {"lang", "kurz", "ecken", "zufall"};
    std::string s = em256 ? std::string("bestueckung=em256,") + (ram512 ? "ram=512," : "") : ram4m ? "bestueckung=voll4m," : "";
    if (!an) return s.empty() ? s : s.substr(0, s.size() - 1);
    s += arten[static_cast<int>(art)];
    s += ",saat=" + std::to_string(saat);
    if (neu) s += ",neu=" + std::to_string(neu);
    if (ab) s += ",ab=" + std::to_string(ab);
    if (fensterP) s += ",fenster=" + std::to_string(fensterW) + "/" + std::to_string(fensterP);
    if (osz) s += ",osz";
    if (mhz != 4) s += ",mhz=" + std::to_string(mhz);
    if (taktfrei) s += ",taktfrei";
    if (mreq) s += ",mreq=" + std::to_string(mreq);
    if (gleichlauf >= 0) s += ",gleichlauf=" + std::to_string(gleichlauf);
    return s;
}

// --- Schalten ----------------------------------------------------------------

void Adapter::stelleZeit(const Zeitoption& o) {
    opt_ = o;
    if (o.an && !z_) zeitAn();
    else if (!o.an && z_) zeitAb();
}

void Adapter::zeitAn() {
    ruhe();
    if (!opt_.tabelle && opt_.takt8() != gebaut_.takt8)
        throw std::runtime_error("Netzadapter: JP401 (Optionen::takt8) passt nicht zu mhz=" + std::to_string(opt_.mhz));
    const Zeittabelle& tabelle = opt_.tabelle ? *opt_.tabelle : em1024::zeiten(gebaut_.em256, gebaut_.ram512, opt_.mhz, gebaut_.ram4m);
    p_->netz.setzeGleichlauf(opt_.gleichlauf < 0 ? -1 : int64_t(opt_.gleichlauf) * TICKS_JE_NS);
    p_->netz.setzeZeiten(tabelle, opt_.art, opt_.saat);
    p_->netz.setzePruefungen(false);
    z_ = std::make_unique<Zeitlage>(tabelle, gebaut_.teiler());
    Zeitlage& z = *z_;
    // Erwartete Verletzungen.  Eng: Baustein, Pin, Art UND Zugriffsart.  Alles andere ist ein Befund.
    //  * U602 (IDE D0..7), A-Register: LH taktet es auch am Ende des ersten LESEzugriffs auf D8H, und dann haengt KD
    //    in der Luft.  Der Inhalt wird nie benutzt: vor jedem Schreiben mit SAB = H laedt das erste Byte ihn neu.
    //  * U509 2D (VIOLM am Flipflop VT) am fallenden CLK in T3: /MREQ ist gerade weggegangen und VIOLM faellt mit.  Ob VT noch H
    //    oder schon L uebernimmt, ist gleich: ein zweiter Takt an U510/U511 laedt dasselbe Fehlerwort (Adresse und Tabelle
    //    stehen bis zum naechsten /AS), die Anforderung haelt sich ueber /S.  Eng: nur bis 25 ns nach dem Ende von /MREQ.
    const int nrd = p_->netz.finde("NRD"), nwr = p_->netz.finde("NWR"), nmreq = p_->netz.finde("NMREQ16");
    p_->netz.setzeAusnahme([this, nrd, nwr, nmreq](const std::string& teil, const std::string& pin, Pruefart art) {
        if (teil == "U509" && (pin == "2D" || pin == "1D") && art == Pruefart::Setz && p_->netz.pegel(nmreq) == Pegel::H &&
            p_->netz.zeit() - p_->netz.wechselZeit(nmreq) < 25 * uint64_t(TICKS_JE_NS))
            return true;
        const bool lesen = p_->netz.wechselZeit(nrd) > p_->netz.wechselZeit(nwr);
        return teil == "U602" && pin.size() == 2 && pin[0] == 'A' && (art == Pruefart::Setz || art == Pruefart::Halt) && lesen;
    });
    z.clk = p_->netzVon("U401", "35");
    z.segt = p_->netzVon("U401", "14");
    z.violm = p_->netzVon("U509", "12");
    z.pioce = p_->netzVon("U201", "4");
    z.pioba = p_->netzVon("U201", "6");
    z.piocd = p_->netzVon("U201", "5");
    z.pioiorq = p_->netzVon("U201", "36");
    z.piord = p_->netzVon("U201", "35");
    const Zeittabelle& t = tabelle;
    for (int i = 0; i < t.anzahlTeile; ++i) {
        if (!std::strcmp(t.teile[i].ref, "U509"))
            for (int k = 0; k < t.teile[i].gruppe->anzahl; ++k)
                if (!std::strcmp(t.teile[i].gruppe->werte[k].name, "su")) z.su_vt = t.teile[i].gruppe->werte[k].max;
        if (!std::strcmp(t.teile[i].ref, "U201"))
            for (int k = 0; k < t.teile[i].gruppe->anzahl; ++k) {
                const Zeitwert& w = t.teile[i].gruppe->werte[k];
                if (!std::strcmp(w.name, "cs_su")) z.su_pioce = w.max;
                if (!std::strcmp(w.name, "iorq_su")) z.su_pioiorq = w.max;
                if (!std::strcmp(w.name, "rd_su")) z.su_piord = w.max;
            }
    }
    wuerfle(opt_.saat);
    p_->netz.setzePruefungen(pruefen_);
}

void Adapter::zeitAb() {
    nachlauf();
    p_->netz.verlasseZeiten();
    z_.reset();
    cpuRuhe();                             // wie der Zustand zwischen Zyklen ohne Zeiten
    ruhe();
}

void Adapter::wuerfle(uint64_t saat) {
    if (!z_) return;
    opt_.saat = saat;
    nachlauf();
    p_->netz.setzeGleichlauf(opt_.gleichlauf < 0 ? -1 : int64_t(opt_.gleichlauf) * TICKS_JE_NS);
    unsigned i = 0;
    const auto zug = [&](uint64_t lo, uint64_t hi, bool spaet) -> uint64_t {
        const uint64_t r = mische(mische(saat) ^ ++i);
        switch (opt_.art) {
            case Betriebsart::Lang: return spaet ? hi : lo;
            case Betriebsart::Kurz: return lo;
            case Betriebsart::Ecken: return r & 1 ? hi : lo;
            default: return lo + r % (hi - lo + 1);
        }
    };
    constexpr bool SPAET = true, FRUEH = false;
    const U8001Zeit& u = z_->u;
    const uint64_t mreqMin = uint64_t(opt_.mreq) * TICKS_JE_NS;
#define ZUG(n, lo, hi, r) z_->n = zug(lo, hi, r);
    CPU_ZEITEN(ZUG)
#undef ZUG
    // Ein Aufbau, dessen CLK laenger H ist als zugelassen, wird nicht in Betrieb genommen: neu wuerfeln
    for (uint64_t k = 0;; ++k) {
        p_->netz.wuerfle(k ? mische(saat ^ mische(k)) : saat);
        kalibriere();
        if (!u.twchMax || opt_.taktfrei || u.tcc / 2 + z_->df <= u.twchMax + z_->dr) break;
        if (k > 1000) throw std::runtime_error("Netzadapter: kein Wurf mit zulaessiger H-Phase des CLK");
    }
}

void Adapter::pruefungen(bool an) {
    pruefen_ = an;
    if (z_) p_->netz.setzePruefungen(an);
}

void Adapter::nachlauf() {
    if (!z_) return;
    ruhe();
}

/// Verzoegerung Oszillatorflanke -> CLK am U8001 (je Wurf fest, fuer beide Richtungen) und Phase des Teilers messen
void Adapter::kalibriere() {
    Netzwerk& n = p_->netz;
    n.setzePruefungen(false);
    const U8001Zeit& u = z_->u;
    const uint64_t t0 = n.zeit() + 1000;
    bool r = false, f = false;
    for (int j = 0; j < 8; ++j) {
        const uint64_t t = t0 + u.osz(uint64_t(j)), naechste = t0 + u.osz(uint64_t(j) + 1);
        um(s_.osz, 1, t);
        um(s_.osz, 0, (t + naechste) / 2);
        n.laufe(naechste - 1);
        if (n.wechselZeit(z_->clk) < t) continue;
        if (n.pegel(z_->clk) == Pegel::H) z_->k0 = uint64_t(j) % u.teiler, z_->dr = n.wechselZeit(z_->clk) - t, r = true;
        else z_->df = n.wechselZeit(z_->clk) - t, f = true;
    }
    if (!r || !f) throw std::runtime_error("Netzadapter: CLK am U8001 schwingt nicht");
    z_->gitter = t0 + u.osz(8);
    n.setzePruefungen(pruefen_);
}

void Adapter::um(int treiber, int w, uint64_t t) {
    if (treiber >= 0) p_->netz.treibeUm(treiber, w < 0 ? Pegel::U : emnetz::pegel(w != 0), w < 0 ? Staerke::Keine : Staerke::Stark, t);
}

void Adapter::planeOsz(uint64_t bis) {
    uint64_t& g = z_->gitter;
    g = std::max(g, jetzt() + 1);          // stand er still, beginnt das Raster neu
    const U8001Zeit& u = z_->u;
    for (; g <= bis; g += u.tcc)
        for (uint64_t j = 0; j < u.teiler; ++j) {
            um(s_.osz, 1, g + u.osz(j));
            um(s_.osz, 0, g + (u.osz(j) + u.osz(j + 1)) / 2);
        }
}

// --- Randpruefungen ----------------------------------------------------------

void Adapter::reserve(const std::string& name, int64_t wert, bool hart, const std::string& was) {
    if (!pruefen_) return;
    Reserve& r = reserven_[name];
    if (!r.anzahl++ || wert < r.wert) r.wert = wert, r.zeit = jetzt();
    if (wert >= 0 || !hart) return;
    Randverstoss& v = rand_[name];
    if (!v.anzahl++) v.erster = was, v.zeit = jetzt(), v.schlimmste = wert;
    v.schlimmste = std::min(v.schlimmste, wert);
}

/// Bei jedem Netz der Maske: letzte Aenderung mindestens @p su vor der abtastenden Flanke (jetzt)
void Adapter::pruefeStabil(const std::string& name, const int* netze, uint16_t maske, uint64_t flanke, uint64_t su, const char* was) {
    int64_t knapp = INT64_MAX;
    int netz = -1;
    for (int i = 0; i < 16; ++i) {
        if (!(maske >> i & 1) || netze[i] < 0) continue;
        uint64_t w = p_->netz.wechselZeit(netze[i]);
        // Unbestimmt und der Wert ist noch unterwegs (SRAM in der Zugriffszeit): er kommt erst dann
        if (p_->netz.pegel(netze[i]) == Pegel::U) w = std::max(w, p_->netz.kommtNoch(netze[i]));
        if (!w) continue;
        const int64_t r = int64_t(flanke - su) - int64_t(w);
        if (r < knapp) knapp = r, netz = netze[i];
    }
    if (netz < 0) return;
    reserve(name, knapp, true, std::string(was) + " " + p_->netz.netzName(netz) + " Flanke " + std::to_string(flanke));
}

/// Nur Messwert: Abstand der letzten (auch noch ausstehenden) Aenderung zur Setzzeit eines 74ACT74 vor der Flanke
void Adapter::pruefeAnkunft(const std::string& name, int netz, uint64_t flanke) {
    if (netz < 0) return;
    const uint64_t w = std::max(p_->netz.wechselZeit(netz), p_->netz.kommtNoch(netz));
    if (w + z_->u.tcc < flanke) return;                                  // in diesem Takt nichts geschehen
    reserve(name, int64_t(flanke - z_->su_vt) - int64_t(w), false, "");
}

/// Am Ende des Strobes: seit der abtastenden Flanke darf sich nichts geaendert haben
void Adapter::pruefeGehalten(const std::string& name, const int* netze, uint16_t maske, uint64_t flanke, const char* was) {
    if (!pruefen_) return;
    for (int i = 0; i < 16; ++i) {
        if (!(maske >> i & 1) || netze[i] < 0) continue;
        const uint64_t w = p_->netz.wechselZeit(netze[i]);
        if (w > flanke) reserve(name + "-H", int64_t(flanke) - int64_t(w), true, std::string(was) + " " + p_->netz.netzName(netze[i]));
    }
}

void Adapter::fahre(std::vector<Ablauf*> a) {
    std::vector<Ablauf::Punkt*> punkte;
    uint64_t ende = 0;
    for (Ablauf* x : a) {
        for (auto& p : x->punkte) punkte.push_back(&p);
        ende = std::max(ende, x->ende);
    }
    std::stable_sort(punkte.begin(), punkte.end(), [](const Ablauf::Punkt* x, const Ablauf::Punkt* y) { return x->t < y->t; });
    for (auto* p : punkte) {
        p_->netz.laufe(p->t);
        p->f();
    }
    // bis unmittelbar vor T1 des Folgezyklus: er kann noch ohne Luecke angeschlossen werden
    p_->netz.laufe(ende - 1);
}

// --- U880 --------------------------------------------------------------------

Ablauf Adapter::planeU880(uint64_t t0, bool ea, bool schreiben, uint16_t adr, uint8_t data) {
    const Zeitlage& z = *z_;
    Ablauf a;
    t0 = std::max(t0, jetzt() + 1);
    a.beginn = t0;
    a.ende = t0 + (ea ? 4 : 3) * TC8;
    // Adresse: tD(AD) nach T1, aber nicht vor taRD = 130 ns nach dem Ende von /RD, /WR des Vorgaengers (TGL 37271/01 Tab. 10)
    const uint64_t ab = std::max(t0 + z.ab, z.rdEnde ? z.rdEnde + 1300 : 0);
    for (int i = 0; i < 16; ++i) um(s_.a[i], adr >> i & 1, ab);
    const int req = ea ? s_.iorq : s_.mreq, strobe = schreiben ? s_.wr : s_.rd;
    // Anforderung und Strobe; tam (95) bzw. taIO (300) nach der Adresse
    const uint64_t rf = ea ? std::max(t0 + TC8 + z.iorq, ab + 3000) : std::max(t0 + TC8 / 2 + z.mreq, ab + 950);
    const uint64_t ts = t0 + (ea ? 7 * TC8 / 2 : 5 * TC8 / 2);          // fallende Flanke von T3
    const uint64_t te = ts + z.ende;
    uint64_t sf;
    if (!schreiben) sf = ea ? t0 + TC8 + z.rdio : t0 + TC8 / 2 + z.rdm;
    else {
        const uint64_t dv = t0 + (ea ? z.dio : z.dm);
        for (int i = 0; i < 8; ++i) um(s_.d[i], data >> i & 1, dv);
        sf = ea ? std::max(t0 + TC8 + z.wrio, dv + 200) : std::max(t0 + 3 * TC8 / 2 + z.wrm, dv + 1600);   // tdIO, tdm
    }
    um(req, 0, rf);
    um(strobe, 0, sf);
    um(strobe, 1, te);
    um(req, 1, te);
    z_->rdEnde = te;
    if (schreiben)
        for (int i = 0; i < 8; ++i) um(s_.d[i], -1, te + z.dlos);        // tdWR (120)
    auto erg = a.ergebnis;
    const int tor = adr & 0xFF;
    const std::string name = !ea ? "K-RD" : tor >= 0xD6 && tor <= 0xDF ? "I-RD" : tor == 0xD5 ? "I-RTC-RD"
                             : tor >= 0xA8 && tor <= 0xAB ? "K-IO-PIO" : "K-IO-RD";
    // /RDY vor der Flanke, an der /WAIT abgetastet wird (fallend in T2 bzw. TW), tsRDY 165
    const uint64_t tw = t0 + (ea ? 5 * TC8 / 2 : 3 * TC8 / 2);
    const std::string was = std::string(ea ? (schreiben ? "OUT " : "IN ") : (schreiben ? "MW " : "MR ")) + std::to_string(adr);
    a.punkte.push_back({tw, [this, erg, tw, ea, was] {
        erg->rdy = pegelVon(s_.rdynetz);
        if (erg->rdy == Pegel::L) pruefeStabil(ea ? "K-IO-RDY" : "K-RDY", &s_.rdynetz, 1, tw, 1650, was.c_str());
    }});
    if (ea) {
        const uint64_t takt = t0 + 2 * TC8;                              // steigende Flanke von TW: Setzzeiten der PIO
        a.punkte.push_back({takt, [this, takt, schreiben, was] {
            const Zeitlage& l = *z_;
            if (pegelVon(l.pioce) != Pegel::L) return;
            const int cs[3] = {l.pioce, l.pioba, l.piocd};
            pruefeStabil("K-PIO-CS", cs, 7, takt, l.su_pioce, was.c_str());
            pruefeStabil("K-PIO-IORQ", &l.pioiorq, 1, takt, l.su_pioiorq, was.c_str());
            if (!schreiben) pruefeStabil("K-PIO-RD", &l.piord, 1, takt, l.su_piord, was.c_str());
        }});
    } else {
        a.punkte.push_back({ab + 950 - 300, [this, ab] {                 // nur zur Kenntnis: tam - tsMEMDI nach der Adresse
            if (pegelVon(s_.memdinetz) != Pegel::L) return;
            reserve("K-MEMDI", int64_t(ab + 650) - int64_t(p_->netz.wechselZeit(s_.memdinetz)), false, "");
        }});
    }
    a.punkte.push_back({ts, [this, erg, ts, name, schreiben, was] {
        erg->memdi = pegelVon(s_.memdinetz);
        if (schreiben) return;
        erg->wert = lies(s_.dnetz, 8);
        pruefeStabil(name, s_.dnetz, 0xFF, ts, 850, was.c_str());       // tscp(D), fallende Flanke
    }});
    if (!schreiben)
        a.punkte.push_back({te, [this, ts, name, was] { pruefeGehalten(name, s_.dnetz, 0xFF, ts, was.c_str()); }});
    if (opt_.osz) planeOsz(a.ende);
    return a;
}

/// Holezyklus (T1..T4).  @p byte >= 0: Befehlsbyte vom Speicher des Rechners (RETI), sonst bleibt der Datenbus frei.
Ablauf Adapter::planeHolen(uint64_t t0, int byte) {
    const Zeitlage& z = *z_;
    Ablauf a;
    t0 = std::max(t0, jetzt() + 1);
    a.beginn = t0;
    a.ende = t0 + 4 * TC8;
    const uint64_t rd = t0 + TC8 / 2 + z.rdm, te = t0 + 2 * TC8 + z.ende;
    um(s_.m1, 0, t0 + z.m1f);
    um(s_.rd, 0, rd);
    if (byte >= 0)
        for (int i = 0; i < 8; ++i) um(s_.d[i], byte >> i & 1, std::max(rd, t0 + 2 * TC8 - 750 - 1900 + z.dholen));
    um(s_.rd, 1, te);
    z_->rdEnde = te;
    um(s_.m1, 1, te);
    if (byte >= 0)
        for (int i = 0; i < 8; ++i) um(s_.d[i], -1, te + z.dlos - 1200);
    if (opt_.osz) planeOsz(a.ende);
    return a;
}

/// Quittung: T1 T2 TW TW T3 T4; /IORQ faellt in der ersten TW, Vektor an der steigenden Flanke von T3
Ablauf Adapter::planeQuittung(uint64_t t0) {
    const Zeitlage& z = *z_;
    Ablauf a;
    t0 = std::max(t0, jetzt() + 1);
    a.beginn = t0;
    a.ende = t0 + 6 * TC8;
    const uint64_t ts = t0 + 4 * TC8, te = ts + z.ende;
    um(s_.m1, 0, t0 + z.m1f);
    um(s_.iorq, 0, t0 + 5 * TC8 / 2 + z.iorqi);
    um(s_.iorq, 1, te);
    um(s_.m1, 1, te);
    auto erg = a.ergebnis;
    a.punkte.push_back({ts, [this, erg, ts] {
        erg->wert = lies(s_.dnetz, 8);
        pruefeStabil("K-INTA", s_.dnetz, 0xFF, ts, 750, "Quittung");   // tscp(D), steigende Flanke
    }});
    a.punkte.push_back({te, [this, ts] { pruefeGehalten("K-INTA", s_.dnetz, 0xFF, ts, "Quittung"); }});
    if (opt_.osz) planeOsz(a.ende);
    return a;
}

// --- U8001 -------------------------------------------------------------------

Ablauf Adapter::planeZ8k(uint64_t t0, const Z8kBusCycle& c, bool schreiben, uint16_t wert, const Z8kBusCycle* naechster) {
    Zeitlage& z = *z_;
    const U8001Zeit& u = z.u;
    const uint64_t T16 = u.tcc;
    const int status = static_cast<int>(c.st);
    const bool mem = c.isMemory(), ack = status >= 4 && status <= 7, io = !mem && !ack;
    const int takte = mem ? 3 : io ? 4 : 8;       // E/A: 1 Wartetakt, Quittung: 5 (Kap. 8.4.5)
    Ablauf a;
    // naechste steigende CLK-Flanke am Pin im Oszillatorraster
    // Ohne Vorgaenger beginnt der Zyklus fruehestens einen Takt spaeter: seine SN erscheint im Takt davor
    if (z.z8kEnde >= jetzt() + 1 && z.z8kEnde + 1 >= t0) t0 = z.z8kEnde;
    else t0 = std::max(t0, jetzt() + 1 + T16);
    z.gitter = std::max(z.gitter, jetzt() + 1);
    const uint64_t phase = (z.gitter + u.osz(z.k0) + z.dr) % T16;
    const uint64_t c0 = t0 + (phase + T16 - t0 % T16) % T16;
    a.beginn = c0;
    a.ende = c0 + uint64_t(takte) * T16;
    z.z8kEnde = a.ende;
    planeOsz(a.ende + T16);
    const auto steigt = [&](int n) { return c0 + uint64_t(n) * T16; };
    const auto faellt = [&](int n) { return c0 + uint64_t(n) * T16 + uint64_t(int64_t(T16 / 2 + z.df) - int64_t(z.dr)); };
    const uint64_t vor = z.dsHoch;                // /DS des Vorgaengers

    // SN (Nr. 6): gueltig nach der steigenden Flanke des Takts VOR T1
    const uint64_t jetztt = jetzt() + 1;
    for (int i = 0; i < 7; ++i) um(s_.sn[i], c.seg >> i & 1, c0 - T16 + z.sn);
    // Status, R/W, B/W, N/S: Nr. 47, nicht vor Nr. 69 (nach /DS)
    const uint64_t st = std::max({c0 + z.st, vor ? vor + u.tdDS_S : 0, jetztt});
    normal_ = !c.system;
    for (int i = 0; i < 4; ++i) um(s_.st[i], status >> i & 1, st);
    um(s_.rw, !schreiben, st);
    um(s_.ns, normal_, st);
    um(s_.bw, !c.word, st);
    // Adresse: nicht vor Nr. 13 (nach /DS)
    const uint64_t adr = std::max({c0 + z.adr, vor ? vor + u.tdDS_A : 0, jetztt});
    if (ack)
        for (int id : s_.ad) um(id, -1, adr);
    else
        for (int i = 0; i < 16; ++i) um(s_.ad[i], c.addr >> i & 1, adr);
    const uint64_t asf = std::max({c0 + z.asf, vor ? vor + u.tdDS_AS : 0, jetztt});                   // Nr. 28
    const uint64_t asr = std::max({faellt(0) + z.asr, asf + u.tWAS, adr + u.tdA_AS, st + u.tdS_AS});        // Nr. 29, 25, 48
    um(s_.as, 0, asf);
    um(s_.as, 1, asr);
    uint64_t mrf = 0;
    if (mem) {
        mrf = std::max(faellt(0) + z.mrf, adr + u.tdA_MR);                                          // Nr. 17
        um(s_.zmreq, 0, mrf);
        um(s_.zmreq, 1, faellt(takte - 1) + z.mrr);
    }
    // AD: Adresse bis Nr. 30 (nach /AS) und Nr. 20 (nach /MREQ)
    const uint64_t halt = std::max(asr + u.tdAS_A, mem ? mrf + u.tdMR_A : 0);
    uint64_t dsf, dsr;
    if (!schreiben) {
        const uint64_t los = std::max(steigt(1) + z.adrfrei, halt);
        if (!ack)
            for (int id : s_.ad) um(id, -1, los);
        const uint64_t basis = ack ? steigt(5) + z.dsaf : io ? faellt(1) + z.dsif : steigt(1) + z.dsrf;
        dsf = std::max({basis, asr + u.tdAS_DSR, los, ack ? asr + u.tdAS_DSA : adr + u.tdA_DSR});               // Nr. 32, 31, 36, 44
        dsr = std::max(faellt(takte - 1) + z.dsr, dsf + (mem ? u.tWDSR : u.tWDS)); // Nr. 34, 38, 43
    } else {
        const uint64_t dv = std::max(steigt(1) + z.dw, halt);                                  // Nr. 14
        for (int i = 0; i < 16; ++i) um(s_.ad[i], wert >> i & 1, dv);
        const uint64_t basis = faellt(1) + (io ? z.dsif : z.dswf);
        dsf = std::max({basis, dv + u.tdDW_DSW, asr + u.tdAS_DSR, adr + u.tdA_DSR});                              // Nr. 21, 32, 36
        dsr = std::max({faellt(takte - 1) + z.dsr, dsf + (io ? u.tWDS : u.tWDSW), dv + u.tdDW_DS});  // Nr. 34, 43, 40, 16
    }
    um(s_.ds, 0, dsf);
    um(s_.ds, 1, dsr);
    z.dsHoch = dsr;
    if (schreiben)
        for (int id : s_.ad) um(id, -1, dsr + z.dwlos);                                        // Nr. 35
    // SN (Nr. 7): nur bis 20 ns (10-MHz-Klasse: 0) nach der steigenden Flanke von T2 DIESES Zyklus zugesichert, danach
    // undefiniert - dargestellt durch einen falschen Wert (Lang/Kurz Komplement, sonst gewuerfelt)
    if (mem) {
        const uint64_t weg = steigt(1) + z.snu;
        const bool wurf = opt_.art == Betriebsart::Ecken || opt_.art == Betriebsart::Zufall;
        const unsigned falsch = wurf ? unsigned(mische(mische(opt_.saat) + ++z.snZahl)) : ~unsigned(c.seg);
        for (int i = 0; i < 7; ++i) um(s_.sn[i], falsch >> i & 1, weg);
    }
    // SN des Folgezyklus: Nr. 6, nach der steigenden Flanke seines Tn (= letzter Takt dieses Zyklus)
    if (naechster && naechster->isMemory())
        for (int i = 0; i < 7; ++i) um(s_.sn[i], naechster->seg >> i & 1, steigt(takte - 1) + z.sn);

    auto erg = a.ergebnis;
    char was[64];
    std::snprintf(was, sizeof was, "%s st%d %02X:%04X", schreiben ? "ZW" : "ZR", status, c.seg, c.addr);
    const std::string w = was;
    // /WAIT an der fallenden Flanke (Nr. 62/63), /SEGT an der steigenden von T3 (Nr. 55)
    const int ww = mem ? 1 : io ? 2 : 6;
    const uint64_t wait = faellt(ww);
    a.punkte.push_back({wait, [this, erg, wait, w] {
        erg->wait = pegelVon(s_.waitnetz);
        pruefeStabil("Z-WAIT", &s_.waitnetz, 1, wait, z_->u.tsWAIT, w.c_str());
    }});
    a.punkte.push_back({wait + u.thWAIT, [this, wait, w] { pruefeGehalten("Z-WAIT", &s_.waitnetz, 1, wait, w.c_str()); }});
    if (mem) {
        const uint64_t t3 = steigt(2);
        // VIOLM am Flipflop VT, fallender CLK: in T2 (Verstoss) und in T1 des Folgezyklus (wieder L).  Nur Messwerte; ob es verletzt ist, meldet U509
        const uint64_t t2 = faellt(1), t1 = faellt(takte);
        a.punkte.push_back({t2 - 1, [this, t2] { pruefeAnkunft("Z-VIOL", z_->violm, t2); }});
        a.punkte.push_back({t1 - 1, [this, t1] { pruefeAnkunft("Z-VIOL-E", z_->violm, t1); }});
        a.punkte.push_back({t3, [this, t3, w] { pruefeStabil("Z-SEGT", &z_->segt, 1, t3, z_->u.tsSEGT, w.c_str()); }});
    }
    if (!schreiben) {
        uint16_t maske = 0xFFFF;                  // wie Schatten::z8k: nur was die CPU uebernimmt
        if (!c.word && mem) maske = (c.addr & 1) ? 0x00FF : 0xFF00;
        if (c.st == Z8kStatus::Io) maske = (c.addr & 0x80) ? 0xFF00 : 0;
        if (status >= 4 && status <= 6) maske = 0;
        const std::string name = ack ? "Z-VI" : io ? "Z-IO-RD" : c.system && (c.seg & 0x40) ? "Z-TAB-RD" : "Z-RD";
        const uint64_t ts = faellt(takte - 1);
        a.punkte.push_back({ts, [this, erg, ts, maske, name, w] {
            erg->wert = lies(s_.adnetz, 16);
            pruefeStabil(name, s_.adnetz, maske, ts, z_->u.tsDR, w.c_str());                          // Nr. 12
        }});
        // Nr. 15: Haltezeit 0 bis zum Ende von /DS
        a.punkte.push_back({dsr, [this, ts, maske, name, w] { pruefeGehalten(name, s_.adnetz, maske, ts, w.c_str()); }});
    }
    return a;
}

}  // namespace emnetz
