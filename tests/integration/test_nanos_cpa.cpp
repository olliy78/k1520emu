/**
 * @file test_nanos_cpa.cpp
 * @brief NANOS-RAF mit den CP/A-Treibern (Entwurf 55 K2): `OSNAN1.COM`/`OSNAN4.COM` aus
 *        tests/fixtures/karten, vom Prompt eines laufenden CP/A gestartet.
 *
 * Meldungen woertlich aus biosrnai.mac.  Nachweis: Groesse im Banner, `PIP` nach M: und zurueck
 * (Rueckkopie bytegleich, mit DiskVolume von der Diskette gelesen), Inhalt ueberlebt RESET,
 * ohne Karte `??`.
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <memory>
#include <string>

#include "core/filesystem/disk_volume.h"
#include "core/filesystem/fs_catalog.h"
#include "core/logger.h"
#include "core/machines/a5120/a5120.h"
#include "core/peripherals/floppy_drive/format_catalog.h"
#include "tests/support/fixtures.h"
#include "tests/support/keyboard.h"
#include "tests/support/machine_run.h"
#include "tests/support/screen.h"
#include "tests/support/temp_path.h"

using k1520test::runSmallUntilVisible;
using k1520test::runUntilVramContains;
using k1520test::TempDisk;
using k1520test::typeKey;
using k1520test::typeString;
using k1520test::vramLines;
using k1520test::visibleText;

namespace {

constexpr long long kBootBudget = 90'000'000;
constexpr long long kStart      = 600'000'000;    // neues System laden und M: formatieren
constexpr long long kBefehl     = 200'000'000;
const char*         kCpa        = "cpa_cpa780_k5601_noclock.img";

const char* kGeladen = "M: ist noch wie bei letzter Benutzung geladen!";
const char* kUndef   = "M: ist undefiniert, es folgt Formatierung ...";

/// Testmuster mit 1AH (PIP-Textende) und allen Bytewerten, 12 KB.
std::string muster() {
    std::string s;
    for (int i = 0; i < 12 * 1024; ++i) s += char((i * 37 + (i >> 8) * 11 + 0x1A) & 0xFF);
    return s;
}

std::string liesDatei(const std::string& pfad) { return k1520test::readFileBytes(pfad); }

std::unique_ptr<DiskVolume> oeffne(const std::string& disk, bool nur_lesen, std::string& err) {
    static std::string    f;
    static const FormatCatalog fk = FormatCatalog::loadDefault(&f);
    static const FsCatalog     fs = FsCatalog::loadDefault(fk, &f);
    return DiskVolume::open(disk, "cpa_ds80_5x1024_boot", fk, fs, err, nur_lesen);
}

::testing::AssertionResult aufDiskette(const std::string& disk, const std::string& quelle,
                                       const std::string& name) {
    std::string err;
    auto vol = oeffne(disk, false, err);
    if (!vol) return ::testing::AssertionFailure() << err;
    FileRef ref;
    ref.name = name;
    if (!vol->insert(quelle, ref, TransferOptions{}) || !vol->flush())
        return ::testing::AssertionFailure() << vol->lastError();
    return ::testing::AssertionSuccess();
}

std::string vonDiskette(const std::string& disk, const std::string& name) {
    std::string err;
    auto vol = oeffne(disk, true, err);
    if (!vol) return "Fehler: " + err;
    FileRef ref;
    ref.name = name;
    const std::string ziel = k1520test::tempPath("k1520_nanos_" + name);
    std::remove(ziel.c_str());
    if (!vol->extract(ref, ziel, TransferOptions{})) return "Fehler: " + vol->lastError();
    std::string d = liesDatei(ziel);
    std::remove(ziel.c_str());
    return d;
}

std::string letzteZeile(A5120Machine& m) {
    const std::string t = visibleText(m);
    std::string letzte;
    for (size_t z = 0; z + 80 <= t.size(); z += 80) {
        std::string zeile = t.substr(z, 80);
        zeile.erase(zeile.find_last_not_of(' ') + 1);
        if (!zeile.empty()) letzte = zeile;
    }
    return letzte;
}

bool bisPrompt(A5120Machine& m, long long frist) {
    long long ruhig = 0;
    for (long long d = 0; d < frist; d += 100'000) {
        k1520test::runCycles(m, 100'000);
        ruhig = (letzteZeile(m) == "A>") ? ruhig + 100'000 : 0;
        if (ruhig >= 1'000'000) return true;
    }
    return false;
}

bool kommando(A5120Machine& m, const std::string& cmd) {
    typeString(m, cmd);
    typeKey(m, k1520test::QK_RETURN);
    return bisPrompt(m, kBefehl);
}

bool steht(A5120Machine& m, const std::string& s) {
    return k1520test::vramText(m).find(s) != std::string::npos;
}

/// `OSNANx` am Prompt: bis das neue System seine NANOS-Zeile gemeldet hat und am Prompt steht.
void starte(A5120Machine& m, const std::string& sys) {
    typeString(m, sys);
    typeKey(m, k1520test::QK_RETURN);
    ASSERT_TRUE(runUntilVramContains(m, "NANOS-RAF", kStart)) << vramLines(m);
    ASSERT_TRUE(bisPrompt(m, kStart)) << vramLines(m);
}

struct Aufbau {
    TempDisk                      disk;
    std::unique_ptr<A5120Machine> m;
    std::string                   daten = muster();
    Aufbau(const char* tmp, const std::string& sys, const char* karte)
        : disk(kCpa, tmp), m(std::make_unique<A5120Machine>()) {
        const std::string q = k1520test::tempPath("k1520_nanos_quelle.bin");
        std::ofstream(q, std::ios::binary) << daten;
        EXPECT_TRUE(aufDiskette(disk.path(), q, "TEST.BIN"));
        EXPECT_TRUE(aufDiskette(disk.path(), std::string(KARTEN_FIXTURE_DIR) + "/" + sys, sys));
        std::remove(q.c_str());
        if (karte) EXPECT_TRUE(m->installRamFloppy(karte)) << m->ramFloppyFehler();
        EXPECT_TRUE(m->mountDisk(0, disk.path(), "cpa780", false)) << m->lastError();
    }
    void kaltstart() {
        m->powerOn();
        ASSERT_TRUE(runSmallUntilVisible(*m, "A>", kBootBudget)) << vramLines(*m);
        ASSERT_TRUE(bisPrompt(*m, kBefehl)) << vramLines(*m);
    }
    /// M: beschreiben, zurueckkopieren, Bytes vergleichen.
    void rundreise() {
        ASSERT_TRUE(kommando(*m, "PIP M:=A:TEST.BIN[OV]")) << vramLines(*m);
        ASSERT_TRUE(kommando(*m, "PIP A:ZUR.BIN=M:TEST.BIN[OV]")) << vramLines(*m);
        ASSERT_TRUE(m->flushDisks());
        const std::string zur = vonDiskette(disk.path(), "ZUR.BIN");
        ASSERT_EQ(zur.size(), daten.size()) << zur.substr(0, 200) << vramLines(*m);
        EXPECT_TRUE(zur == daten) << "Rueckkopie nicht bytegleich";
    }
};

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
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN1"));
    EXPECT_TRUE(steht(m, "- NANOS-RAF M:")) << vramLines(m);
    EXPECT_TRUE(steht(m, "256 kByte (    8 Spuren zu 256 Sektoren)")) << vramLines(m);
    EXPECT_TRUE(steht(m, kUndef)) << vramLines(m);
    ASSERT_NO_FATAL_FAILURE(x.rundreise());

    k1520test::wipeVram(m);
    m.reset();
    ASSERT_TRUE(runSmallUntilVisible(m, "A>", kBootBudget)) << vramLines(m);
    ASSERT_TRUE(bisPrompt(m, kBefehl)) << vramLines(m);
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN1"));
    EXPECT_TRUE(steht(m, kGeladen)) << vramLines(m);
    EXPECT_FALSE(steht(m, kUndef)) << vramLines(m);
    ASSERT_TRUE(kommando(m, "DIR M:")) << vramLines(m);
    EXPECT_TRUE(steht(m, "M: TEST     BIN")) << vramLines(m);
}

TEST_F(NanosCpa, VierKarten) {
    Aufbau x("k1520_nanos_cpa4.img", "OSNAN4.COM", "nanos4");
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN4"));
    EXPECT_TRUE(steht(m, "- NANOS-RAF M:")) << vramLines(m);
    EXPECT_TRUE(steht(m, "1024 kByte (   32 Spuren zu 256 Sektoren)")) << vramLines(m);
    ASSERT_NO_FATAL_FAILURE(x.rundreise());
}

TEST_F(NanosCpa, OhneKarte) {
    Aufbau x("k1520_nanos_cpa0.img", "OSNAN1.COM", nullptr);
    A5120Machine& m = *x.m;
    ASSERT_NO_FATAL_FAILURE(x.kaltstart());
    ASSERT_NO_FATAL_FAILURE(starte(m, "OSNAN1"));
    EXPECT_TRUE(steht(m, "- NANOS-RAF ??")) << vramLines(m);
    EXPECT_FALSE(steht(m, "ist undefiniert")) << vramLines(m);
    typeString(m, "DIR M:");
    typeKey(m, k1520test::QK_RETURN);
    EXPECT_TRUE(runUntilVramContains(m, "Bdos Err On M: Select", kBefehl)) << vramLines(m);
}
