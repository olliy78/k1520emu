/**
 * @file test_mkd_cpa.cpp
 * @brief MKD256 als RAM-Floppy mit dem CP/A-Treiber (Entwurf 55 K4): `OSMKD.COM` aus
 *        tests/fixtures/karten; dazu Konflikte, Zwischenstand und die Debugger-Sicht in der
 *        Maschine.
 *
 * Meldung aus biosrmkc.mac: `- RAM-Floppy M: mit 512 kByte` (bzw. 256, `??` ohne Karte).
 * Nachweis: eine 120-KB-Datei nach M:, dort kopiert, bis die hinteren Seiten (bei 512 KB der
 * zweite Block) belegt sind; die letzte Kopie kommt bytegleich zurueck.  PIP liest dabei mit
 * dem Floppy-DMA bei ausgeschalteter Karte.
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "core/cards/gun_net/gun_net.h"
#include "core/cards/raf/raf.h"
#include "core/logger.h"
#include "tests/support/ramfloppy_cpa.h"

using namespace k1520test::rfcpa;
using k1520test::runUntilVramContains;
using k1520test::vramLines;

namespace {

const char* kTreiber = "RAM-Floppy";

/// Bildspeicher F800H-FFFFH enthaelt nur Text (das Testmuster traegt alle Bytewerte).
::testing::AssertionResult bildHeil(A5120Machine& m) {
    for (int a = 0xF800; a < 0xF800 + 24 * 80; ++a) {
        const uint8_t c = m.memReadDebug(uint16_t(a)) & 0x7F;
        if (c != 0 && (c < 0x20 || c > 0x7E))
            return ::testing::AssertionFailure() << "Zelle " << std::hex << a << " = " << int(c);
    }
    return ::testing::AssertionSuccess();
}

/// Ob in [ab, ab+n) der Karte mehr als die E5H/00H einer leeren Disk steht.
bool belegt(const RamFloppyKarte& k, uint32_t ab, uint32_t n) {
    for (uint32_t a = ab; a < ab + n; ++a)
        if (k.peek(a) != 0x00 && k.peek(a) != 0xE5) return true;
    return false;
}

void fuellen(const char* karte, const char* groesse, int kopien) {
    const std::string abbild = std::string("k1520_") + karte + ".img";
    Aufbau x(abbild.c_str(), "OSMKD.COM", karte, 120);
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSMKD", kTreiber));
    EXPECT_TRUE(steht(m, std::string("- RAM-Floppy M: mit ") + groesse + " kByte")) << vramLines(m);
    ASSERT_TRUE(kommando(m, "PIP M:=A:TEST.BIN[OV]")) << vramLines(m);
    std::string von = "TEST.BIN";
    for (int i = 1; i < kopien; ++i) {
        const std::string nach = "K" + std::to_string(i) + ".BIN";
        ASSERT_TRUE(kommando(m, "PIP M:" + nach + "=M:" + von + "[OV]")) << vramLines(m);
        von = nach;
    }
    ASSERT_TRUE(kommando(m, "PIP A:ZUR.BIN=M:" + von + "[OV]")) << vramLines(m);
    ASSERT_TRUE(m.flushDisks());
    const std::string zur = vonDiskette(x.disk.path(), "ZUR.BIN");
    ASSERT_EQ(zur.size(), x.daten.size()) << zur.substr(0, 200) << vramLines(m);
    EXPECT_TRUE(zur == x.daten) << "Rueckkopie nicht bytegleich";
    EXPECT_TRUE(bildHeil(m)) << vramLines(m);

    const RamFloppyKarte& k = *m.ramFloppy();
    const uint32_t letzte = k.kapazitaet() == 512 * 1024 ? 5 : 3;    // mkd512: Block 2
    EXPECT_TRUE(belegt(k, letzte * 0x10000, 0x10000)) << "Seite " << letzte << " unbenutzt";
    EXPECT_TRUE(belegt(k, 0x10000 + 0xF800, 0x800)) << "Seite 1 oberhalb F800H";

    // RESET erhaelt den Inhalt: der Treiber formatiert nicht neu, die Datei steht noch da.
    ASSERT_NO_FATAL_FAILURE(x.neustart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSMKD", kTreiber));
    k1520test::wipeVram(m);
    ASSERT_TRUE(kommando(m, "DIR M:")) << vramLines(m);
    EXPECT_TRUE(steht(m, "M: TEST     BIN")) << vramLines(m);
}

}  // namespace

class MkdCpa : public ::testing::Test {
protected:
    void SetUp() override {
        k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    }
};

TEST_F(MkdCpa, Karte256) { fuellen("mkd256", "256", 2); }
TEST_F(MkdCpa, Karte512) { fuellen("mkd512", "512", 3); }

TEST_F(MkdCpa, OhneKarte) {
    Aufbau x("k1520_mkd_cpa0.img", "OSMKD.COM", nullptr);
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSMKD", kTreiber));
    EXPECT_TRUE(steht(m, "- RAM-Floppy ?? mit 512 kByte")) << vramLines(m);
    tippe(m, "DIR M:");
    EXPECT_TRUE(runUntilVramContains(m, "Bdos Err On M: Select", kBefehl)) << vramLines(m);
}

TEST(MkdMaschine, KonfliktMitRafUndNetzInBeidenReihenfolgen) {
    k1520::GunNet::Config netz;
    netz.basis = 0x88;
    {
        A5120Machine m;
        ASSERT_TRUE(m.installRamFloppy("mkd256"));
        EXPECT_FALSE(m.installRaf(RAF::Typ::RAF512));
        EXPECT_NE(m.rafFehler().find("conflict"), std::string::npos) << m.rafFehler();   // Text der RAF
        EXPECT_FALSE(m.installGunNet(netz));
        EXPECT_NE(m.gunNetFehler().find("88"), std::string::npos) << m.gunNetFehler();
    }
    {
        A5120Machine m;
        ASSERT_TRUE(m.installRaf(RAF::Typ::RAF512));
        EXPECT_FALSE(m.installRamFloppy("mkd512"));
        EXPECT_NE(m.ramFloppyFehler().find("88H belegt"), std::string::npos) << m.ramFloppyFehler();
    }
    {
        A5120Machine m;
        ASSERT_TRUE(m.installGunNet(netz)) << m.gunNetFehler();
        EXPECT_FALSE(m.installRamFloppy("mkd256"));
        EXPECT_NE(m.ramFloppyFehler().find("88H belegt"), std::string::npos) << m.ramFloppyFehler();
    }
}

TEST(MkdMaschine, ZwischenstandUndDebuggerSicht) {
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    const std::string pfad = k1520test::tempPath("k1520_mkd_state.bin");
    A5120Machine a;
    ASSERT_TRUE(a.installRamFloppy("mkd512")) << a.ramFloppyFehler();
    a.powerOn();
    a.memWriteDebug(0x2000, 0x55);              // Hauptspeicher
    a.ramFloppy()->poke(5 * 0x10000 + 0x2000, 0x77);
    a.bus().ioWrite(0x88, 0x8A);                // Block 2 Seite 1 lesen
    EXPECT_EQ(a.bus().memRead(0x2000), 0x77) << "Datenlesen der CPU: Karte";
    EXPECT_EQ(a.memReadDebug(0x2000), 0x55) << "Debugger: Sicht des Befehlsholens";
    ASSERT_TRUE(a.saveState(pfad)) << a.stateError();

    A5120Machine b;
    ASSERT_TRUE(b.installRamFloppy("mkd512"));
    b.powerOn();
    ASSERT_TRUE(b.loadState(pfad)) << b.stateError();
    EXPECT_EQ(b.ramFloppy()->peek(5 * 0x10000 + 0x2000), 0x77);
    EXPECT_EQ(b.bus().memRead(0x2000), 0x77) << "Steuerwort wieder da";
    b.reset();
    EXPECT_EQ(b.bus().memRead(0x2000, false), b.memReadDebug(0x2000)) << "RESET: Karte aus";
    EXPECT_EQ(b.ramFloppy()->peek(5 * 0x10000 + 0x2000), 0x77);

    A5120Machine c;
    ASSERT_TRUE(c.installRamFloppy("mkd256"));
    c.powerOn();
    EXPECT_FALSE(c.loadState(pfad));
    std::remove(pfad.c_str());
}
