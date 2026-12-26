/**
 * @file test_em_netz_zeitlauf.cpp
 * @brief Netzmodell mit Buszeiten (Entwurf 53 Abschnitt 7.1, N6): Adapter in den vier Betriebsarten, Randpruefungen,
 *   ueberlappende Zyklen beider Prozessoren und die Befunde der Platine.
 *
 * Soll der Daten ist derselbe Ablauf ohne Zeiten.
 */
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/cards/em_netz/adapter.h"
#include "core/cards/em_netz/em1024_zeiten.gen.h"

using namespace emnetz;

namespace {

int mhz = 4;                              ///< Takt des U8001 im laufenden Test
bool ram4m = false;                       ///< Bestueckung voll4m (RAM-Platine mit 4 MB)

struct Fall { int mhz; bool ram4m; };
Optionen bestueckung() { Optionen o; o.ram4m = ram4m; o.takt8 = em1024::teiler(mhz) == 2; return o; }
/// Adapter mit der Bestueckung des laufenden Tests
struct Pruefling : Adapter { Pruefling() : Adapter(bestueckung()) {} };

/// Alle Tests zweimal: Platine wie gezeichnet (4 MHz) und mit der schnelleren Bestueckung bei 7,37 und 8 MHz (mutos8k em1024mmu/doc/takt8.md)
class EmNetzZeitlauf : public ::testing::TestWithParam<Fall> {
protected:
    void SetUp() override { mhz = GetParam().mhz; ram4m = GetParam().ram4m; }
    void TearDown() override { mhz = 4; ram4m = false; }
};
INSTANTIATE_TEST_SUITE_P(Takt, EmNetzZeitlauf, ::testing::Values(Fall{4, false}, Fall{7, false}, Fall{8, false}, Fall{4, true}, Fall{8, true}),
                         [](const auto& i) { return std::to_string(i.param.mhz) + "MHz" + (i.param.ram4m ? "_4MB" : ""); });

Zeitoption zeit(std::string s) {
    if (ram4m) s = "bestueckung=voll4m," + s;
    // U509 tastet mit dem fallenden CLK ab: /MREQ darf nicht frueher als 1 ns danach fallen (ANNAHME, das Datenbuch nennt
    // keinen Kleinstwert; Gegenprobe FruehesMreqGibtFehlalarm)
    if (s.find("mreq=") == std::string::npos) s += ",mreq=1";
    if (mhz != 4) s += ",mhz=" + std::to_string(mhz);
    Zeitoption o;
    std::string f;
    EXPECT_TRUE(Zeitoption::lies(s, o, f)) << f;
    return o;
}

void aus(Adapter& a, int tor, int wert, int hoch = 0) { a.u880(true, true, uint16_t(hoch << 8 | tor), uint8_t(wert)); a.nachlauf(); }

/// PIO programmieren, Fenster Seite 4 frei, U8001 noch im Reset (8-Bit-Betrieb)
void pio8(Adapter& a) {
    aus(a, 0xAA, 0xCF); aus(a, 0xAA, 0xFF); aus(a, 0xAB, 0xCF); aus(a, 0xAB, 0x80);
    aus(a, 0xA9, 0x30);                   // RESET16 | /TRQ8, /RAMEN = 0
    aus(a, 0xAF, 0x08, 0x40);
}
/// U8001 freigeben (16-Bit-Betrieb)
void pio16(Adapter& a) {
    aus(a, 0xA9, 0x28);                   // /TRQ8 | /STOP
    a.takte(8);
    a.nachlauf();
}

Z8kBusCycle zyklus(Z8kStatus st, int seg, int addr, bool wort = true) {
    Z8kBusCycle c{};
    c.st = st;
    c.seg = uint8_t(seg);
    c.addr = uint16_t(addr);
    c.system = true;
    c.word = wort;
    return c;
}

struct Gelesen {
    std::string was;
    uint16_t daten, bekannt;
};

/// Von jeder Zyklusart etwas; zurueck kommt alles Gelesene
std::vector<Gelesen> ablauf(Adapter& a, bool ohneBefund7 = false) {
    std::vector<Gelesen> r;
    const auto g = [&r](const std::string& was, const Wert& w, uint16_t maske = 0xFFFF) {
        r.push_back({was, uint16_t(w.daten & w.bekannt & maske), uint16_t(w.bekannt & maske)});
    };
    pio8(a);
    for (int i = 0; i < 16; ++i) a.u880(false, true, uint16_t(0x4000 + i), uint8_t(0x5B * i + 3));
    for (int i = 0; i < 16; ++i) g("MR " + std::to_string(i), a.u880(false, false, uint16_t(0x4000 + i), 0).wert);
    a.m1();
    g("IN A9", a.u880(true, false, 0x00A9, 0).wert);
    g("IN AC", a.u880(true, false, 0x00AC, 0).wert);
    g("IN B0", a.u880(true, false, 0x00B0, 0).wert);
    a.reti();
    g("INTA", a.quittung());
    a.reset();
    pio8(a);
    pio16(a);
    using S = Z8kStatus;
    const S daten = static_cast<S>(8);
    for (int i = 0; i < 8; ++i) a.z8k(zyklus(daten, 0, 0x1000 + 2 * i), true, uint16_t(0x9E37 * (i + 1)));
    a.z8k(zyklus(daten, 0, 0x1001, false), true, 0x4242);
    a.z8k(zyklus(daten, 0, 0x1004, false), true, 0x6969);
    for (int i = 0; i < 8; ++i) g("ZR " + std::to_string(i), a.z8k(zyklus(daten, 0, 0x1000 + 2 * i), false, 0).wert);
    g("ZRB gerade", a.z8k(zyklus(daten, 0, 0x1004, false), false, 0).wert, 0xFF00);
    g("ZRB ungerade", a.z8k(zyklus(daten, 0, 0x1001, false), false, 0).wert, 0x00FF);
    // Tabellenfenster (Segment 64): Seiten- und Schutztabelle
    for (int i = 0; i < 4; ++i) a.z8k(zyklus(daten, 0x40, 0x1000 + 0x800 * i), true, uint16_t(0x1203 + 0x1100 * i));
    if (ohneBefund7) {                    // nur Fehlersonde (BefundTabelleSchreibenDannLesen): RW wieder H, WIN zu
        a.z8k(zyklus(daten, 0, 0x1000), true, 0x9E37);
        a.z8k(zyklus(daten, 0, 0x1000), false, 0);
    }
    for (int i = 0; i < 4; ++i) g("TAB " + std::to_string(i), a.z8k(zyklus(daten, 0x40, 0x1000 + 0x800 * i), false, 0).wert);
    a.z8k(zyklus(S::Io, 0, 0x0080), true, 0x00C0);                       // A33: Segmentweiche Modus 2
    g("SIN", a.z8k(zyklus(S::SpecialIo, 0, 0x0000), false, 0).wert, 0);  // Fehlerwort ohne Verstoss: unbestimmt
    g("IN 80", a.z8k(zyklus(S::Io, 0, 0x0080), false, 0).wert, 0xFF00);
    a.z8k(zyklus(S::SpecialIo, 0, 0x0000), true, 0x0000);                // Mapperregister
    a.z8k(zyklus(S::NviAck, 0, 0), false, 0);
    g("ZR Segment 1", a.z8k(zyklus(daten, 1, 0x1000), false, 0).wert, 0);  // nur fahren
    for (int i = 0; i < 4; ++i) g("ZR nach Modus 2 " + std::to_string(i), a.z8k(zyklus(daten, 0, 0x1000 + 2 * i), false, 0).wert);
    a.nachlauf();
    return r;
}

std::string verletzt(Adapter& a) {
    std::string s;
    for (const auto& [n, v] : a.randverstoesse()) s += "Rand " + n + " " + std::to_string(v.schlimmste) + " " + v.erster + "\n";
    for (const auto& o : a.platine().netz.verstoesse())
        s += o.erster.teil + " " + o.erster.pin + " " + text(o.erster.art) + " " + std::to_string(o.anzahl) + "x, knappster " + std::to_string(double(o.kleinstes) / TICKS_JE_NS) + " ns\n";
    return s;
}

std::vector<std::string> zeilen(const std::string& s) {
    std::vector<std::string> r;
    for (size_t a = 0; a < s.size();) {
        const size_t e = s.find('\n', a);
        r.push_back(s.substr(a, e - a));
        a = e + 1;
    }
    return r;
}
/// Alle Verletzungen als Menge "Teil Pin Art" bzw. "Rand Name"
std::set<std::string> menge(Adapter& a) {
    std::set<std::string> s;
    for (const auto& [n, v] : a.randverstoesse()) s.insert("Rand " + n);
    for (const auto& o : a.platine().netz.verstoesse()) s.insert(o.erster.teil + " " + o.erster.pin + " " + text(o.erster.art));
    return s;
}
bool istTabellenbefund(const std::string& z) {
    return (z.rfind("U505 DQ", 0) == 0 || z.rfind("U506 DQ", 0) == 0) && z.find("Daten vor Schreibende") != std::string::npos;
}

double reserveNs(Adapter& a, const char* name) {
    const auto i = a.reserven().find(name);
    return i == a.reserven().end() ? -1e9 : double(i->second.wert) / TICKS_JE_NS;
}

}  // namespace

