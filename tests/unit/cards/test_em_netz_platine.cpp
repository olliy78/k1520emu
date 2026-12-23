/**
 * @file test_em_netz_platine.cpp
 * @brief Unit-Tests: die erzeugte Platine (em1024_netz.gen.cpp) im Netzmodell.
 *
 * Soll: die Platine laesst sich in allen Bestueckungsvarianten aufbauen und kommt zur Ruhe; eine mit
 * mutos8k (tools/em1024/gleich.py) aufgezeichnete Reizfolge der Python-Platinensimulation liefert an
 * jedem Netz mit bestimmtem Pegel dasselbe.
 */
#include <gtest/gtest.h>

#include <fstream>

#include "core/cards/em_netz/bausteine.h"
#include "core/cards/em_netz/em1024_netz.gen.h"
#include "core/cards/em_netz/nachspiel.h"
#include "core/cards/em_netz/u855.h"

using namespace emnetz;

namespace {

TEST(EmNetzPlatine, AlleVariantenKommenOhneKonfliktZurRuhe) {
    for (const bool diagnose : {false, true}) {
        for (const bool gekreuzt : {false, true}) {
            Platine p;
            em1024::baue(p, {diagnose, gekreuzt});
            ASSERT_TRUE(p.netz.beruhige()) << p.netz.schwingtBei();
            EXPECT_EQ(p.netz.anzahlKonflikte(), 0);
            EXPECT_EQ(p.pegel("X1", "A29"), Pegel::H) << "+5 V";
            // JP109: X2 A17 ist gerade mit /MDI, gekreuzt mit /MDO verbunden (/MDI: KCTL Pin 14 seit dem Pintausch der Platine)
            const int a17 = p.netzVon("X2", "A17"), c17 = p.netzVon("X2", "C17");
            ASSERT_GE(a17, 0);
            ASSERT_GE(c17, 0);
            EXPECT_EQ(a17 == p.netzVon("U102", "14"), !gekreuzt);
            EXPECT_EQ(c17 == p.netzVon("U102", "14"), gekreuzt);
        }
    }
}

TEST(EmNetzPlatine, DerTaktteilerLaeuftNachDemEinschalten) {
    Platine p;
    em1024::baue(p, {});
    p.einschalten();
    const int osz = p.treiber("U402", "8");
    int flanken = 0;
    Pegel alt = Pegel::U;
    for (int i = 0; i < 32; ++i) {
        p.netz.treibe(osz, pegel(i % 2 != 0));
        ASSERT_TRUE(p.netz.beruhige());
        const Pegel clk = p.pegel("U401", "35");
        if (i > 8) {
            EXPECT_NE(clk, Pegel::U);
            flanken += clk != alt;
        }
        alt = clk;
    }
    EXPECT_GE(flanken, 4) << "16 MHz / 4";
}

TEST(EmNetzPlatine, BausteineSindNachBezeichnerErreichbar) {
    Platine p;
    em1024::baue(p, {});
    EXPECT_NE(p.teil<Sram>("U302"), nullptr);
    EXPECT_EQ(p.teil<Sram>("U302")->groesse(), 1u << 19);
    EXPECT_EQ(p.teil<Sram>("U505")->groesse(), 1u << 15);
    EXPECT_NE(p.teil<U855>("U201"), nullptr);
    EXPECT_NE(p.teil<IdeAttrappe>("X3"), nullptr);
    EXPECT_EQ(p.teil<Sram>("U101"), nullptr);
    EXPECT_EQ(p.netzVon("U999", "1"), -1);
}

TEST(EmNetzPlatine, GleichWieDiePythonSimulation) {
    std::ifstream f(EM_NETZ_REIZE);
    ASSERT_TRUE(f) << EM_NETZ_REIZE;
    const Nachspiel r = nachspielen(f);
    EXPECT_TRUE(r.gleich()) << r.bericht();
    EXPECT_GT(r.schritte, 1000u);
    EXPECT_GT(r.verglichen, 100000u);
}

}  // namespace
