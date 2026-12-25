/**
 * @file test_em_netz_em256.cpp
 * @brief Netzmodell der Bestueckung em256 (mutos8k em1024mmu/doc/em256.md) mit Buszeiten: SEGSEL treibt SG0..3 nur in
 *   Speicherzyklen (MEMC) und speichert sie selbst, die Draehte in U502/U504 verbinden sie mit MA16..19, die der U880 treibt.
 *
 * Soll ist eine eigene Rechnung der physischen Zelle (nicht das Netzmodell ohne Zeiten): Segment = zwei Bit, je nach
 * Segmentweiche A33 aus SN (Modus 2), Befehl/N-S (Modus 1) oder A33 Bit 5, 6 (Modus 0).
 */
#include <gtest/gtest.h>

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

constexpr int kWuerfe = 200;

Optionen em256(bool ram512) {
    Optionen o;
    o.em256 = true;
    o.ram512 = ram512;
    return o;
}

Zeitoption zeit(const std::string& s) {
    Zeitoption o;
    std::string f;
    EXPECT_TRUE(Zeitoption::lies(s, o, f)) << f;
    return o;
}

void aus(Adapter& a, int tor, int wert, int hoch = 0) { a.u880(true, true, uint16_t(hoch << 8 | tor), uint8_t(wert)); a.nachlauf(); }

std::string verletzt(Adapter& a) {
    std::string s;
    for (const auto& [n, v] : a.randverstoesse()) s += "Rand " + n + " " + std::to_string(v.schlimmste) + " " + v.erster + "\n";
    for (const auto& o : a.platine().netz.verstoesse())
        s += o.erster.teil + " " + o.erster.pin + " " + text(o.erster.art) + " " + std::to_string(o.anzahl) + "x\n";
    return s;
}

/// Die Platine und was nach der eigenen Rechnung in ihrem Speicher steht
struct Karte {
    Adapter a;
    std::map<uint32_t, uint8_t> soll;          ///< physische Zelle (2 Bit Segment, 16 Bit Adresse)
    int a33 = 0;                               ///< Segmentweiche (Bit 5..7)
    std::string fehler;
    uint64_t gelesen = 0;

    explicit Karte(bool ram512, const Zeitoption* z = nullptr) : a(em256(ram512)) {
        if (z) {
            a.stelleZeit(*z);
            a.netzEin();
        }
        aus(a, 0xAA, 0xCF); aus(a, 0xAA, 0xFF); aus(a, 0xAB, 0xCF); aus(a, 0xAB, 0x80);   // PIO
        aus(a, 0xA9, 0x30);                    // RESET16 | /TRQ8, /RAMEN = 0
        aus(a, 0xAF, 0x0C, 0x50);              // Fenster Seite 5 = Adressen 1000H..1FFFH
    }

    void fehlt(const std::string& was, int ist, int soll_) {
        char z[96];
        std::snprintf(z, sizeof z, " ist %04X soll %04X\n", ist, soll_);
        if (fehler.size() < 600) fehler += was + z;
    }

    // --- U880: Fenster 5000H..5FFFH = Segment seg, Adresse 1000H..1FFFH --------
    void seg880(int seg, bool reset16) { aus(a, 0xA9, (reset16 ? 0x30 : 0x08) | seg); }
    void schreib880(int seg, int adr, int wert, bool reset16) {
        seg880(seg, reset16);
        a.u880(false, true, uint16_t(0x5000 | (adr & 0xFFF)), uint8_t(wert));
        soll[uint32_t(seg) << 16 | adr] = uint8_t(wert);
    }
    void lies880(int seg, int adr, bool reset16) {
        seg880(seg, reset16);
        const Wert w = a.u880(false, false, uint16_t(0x5000 | (adr & 0xFFF)), 0).wert;
        const int s = soll.at(uint32_t(seg) << 16 | adr);
        ++gelesen;
        if ((w.bekannt & 0xFF) != 0xFF || (w.daten & 0xFF) != s)
            fehlt("U880 lies " + std::to_string(seg) + ":" + std::to_string(adr), w.daten | (~w.bekannt & 0xFF) << 8, s);
    }