/**
 * @test EmNetzZeitlauf/AlleZyklenInVierBetriebsarten
 * @brief Jede Zyklusart liefert mit Zeiten dieselben Daten wie ohne und verletzt in keiner Betriebsart etwas.
 */
TEST_P(EmNetzZeitlauf, AlleZyklenInVierBetriebsarten) {
    Pruefling ohne;
    const auto soll = ablauf(ohne);
    for (const char* art : {"lang", "kurz", "ecken", "zufall"}) {
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        const auto ist = ablauf(a);
        ASSERT_EQ(ist.size(), soll.size());
        for (size_t i = 0; i < soll.size(); ++i) {
            EXPECT_EQ(ist[i].bekannt, soll[i].bekannt) << art << " " << soll[i].was;
            EXPECT_EQ(ist[i].daten, soll[i].daten) << art << " " << soll[i].was;
        }
        EXPECT_EQ(verletzt(a), "") << art;
        for (const auto& [n, r] : a.reserven()) std::printf("  %-6s Reserve %-10s %8.1f ns\n", art, n.c_str(), double(r.wert) / TICKS_JE_NS);
    }
}

/**
 * @test EmNetzZeitoption/ReserveGegenHandrechnung
 * @brief Wege ohne Bausteine: /IORQ und /RD gehen direkt an die PIO.  tc = 407 ns, tsc(IR) = 250 ns, tsc(RD) = 240 ns.
 *   Lang: Adresse 230 ns nach T1, /IORQ taIO = 300 ns danach (530 > tc), /RD bei tc: 814 - 250 - 530 = 34 und
 *   814 - 240 - 407 = 167.  Kurz: Adresse bei 0, /IORQ bei tc: 814 - 250 - 407 = 157.
 */
TEST(EmNetzZeitoption, ReserveGegenHandrechnung) {
    for (const bool lang : {true, false}) {
        Pruefling a;
        a.stelleZeit(zeit(lang ? "lang" : "kurz"));
        a.netzEin();
        a.loescheRandbefunde();
        a.u880(true, false, 0x00A8, 0);
        EXPECT_DOUBLE_EQ(reserveNs(a, "K-PIO-IORQ"), lang ? 34.0 : 157.0);
        EXPECT_DOUBLE_EQ(reserveNs(a, "K-PIO-RD"), 167.0);
    }
}

/**
 * @test EmNetzZeitlauf/ZuLangsamerBausteinFaelltAuf
 * @brief Verfaelschte Zeittabelle: die Haupt-SRAMs haben 600 ns Zugriffszeit.  Der Lesezyklus beider Prozessoren
 *   muss als Randverstoss gemeldet werden.
 */
TEST_P(EmNetzZeitlauf, ZuLangsamerBausteinFaelltAuf) {
    const Zeittabelle& echt = em1024::zeiten(false, false, mhz, ram4m);
    std::deque<std::vector<Zeitwert>> werte;
    std::deque<Zeitgruppe> gruppen;
    std::vector<Teilzeit> teile(echt.teile, echt.teile + echt.anzahlTeile);
    for (Teilzeit& t : teile) {
        if (std::string(t.ref) != "U302" && std::string(t.ref) != "U303") continue;
        werte.emplace_back(t.gruppe->werte, t.gruppe->werte + t.gruppe->anzahl);
        for (Zeitwert& w : werte.back())
            if (std::string(w.name) == "aa" || std::string(w.name) == "ace" || std::string(w.name) == "oe") w.max = 600 * TICKS_JE_NS;
        gruppen.push_back({t.gruppe->name, t.gruppe->lastPf, werte.back().data(), t.gruppe->anzahl});
        t.gruppe = &gruppen.back();
    }
    Zeittabelle falsch = echt;
    falsch.teile = teile.data();
    Zeitoption o = zeit("lang");
    o.tabelle = &falsch;
    Pruefling a;
    a.stelleZeit(o);
    a.netzEin();
    ablauf(a);
    EXPECT_GT(a.randverstoesse().count("Z-RD"), 0u) << verletzt(a);
    EXPECT_GT(a.randverstoesse().count("K-RD") + a.randverstoesse().count("K-RD-H"), 0u) << verletzt(a);
}

/**
 * @test EmNetzZeitlauf/EaDerAchtBitSeiteMittenInSpeicherzyklen
 * @brief Der U880 liest Tore, waehrend der U8001 Speicher liest: jede Phasenlage, Daten beider Seiten richtig.
 */
