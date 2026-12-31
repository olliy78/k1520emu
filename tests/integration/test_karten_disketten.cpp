/**
 * @file test_karten_disketten.cpp
 * @brief Die ausgelieferten Startdisketten der K1520-Karten (Entwurf 55 K11): Kaltstart mit
 *        gesteckter Karte, das CP/A mit dem Treiber starten, Datei hin und bytegleich zurueck.
 *
 * Geprueft werden die Abbilder aus disks/ (immer als Kopie):
 *   a5120_cpa/a5120_cpa_k5601_karten.hfe     NANOS, MKD256, OSS, DSY5, Farb-BWS, K5120, XT
 *   a5120_scpx17/a5120_scpx17_k5601_system.hfe   HDFORMAT samt HDPARAM.DAT
 * Die BC25-Disketten prueft test_k5126_cpm.cpp.  Das Verhalten der Karten selbst pruefen
 * die Tests je Karte (test_*_cpa.cpp).
 */
#include <gtest/gtest.h>

#include <filesystem>
#include <functional>

#include "core/logger.h"
#include "core/util/gzip_datei.h"
#include "tests/support/ramfloppy_cpa.h"

using namespace k1520test;
using namespace k1520test::rfcpa;

namespace {

const std::string kKarten = A5120_LIEFERDISKETTEN "/a5120_cpa/a5120_cpa_k5601_karten.hfe";
const std::string kScpx = A5120_LIEFERDISKETTEN "/a5120_scpx17/a5120_scpx17_k5601_system.hfe";
constexpr const char* kScpxProfil = "scpx_ds80_5x1024_boot";
/// HDFORMAT.COM (Turbo Pascal 3) bricht mit "Not enough memory" ab, wenn (0006H) darunter liegt.
constexpr unsigned kHdformatEnde = 0xCD42;

using Config = A5120Machine::Config;

/// 80x24 (alle Faelle hier; die Farb-BWS steht nach Reset auf diesem Format).
std::string bildText(A5120Machine& m) {
    std::string b;
    for (int r = 0; r < 24; ++r) {
        for (int c = 0; c < 80; ++c) {
            const uint8_t z = m.screenChar(c, r) & 0x7F;
            b.push_back(z >= 0x20 && z < 0x7F ? char(z) : ' ');
        }
        b.push_back('\n');
    }
    return b;
}

bool bis(A5120Machine& m, const std::string& s, long long frist) {
    for (long long d = 0; d < frist; d += 100'000) {
        if (bildText(m).find(s) != std::string::npos) return true;
        runCycles(m, 100'000);
    }
    return false;
}

/// Kopie der Kartendiskette in A:, Maschine nach @p cfg; @p stecken steckt die Karte.
struct Geraet {
    TempDisk                      disk;
    std::unique_ptr<A5120Machine> m;
    Geraet(const char* tmp, Config cfg = {}, const std::function<void(A5120Machine&)>& stecken = {})
        : disk(TempDisk::empty(tmp)), m() {
        k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
        std::filesystem::copy_file(kKarten, disk.path(), std::filesystem::copy_options::overwrite_existing);
        m = std::make_unique<A5120Machine>(cfg);
        if (stecken) stecken(*m);
        EXPECT_TRUE(m->mountDisk(0, disk.path(), "cpa780", false)) << m->lastError();
    }
    void kaltstart() {
        m->powerOn();
        ASSERT_TRUE(runSmallUntilVisible(*m, "A>", kBootBudget)) << bildText(*m);
        ASSERT_TRUE(bisPrompt(*m, kBefehl)) << bildText(*m);
    }
    /// STAT.COM der Diskette nach @p lw: und zurueck.
    void rundreise(const std::string& lw) {
        const std::string soll = vonDiskette(disk.path(), "STAT.COM");
        ASSERT_GT(soll.size(), 1000u) << soll;
        ASSERT_TRUE(kommando(*m, "PIP " + lw + ":=A:STAT.COM[OV]")) << bildText(*m);
        ASSERT_TRUE(kommando(*m, "PIP A:ZUR.COM=" + lw + ":STAT.COM[OV]")) << bildText(*m);
        ASSERT_TRUE(m->flushDisks());
        const std::string zur = vonDiskette(disk.path(), "ZUR.COM");
        ASSERT_EQ(zur.size(), soll.size()) << zur.substr(0, 200) << bildText(*m);
        EXPECT_TRUE(zur == soll) << "Rueckkopie nicht bytegleich";
    }
};

void ramFloppy(const char* karte, const std::string& sys, const std::string& meldung) {
    Geraet g("k1520_kd_rf.hfe", {}, [karte](A5120Machine& m) {
        ASSERT_TRUE(m.installRamFloppy(karte)) << m.ramFloppyFehler();
    });
    ASSERT_NO_FATAL_FAILURE(g.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(*g.m, sys, meldung));
    g.rundreise("M");
}

}  // namespace

TEST(KartenDisketten, NanosEineKarte) { ramFloppy("nanos1", "OSNAN1", "- NANOS-RAF M:"); }
TEST(KartenDisketten, NanosVierKarten) { ramFloppy("nanos4", "OSNAN4", "1024 kByte"); }
TEST(KartenDisketten, NanosDreiKartenMitDemViererSystem) { ramFloppy("nanos3", "OSNAN4", "768 kByte"); }
TEST(KartenDisketten, NanosZweiKartenMitDemViererSystem) { ramFloppy("nanos2", "OSNAN4", "512 kByte"); }
TEST(KartenDisketten, NanosEineKarteMitDemViererSystem) { ramFloppy("nanos1", "OSNAN4", "256 kByte"); }
TEST(KartenDisketten, Mkd256) { ramFloppy("mkd256", "OSMKD", "RAM-Floppy M: mit 256 kByte"); }
TEST(KartenDisketten, Mkd512) { ramFloppy("mkd512", "OSMKD", "RAM-Floppy M: mit 512 kByte"); }
TEST(KartenDisketten, Oss) { ramFloppy("oss", "OSOSS", "- OSS als RAM-Floppy M:"); }

TEST(KartenDisketten, Dsy5) {
    Config cfg;
    cfg.bildschirm = Config::Bildschirm::DSY5;
    Geraet g("k1520_kd_dsy5.hfe", cfg);
    ASSERT_NO_FATAL_FAILURE(g.kaltstart());
    tippe(*g.m, "OSDSY5");
    ASSERT_TRUE(bis(*g.m, "OSK5120  COM", kStart)) << bildText(*g.m);   // Autostart DIR *.COM
}

TEST(KartenDisketten, FarbBws) {
    Config cfg;
    cfg.bildschirm = Config::Bildschirm::BWS;
    Geraet g("k1520_kd_bws.hfe", cfg);
    g.m->powerOn();
    ASSERT_TRUE(runSmallUntilVisible(*g.m, "A>", kBootBudget)) << bildText(*g.m);
    ASSERT_TRUE(bisPrompt(*g.m, kBefehl)) << bildText(*g.m);
    tippe(*g.m, "OSBWS");
    ASSERT_TRUE(bis(*g.m, "Version 31.07.25", kStart)) << bildText(*g.m);
    ASSERT_TRUE(bisPrompt(*g.m, kStart)) << bildText(*g.m);   // das GIDE-CP/A hat keinen Autostart
    ASSERT_TRUE(kommando(*g.m, "DIR *.COM")) << bildText(*g.m);
    EXPECT_NE(bildText(*g.m).find("OSK5120  COM"), std::string::npos) << bildText(*g.m);
    uint32_t pal[16];
    EXPECT_EQ(g.m->fbPalette(pal, 16), 16);
}

TEST(KartenDisketten, K5120) {
    Config cfg;
    cfg.afs = Config::Afs::K5120;
    Geraet g("k1520_kd_k5120.hfe", cfg);
    TempDisk b = TempDisk::empty("k1520_kd_k5120b.hfe");
    std::filesystem::copy_file(kKarten, b.path(), std::filesystem::copy_options::overwrite_existing);
    ASSERT_TRUE(g.m->mountDisk(1, b.path(), "cpa780", false)) << g.m->lastError();
    ASSERT_NO_FATAL_FAILURE(g.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(*g.m, "OSK5120", "OSK5120"));
    g.rundreise("B");
}

/// HDFORMAT von der SCPX-Diskette mit der beigelegten HDPARAM.DAT, dann H: unter OSHDXT.
TEST(KartenDisketten, XtPlatte) {
    const std::string hd = tempPath("k1520_kd_xt.img.gz");
    std::filesystem::remove(hd);
    std::string f;
    ASSERT_TRUE(k1520::XtAdapter::abbildAnlegen(hd, {612, 4}, &f)) << f;
    {
        TempDisk scpx = TempDisk::empty("k1520_kd_xt_scpx.hfe");
        std::filesystem::copy_file(kScpx, scpx.path(), std::filesystem::copy_options::overwrite_existing);
        A5120Machine m;
        ASSERT_TRUE(m.installXtAdapter(hd)) << m.xtFehler();
        ASSERT_TRUE(m.mountDisk(0, scpx.path(), "cpa780", false)) << m.lastError();
        m.powerOn();
        ASSERT_TRUE(runSmallUntilVisible(m, "A>", kBootBudget)) << bildText(m);
        ASSERT_TRUE(bisPrompt(m, kBefehl)) << bildText(m);
        EXPECT_GE(unsigned(m.bus().memRead(6) | (m.bus().memRead(7) << 8)), kHdformatEnde);
        auto antworte = [&m](const std::string& frage, const std::string& antwort) {
            ASSERT_TRUE(runUntilVramContains(m, frage, kStart)) << bildText(m);
            runCycles(m, 3'000'000);
            wipeVram(m);
            tippe(m, antwort);
        };
        wipeVram(m);
        tippe(m, "HDFORMAT");
        ASSERT_NO_FATAL_FAILURE(antworte("Sind diese Parameter richtig?", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte("physisch formatiert werden?", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte("wirklich formatiert werden", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte("MasterBootSektor geschrieben werden?", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte("benutzt werden? (>=0)", "1"));
        ASSERT_NO_FATAL_FAILURE(antworte("benutzt werden? (>=0)", "611"));
        ASSERT_TRUE(runUntilVramContains(m, "HardDisk ist nach Kaltstart bereit!", kStart)) << bildText(m);
        ASSERT_TRUE(bisPrompt(m, kBefehl)) << bildText(m);
    }
    {
        Geraet g("k1520_kd_xt.hfe", {}, [&hd](A5120Machine& m) {
            ASSERT_TRUE(m.installXtAdapter(hd)) << m.xtFehler();
        });
        ASSERT_NO_FATAL_FAILURE(g.kaltstart());
        wipeVram(*g.m);
        ASSERT_NO_FATAL_FAILURE(starte(*g.m, "OSHDXT", "OSK5120"));
        ASSERT_EQ(bildText(*g.m).find("HardDisk"), std::string::npos) << bildText(*g.m);
        g.rundreise("H");
    }
    std::filesystem::remove(hd);
    std::filesystem::remove(hd + ".lock");
}
