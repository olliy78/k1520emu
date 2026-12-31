/**
 * @file ramfloppy_cpa.h
 * @brief Gemeinsames der Systemtests "RAM-Floppy mit CP/A-Treiber" (Entwurf 55 K2-K4): ein
 *        CP/A-System aus tests/fixtures/karten wird vom Prompt gestartet, TEST.BIN geht mit
 *        PIP nach M: und zurueck und wird von der Diskette gelesen.
 *
 * Braucht KARTEN_FIXTURE_DIR, k1520_a5120 und k1520_fs.
 */

#pragma once
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <memory>
#include <string>

#include "core/filesystem/disk_volume.h"
#include "core/filesystem/fs_catalog.h"
#include "core/machines/a5120/a5120.h"
#include "core/peripherals/floppy_drive/format_catalog.h"
#include "tests/support/fixtures.h"
#include "tests/support/keyboard.h"
#include "tests/support/machine_run.h"
#include "tests/support/screen.h"
#include "tests/support/temp_path.h"

namespace k1520test::rfcpa {

constexpr long long kBootBudget = 90'000'000;
constexpr long long kStart      = 600'000'000;    // neues System laden und M: formatieren
constexpr long long kBefehl     = 200'000'000;
inline const char*  kCpa        = "cpa_cpa780_k5601_noclock.img";

/// Testmuster mit 1AH (PIP-Textende) und allen Bytewerten, Vorgabe 12 KB.
inline std::string muster(int kbyte = 12) {
    std::string s;
    for (int i = 0; i < kbyte * 1024; ++i) s += char((i * 37 + (i >> 8) * 11 + 0x1A) & 0xFF);
    return s;
}

inline std::unique_ptr<DiskVolume> oeffne(const std::string& disk, bool nur_lesen, std::string& err,
                                          const char* profil = "cpa_ds80_5x1024_boot") {
    static std::string         f;
    static const FormatCatalog fk = FormatCatalog::loadDefault(&f);
    static const FsCatalog     fs = FsCatalog::loadDefault(fk, &f);
    return DiskVolume::open(disk, profil, fk, fs, err, nur_lesen);
}

inline ::testing::AssertionResult aufDiskette(const std::string& disk, const std::string& quelle,
                                              const std::string& name,
                                              const char* profil = "cpa_ds80_5x1024_boot") {
    std::string err;
    auto vol = oeffne(disk, false, err, profil);
    if (!vol) return ::testing::AssertionFailure() << err;
    FileRef ref;
    ref.name = name;
    if (!vol->insert(quelle, ref, TransferOptions{}) || !vol->flush())
        return ::testing::AssertionFailure() << vol->lastError();
    return ::testing::AssertionSuccess();
}

inline std::string vonDiskette(const std::string& disk, const std::string& name) {
    std::string err;
    auto vol = oeffne(disk, true, err);
    if (!vol) return "Fehler: " + err;
    FileRef ref;
    ref.name = name;
    const std::string ziel = k1520test::tempPath("k1520_rfcpa_" + name);
    std::remove(ziel.c_str());
    if (!vol->extract(ref, ziel, TransferOptions{})) return "Fehler: " + vol->lastError();
    std::string d = k1520test::readFileBytes(ziel);
    std::remove(ziel.c_str());
    return d;
}

inline std::string letzteZeile(A5120Machine& m) {
    const std::string t = k1520test::visibleText(m);
    std::string letzte;
    for (size_t z = 0; z + 80 <= t.size(); z += 80) {
        std::string zeile = t.substr(z, 80);
        zeile.erase(zeile.find_last_not_of(' ') + 1);
        if (!zeile.empty()) letzte = zeile;
    }
    return letzte;
}

inline bool bisPrompt(A5120Machine& m, long long frist) {
    long long ruhig = 0;
    for (long long d = 0; d < frist; d += 100'000) {
        k1520test::runCycles(m, 100'000);
        ruhig = (letzteZeile(m) == "A>") ? ruhig + 100'000 : 0;
        if (ruhig >= 1'000'000) return true;
    }
    return false;
}

inline void tippe(A5120Machine& m, const std::string& cmd) {
    k1520test::typeString(m, cmd);
    k1520test::typeKey(m, k1520test::QK_RETURN);
}

inline bool kommando(A5120Machine& m, const std::string& cmd) {
    tippe(m, cmd);
    return bisPrompt(m, kBefehl);
}

inline bool steht(A5120Machine& m, const std::string& s) {
    return k1520test::vramText(m).find(s) != std::string::npos;
}

/// `OSxxx` am Prompt: bis das neue System die Zeile @p meldung gemeldet hat und am Prompt steht.
inline void starte(A5120Machine& m, const std::string& sys, const std::string& meldung) {
    tippe(m, sys);
    ASSERT_TRUE(k1520test::runUntilVramContains(m, meldung, kStart)) << k1520test::vramLines(m);
    ASSERT_TRUE(bisPrompt(m, kStart)) << k1520test::vramLines(m);
}

/// A5120 mit Karte @p karte (nullptr = ohne) und Diskette, auf der TEST.BIN und @p sys liegen.
struct Aufbau {
    TempDisk                      disk;
    std::unique_ptr<A5120Machine> m;
    std::string                   daten;
    Aufbau(const char* tmp, const std::string& sys, const char* karte, int kbyte = 12)
        : disk(kCpa, tmp), m(std::make_unique<A5120Machine>()), daten(muster(kbyte)) {
        const std::string q = k1520test::tempPath("k1520_rfcpa_quelle.bin");
        std::ofstream(q, std::ios::binary) << daten;
        EXPECT_TRUE(aufDiskette(disk.path(), q, "TEST.BIN"));
        EXPECT_TRUE(aufDiskette(disk.path(), std::string(KARTEN_FIXTURE_DIR) + "/" + sys, sys));
        std::remove(q.c_str());
        if (karte) EXPECT_TRUE(m->installRamFloppy(karte)) << m->ramFloppyFehler();
        EXPECT_TRUE(m->mountDisk(0, disk.path(), "cpa780", false)) << m->lastError();
    }
    void kaltstart() {
        m->powerOn();
        ASSERT_TRUE(k1520test::runSmallUntilVisible(*m, "A>", kBootBudget)) << k1520test::vramLines(*m);
        ASSERT_TRUE(bisPrompt(*m, kBefehl)) << k1520test::vramLines(*m);
    }
    /// RESET und wieder bis zum Prompt des Ausgangssystems.
    void neustart() {
        k1520test::wipeVram(*m);
        m->reset();
        ASSERT_TRUE(k1520test::runSmallUntilVisible(*m, "A>", kBootBudget)) << k1520test::vramLines(*m);
        ASSERT_TRUE(bisPrompt(*m, kBefehl)) << k1520test::vramLines(*m);
    }
    /// M: beschreiben, zurueckkopieren, Bytes vergleichen.
    void rundreise() {
        ASSERT_TRUE(kommando(*m, "PIP M:=A:TEST.BIN[OV]")) << k1520test::vramLines(*m);
        ASSERT_TRUE(kommando(*m, "PIP A:ZUR.BIN=M:TEST.BIN[OV]")) << k1520test::vramLines(*m);
        ASSERT_TRUE(m->flushDisks());
        const std::string zur = vonDiskette(disk.path(), "ZUR.BIN");
        ASSERT_EQ(zur.size(), daten.size()) << zur.substr(0, 200) << k1520test::vramLines(*m);
        EXPECT_TRUE(zur == daten) << "Rueckkopie nicht bytegleich";
    }
};

}  // namespace k1520test::rfcpa
