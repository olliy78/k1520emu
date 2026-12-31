/**
 * @file test_bws_cpa.cpp
 * @brief Farb-BWS am echten CP/A-Treiber (doc/design/55_k1520_karten.md K7).
 *
 * `tests/fixtures/karten/OSBWS.COM` (GIDE-CP/A mit `crt = bwshp`) wird vom Prompt einer Kopie der
 * CP/A-Systemdiskette aus gestartet; es fragt Bit 1 von F2H ab (JP4) und waehlt 80x24 oder 64x32,
 * fuellt das Farb-RAM mit 8AH (gruen auf schwarz) und wird von FARBON/SETCOLOR bedient.
 *
 * Umgebung BWS_BILD=<Ordner>: die Farbbilder beider Formate als PPM ablegen (Sichtkontrolle).
 */
#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/cards/bws_poppe/chargen_bws_poppe.h"
#include "core/logger.h"
#include "tests/support/ramfloppy_cpa.h"

using k1520test::runCycles;
using k1520test::TempDisk;
namespace rf = k1520test::rfcpa;

namespace {

int cols(const A5120Machine& m) { return m.fbWidth() == 640 ? 80 : 64; }
int rows(const A5120Machine& m) { return m.fbWidth() == 640 ? 24 : 32; }

std::string zeile(A5120Machine& m, int r) {
    std::string z;
    for (int c = 0; c < cols(m); ++c) {
        const uint8_t ch = m.screenChar(c, r);
        z.push_back(ch >= 0x20 && ch < 0x7F ? char(ch) : ' ');
    }
    return z;
}

std::string bild(A5120Machine& m) {
    std::string b;
    for (int r = 0; r < rows(m); ++r) b += zeile(m, r) + "\n";
    return b;
}

std::string letzte(A5120Machine& m) {
    for (int r = rows(m) - 1; r >= 0; --r) {
        std::string z = zeile(m, r);
        z.erase(z.find_last_not_of(' ') + 1);
        if (!z.empty()) return z;
    }
    return {};
}

/// Bis @p s im Bild steht und der Schirm mit dem Prompt `A>` ruht.
bool bis(A5120Machine& m, const std::string& s, long long frist) {
    int ruhig = 0;
    for (long long d = 0; d < frist; d += 100'000) {
        runCycles(m, 100'000);
        ruhig = (bild(m).find(s) != std::string::npos && letzte(m) == "A>") ? ruhig + 1 : 0;
        if (ruhig >= 10) return true;
    }
    return false;
}

/// Jede Zelle des Bildes: Pixel = Zeichengenerator in den Farben ihres Farbbytes.
::testing::AssertionResult bildStimmt(A5120Machine& m, int zg_basis) {
    const bool breit = m.fbWidth() == 640;
    const int b = breit ? 8 : 6, h = breit ? 10 : 8;
    const uint8_t* fb = m.framebuffer();
    for (int r = 0; r < rows(m); ++r)
        for (int c = 0; c < cols(m); ++c) {
            const uint8_t ch = m.screenChar(c, r);
            // Farbbyte aus den Pixeln: hoechstens zwei Farben je Zelle, die aus dem Farb-RAM.
            std::set<int> farben;
            for (int y = 0; y < h; ++y) {
                const uint8_t muster = y < 8 ? CHARGEN_BWS_POPPE[zg_basis + ch * 8 + y] : 0;
                for (int x = 0; x < b; ++x) {
                    const uint8_t p = fb[(r * h + y) * m.fbWidth() + c * b + x];
                    farben.insert((muster & (0x80 >> x)) ? 0x100 + p : p);
                }
            }
            int vorn = -1, hinten = -1, anzahl_v = 0, anzahl_h = 0;
            for (int f : farben)
                if (f >= 0x100) { vorn = f - 0x100; ++anzahl_v; }
                else            { hinten = f; ++anzahl_h; }
            if (anzahl_v > 1 || anzahl_h > 1 || (vorn >= 0 && vorn == hinten))
                return ::testing::AssertionFailure() << "Zelle " << c << "," << r << " Zeichen " << int(ch);
        }
    return ::testing::AssertionSuccess();
}

/// Farbindizes, die im Bild vorkommen.
std::set<int> farbenImBild(A5120Machine& m) {
    return {m.framebuffer(), m.framebuffer() + m.fbWidth() * m.fbHeight()};
}

void bildSpeichern(A5120Machine& m, const std::string& name) {
    const char* dir = std::getenv("BWS_BILD");
    if (!dir) return;
    uint32_t pal[16];
    ASSERT_EQ(m.fbPalette(pal, 16), 16);
    // Nur fuers Bild: Zeilen des Verzeichnisses verschieden einfaerben, darunter ein Farbbalken.
    const int sp = cols(m);
    m.bus().ioWrite(0xF2, 1);
    for (int r = 0; r < 10; ++r)
        for (int c = 0; c < sp; ++c) m.memWriteDebug(uint16_t(0xF800 + r * sp + c), uint8_t(0x0F - r));
    for (int r = 12; r < 15; ++r)
        for (int c = 0; c < sp; ++c)
            m.memWriteDebug(uint16_t(0xF800 + r * sp + c), uint8_t(((c * 16 / sp) << 4) | 0x0F));
    m.bus().ioWrite(0xF2, 0);
    const int w = m.fbWidth(), h = m.fbHeight();
    std::ofstream f(std::string(dir) + "/" + name, std::ios::binary);
    f << "P6\n" << w << " " << h * 2 << "\n255\n";      // Zeilen verdoppelt wie am Monitor
    for (int y = 0; y < h * 2; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t v = pal[m.framebuffer()[(y / 2) * w + x]];
            f.put(char(v >> 16)).put(char(v >> 8)).put(char(v));
        }
}

struct Aufbau {
    TempDisk                      disk;
    std::unique_ptr<A5120Machine> m;
    Aufbau(const char* tmp, bool start64) : disk(rf::kCpa, tmp) {
        k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
        for (const char* n : {"OSBWS.COM", "FARBON.COM", "SETCOLOR.COM"})
            EXPECT_TRUE(rf::aufDiskette(disk.path(), std::string(KARTEN_FIXTURE_DIR) + "/" + n, n));
        A5120Machine::Config cfg;
        cfg.bildschirm = A5120Machine::Config::Bildschirm::BWS;
        cfg.bws_start64 = start64;
        m = std::make_unique<A5120Machine>(cfg);
        EXPECT_TRUE(m->mountDisk(0, disk.path(), "cpa780", false)) << m->lastError();
    }
    /// Kaltstart des Ausgangssystems (es schreibt 80 Spalten in den Bildspeicher), dann OSBWS.
    void starte() {
        m->powerOn();
        ASSERT_TRUE(k1520test::runSmallUntilVisible(*m, "A>", rf::kBootBudget)) << k1520test::vramLines(*m);
        ASSERT_TRUE(rf::bisPrompt(*m, rf::kBefehl)) << k1520test::vramLines(*m);
        rf::tippe(*m, "OSBWS");
        ASSERT_TRUE(bis(*m, "Version 31.07.25", rf::kStart)) << bild(*m);
    }
    void befehl(const std::string& cmd, const std::string& erwartet) {
        rf::tippe(*m, cmd);
        ASSERT_TRUE(bis(*m, erwartet, rf::kBefehl)) << bild(*m);
    }
};

/// SETCOLOR beantworten: Vordergrund, Hintergrund (es fragt beide nacheinander ab).
void setcolor(A5120Machine& m, const std::string& vorn, const std::string& hinten) {
    auto warte = [&](const std::string& s) {
        for (long long d = 0; d < rf::kBefehl; d += 100'000) {
            runCycles(m, 100'000);
            if (bild(m).find(s) != std::string::npos) { runCycles(m, 2'000'000); return true; }
        }
        return false;
    };
    rf::tippe(m, "SETCOLOR");
    ASSERT_TRUE(warte("Vordergrund")) << bild(m);
    rf::tippe(m, vorn);
    ASSERT_TRUE(warte("Hintergrund")) << bild(m);
    rf::tippe(m, hinten);
    ASSERT_TRUE(bis(m, "A>", rf::kBefehl)) << bild(m);
}

}  // namespace

/** @test 80x24: Banner, Farb-RAM, Bild gegen Zeichengenerator, FARBON, SETCOLOR. */
TEST(BwsCpa, Format80x24) {
    Aufbau a("k1520_bws80.img", false);
    A5120Machine& m = *a.m;
    a.starte();
    ASSERT_EQ(m.fbWidth(), 640);
    ASSERT_EQ(m.fbHeight(), 240);
    EXPECT_NE(bild(m).find("GIDE-CP/A (mod. KW)"), std::string::npos) << bild(m);
    EXPECT_EQ(farbenImBild(m), (std::set<int>{0x08, 0x0A})) << "bwshz = 8AH";
    EXPECT_TRUE(bildStimmt(m, 0x1000));

    a.befehl("FARBON", "Farbmodus: EIN");
    ASSERT_NO_FATAL_FAILURE(setcolor(m, "14", "4"));
    a.befehl("DIR *.COM", "SETCOLOR");
    EXPECT_TRUE(farbenImBild(m).count(0x0E)) << "intensiv tuerkis als Zeichenfarbe";
    EXPECT_TRUE(farbenImBild(m).count(0x04)) << "blauer Hintergrund";
    EXPECT_TRUE(bildStimmt(m, 0x1000));
    // Zweite Farbe fuer die Sichtkontrolle: Zeichenfarbe ueber ESC 5AH aendert nur neue Zeichen.
    ASSERT_NO_FATAL_FAILURE(setcolor(m, "11", "1"));
    a.befehl("DIR *.COM", "SETCOLOR");
    bildSpeichern(m, "bws80.ppm");
}

/** @test JP4 gesteckt: das System erkennt 64x32. */
TEST(BwsCpa, Format64x32) {
    Aufbau a("k1520_bws64.img", true);
    A5120Machine& m = *a.m;
    a.starte();
    ASSERT_EQ(m.fbWidth(), 384);
    ASSERT_EQ(m.fbHeight(), 256);
    EXPECT_EQ(farbenImBild(m), (std::set<int>{0x08, 0x0A}));
    EXPECT_TRUE(bildStimmt(m, 0x0000));
    a.befehl("FARBON", "Farbmodus: EIN");
    ASSERT_NO_FATAL_FAILURE(setcolor(m, "11", "1"));
    a.befehl("DIR *.COM", "SETCOLOR");
    EXPECT_TRUE(farbenImBild(m).count(0x0B)) << bild(m);
    EXPECT_TRUE(farbenImBild(m).count(0x01)) << bild(m);
    EXPECT_TRUE(bildStimmt(m, 0x0000));
    bildSpeichern(m, "bws64.ppm");
}

/** @test Ohne Farb-BWS meldet FARBON keine Karte (K7024, Gegenprobe). */
TEST(BwsCpa, OhneKarteKeineFarbe) {
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    TempDisk disk(rf::kCpa, "k1520_bws_ohne.img");
    ASSERT_TRUE(rf::aufDiskette(disk.path(), std::string(KARTEN_FIXTURE_DIR) + "/FARBON.COM", "FARBON.COM"));
    auto m = std::make_unique<A5120Machine>();
    ASSERT_TRUE(m->mountDisk(0, disk.path(), "cpa780", false)) << m->lastError();
    m->powerOn();
    ASSERT_TRUE(k1520test::runSmallUntilVisible(*m, "A>", rf::kBootBudget));
    ASSERT_TRUE(rf::bisPrompt(*m, rf::kBefehl));
    ASSERT_TRUE(rf::kommando(*m, "FARBON"));
    EXPECT_TRUE(rf::steht(*m, "Keine BWS mit Farboption")) << k1520test::vramLines(*m);
}

/** @test Zwischenstand: nur dieselbe Bestueckung; Register und beide RAMs kommen zurueck. */
TEST(BwsZwischenstand, NurMitDerselbenKarte) {
    A5120Machine::Config cfg;
    cfg.bildschirm = A5120Machine::Config::Bildschirm::BWS;
    A5120Machine a(cfg), b(cfg), ohne;
    a.powerOn(); b.powerOn(); ohne.powerOn();
    a.memWriteDebug(0xF800, 'S');
    a.bus().ioWrite(0xF2, 1);
    a.memWriteDebug(0xF800, 0x2C);
    a.bus().ioWrite(0xF1, 0x0E);
    const std::string mit = k1520test::tempPath("k1520_bws.state");
    const std::string alt = k1520test::tempPath("k1520_bws_ohne.state");
    ASSERT_TRUE(a.saveState(mit));
    ASSERT_TRUE(ohne.saveState(alt));
    ASSERT_TRUE(b.loadState(mit)) << b.stateError();
    EXPECT_EQ(b.ioReadDebug(0xF2), 0xFF);
    EXPECT_EQ(b.screenChar(0, 0), 'S');
    EXPECT_EQ(b.memReadDebug(0xF800), 0x2C);
    EXPECT_FALSE(ohne.loadState(mit));
    EXPECT_NE(ohne.stateError().find("Farb-BWS"), std::string::npos) << ohne.stateError();
    EXPECT_FALSE(b.loadState(alt));
    EXPECT_EQ(b.screenChar(0, 0), 'S') << "abgelehnt = unveraendert";
    EXPECT_TRUE(ohne.loadState(alt)) << ohne.stateError();
    std::remove(mit.c_str());
    std::remove(alt.c_str());
}

/** @test Eine Karte auf F0H (hier Sound) stoesst mit F1H/F2H zusammen: abgelehnt mit Grund. */
TEST(BwsMaschine, TorkonfliktWirdGemeldet) {
    A5120Machine::Config cfg;
    cfg.bildschirm = A5120Machine::Config::Bildschirm::BWS;
    A5120Machine m(cfg);
    k1520::SoundK1520::Config s;
    s.basis = 0xF0;
    EXPECT_FALSE(m.installSound(s));
    EXPECT_FALSE(m.soundFehler().empty());
    s.basis = 0x38;
    EXPECT_TRUE(m.installSound(s)) << m.soundFehler();
}

/** @test Mit dem EM256: ein Fenster ueber F800H beschreibt das Bild nicht. */
TEST(BwsMaschine, EmFensterUeberDemBildHatVorrang) {
    A5120Machine::Config cfg;
    cfg.bildschirm = A5120Machine::Config::Bildschirm::BWS;
    cfg.em = A5120Machine::Config::Em::em256;
    A5120Machine m(cfg);
    m.powerOn();
    m.memWriteDebug(0xF800, 'E');
    ASSERT_EQ(m.screenChar(0, 0), 'E');
    // U880-Programm wie in test_em16_maschine.cpp: PIO A32, /RAMEN=0, A22[FH] = Block 0 schreibbar.
    const uint8_t prog[] = {
        0xF3, 0x31, 0x00, 0x7F,
        0x3E, 0xCF, 0xD3, 0xAA, 0x3E, 0xFF, 0xD3, 0xAA,
        0x3E, 0xCF, 0xD3, 0xAB, 0x3E, 0x80, 0xD3, 0xAB,
        0x3E, 0x38, 0xD3, 0xA9,
        0x01, 0xAF, 0xF0, 0x3E, 0x0C, 0xED, 0x79,   // OUT (F0AFH),0CH
        0x3E, 0x99, 0x32, 0x00, 0xF8,               // LD (F800H),99H
        0x3A, 0x00, 0xF8, 0x32, 0x00, 0x70,         // LD A,(F800H); LD (7000H),A
        0x76,
    };
    for (size_t i = 0; i < sizeof prog; ++i) m.memWriteDebug(uint16_t(0x8000 + i), prog[i]);
    m.cpuDebug().PC = 0x8000;
    for (int i = 0; i < 200 && !m.cpuDebug().halted; ++i) m.run(1000);
    ASSERT_TRUE(m.cpuDebug().halted);
    EXPECT_EQ(m.screenChar(0, 0), 'E') << "das Bild bleibt";
    EXPECT_EQ(m.memReadDebug(0x7000), 0x99) << "gelesen wird das EM";
}
