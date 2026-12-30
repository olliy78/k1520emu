/**
 * @file test_dsy5_cpa.cpp
 * @brief Bildschirmkarte DSY5 am echten CP/A-Treiber (doc/design/55_k1520_karten.md K5).
 *
 * `tests/fixtures/karten/OSDSY5.COM` (CP/A mit `crt = dsy5`) wird vom Prompt einer Kopie der
 * CP/A-Systemdiskette (ohne Uhrabfrage) aus gestartet.  Der Treiber bildet den Kursor ueber Bit 7 und schreibt
 * inversen Text (Steuerzeichen 84H..87H) mit gesetztem Bit 7 in den Bildspeicher.
 */
#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "core/filesystem/disk_volume.h"
#include "core/filesystem/fs_catalog.h"
#include "core/logger.h"
#include "core/machines/a5120/a5120.h"
#include "core/peripherals/floppy_drive/format_catalog.h"
#include "tests/support/fixtures.h"
#include "tests/support/keyboard.h"
#include "tests/support/machine_run.h"

using k1520test::runSmallUntilVisible;
using k1520test::TempDisk;
using k1520test::typeKey;
using k1520test::typeString;

namespace {

constexpr long long kBoot = 120'000'000;

/// Sichtbares Bild (80x24) als Text, Bit 7 ausgeblendet.
std::string zeile(A5120Machine& m, int row) {
    std::string z;
    for (int col = 0; col < 80; ++col) {
        const uint8_t c = m.screenChar(col, row) & 0x7F;
        z.push_back(c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ');
    }
    return z;
}

std::string bild(A5120Machine& m) {
    std::string b;
    for (int r = 0; r < 24; ++r) b += zeile(m, r) + "\n";
    return b;
}

/// Alle Zellen mit gesetztem Bit 7 als (Spalte, Zeile).
std::vector<std::pair<int, int>> inverse(A5120Machine& m) {
    std::vector<std::pair<int, int>> v;
    for (int r = 0; r < 24; ++r)
        for (int c = 0; c < 80; ++c)
            if (m.screenChar(c, r) & 0x80) v.push_back({c, r});
    return v;
}

/// Die Zeile, die mit dem Prompt `A>` beginnt (letzte); -1 ohne.
int promptZeile(A5120Machine& m) {
    for (int r = 23; r >= 0; --r)
        if (zeile(m, r).compare(0, 2, "A>") == 0) return r;
    return -1;
}

/// Bis der Kursor (einzige inverse Zelle) in der Prompt-Zeile in Spalte @p col steht und bleibt.
bool bisKursor(A5120Machine& m, int col, long long frist) {
    int ruhig = 0;
    for (long long d = 0; d < frist; d += 100'000) {
        k1520test::runCycles(m, 100'000);
        const auto v = inverse(m);
        const bool passt = v.size() == 1 && v[0].first == col && v[0].second == promptZeile(m);
        ruhig = passt ? ruhig + 1 : 0;
        if (ruhig >= 20) return true;
    }
    return false;
}

/// Zelle im Bildpuffer (8x12).
std::vector<uint8_t> pixel(A5120Machine& m, int col, int row) {
    std::vector<uint8_t> z;
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 8; ++x)
            z.push_back(m.framebuffer()[(row * 12 + y) * 640 + col * 8 + x]);
    return z;
}

::testing::AssertionResult aufDiskette(const std::string& pfad, const std::string& host,
                                       const std::string& name) {
    std::string f, err;
    static const FormatCatalog fk = FormatCatalog::loadDefault(&f);
    static const FsCatalog     fs = FsCatalog::loadDefault(fk, &f);
    auto vol = DiskVolume::open(pfad, "cpa_ds80_5x1024_boot", fk, fs, err, /*read_only=*/false);
    if (!vol) return ::testing::AssertionFailure() << err;
    FileRef ref;
    ref.name = name;
    if (!vol->insert(host, ref, TransferOptions{}))
        return ::testing::AssertionFailure() << vol->lastError();
    if (!vol->flush()) return ::testing::AssertionFailure() << vol->lastError();
    return ::testing::AssertionSuccess();
}

}  // namespace

/**
 * @test Dsy5Cpa.BannerKursorUndInverserText
 * @brief OSDSY5 meldet sich, der Kursor ist genau ein inverses Zeichen und wandert beim
 *        Tippen; 87H..84H erzeugen inversen Text, nur dort.
 */
TEST(Dsy5Cpa, BannerKursorUndInverserText) {
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    TempDisk disk("cpa_cpa780_k5601_noclock.img", "k1520_dsy5.img");
    ASSERT_TRUE(aufDiskette(disk.path(), std::string(KARTEN_FIXTURE_DIR) + "/OSDSY5.COM",
                            "OSDSY5.COM"));
    // INV.COM: BDOS 9 gibt "x" 87H "INVERS" 84H "y" CR LF aus, dann RET.
    TempDisk com = TempDisk::empty("k1520_dsy5_INV.COM");
    {
        const std::string prog("\x0E\x09\x11\x09\x01\xCD\x05\x00\xC9"
                               "x\x87INVERS\x84y\r\n$", 9 + 13);
        std::ofstream(com.path(), std::ios::binary).write(prog.data(), std::streamsize(prog.size()));
    }
    ASSERT_TRUE(aufDiskette(disk.path(), com.path(), "INV.COM"));

    A5120Machine::Config cfg;
    cfg.bildschirm = A5120Machine::Config::Bildschirm::DSY5;
    auto mp = std::make_unique<A5120Machine>(cfg);
    A5120Machine& m = *mp;
    ASSERT_TRUE(m.mountDisk(0, disk.path(), "cpa780", false)) << m.lastError();
    m.powerOn();
    ASSERT_TRUE(runSmallUntilVisible(m, "A>", kBoot)) << bild(m);
    k1520test::runCycles(m, 20'000'000);

    typeString(m, "OSDSY5");
    typeKey(m, k1520test::QK_RETURN);
    // Neustart des nachgeladenen Systems abwarten: Autostart DIR, dann Prompt mit Kursor.
    ASSERT_TRUE(bisKursor(m, 2, kBoot)) << bild(m) << "inverse Zellen: " << inverse(m).size();
    ASSERT_NE(bild(m).find("CP/A"), std::string::npos) << bild(m);

    // Kursor = invertiertes Leerfeld (ganze Zelle hell), Nachbar dunkel.
    int z = promptZeile(m);
    EXPECT_EQ(pixel(m, 2, z), std::vector<uint8_t>(96, 0xFF));
    EXPECT_EQ(pixel(m, 3, z), std::vector<uint8_t>(96, 0x00));

    typeString(m, "inv");
    ASSERT_TRUE(bisKursor(m, 5, kBoot)) << bild(m) << "inverse Zellen: " << inverse(m).size();
    EXPECT_EQ(pixel(m, 5, promptZeile(m)), std::vector<uint8_t>(96, 0xFF));

    typeKey(m, k1520test::QK_RETURN);
    // Inverser Text ist fuer die Suche des Testgeruests unsichtbar (Bit 7) — hier selbst warten.
    for (long long d = 0; d < kBoot && bild(m).find("INVERS") == std::string::npos; d += 100'000)
        k1520test::runCycles(m, 100'000);
    k1520test::runCycles(m, 20'000'000);
    ASSERT_GE(promptZeile(m), 1) << bild(m);
    // Die Ausgabezeile: "x", Platzhalter 87H (normal), "INVERS" + Platzhalter 84H, "y".
    int r = -1;
    for (int i = 0; i < 24; ++i)
        if (zeile(m, i).compare(0, 1, "x") == 0 && zeile(m, i).find("INVERS") == 2) r = i;
    ASSERT_GE(r, 0) << bild(m);
    std::string attr;
    for (int c = 0; c < 12; ++c) attr += (m.screenChar(c, r) & 0x80) ? '1' : '0';
    EXPECT_EQ(attr, "001111110000") << bild(m);

    // Pixel: inverses "I" ist genau das Komplement eines normalen "I" desselben Generators.
    K1520Bus bus;
    K7024 vorlage(bus);
    vorlage.vramWrite(0, 0, 'I');
    std::vector<uint8_t> soll;
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 8; ++x) soll.push_back(vorlage.getFramebuffer()[y * 640 + x] ^ 0xFF);
    EXPECT_EQ(pixel(m, 2, r), soll);
}