TEST_P(EmNetzZeitlauf, EaDerAchtBitSeiteMittenInSpeicherzyklen) {
    for (const char* art : {"lang", "kurz"}) {
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        pio8(a);
        pio16(a);
        const auto daten = static_cast<Z8kStatus>(8);
        a.z8k(zyklus(daten, 0, 0x1000), true, 0x1234);
        a.z8k(zyklus(daten, 0, 0x1002), true, 0xFEDC);
        a.nachlauf();
        const Wert b = a.u880(true, false, 0x00A9, 0).wert, c = a.u880(true, false, 0x00AC, 0).wert;
        a.nachlauf();
        a.loescheRandbefunde();
        a.platine().netz.loescheBefunde();
        for (int phase = 0; phase < 4070; phase += 137) {
            const bool zwei = phase / 137 & 1;
            const uint64_t t = a.jetzt() + 1;
            Ablauf z1 = a.planeZ8k(t, zyklus(daten, 0, 0x1000), false, 0);
            Ablauf u = a.planeU880(t + uint64_t(phase), true, false, zwei ? 0x00AC : 0x00A9, 0);
            a.fahre({&z1, &u});
            Ablauf z2 = a.planeZ8k(a.jetzt() + 1, zyklus(daten, 0, 0x1002), false, 0);
            a.fahre({&z2});
            EXPECT_EQ(z1.ergebnis->wert.daten, 0x1234) << art << " Phase " << phase;
            EXPECT_EQ(z2.ergebnis->wert.daten, 0xFEDC) << art << " Phase " << phase;
            const Wert& soll = zwei ? c : b;
            EXPECT_EQ(u.ergebnis->wert.bekannt, soll.bekannt) << art << " Phase " << phase;
            EXPECT_EQ(u.ergebnis->wert.daten, soll.daten) << art << " Phase " << phase;
            a.nachlauf();
        }
        EXPECT_EQ(verletzt(a), "") << art;
    }
}

// --- Befunde der PLATINE ------------------------------------------------------
// Offene Befunde (IDE): jeder Fall verlangt GENAU die bekannte Menge von Verletzungen (Teil, Pin, Art): kommt eine dazu
// ODER fehlt eine, wird er rot.  Behobene Befunde (SN, Tabellenpuffer, U880-Datenhaltezeit): nichts wird gemeldet.

namespace {
/// Segmentweiche Modus 2 (SG = SN), zwei Segmente belegt
void segmentVorbereitung(Adapter& a) {
    pio8(a);
    pio16(a);
    a.z8k(zyklus(Z8kStatus::Io, 0, 0x0080), true, 0x00C0);
    const auto daten = static_cast<Z8kStatus>(8);
    a.z8k(zyklus(daten, 1, 0x1000), true, 0x1111);
    a.z8k(zyklus(daten, 2, 0x1000), true, 0x2222);
    a.nachlauf();
    a.loescheRandbefunde();
    a.platine().netz.loescheBefunde();
}
/// Segment 1 schreiben, Segment 2 lesen ohne Pause; zurueck: was danach in Segment 2 steht
uint16_t segmentwechsel(Adapter& a) {
    const auto daten = static_cast<Z8kStatus>(8);
    const Z8kBusCycle danach = zyklus(daten, 2, 0x1000);
    a.z8k(zyklus(daten, 1, 0x1000), true, 0xAAAA, &danach);
    a.z8k(danach, false, 0);
    a.nachlauf();
    return a.z8k(danach, false, 0).wert.daten;
}
}  // namespace

/**
 * @test EmNetzZeitlauf/BehobenSnUndTabellenPuffer
 * @brief Befund 1 (SN ungelatcht: SEGSEL haelt jetzt selbst, NAS) und Befund 2 (Tabellenpuffer bleiben beim Schreiben
 *   den ganzen Zyklus frei): Segmentwechsel ohne Pause, Tabellenschreiben, direkt danach Schreiben am Mapper vorbei.
 */
TEST_P(EmNetzZeitlauf, BehobenSnUndTabellenPuffer) {
    const auto daten = static_cast<Z8kStatus>(8);
    for (const char* art : {"lang", "kurz", "ecken", "zufall"}) {
        const bool wurf = std::string(art) == "ecken" || std::string(art) == "zufall";
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        segmentVorbereitung(a);
        for (int saat = 1; saat <= (wurf ? 200 : 1); ++saat) {
            if (wurf) a.wuerfle(uint64_t(saat));
            ASSERT_EQ(segmentwechsel(a), 0x2222) << art << " saat " << saat;
            ASSERT_EQ(a.z8k(zyklus(daten, 1, 0x1000), false, 0).wert.daten, 0xAAAA) << art << " saat " << saat;
            a.nachlauf();
            const uint16_t w = uint16_t(saat & 1 ? 0x1203 : 0x2FFC);
            // dahinter ein Schreibzyklus am Mapper vorbei (RW bleibt L; Folgen Tabelle/Schreiben: BefundTabelleSchreibenDannLesen)
            const Z8kBusCycle weiter = zyklus(daten, 2, 0x1002);
            a.z8k(zyklus(daten, 0x40, 0x1000), true, w, &weiter);
            a.z8k(weiter, true, 0x3333);
            a.nachlauf();
            ASSERT_EQ(a.z8k(zyklus(daten, 2, 0x1000), false, 0).wert.daten, 0x2222) << art << " saat " << saat;   // RW = H
            a.nachlauf();
            const Wert t = a.z8k(zyklus(daten, 0x40, 0x1000), false, 0).wert;
            a.nachlauf();
            static uint16_t gelesen[2];                 // die Tabellen sind schmaler als das Wort: gegen Saat 1 und 2
            if (saat <= 2) gelesen[saat & 1] = t.daten & t.bekannt;
            ASSERT_EQ(t.daten & t.bekannt, gelesen[saat & 1]) << art << " saat " << saat;
            ASSERT_EQ(verletzt(a), "") << art << " saat " << saat;
        }
    }
}

/**
 * @test EmNetzZeitlauf/BefundTabelleSchreibenDannLesen
 * @brief OFFENER BEFUND 7, der Test ist ROT: seit MAPCTL NE245M/NE245P beim Schreiben ohne /DS freigibt (Abhilfe zu
 *   Befund 2), sind die Tabellenpuffer frei, solange WIN gilt und RW = L ist - auch noch, wenn der folgende Lesezyklus RW
 *   auf H legt, und schon, wenn das Fenster oeffnet, waehrend RW vom vorigen Schreibzyklus noch L ist.  Sie treiben dann
 *   gegen die Adresspuffer (BD) bzw. gegen den Mapper-Umgehungstreiber (MA).  Soll: sauber.
 */
TEST_P(EmNetzZeitlauf, BefundTabelleSchreibenDannLesen) {
    const auto daten = static_cast<Z8kStatus>(8);
    const struct {
        const char* name;
        int davorSeg;                                   ///< Schreibzyklus davor
        Z8kBusCycle danach;                             ///< gelesen
    } faelle[] = {{"Tabelle-W, Tabelle-R", 0x40, zyklus(daten, 0x40, 0x1000)}, {"Tabelle-W, RAM-R", 0x40, zyklus(daten, 2, 0x1000)},
                  {"Tabelle-W, E/A-R", 0x40, zyklus(Z8kStatus::Io, 0, 0x0080)},
                  {"Tabelle-W, SEA-R", 0x40, zyklus(Z8kStatus::SpecialIo, 0, 0)},
                  {"RAM-W, Tabelle-R", 2, zyklus(daten, 0x40, 0x1000)}};
    for (const char* art : {"lang", "kurz", "ecken", "zufall"}) {
        const bool wurf = std::string(art) == "ecken" || std::string(art) == "zufall";
        for (const auto& f : faelle) {
            Pruefling a;
            a.stelleZeit(zeit(art));
            a.netzEin();
            pio8(a);
            pio16(a);
            a.nachlauf();
            a.loescheRandbefunde();
            a.platine().netz.loescheBefunde();
            for (int saat = 1; saat <= (wurf ? 200 : 1); ++saat) {
                if (wurf) a.wuerfle(uint64_t(saat));
                const bool sofort = f.danach.isMemory();
                a.z8k(zyklus(daten, f.davorSeg, 0x1800), true, 0x1203, sofort ? &f.danach : nullptr);
                a.z8k(f.danach, false, 0);
                a.nachlauf();
            }
            const std::set<std::string> m = menge(a);
            double bd = 0, ma = 0;
            for (const auto& u : a.platine().netz.ueberlappungen()) {
                double& d = u.netz.rfind("BD", 0) == 0 ? bd : ma;
                if (u.netz.rfind("BD", 0) == 0 || u.netz.rfind("MA", 0) == 0) d = std::max(d, double(u.dauer) / TICKS_JE_NS);
            }
            std::printf("  %-6s Folge %-22s %2zu Verletzungsorte, Ueberlappung BD %.1f ns, MA %.1f ns\n", art, f.name,
                        m.size(), bd, ma);
            EXPECT_EQ(m.size(), 0u) << art << " " << f.name << ": " << (m.empty() ? "" : *m.begin());
        }
    }
}

