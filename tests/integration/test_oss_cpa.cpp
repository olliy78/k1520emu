/**
 * @file test_oss_cpa.cpp
 * @brief OSS 062-8471 als RAM-Floppy mit dem CP/A-Treiber (Entwurf 55 K3): `OSOSS.COM` aus
 *        tests/fixtures/karten, vom Prompt eines laufenden CP/A gestartet; Save-State in der
 *        Maschine.
 *
 * Der Treiber fuellt das Verzeichnis bei JEDEM Kaltstart mit E5H (biosrosc.mac): nach einem
 * Neustart ist M: leer.  Ohne Karte schreibt er `??` und laesst M: undefiniert.
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "core/cards/oss/oss.h"
#include "core/logger.h"
#include "tests/support/ramfloppy_cpa.h"

using namespace k1520test::rfcpa;
using k1520test::runUntilVramContains;
using k1520test::vramLines;

class OssCpa : public ::testing::Test {
protected:
    void SetUp() override {
        k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    }
};

TEST_F(OssCpa, DateiHinUndZurueckUndLeerNachNeustart) {
    Aufbau x("k1520_oss_cpa.img", "OSOSS.COM", "oss");
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSOSS", "OSS als RAM-Floppy"));
    EXPECT_TRUE(steht(m, "- OSS als RAM-Floppy M:")) << vramLines(m);
    ASSERT_NO_FATAL_FAILURE(x.rundreise());

    ASSERT_NO_FATAL_FAILURE(x.neustart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSOSS", "OSS als RAM-Floppy"));
    EXPECT_TRUE(steht(m, "- OSS als RAM-Floppy M:")) << vramLines(m);
    k1520test::wipeVram(m);
    ASSERT_TRUE(kommando(m, "DIR M:")) << vramLines(m);
    EXPECT_FALSE(steht(m, "TEST     BIN")) << vramLines(m);
    EXPECT_TRUE(steht(m, "NO FILE") || steht(m, "No File")) << vramLines(m);
}

TEST_F(OssCpa, OhneKarte) {
    Aufbau x("k1520_oss_cpa0.img", "OSOSS.COM", nullptr);
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSOSS", "OSS als RAM-Floppy"));
    EXPECT_TRUE(steht(m, "- OSS als RAM-Floppy ??")) << vramLines(m);
    tippe(m, "DIR M:");
    EXPECT_TRUE(runUntilVramContains(m, "Bdos Err On M: Select", kBefehl)) << vramLines(m);
}

TEST(OssMaschine, SaveStateMitUndOhneKarte) {
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    const std::string pfad = k1520test::tempPath("k1520_oss_state.bin");
    A5120Machine a;
    ASSERT_TRUE(a.installRamFloppy("oss")) << a.ramFloppyFehler();
    a.powerOn();
    a.ramFloppy()->poke(1234, 0x42);
    ASSERT_TRUE(a.saveState(pfad)) << a.stateError();

    A5120Machine b;
    ASSERT_TRUE(b.installRamFloppy("oss"));
    b.powerOn();
    EXPECT_EQ(b.ramFloppy()->peek(1234), OssKarte::kFuellung);
    ASSERT_TRUE(b.loadState(pfad)) << b.stateError();
    EXPECT_EQ(b.ramFloppy()->peek(1234), 0x42);

    A5120Machine ohne;
    ohne.powerOn();
    EXPECT_FALSE(ohne.loadState(pfad));
    EXPECT_NE(ohne.stateError().find("oss"), std::string::npos) << ohne.stateError();

    A5120Machine nanos;
    ASSERT_TRUE(nanos.installRamFloppy("nanos1"));
    nanos.powerOn();
    EXPECT_FALSE(nanos.loadState(pfad));
    std::remove(pfad.c_str());
}