    // --- Wechsel der Prozessoren ------------------------------------------------
    void auf16(bool erstes) {
        if (erstes) aus(a, 0xA9, 0x28);        // /TRQ8 | /STOP, RESET16 weg
        else {
            aus(a, 0xA9, 0x28);
            a.cpuPins(false, false, false);    // der U8001 nimmt den Bus zurueck
        }
        a.takte(8);
        a.nachlauf();
        if (a.pegel("U207", "5") != Pegel::L) fehler += "M8 nicht L nach dem Wechsel zum U8001\n";
    }
    void auf8() {
        aus(a, 0xA9, 0x08);                    // /TRQ8 = 0
        a.cpuPins(true, false, false);         // MO
        a.takte(4);
        a.cpuPins(true, true, false);          // BUSACK: alle Ausgaenge der CPU los
        a.m1();                                // der M1 des U880 setzt M8 (U207)
        a.takte(4);
        a.nachlauf();
        if (a.pegel("U207", "5") != Pegel::H) fehler += "M8 nicht H nach dem Wechsel zum U880\n";
    }

    // --- U8001 -------------------------------------------------------------------
    static Z8kBusCycle zyklus(int st, int seg, int adr, bool normal, bool wort) {
        Z8kBusCycle c{};
        c.st = static_cast<Z8kStatus>(st);
        c.seg = uint8_t(seg);
        c.addr = uint16_t(adr);
        c.system = !normal;
        c.word = wort;
        return c;
    }
    int physisch(const Z8kBusCycle& c) const {
        if (!(a33 & 0x80)) return a33 >> 5 & 3;
        const int st = static_cast<int>(c.st);
        if (!(a33 & 0x40)) return (st == 12 || st == 13 ? 1 : 0) | (c.system ? 0 : 2);
        return c.seg & 3;
    }
    void weiche(int wert) {
        a.z8k(zyklus(2, 0, 0x80, false, true), true, uint16_t(wert));
        a.nachlauf();
        a33 = wert;
    }
    void schreibe(const Z8kBusCycle& c, int wert, const Z8kBusCycle* danach = nullptr) {
        a.z8k(c, true, uint16_t(wert), danach);
        const uint32_t z = uint32_t(physisch(c)) << 16 | c.addr;
        if (c.word) soll[z] = uint8_t(wert >> 8), soll[z + 1] = uint8_t(wert);
        else soll[z] = uint8_t(c.addr & 1 ? wert : wert >> 8);
    }
    void lies(const Z8kBusCycle& c, const Z8kBusCycle* danach = nullptr) {
        const Wert w = a.z8k(c, false, 0, danach).wert;
        const uint32_t z = uint32_t(physisch(c)) << 16 | c.addr;
        int s, maske = 0xFFFF;
        if (c.word) s = soll.at(z) << 8 | soll.at(z + 1);
        else maske = c.addr & 1 ? 0x00FF : 0xFF00, s = soll.at(z) * 0x0101 & maske;
        ++gelesen;
        if ((w.bekannt & maske) != maske || (w.daten & maske) != s)
            fehlt("U8001 st" + std::to_string(int(c.st)) + " " + std::to_string(c.seg) + ":" + std::to_string(c.addr) + " A33 " +
                      std::to_string(a33),
                  (w.daten & maske) | (~w.bekannt & maske), s);
    }
    void ea(int adr) {
        a.z8k(zyklus(2, 0, adr, false, true), false, 0);
        a.nachlauf();
    }
    void sea() {
        a.z8k(zyklus(3, 0, 0, false, true), false, 0);
        a.nachlauf();
    }
    void quittung() {
        a.z8k(zyklus(6, 0, 0, false, true), false, 0);
        a.nachlauf();
    }
};

constexpr int DATEN = 8, STAPEL = 9, HOLEN = 12, ERSTES = 13;

