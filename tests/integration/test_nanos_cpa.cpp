/**
 * @file test_nanos_cpa.cpp
 * @brief NANOS-RAF mit den CP/A-Treibern (Entwurf 55 K2): `OSNAN1.COM`/`OSNAN4.COM` aus
 *        tests/fixtures/karten, vom Prompt eines laufenden CP/A gestartet.
 *
 * Meldungen woertlich aus biosrnai.mac.  Nachweis: Groesse im Banner, `PIP` nach M: und zurueck
 * (Rueckkopie bytegleich, mit DiskVolume von der Diskette gelesen), Inhalt ueberlebt RESET,
 * ohne Karte `??`.
 */
#include "core/logger.h"
#include "tests/support/ramfloppy_cpa.h"

using namespace k1520test::rfcpa;
using k1520test::runUntilVramContains;
using k1520test::typeKey;
using k1520test::typeString;
using k1520test::vramLines;

namespace {
const char* kGeladen = "M: ist noch wie bei letzter Benutzung geladen!";
const char* kUndef   = "M: ist undefiniert, es folgt Formatierung ...";
}  // namespace

class NanosCpa : public ::testing::Test {
protected:
    void SetUp() override {
        k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    }
};

TEST_F(NanosCpa, EineKarteDateiHinUndZurueckUndReset) {
    Aufbau x("k1520_nanos_cpa1.img", "OSNAN1.COM", "nanos1");
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN1", "NANOS-RAF"));
    EXPECT_TRUE(steht(m, "- NANOS-RAF M:")) << vramLines(m);
    EXPECT_TRUE(steht(m, "256 kByte (    8 Spuren zu 256 Sektoren)")) << vramLines(m);
    EXPECT_TRUE(steht(m, kUndef)) << vramLines(m);
    ASSERT_NO_FATAL_FAILURE(x.rundreise());

    ASSERT_NO_FATAL_FAILURE(x.neustart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN1", "NANOS-RAF"));
    EXPECT_TRUE(steht(m, kGeladen)) << vramLines(m);
    EXPECT_FALSE(steht(m, kUndef)) << vramLines(m);
    ASSERT_TRUE(kommando(m, "DIR M:")) << vramLines(m);
    EXPECT_TRUE(steht(m, "M: TEST     BIN")) << vramLines(m);
}

TEST_F(NanosCpa, VierKarten) {
    Aufbau x("k1520_nanos_cpa4.img", "OSNAN4.COM", "nanos4");
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN4", "NANOS-RAF"));
    EXPECT_TRUE(steht(m, "- NANOS-RAF M:")) << vramLines(m);
    EXPECT_TRUE(steht(m, "1024 kByte (   32 Spuren zu 256 Sektoren)")) << vramLines(m);
    ASSERT_NO_FATAL_FAILURE(x.rundreise());
}

TEST_F(NanosCpa, OhneKarte) {
    Aufbau x("k1520_nanos_cpa0.img", "OSNAN1.COM", nullptr);
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN1", "NANOS-RAF"));
    EXPECT_TRUE(steht(m, "- NANOS-RAF ??")) << vramLines(m);
    EXPECT_FALSE(steht(m, "ist undefiniert")) << vramLines(m);
    typeString(m, "DIR M:");
    typeKey(m, k1520test::QK_RETURN);
    EXPECT_TRUE(runUntilVramContains(m, "Bdos Err On M: Select", kBefehl)) << vramLines(m);
}