/**
 * @test EmNetzZeitlauf/SystemdatenUeberDenMapper
 * @brief SEGSEL seit 2026-12-24 (mutos8k em1024mmu/doc/segsel_systemdaten.md, Abschnitt 4): Daten und Stapel des Systembetriebs
 *   laufen durch den Mapper.  Dicht aufeinander: System/Benutzer, Tabellenfenster, eigener Stapeleintrag neu und sofort
 *   benutzt, gesperrtes Schreiben (auch abwechselnd mit Lesen wie LDIR), MAPEN und PROTEN umschalten.  Soll: eigenes Modell.
 */
TEST_P(EmNetzZeitlauf, SystemdatenUeberDenMapper) {
    using S = Z8kStatus;
    const S daten = static_cast<S>(8), stapel = static_cast<S>(9), befehl = static_cast<S>(12);
    struct Schritt { Z8kBusCycle c; bool schreiben; uint16_t wert; };
    for (const char* art : {"lang", "kurz", "ecken", "zufall"}) {
        const bool wurf = std::string(art) == "ecken" || std::string(art) == "zufall";
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        pio8(a);
        pio16(a);
        a.z8k(zyklus(S::SegTrapAck, 0, 0), false, 0);
        a.z8k(zyklus(S::Io, 0, 0x0080), true, 0x00C0);                   // Segmentweiche Modus 2
        a.nachlauf();
        a.loescheRandbefunde();
        a.platine().netz.loescheBefunde();
        std::map<uint32_t, uint16_t> zelle;                              // Modell: Speicherworte und Tabelle
        std::map<unsigned, uint16_t> tabelle;
        int gelesen = 0, gesperrt = 0, worte = 0;
        for (int saat = 1; saat <= (wurf ? 200 : 1); ++saat) {
            if (wurf) a.wuerfle(uint64_t(saat));
            uint16_t zahl = uint16_t(saat * 0x1357);
            const auto w = [&zahl] { return zahl = uint16_t(zahl * 0x6255 + 0x3619); };
            std::vector<Schritt> f;
            const auto mem = [&f](S st, int seg, int adr, bool schreiben, uint16_t v, bool system = true, bool wort = true) {
                Z8kBusCycle c = zyklus(st, seg, adr, wort);
                c.system = system;
                f.push_back({c, schreiben, v});
            };
            const auto reg = [&f](uint16_t v) { f.push_back({zyklus(S::SpecialIo, 0, 0), true, v}); };
            const auto tab = [&](int seg, int seite, bool i, uint16_t v) { mem(daten, 0x40 | seg, seite << 12 | (i ? 0x800 : 0), true, v); };
            reg(0);
            mem(daten, 0, 0x1000, true, w());                            // Zellen am Mapper vorbei
            mem(daten, 2, 0x2000, true, w());
            mem(daten, 2, 0x4000, true, w());
            tab(0, 1, false, 0x2103); tab(0, 2, false, 0x2201); tab(1, 1, false, 0x3103); tab(0, 1, true, 0x2401);
            tab(2, 4, false, 0x2600);                                    // ganz gesperrt (V = 0)
            reg(0x50);
            mem(stapel, 0, 0x1000, true, w());                           // Rahmen: schreiben, lesen
            mem(stapel, 0, 0x1000, false, 0);
            mem(daten, 1, 0x1000, true, w(), false);                     // Benutzer -> System -> Benutzer
            mem(daten, 1, 0x1000, false, 0);
            mem(daten, 1, 0x1002, true, w());
            mem(daten, 1, 0x1002, false, 0, false);
            mem(befehl, 0, 0x1000, false, 0);
            mem(daten, 0, 0x1000, true, 0x4242, true, false);            // Byte, dann Systemdaten -> Fenster -> Systemdaten
            mem(daten, 0x40, 0x1000, false, 0);
            mem(daten, 0, 0x1000, false, 0);
            tab(0, 1, false, 0x2503);                                    // Eintrag des laufenden Stapels, sofort benutzt
            mem(stapel, 0, 0x1006, true, w());
            mem(stapel, 0, 0x1006, false, 0);
            tab(0, 1, false, 0x2103);
            mem(stapel, 0, 0x1000, false, 0);
            for (int i = 0; i < 3; ++i) {                                // LDIR auf eine schreibgeschuetzte Seite
                mem(daten, 0, 0x1000, false, 0);
                mem(daten, 0, 0x2000, true, w());
            }
            mem(stapel, 0, 0x2000, true, 0x1111, true, false);           // gesperrtes Byte
            mem(daten, 0, 0x2000, false, 0);
            f.push_back({zyklus(S::SpecialIo, 0, 0), false, 0});         // Fehlerwort des letzten Verstosses, Soll unten
            mem(daten, 0, 0x2000, true, w());                            // zwei Verstoesse ohne Pause: der letzte zaehlt
            mem(daten, 0, 0x1000, true, 0x4242, true, false);
            mem(daten, 0, 0x2000, true, w());
            mem(daten, 2, 0x4000, true, w());
            f.push_back({zyklus(S::SpecialIo, 0, 0), false, 0});
            f.push_back({zyklus(S::SegTrapAck, 0, 0), false, 0});
            reg(0x10);                                                   // PROTEN aus: dieselbe Seite ist beschreibbar
            mem(daten, 0, 0x2002, true, w());
            mem(daten, 0, 0x2002, false, 0);
            reg(0);                                                      // MAPEN aus: wieder die Zellen selbst
            mem(stapel, 0, 0x1000, false, 0);
            mem(daten, 2, 0x2000, false, 0);
            uint16_t mreg = 0, fehlerwort = 0;
            for (size_t i = 0; i < f.size(); ++i) {
                const Schritt& s = f[i];
                const bool dicht = i + 1 < f.size() && f[i + 1].c.isMemory() && s.c.isMemory();
                const Wert g = a.z8k(s.c, s.schreiben, s.wert, dicht ? &f[i + 1].c : nullptr).wert;
                if (s.c.st == S::SpecialIo && !s.schreiben) {             // wie EM::mapResolve: Segment, A15..12, Bit 8, PV, PW, PX
                    ASSERT_EQ(g.bekannt & 0x3FFF, 0x3FFF) << art << " saat " << saat << " Schritt " << i;
                    ASSERT_EQ(g.daten & 0x3FFF, fehlerwort) << art << " saat " << saat << " Schritt " << i;
                    ++worte;
                    continue;
                }
                if (s.c.st == S::SpecialIo) { mreg = s.wert; continue; }
                if (!s.c.isMemory()) continue;
                const unsigned index = (s.c.st == befehl ? 256u : 0u) | (s.c.seg & 15u) << 4 | s.c.addr >> 12;
                if (s.c.seg & 0x40) {
                    if (s.schreiben) tabelle[(s.c.addr & 0x800 ? 256u : 0u) | (s.c.seg & 15u) << 4 | s.c.addr >> 12] = s.wert;
                    else ASSERT_EQ((g.daten ^ tabelle[index]) & g.bekannt & 0xFF03, 0) << art << " saat " << saat << " Schritt " << i;
                    continue;
                }
                uint32_t z = uint32_t(s.c.seg & 15) << 16 | s.c.addr;
                if (mreg & 0x10) z = uint32_t(tabelle[index] >> 8) << 12 | (s.c.addr & 0xFFF);
                if (s.schreiben && (mreg & 0x40) && !(tabelle[index] & 2)) {
                    ++gesperrt;
                    fehlerwort = uint16_t((s.c.seg & 15) << 4 | s.c.addr >> 12 | 0x100 | (tabelle[index] & 7) << 11);
                    continue;
                }
                if (s.schreiben) {
                    const uint16_t maske = s.c.word ? 0xFFFF : s.c.addr & 1 ? 0x00FF : 0xFF00;
                    zelle[z] = uint16_t((zelle[z] & ~maske) | (s.wert & maske));
                } else if (zelle.count(z)) {
                    ++gelesen;
                    ASSERT_EQ(g.daten, zelle[z]) << art << " saat " << saat << " Schritt " << i;
                    ASSERT_EQ(g.bekannt, 0xFFFF) << art << " saat " << saat << " Schritt " << i;
                }
            }
            a.nachlauf();
            ASSERT_EQ(verletzt(a), "") << art << " saat " << saat;
        }
        EXPECT_EQ(gesperrt, wurf ? 1400 : 7) << art;
        EXPECT_GE(gelesen, wurf ? 2600 : 13) << art;
        EXPECT_EQ(worte, wurf ? 400 : 2) << art;
    }
}