/// Ein Durchgang: Modus 2 (vier Segmente, Segment 4..127 spiegelt), Modus 1 und 0, Stapel und Befehlsholen, E/A, SEA und
/// Quittung dazwischen, Wechsel zum U880 (der mit seinen Segmentbits MA16/17 belegt) und zurueck.  @p n aendert Daten
/// und Adressen.  Der U8001 hat die Karte beim Aufruf und danach.
void durchgang(Karte& k, int n) {
    const int basis = 0x1000 + (n & 7) * 0x40;
    const auto z = Karte::zyklus;
    k.weiche(0xC0);
    for (int seg = 0; seg < 4; ++seg) {
        const Z8kBusCycle w = z(DATEN, seg | (n & 4) | (n & 8 ? 0x40 : 0), basis + 2 * seg, n & 1, true);
        const Z8kBusCycle danach = z(DATEN, (seg + 1) & 3, basis + 2 * seg + 8, n & 1, true);
        k.schreibe(w, 0x1111 * (seg + 1) + n, &danach);                          // Segmentwechsel ohne Pause
        k.schreibe(danach, 0xA500 + seg * 16 + n);
        k.lies(w, &danach);
        k.lies(danach);
    }
    // Bytes, Stapel und Befehlsholen; dazwischen E/A, damit SEGSEL den Ausgang ab- und wieder anschaltet
    for (int seg = 3; seg >= 0; --seg) {
        k.ea(0x80);
        k.schreibe(z(STAPEL, seg, basis + 0x10 + seg, false, false), 0x3C3C ^ (seg * 0x0101) ^ (n * 0x0101));
        k.sea();
        k.lies(z(STAPEL, seg, basis + 0x10 + seg, false, false));
        k.quittung();
        k.lies(z(ERSTES, seg, basis + 2 * seg, false, true));
        k.lies(z(HOLEN, 8 + seg, basis + 2 * seg, false, true));
    }
    // Modus 1: Befehle und Daten, System und Normal getrennt (SN ohne Wirkung)
    k.weiche(0x80);
    for (int i = 0; i < 4; ++i) {
        const bool normal = i & 2;
        const int st = i & 1 ? ERSTES : DATEN;
        const Z8kBusCycle w = z(DATEN, 3 - i, basis + 0x20, normal, true);       // Daten: Segment 0 bzw. 2
        k.schreibe(w, 0x0F00 + i + n);
        if (st == DATEN) k.lies(w);
        else {
            k.weiche(0xC0);                                                      // Befehlszelle ueber Modus 2 fuellen
            k.schreibe(z(DATEN, 1 | (normal ? 2 : 0), basis + 0x20, false, true), 0x0E00 + i + n);
            k.weiche(0x80);
            k.lies(z(ERSTES, 2, basis + 0x20, normal, true));
        }
    }
    // Modus 0: Segment aus A33 Bit 5, 6
    for (int seg = 3; seg >= 0; --seg) {
        k.weiche(seg << 5);
        const Z8kBusCycle w = z(DATEN, 2, basis + 0x30 + 2 * seg, false, true);
        k.schreibe(w, 0x6000 + seg + n);
        k.lies(z(STAPEL, 1, basis + 0x30 + 2 * seg, true, true));
    }
    k.weiche(0xC0);
    // Uebergabe an den U880: er sieht dieselben Zellen und hinterlaesst auf MA16/17 sein Segment
    k.auf8();
    for (int seg = 0; seg < 4; ++seg) k.lies880(seg, basis + 2 * seg, false), k.lies880(seg, basis + 2 * seg + 1, false);
    const int fremd = n & 3 ? 3 : 2;
    k.schreib880(fremd, basis + 0x38, 0x5A ^ n, false);
    k.schreib880(fremd, basis + 0x39, 0xA5 ^ n, false);
    k.lies880(fremd, basis + 0x38, false);
    k.lies880(fremd, basis + 0x39, false);
    k.auf16(false);
    // erste Zyklen nach der Uebergabe: Segment 0, der fremde Pegel darf nicht gespeichert werden
    k.a33 = 0xC0;                                                                // A33 bleibt ueber den Wechsel
    k.lies(z(DATEN, 0, basis, false, true));
    k.lies(z(DATEN, fremd, basis + 0x38, false, true));
    k.ea(0x80);
    k.lies(z(DATEN, 0, basis, false, true));
}

const char* const kArten[] = {"lang", "kurz", "ecken", "zufall"};

}  // namespace

/**
 * @test EmNetzEm256.Teile
 * @brief Die Bestueckung: kein Mapper, keine GIDE, Draehte in U502/U504, SG0..3 = MA16..19, MEMC = SEL16; 128K und 512K.
 */
