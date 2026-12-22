/**
 * @file test_em_netz_kern.cpp
 * @brief Unit-Tests: Simulationskern des Netzmodells (doc/design/53_em1024_netzmodell.md §3.3).
 *
 * Soll: die vier Regeln des Entwurfs — Konflikt, unbestimmter Pegel, Pull, Schwingen — und die
 * Einheitsverzoegerung bzw. Laufzeiten je Ausgang.
 */
#include <gtest/gtest.h>

#include "core/cards/em_netz/kern.h"

using namespace emnetz;

namespace {

/** Nicht-Glied: Netze {Eingang, Ausgang}. */
class Inverter : public Baustein {
public:
    Inverter(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
        eingang(0);
        ausgang(1, "Y");
    }
    void auswerten() override { setze(1, nicht(lies(0))); }
};

/** NAND {Freigabe, Eingang, Ausgang}. */
class Nand : public Baustein {
public:
    Nand(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
        eingang(0);
        eingang(1);
        ausgang(2, "Y");
    }
    void auswerten() override {
        const Pegel a = lies(0), b = lies(1);
        setze(2, a == Pegel::L || b == Pegel::L ? Pegel::H : a == Pegel::H && b == Pegel::H ? Pegel::L : Pegel::U);
    }
};

/** D-Flipflop {Takt, D, Q}: uebernimmt den Pegel von vor der Flanke. */
class Dff : public Baustein {
public:
    Dff(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
        eingang(0);
        eingang(1);
        ausgang(2, "Q");
    }
    void auswerten() override {
        if (steigend(0)) q_ = vorher(1);
        setze(2, q_);
    }
private:
    Pegel q_ = Pegel::L;
};

TEST(EmNetzKern, OhneTreiberUndOhnePullUnbestimmt_KeinBusHalter) {
    Netzwerk n;
    const int a = n.neuesNetz("A");
    const int t = n.neuerTreiber(a, "t");
    ASSERT_TRUE(n.beruhige());
    EXPECT_EQ(n.pegel(a), Pegel::U);
    n.treibe(t, Pegel::H);
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::H);
    n.loslassen(t);
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::U) << "das Netz darf den alten Pegel nicht halten";
}

TEST(EmNetzKern, PullUnterliegtDemStarkenTreiber) {
    Netzwerk n;
    const int a = n.neuesNetz("A");
    n.setzePull(a, Pegel::H);
    const int t = n.neuerTreiber(a, "t");
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::H);
    n.treibe(t, Pegel::L);
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::L);
    EXPECT_EQ(n.anzahlKonflikte(), 0);
    n.loslassen(t);
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::H);
}

TEST(EmNetzKern, ZweiStarkeTreiberSindEinKonfliktMitNamen) {
    Netzwerk n;
    const int a = n.neuesNetz("BD0");
    const int x = n.neuerTreiber(a, "U303.DQ0");
    const int y = n.neuerTreiber(a, "U406.B0");
    n.treibe(x, Pegel::L);
    n.treibe(y, Pegel::L);
    n.beruhige();
    EXPECT_EQ(n.anzahlKonflikte(), 0) << "gleicher Pegel ist kein Konflikt";
    EXPECT_EQ(n.pegel(a), Pegel::L);
    n.treibe(y, Pegel::H);
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::U);
    ASSERT_EQ(n.anzahlKonflikte(), 1);
    ASSERT_EQ(n.konflikte().size(), 1u);
    EXPECT_EQ(n.konflikte()[0], "BD0: U303.DQ0=0 U406.B0=1");
    n.loslassen(x);
    n.beruhige();
    EXPECT_EQ(n.anzahlKonflikte(), 0);
    EXPECT_EQ(n.pegel(a), Pegel::H);
}

TEST(EmNetzKern, DrahtMachtZweiNetzeZuEinem) {
    Netzwerk n;
    const int a = n.neuesNetz("A"), b = n.neuesNetz("B");
    n.verbinde(a, b);
    n.treibe(n.neuerTreiber(b, "t"), Pegel::H);
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::H);
    EXPECT_EQ(n.netzName(b), "A");
    EXPECT_EQ(n.finde("B"), b);
}

TEST(EmNetzKern, SchwingenWirdGemeldet) {
    Netzwerk n;
    const int en = n.neuesNetz("EN"), a = n.neuesNetz("RING");
    n.neu<Nand>("N1", std::vector<int>{en, a, a});
    const int t = n.neuerTreiber(en, "frei");
    n.treibe(t, Pegel::L);
    ASSERT_TRUE(n.beruhige(50));               // gesperrt: stabil H
    n.treibe(t, Pegel::H);
    EXPECT_FALSE(n.beruhige(50));
    EXPECT_NE(n.schwingtBei().find("RING"), std::string::npos);
}

TEST(EmNetzKern, EinheitsverzoegerungUndFlankeMitDenDatenVonVorher) {
    Netzwerk n;
    const int clk = n.neuesNetz("CLK"), q = n.neuesNetz("Q"), nq = n.neuesNetz("NQ");
    n.neu<Inverter>("I1", std::vector<int>{q, nq});
    n.neu<Dff>("F1", std::vector<int>{clk, nq, q});   // Teiler durch zwei
    const int t = n.neuerTreiber(clk, "osz");
    n.treibe(t, Pegel::L);
    n.beruhige();
    EXPECT_EQ(n.pegel(q), Pegel::L);
    for (int i = 0; i < 6; ++i) {
        n.treibe(t, Pegel::H);
        n.beruhige();
        EXPECT_EQ(n.pegel(q), pegel(i % 2 == 0)) << "Takt " << i;
        n.treibe(t, Pegel::L);
        n.beruhige();
    }
}

/** Jeder Ausgang braucht 7 Zeiteinheiten (Haken fuer die Laufzeiten aus Stufe N6). */
struct Sieben : Laufzeiten {
    uint32_t verzoegerung(const Baustein&, int, Pegel) override { return 7; }
};

TEST(EmNetzKern, LaufzeitenJeAusgang) {
    Netzwerk n;
    const int a = n.neuesNetz("A"), b = n.neuesNetz("B"), c = n.neuesNetz("C");
    n.neu<Inverter>("I1", std::vector<int>{a, b});
    n.neu<Inverter>("I2", std::vector<int>{b, c});
    const int t = n.neuerTreiber(a, "t");
    Sieben lz;
    n.setzeLaufzeiten(&lz);
    n.treibe(t, Pegel::L);
    n.beruhige();
    const uint64_t vorher = n.zeit();
    n.treibe(t, Pegel::H);
    n.beruhige();
    EXPECT_EQ(n.pegel(c), Pegel::H);
    EXPECT_EQ(n.zeit() - vorher, 1u + 7u + 7u);   // Aussentreiber 1, zwei Glieder je 7
}

}  // namespace