/**
 * @test EmNetzZeitlauf/JumperPasstZumTakt
 * @brief JP401 in der falschen Stellung: der Adapter faehrt nicht mit den Zeiten des anderen Takts, sondern bricht ab.
 */
TEST_P(EmNetzZeitlauf, JumperPasstZumTakt) {
    Optionen o = bestueckung();
    o.takt8 = !o.takt8;
    Adapter falsch(o);
    EXPECT_THROW(falsch.stelleZeit(zeit("lang")), std::runtime_error);
    Pruefling richtig;
    EXPECT_NO_THROW(richtig.stelleZeit(zeit("lang")));
}

/**
 * @test EmNetzZeitlauf/SchutzAnDerFallendenFlanke
 * @brief U509 tastet VIOLM/SEGD mit dem fallenden CLK ab: ein Verstoss zieht /SEGT noch vor T3 desselben Zyklus, die Quittung
 *   nimmt sie weg, und kein erlaubter Zyklus (auch direkt nach einem gesperrten, /MREQ ohne Mindestverzug) loest sie aus.
 *   Dazu der Rahmen ueber den ganzen Speicher: gleiche untere acht Bits, verschiedene obere (nur voll4m).
 */
TEST_P(EmNetzZeitlauf, SchutzAnDerFallendenFlanke) {
    using S = Z8kStatus;
    const S daten = static_cast<S>(8);
    for (const char* art : {"lang", "kurz", "ecken", "zufall"}) {
        const bool wurf = std::string(art) == "ecken" || std::string(art) == "zufall";
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        pio8(a);
        pio16(a);
        const int segt = a.platine().netzVon("U401", "14");
        const auto pegel = [&] { return a.platine().netz.pegel(segt); };
        const auto tab = [&](int seg, int seite, uint16_t v) { a.z8k(zyklus(daten, 0x40 | seg, seite << 12), true, v); };
        a.z8k(zyklus(S::Io, 0, 0x0080), true, 0x00C0);
        a.z8k(zyklus(S::SpecialIo, 0, 0), true, 0);
        tab(0, 1, 0x2103);                                               // frei
        tab(15, 14, 0x2201);                                             // nur lesen; Adressbits moeglichst verschieden
        for (int i = 0; i < 4; ++i) tab(1, i, uint16_t(0x4503 | i << 3));    // Rahmenbits 8 und 9
        a.z8k(zyklus(S::SpecialIo, 0, 0), true, 0x50);
        a.z8k(zyklus(S::SegTrapAck, 0, 0), false, 0);
        a.nachlauf();
        a.loescheRandbefunde();
        a.platine().netz.loescheBefunde();
        const Z8kBusCycle frei = zyklus(daten, 0, 0x1000), zu = zyklus(daten, 15, 0xEFFE);
        for (int saat = 1; saat <= (wurf ? 200 : 1); ++saat) {
            if (wurf) a.wuerfle(uint64_t(saat));
            for (int i = 0; i < 4; ++i) {
                a.z8k(frei, i & 1, 0x1234, &zu);
                a.z8k(zu, false, 0, &frei);
                ASSERT_EQ(pegel(), Pegel::H) << "Fehlalarm " << art << " saat " << saat;
            }
            a.z8k(frei, false, 0, &zu);
            a.z8k(zu, true, 0xDEAD, &frei);
            ASSERT_EQ(pegel(), Pegel::L) << art << " saat " << saat;
            a.z8k(frei, false, 0);
            ASSERT_EQ(pegel(), Pegel::L) << "Anforderung verloren " << art << " saat " << saat;
            a.z8k(zyklus(S::SegTrapAck, 0, 0), false, 0);
            a.nachlauf();
            ASSERT_EQ(pegel(), Pegel::H) << "Quittung " << art << " saat " << saat;
            const uint16_t w = uint16_t(saat * 0x1357);
            for (int i = 0; i < 4; ++i) a.z8k(zyklus(daten, 1, i << 12 | 0x100), true, uint16_t(w + i));
            for (int i = 0; i < 4; ++i)
                ASSERT_EQ(a.z8k(zyklus(daten, 1, i << 12 | 0x100), false, 0).wert.daten, uint16_t(w + (ram4m ? i : 3))) << art << " saat " << saat;
            a.nachlauf();
            ASSERT_EQ(verletzt(a), "") << art << " saat " << saat;
        }
        if (ram4m)
            EXPECT_EQ(a.platine().teil<Sram>("U302")->groesse(), 1u << 21);
        for (const char* n : {"Z-VIOL", "Z-VIOL-E", "Z-SEGT"}) std::printf("  %-6s %-9s %7.1f ns\n", art, n, reserveNs(a, n));
    }
}

/**
 * @test EmNetzZeitlauf/FruehesMreqGibtFehlalarm
 * @brief Gegenprobe zur Annahme mreq=1: faellt /MREQ gleichzeitig mit CLK und schalten die beiden Ausgaenge des Teilers U403
 *   an entgegengesetzten Grenzen, tastet U509 die Entscheidung mit noch alter Adresse ab.  Laufen sie auf 2 ns gleich, nicht.
 */