TEST(EmNetzEm256, Teile) {
    for (const bool gross : {false, true}) {
        Adapter a(em256(gross));
        Platine& p = a.platine();
        for (const char* ref : {"U502", "U503", "U504", "U505", "U506", "U507", "U508", "U509", "U510", "U511", "U601", "U602",
                                "U603", "U604", "X3"})
            EXPECT_EQ(p.teile.count(ref), 0u) << ref;
        EXPECT_EQ(p.netz.netz(p.netz.finde("MEMC")), p.netz.netz(p.netz.finde("SEL16")));
        for (int k = 0; k < 8; ++k) {
            const std::string m = "MA" + std::to_string(12 + k), q = (k < 4 ? "LA" + std::to_string(12 + k) : "SG" + std::to_string(k - 4));
            EXPECT_EQ(p.netz.netz(p.netz.finde(m)), p.netz.netz(p.netz.finde(q))) << m << " " << q;
        }
        auto* ram = p.teil<Sram>("U302");
        ASSERT_NE(ram, nullptr);
        EXPECT_EQ(ram->groesse(), gross ? 1u << 19 : 1u << 17);
    }
}

/**
 * @test EmNetzEm256.OhneZeiten
 * @brief Alle Zyklusfolgen liefern die Zellen der eigenen Rechnung, ohne Konflikt.
 */
TEST(EmNetzEm256, OhneZeiten) {
    for (const bool gross : {false, true}) {
        Karte k(gross);
        for (int s = 0; s < 4; ++s) k.schreib880(s, 0x1FF0, 0x77 + s, true), k.lies880(s, 0x1FF0, true);
        k.auf16(true);
        const int vorher = k.a.platine().netz.anzahlKonflikte();
        for (int n = 0; n < 16; ++n) durchgang(k, n);
        EXPECT_EQ(k.fehler, "") << gross;
        EXPECT_EQ(k.a.platine().netz.anzahlKonflikte(), vorher) << (k.a.platine().netz.konflikte().empty() ? "" : k.a.platine().netz.konflikte().back());
        EXPECT_GT(k.gelesen, 500u);
    }
}

/**
 * @test Takt/EmNetzEm256Takt.MitZeiten (4, 7,37 und 8 MHz)
 * @brief Dieselben Folgen mit Laufzeiten in allen Betriebsarten (ecken, zufall: je 200 Wuerfe), 128K und 512K: richtige
 *   Daten, keine verletzte Zeit.  Die Ueberlappungen werden gedruckt.
 */
class EmNetzEm256Takt : public ::testing::TestWithParam<int> {};
INSTANTIATE_TEST_SUITE_P(Takt, EmNetzEm256Takt, ::testing::Values(4, 7, 8),
                         [](const auto& i) { return std::to_string(i.param) + "MHz"; });

TEST_P(EmNetzEm256Takt, MitZeiten) {
    const std::string takt = ",mhz=" + std::to_string(GetParam());
    for (const bool gross : {false, true}) {
        // 512K bei 8 MHz ist nicht freigegeben: in der Rechnung fehlen 0,5 ns (Z-SG-HOLD, mutos8k em1024mmu/doc/takt8.md)
        if (gross && GetParam() == 8) continue;
        for (const char* art : kArten) {
            const bool wurf = std::string(art) == "ecken" || std::string(art) == "zufall";
            const Zeitoption o = zeit(art + takt);
            Karte k(gross, &o);
            k.auf16(true);
            k.a.loescheRandbefunde();
            k.a.platine().netz.loescheBefunde();
            for (int saat = 1; saat <= (wurf ? kWuerfe : 1); ++saat) {
                if (wurf) k.a.wuerfle(uint64_t(saat));
                durchgang(k, saat);
                k.a.nachlauf();
                ASSERT_EQ(k.fehler, "") << art << " saat " << saat << "\n" << verletzt(k.a);
                ASSERT_EQ(verletzt(k.a), "") << art << " saat " << saat;
            }
            for (const auto& u : k.a.platine().netz.ueberlappungen())
                std::printf("  %s %-6s Ueberlappung %-6s %6llux laengste %5.1f ns bei%s\n", gross ? "512K" : "128K", art, u.netz.c_str(),
                            static_cast<unsigned long long>(u.anzahl), double(u.dauer) / TICKS_JE_NS, u.treiber.c_str());
            for (const auto& [n, r] : k.a.reserven())
                std::printf("  %s %-6s Reserve %-10s %8.1f ns\n", gross ? "512K" : "128K", art, n.c_str(), double(r.wert) / TICKS_JE_NS);
        }
    }
}