TEST_P(EmNetzZeitlauf, FruehesMreqGibtFehlalarm) {
    const Z8kStatus daten = static_cast<Z8kStatus>(8);
    int falsch[3] = {};
    const char* const arten[3] = {"ecken,mreq=0", "ecken,mreq=0,gleichlauf=2", "ecken,mreq=1"};
    for (int k = 0; k < 3; ++k) {
        Pruefling a;
        a.stelleZeit(zeit(arten[k]));
        a.netzEin();
        pio8(a);
        pio16(a);
        const int segt = a.platine().netzVon("U401", "14");
        a.z8k(zyklus(Z8kStatus::Io, 0, 0x0080), true, 0x00C0);
        a.z8k(zyklus(Z8kStatus::SpecialIo, 0, 0), true, 0);
        a.z8k(zyklus(daten, 0x40, 0x1000), true, 0x2103);
        a.z8k(zyklus(daten, 0x4F, 0xE000), true, 0x2201);
        a.z8k(zyklus(Z8kStatus::SpecialIo, 0, 0), true, 0x50);
        const Z8kBusCycle frei = zyklus(daten, 0, 0x1000), zu = zyklus(daten, 15, 0xEFFE);
        for (int saat = 1; saat <= 200; ++saat) {
            a.wuerfle(uint64_t(saat));
            a.z8k(zyklus(Z8kStatus::SegTrapAck, 0, 0), false, 0);
            for (int i = 0; i < 4; ++i) {
                a.z8k(frei, i & 1, 0x1234, &zu);
                a.z8k(zu, false, 0, &frei);
            }
            falsch[k] += a.platine().netz.pegel(segt) != Pegel::H;
            a.nachlauf();
        }
        std::printf("  %-26s %3d/200 Wuerfe mit Fehlalarm\n", arten[k], falsch[k]);
    }
    EXPECT_GT(falsch[0], 0);
    EXPECT_EQ(falsch[1], 0);
    EXPECT_EQ(falsch[2], 0);
}

/**
 * @test EmNetzZeitlauf/BehobenU880Datenhaltezeit
 * @brief Befund 6: RAMCTL haelt NOEDH/NOEDL, bis /NWEM weg ist.  Schreiben und Lesen des U880 im Fenster.
 */
TEST_P(EmNetzZeitlauf, BehobenU880Datenhaltezeit) {
    for (const char* art : {"lang", "kurz", "ecken", "zufall"}) {
        const bool wurf = std::string(art) == "ecken" || std::string(art) == "zufall";
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        pio8(a);
        a.loescheRandbefunde();
        a.platine().netz.loescheBefunde();
        for (int saat = 1; saat <= (wurf ? 200 : 1); ++saat) {
            if (wurf) a.wuerfle(uint64_t(saat));
            for (int i = 0; i < 2; ++i) a.u880(false, true, uint16_t(0x4000 + i), uint8_t(saat + 0x5B * i));
            for (int i = 0; i < 2; ++i)
                ASSERT_EQ(a.u880(false, false, uint16_t(0x4000 + i), 0).wert.daten & 0xFF, uint8_t(saat + 0x5B * i))
                    << art << " saat " << saat;
            a.nachlauf();
            ASSERT_EQ(verletzt(a), "") << art << " saat " << saat;
        }
    }
}

/**
 * @test EmNetzZeitlauf/U880ErreichtJedesMegabyte
 * @brief B0H Bit 3 und 4 sind ueber R303/R304 MA20 und MA21 des U880-Fensters (nur voll4m).  Jedes Megabyte ist eigener Speicher,
 *   der Zugriff folgt unmittelbar auf das OUT; danach findet der U8001 dieselben Zellen ueber den Mapper, egal was im Latch steht.
 *   Mit 1 MB haben die beiden Bits keine Wirkung.
 */
TEST_P(EmNetzZeitlauf, U880ErreichtJedesMegabyte) {
    using S = Z8kStatus;
    const S daten = static_cast<S>(8);
    for (const char* art : {"lang", "kurz", "ecken", "zufall"}) {
        const bool wurf = std::string(art) == "ecken" || std::string(art) == "zufall";
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        for (int saat = 1; saat <= (wurf ? 60 : 1); ++saat) {
            pio8(a);
            a.loescheRandbefunde();
            a.platine().netz.loescheBefunde();
            if (wurf) a.wuerfle(uint64_t(saat));
            const auto wert = [&](int mb, int k) { return uint8_t(saat * 0x35 + mb * 0x1D + k * 0x5B); };
            for (int mb = 0; mb < 4; ++mb) {
                aus(a, 0xB0, uint8_t(mb << 3));
                for (int k = 0; k < 2; ++k) a.u880(false, true, uint16_t(0x4100 + k), wert(mb, k));
            }
            for (int mb : {2, 1, 3, 0, 3}) {
                aus(a, 0xB0, uint8_t(mb << 3));
                for (int k = 0; k < 2; ++k)
                    ASSERT_EQ(a.u880(false, false, uint16_t(0x4100 + k), 0).wert.daten & 0xFF, wert(ram4m ? mb : 3, k))
                        << art << " saat " << saat << " MB " << mb;
            }
            a.nachlauf();
            ASSERT_EQ(verletzt(a), "") << art << " saat " << saat;
            pio16(a);
            a.z8k(zyklus(S::Io, 0, 0x0080), true, 0x00C0);
            a.z8k(zyklus(S::SpecialIo, 0, 0), true, 0);
            for (int mb = 0; mb < 4; ++mb) a.z8k(zyklus(daten, 0x41, mb << 12), true, uint16_t(0x0403 | mb << 3));
            a.z8k(zyklus(S::SpecialIo, 0, 0), true, 0x50);
            for (int mb = 0; mb < 4; ++mb) {
                const int w = ram4m ? mb : 3;
                ASSERT_EQ(a.z8k(zyklus(daten, 1, mb << 12 | 0x100), false, 0).wert.daten, uint16_t(wert(w, 0) << 8 | wert(w, 1)))
                    << art << " saat " << saat << " MB " << mb;
            }
            a.nachlauf();
            ASSERT_EQ(verletzt(a), "") << art << " saat " << saat;
        }
    }
}

/**
 * @test EmNetzZeitlauf/SegmentLatchNieZuFaelltAuf
 * @brief Gegenprobe zu Befund 1: sieht nur SEGSEL NAS dauernd L, schliesst sein Latch nie.  Die ungueltige SN ab T2
 *   muss dann als falsche Adresse am Mapper auffallen, sonst koennte der Test oben nichts sehen.
 */