/**
 * @test EmNetzEm256.OhneSpeicherungFaelltAuf
 * @brief Gegenprobe: schliesst das Latch in SEGSEL nie (/AS an U501 fest L), bestimmt die ab T2 ungueltige SN die Adresse.
 */
TEST(EmNetzEm256, OhneSpeicherungFaelltAuf) {
    for (const char* art : {"lang", "kurz"}) {
        const Zeitoption o = zeit(art);
        Karte k(false, &o);
        k.a.platine().teil<Gal22V10>("U501")->halte(13, Pegel::L);
        k.auf16(true);
        k.a.loescheRandbefunde();
        k.a.platine().netz.loescheBefunde();
        durchgang(k, 1);
        k.a.nachlauf();
        const std::string v = verletzt(k.a);
        std::printf("  %s Latch nie zu:\n%s%s", art, k.fehler.c_str(), v.c_str());
        EXPECT_NE(v, "") << art;
    }
}

/**
 * @test EmNetzEm256.SpaeteFreigabeFaelltAuf
 * @brief Gegenprobe zum Freigabeweg ST -> MEMC -> OE von SEGSEL -> Pin: ist die Freigabe (ea) 100 ns langsamer, steht SG
 *   nicht vor dem Schliessen des Latches, und es wird der Pegel gespeichert, der vorher am Pin war.
 */
TEST(EmNetzEm256, SpaeteFreigabeFaelltAuf) {
    const Zeittabelle& echt = em1024::zeiten(true, false);
    std::deque<std::vector<Zeitwert>> werte;
    std::deque<Zeitgruppe> gruppen;
    std::vector<Teilzeit> teile(echt.teile, echt.teile + echt.anzahlTeile);
    for (Teilzeit& t : teile) {
        if (std::string(t.ref) != "U501") continue;
        werte.emplace_back(t.gruppe->werte, t.gruppe->werte + t.gruppe->anzahl);
        for (Zeitwert& w : werte.back())
            if (std::string(w.name) == "ea") w.min += 100 * TICKS_JE_NS, w.max += 100 * TICKS_JE_NS;
        gruppen.push_back({t.gruppe->name, t.gruppe->lastPf, werte.back().data(), t.gruppe->anzahl});
        t.gruppe = &gruppen.back();
    }
    Zeittabelle falsch = echt;
    falsch.teile = teile.data();
    Zeitoption o = zeit("lang");
    o.tabelle = &falsch;
    Karte k(false, &o);
    k.auf16(true);
    durchgang(k, 1);
    std::printf("%s", k.fehler.c_str());
    EXPECT_NE(k.fehler, "");
}

/** @test EmNetzEm256.Zeitoption @brief "bestueckung=em256[,ram=512]" in --em-schatten= und EM_NETZ_ZEIT. */
TEST(EmNetzEm256, Zeitoption) {
    Zeitoption o = zeit("bestueckung=em256");
    EXPECT_TRUE(o.em256);
    EXPECT_FALSE(o.an);
    EXPECT_EQ(o.text(), "bestueckung=em256");
    o = zeit("bestueckung=em256,ram=512,zufall,saat=3");
    EXPECT_TRUE(o.em256 && o.ram512 && o.an);
    EXPECT_EQ(zeit(o.text()).text(), o.text());
    o = zeit("kurz");
    EXPECT_TRUE(o.an);
    EXPECT_FALSE(o.em256);
    std::string f;
    for (const char* s : {"bestueckung=", "bestueckung=em1024", "lang,bestueckung=x", "ram=512", "ram=512,lang",
                          "bestueckung=voll,ram=128", "bestueckung=em256,ram=64", "bestueckung=em256,saat=1", ""}) {
        f.clear();
        EXPECT_FALSE(Zeitoption::lies(s, o, f)) << s;
        EXPECT_FALSE(f.empty()) << s;
    }
}