TEST_P(EmNetzZeitlauf, SegmentLatchNieZuFaelltAuf) {
    for (const char* art : {"lang", "kurz"}) {
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        a.platine().teil<Gal22V10>("U501")->halte(13, Pegel::L);
        segmentVorbereitung(a);
        const uint16_t w = segmentwechsel(a);
        std::printf("  %s Latch nie zu: Segment 2 danach %04X (Soll 2222)\n", art, w);
        if (mhz != 4) {
            // Die schnelleren GALs haben die falsche Adresse schon vor /DS eingestellt: kein Adresswechsel im Schreibimpuls,
            // das Wort landet nur in der Mappertabelle statt in Segment 1.  Gelesen wird wieder mit richtigem Latch
            a.platine().teil<Gal22V10>("U501")->loese(13);
            EXPECT_NE(a.z8k(zyklus(static_cast<Z8kStatus>(8), 1, 0x1000), false, 0).wert.daten, 0xAAAA) << art;
            continue;
        }
        // Das Komplement der SN legt das Tabellenfenster an: der Mapper wird beschrieben (weitere Orte je nach Phase)
        const std::set<std::string> m = menge(a);
        for (const char* ort : {"U505 A0", "U505 A1", "U506 A12", "U506 A4"})
            EXPECT_EQ(m.count(std::string(ort) + " Adresswechsel beim Schreiben"), 1u) << art << " " << ort;
    }
}

/**
 * @test EmNetzZeitlauf/BefundIdeStecker
 * @brief ATA t4 = 30 ns nach /IOWR wird eingehalten (bis 2026-12-24 schaltete /NG1 eine GAL-Laufzeit nach /IOWR ab); es bleibt U603 Haltezeit (Ecken: /NIORD vor dem Pin LH desselben GAL gezogen, ohne Gleichlauf im Chip).
 */
TEST_P(EmNetzZeitlauf, BefundIdeStecker) {
    for (const char* art : {"kurz", "ecken,saat=1"}) {
        Pruefling a;
        a.stelleZeit(zeit(art));
        a.netzEin();
        a.loescheRandbefunde();
        a.platine().netz.loescheBefunde();
        auto* ide = a.platine().teil<IdeAttrappe>("X3");
        a.u880(true, true, 0x00D9, 0);                                  // loescht LH (wie das erste Taskfile-Register)
        a.nachlauf();
        const auto d8 = [&](bool schreiben, uint8_t wert) {
            ide->erwarte(0, 0, 0x1234);
            const Wert w = a.u880(true, schreiben, 0x00D8, wert).wert;
            a.m1();
            a.nachlauf();
            return w;
        };
        for (int i = 0; i < 4; ++i) d8(true, uint8_t(i & 1 ? 0x5A : 0xA5));
        EXPECT_EQ(d8(false, 0).daten, 0x34) << art;
        EXPECT_EQ(d8(false, 0).daten, 0x12) << art;
        std::set<std::string> soll;
        const bool ecken = std::string(art) != "kurz";
        for (int i = 0; ecken && i < 8; ++i) soll.insert("U603 B" + std::to_string(i) + " Haltezeit");
        EXPECT_EQ(menge(a), soll) << art;
    }
}

/**
 * @test EmNetzZeitlauf/GleichlaufImChip
 * @brief Trennt bei den Befunden 3 (ATA t4), 4 (U603 Haltezeit) und 5 (SAB1 schaltet die
 *   IDE-Daten vor dem Ende von /IOWR um: ATA t3) den Anteil des unabhaengigen Wuerfelns je Ausgang.  gleichlauf=2 ist eine ANNAHME (ein Tempo je Chip, +-1 ns je Weg), keine Datenblattangabe.
 *   Streng (ohne) muessen 3 und 4 sichtbar bleiben; 2 (Tabellenpuffer) und 5 sind behoben und duerfen nie erscheinen.
 */
TEST_P(EmNetzZeitlauf, GleichlaufImChip) {
    struct Zahl {
        int wuerfe = 0;
        double schlimmste = 1e9;
    };
    for (const char* art : {"zufall", "ecken"})
        for (const bool gl : {false, true}) {
            Zahl befund[4];
            Pruefling a;
            a.stelleZeit(zeit(std::string(art) + (gl ? ",gleichlauf=2" : "")));
            a.netzEin();
            pio8(a);
            pio16(a);
            auto* ide = a.platine().teil<IdeAttrappe>("X3");
            constexpr int N = 200;
            for (int saat = 1; saat <= N; ++saat) {
                a.pruefungen(false);
                a.wuerfle(uint64_t(saat));
                a.u880(true, true, 0x00D9, 0);
                a.nachlauf();
                a.pruefungen(true);
                a.platine().netz.loescheBefunde();
                a.loescheRandbefunde();
                a.z8k(zyklus(static_cast<Z8kStatus>(8), 0x40, 0x1000), true, uint16_t(saat & 1 ? 0x1203 : 0x2FFC));
                a.nachlauf();
                for (int i = 0; i < 4; ++i) {
                    ide->erwarte(0, 0, 0x1234);
                    a.u880(true, true, 0x00D8, uint8_t(i & 1 ? 0x5A : 0xA5));
                    a.m1();
                    a.nachlauf();
                }
                for (int i = 0; i < 2; ++i) {
                    ide->erwarte(0, 0, 0x1234);
                    a.u880(true, false, 0x00D8, 0);
                    a.m1();
                    a.nachlauf();
                }
                bool da[4] = {};
                for (const auto& o : a.platine().netz.verstoesse()) {
                    const Verstoss& e = o.erster;
                    const std::string art_ = text(e.art);
                    const int k = istTabellenbefund(e.teil + " " + e.pin + " " + art_) ? 0
                                  : e.teil == "X3" ? (art_ == "Daten nach Schreibende" ? 1 : 3) : e.teil == "U603" ? 2 : -1;
                    if (k < 0) continue;
                    da[k] = true;
                    befund[k].schlimmste = std::min(befund[k].schlimmste, (double(o.kleinstes) - double(e.soll)) / TICKS_JE_NS);
                }
                for (int k = 0; k < 4; ++k) befund[k].wuerfe += da[k];
            }
            static const char* const kName[4] = {"2 Tabellenpuffer", "3 ATA t4", "4 U603 Haltezeit", "5 ATA t3 (SAB1)"};
            for (int k = 0; k < 4; ++k)
                std::printf("  %-6s %-11s Befund %-16s %3d/%d Wuerfe, schlimmste %.1f ns\n", art, gl ? "gleichlauf2" : "streng",
                            kName[k], befund[k].wuerfe, N, befund[k].wuerfe ? befund[k].schlimmste : 0.0);
            EXPECT_EQ(befund[0].wuerfe, 0) << art;
            EXPECT_EQ(befund[1].wuerfe, 0) << art;            // behoben: die Treiber bleiben an, bis die Adresse wechselt
            EXPECT_EQ(befund[3].wuerfe, 0) << art;            // behoben: SAB1 haelt sich, bis /NG1 weg ist (gide.pld)
            if (!gl) {
                // 4: seit der laengeren /IORD (gide.pld) nur noch in den Ecken und unter 1 ns
                EXPECT_EQ(befund[2].wuerfe > 0, std::string(art) == "ecken") << art;
                EXPECT_GT(befund[2].schlimmste, -1.0) << art;
            }
        }
}

/**
 * @test EmNetzZeitlauf/ReserveTabelle
 * @brief Alle abgetasteten Randpruefungen in Lang: nichts negativ.  Die Zeilen
 *   "lang Reserve" liest mutos8k tools/em1024/reserven.py (Gegenprobe zur statischen Rechnung).
 */
TEST_P(EmNetzZeitlauf, ReserveTabelle) {
    Pruefling a;
    a.stelleZeit(zeit("lang"));
    a.netzEin();
    ablauf(a);
    a.u880(true, true, 0x00D9, 0);
    auto* ide = a.platine().teil<IdeAttrappe>("X3");
    for (int i = 0; i < 4; ++i) {
        ide->erwarte(0, 0, 0x1234);
        a.u880(true, false, 0x00D8, 0);
        a.m1();
    }
    a.u880(true, false, 0x00D5, 0);
    a.nachlauf();
    EXPECT_TRUE(a.randverstoesse().empty());
    for (const auto& [n, r] : a.reserven()) std::printf("  lang Reserve %-10s %8.1f ns\n", n.c_str(), double(r.wert) / TICKS_JE_NS);
}

// --- Fehlersonde -------------------------------------------------------------
namespace {
/// Meldet das Netzmodell etwas, wenn bei den Bausteinen @p refs die Werte @p namen um @p ns langsamer sind?
std::string sonde(const std::set<std::string>& refs, const std::set<std::string>& namen, unsigned ns) {
    const Zeittabelle& echt = em1024::zeiten(false, false, mhz, ram4m);
    std::deque<std::vector<Zeitwert>> werte;
    std::deque<Zeitgruppe> gruppen;
    std::vector<Teilzeit> teile(echt.teile, echt.teile + echt.anzahlTeile);
    for (Teilzeit& t : teile) {
        if (!refs.count(t.ref)) continue;
        werte.emplace_back(t.gruppe->werte, t.gruppe->werte + t.gruppe->anzahl);
        for (Zeitwert& w : werte.back())
            if (namen.count(w.name)) w.max += ns * TICKS_JE_NS;
        gruppen.push_back({t.gruppe->name, t.gruppe->lastPf, werte.back().data(), t.gruppe->anzahl});
        t.gruppe = &gruppen.back();
    }
    Zeittabelle falsch = echt;
    falsch.teile = teile.data();
    Zeitoption o = zeit("lang");
    o.tabelle = &falsch;
    Pruefling a;
    a.stelleZeit(o);
    ablauf(a, true);
    // dazu ein Zugriff ueber den Mapper (MAPEN): Datenseite 1 des Segments 0 steht seit ablauf() in der Tabelle
    const auto daten = static_cast<Z8kStatus>(8);
    a.z8k(zyklus(Z8kStatus::SpecialIo, 0, 0x0000), true, 0x0010);
    a.z8k(zyklus(daten, 0, 0x1004), true, 0x5AA5);
    a.z8k(zyklus(daten, 0, 0x1004), false, 0);
    a.z8k(zyklus(daten, 0, 0x1004), false, 0);
    a.nachlauf();
    const auto m = menge(a);
    return m.empty() ? "" : *m.begin() + " (" + std::to_string(m.size()) + ")";
}
}  // namespace

/**
 * @test EmNetzZeitlauf/Fehlersonde
 * @brief Je ein Baustein (-gruppe) wird langsamer gemacht: kleinste Zusatzzeit, ab der das Modell meldet; 1 ns
 *   darunter bleibt es still.  mutos8k tools/em1024/reserven.py --sonde stellt die statische Schwelle daneben.
 */
TEST_P(EmNetzZeitlauf, Fehlersonde) {
    struct Fall {
        const char* name;
        std::set<std::string> refs, werte;
    };
    const Fall faelle[] = {{"SRAM U302/U303 aa,ace", {"U302", "U303"}, {"aa", "ace"}},
                           {"SRAM U302/U303 oe", {"U302", "U303"}, {"oe"}},
                           {"GAL U301 pd", {"U301"}, {"pd"}},
                           {"GAL U501 pd", {"U501"}, {"pd"}},
                           {"Adress-Latch U407/U408 pd,le", {"U407", "U408"}, {"pd", "le"}},
                           {"Puffer U405/U406 pd", {"U405", "U406"}, {"pd"}},
                           {"Mapper-SRAM U505 aa,ace", {"U505"}, {"aa", "ace"}},
                           {"Mapper-SRAM U506 aa,ace", {"U506"}, {"aa", "ace"}}};
    ASSERT_EQ(sonde({}, {}, 0), "");
    for (const Fall& f : faelle) {
        unsigned still = 0, laut = 1024;
        ASSERT_NE(sonde(f.refs, f.werte, laut), "") << f.name;
        while (laut - still > 1) {
            const unsigned m = (laut + still) / 2;
            (sonde(f.refs, f.werte, m).empty() ? still : laut) = m;
        }
        const std::string was = sonde(f.refs, f.werte, laut);
        EXPECT_EQ(sonde(f.refs, f.werte, laut - 1), "") << f.name;
        std::printf("SONDE %s; +%u ns; %s\n", f.name, laut, was.c_str());
    }
}

/** @test EmNetzZeitoption/Zeitoption @brief Syntax von --em-schatten= und EM_NETZ_ZEIT. */
TEST(EmNetzZeitoption, Zeitoption) {
    Zeitoption o = zeit("zufall,saat=7,neu=100,ab=5,fenster=10/1000");
    EXPECT_TRUE(o.an);
    EXPECT_EQ(o.saat, 7u);
    EXPECT_EQ(o.neu, 100u);
    EXPECT_EQ(o.ab, 5u);
    EXPECT_EQ(o.fensterW, 10u);
    EXPECT_EQ(o.fensterP, 1000u);
    EXPECT_EQ(zeit(o.text()).text(), o.text());
    o = zeit("kurz,gleichlauf=2");
    EXPECT_EQ(o.gleichlauf, 2);
    EXPECT_EQ(zeit(o.text()).text(), o.text());
    o = zeit("zufall,saat=3,mhz=8");
    EXPECT_EQ(o.mhz, 8);
    EXPECT_EQ(zeit(o.text()).text(), o.text());
    std::string f;
    for (const char* s : {"lang,mhz=9", "mhz=8", "lang,mhz=", "lang,gleichlauf=x", "lang,sn=latch", "", "mittel", "lang,saat=", "lang,saat=x", "kurz,fenster=10", "kurz,fenster=20/10", "lang,foo=1"}) {
        f.clear();
        EXPECT_FALSE(Zeitoption::lies(s, o, f)) << s;
        EXPECT_FALSE(f.empty()) << s;
    }
}

/**
 * @test EmNetzZeitlauf/Geschwindigkeit
 * @brief Nur zur Kenntnis: Zyklen je Sekunde mit und ohne Zeiten.
 */
TEST_P(EmNetzZeitlauf, Geschwindigkeit) {
    for (const bool mit : {false, true}) {
        Pruefling a;
        if (mit) a.stelleZeit(zeit("lang"));
        a.netzEin();
        pio8(a);
        const auto messe = [&](const char* was, int n, auto f) {
            const auto t = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i) f(i);
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
            std::printf("  %s %s: %.0f Zyklen/s\n", mit ? "mit Zeiten " : "ohne Zeiten", was, n / s);
        };
        messe("U880 Speicher", 20000, [&](int i) { a.u880(false, i & 1, uint16_t(0x4000 + (i >> 1 & 0xFF)), uint8_t(i)); });
        pio16(a);
        const auto daten = static_cast<Z8kStatus>(8);
        messe("U8001 Speicher", 20000, [&](int i) { a.z8k(zyklus(daten, 0, 0x1000 + (i & 0x1FE)), !(i & 1), uint16_t(i * 77)); });
    }
}
