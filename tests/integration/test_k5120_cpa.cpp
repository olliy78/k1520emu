/**
 * @file test_k5120_cpa.cpp
 * @brief AFS K5120 (Bauart der K5122, Entwurf 55 K6) am echten CP/A.
 *
 * `tests/fixtures/karten/OSK5120.COM` ist das CP/A mit `fdc = k5120`; die Startdiskette entsteht wie
 * in `tests/fixtures/karten/README.md` beschrieben (DiskTool-Bibliothek, `bootsec.bin`).
 */
#include <gtest/gtest.h>

#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "core/filesystem/disk_volume.h"
#include "core/filesystem/fs_catalog.h"
#include "core/logger.h"
#include "core/machines/a5120/a5120.h"
#include "core/peripherals/floppy_drive/disk_image.h"
#include "core/peripherals/floppy_drive/format_catalog.h"
#include "core/peripherals/floppy_drive/track_codec.h"
#include "tests/support/fixtures.h"
#include "tests/support/keyboard.h"
#include "tests/support/machine_run.h"

using k1520test::runCycles;
using k1520test::runSmallUntilVisible;
using k1520test::TempDisk;
using k1520test::typeKey;
using k1520test::typeString;

namespace {

constexpr long long kBoot = 120'000'000;
constexpr const char* kBootFs = "cpa_ds80_5x1024_boot";

std::string bild(A5120Machine& m) {
    std::string b;
    for (int r = 0; r < 24; ++r) {
        for (int c = 0; c < 80; ++c) {
            const uint8_t z = m.screenChar(c, r) & 0x7F;
            b.push_back(z >= 0x20 && z < 0x7F ? static_cast<char>(z) : ' ');
        }
        b.push_back('\n');
    }
    return b;
}

const FormatCatalog& formate() {
    static std::string f;
    static const FormatCatalog k = FormatCatalog::loadDefault(&f);
    return k;
}
const FsCatalog& dateisysteme() {
    static std::string f;
    static const FsCatalog k = FsCatalog::loadDefault(formate(), &f);
    return k;
}

std::vector<char> inhalt(const std::string& pfad) {
    std::ifstream f(pfad, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

/// Zeile eintippen und abschicken.
void befehl(A5120Machine& m, const std::string& s) {
    typeString(m, s);
    typeKey(m, k1520test::QK_RETURN);
}

/// @p mio Millionen Takte laufen lassen.
void lauf(A5120Machine& m, int mio) { runCycles(m, mio * 1'000'000LL); }

/// Bis @p text sichtbar ist (bis @p mio Millionen Takte).
bool bis(A5120Machine& m, const std::string& text, int mio) {
    for (int i = 0; i < mio; ++i) {
        if (bild(m).find(text) != std::string::npos) return true;
        lauf(m, 1);
    }
    return bild(m).find(text) != std::string::npos;
}

std::unique_ptr<A5120Machine> maschine(A5120Machine::Config::Afs afs) {
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    A5120Machine::Config cfg;
    cfg.afs = afs;
    return std::make_unique<A5120Machine>(cfg);
}

}  // namespace

/**
 * @test K5120Cpa.StartFormatSchreibenLesen
 * @brief CP/A fuer die K5120 bootet auf der K5120; FORMAT.COM formatiert B: (Spur 0-2, mit
 *        Vergleichslesen); eine Datei geht auf eine zweite Diskette in B: und bytegleich zurueck.
 */
TEST(K5120Cpa, StartFormatSchreibenLesen) {
    const std::string fx = KARTEN_FIXTURE_DIR, inh = CPA_INHALT_DIR;
    TempDisk a = TempDisk::empty("k1520_k5120_a.hfe");
    TempDisk b = TempDisk::empty("k1520_k5120_b.hfe");
    TempDisk c = TempDisk::empty("k1520_k5120_c.hfe");
    TempDisk os = TempDisk::empty("k1520_k5120_os.com");
    {
        std::ofstream(os.path(), std::ios::binary)
            << std::ifstream(fx + "/OSK5120.COM", std::ios::binary).rdbuf();
        std::string err;
        auto vol = DiskVolume::create(a.path(), kBootFs, "", formate(), dateisysteme(), err,
                                      fx + "/bootsec.bin");
        ASSERT_TRUE(vol) << err;
        const std::pair<std::string, std::string> dateien[] = {
            {os.path(), "@OS.COM"}, {inh + "/PIP.COM", "PIP.COM"},
            {inh + "/FORMAT.COM", "FORMAT.COM"}};
        for (const auto& [host, name] : dateien) {
            FileRef ref;
            ref.name = name;
            ASSERT_TRUE(vol->insert(host, ref, TransferOptions{})) << name << ": " << vol->lastError();
        }
        ASSERT_TRUE(vol->flush()) << vol->lastError();
    }

    auto mp = maschine(A5120Machine::Config::Afs::K5120);
    A5120Machine& m = *mp;
    ASSERT_EQ(m.afs(), A5120Machine::Config::Afs::K5120);
    ASSERT_TRUE(m.mountDisk(0, a.path(), "cpa800", false)) << m.lastError();
    ASSERT_TRUE(m.createDisk(1, b.path(), "", false)) << m.lastError();   // echte Leerdiskette
    m.powerOn();
    ASSERT_TRUE(runSmallUntilVisible(m, "A>", kBoot)) << bild(m);
    lauf(m, 20);

    // FORMAT.COM wie tests/system/drivers/format_all.py: Laufwerk B, Verify, 800K, Spur 0-2.
    befehl(m, "FORMAT");                lauf(m, 30);
    typeKey(m, k1520test::QK_RETURN);   lauf(m, 6);      // Funktion 0
    befehl(m, "B");                     lauf(m, 10);     // Laufwerk + Einlegen
    typeKey(m, k1520test::QK_RETURN);   lauf(m, 8);      // Vergleichslesen ja
    for (const char* t : {"X", "Y", "H"}) { typeString(m, t); lauf(m, 4); }
    typeKey(m, k1520test::QK_RETURN);   lauf(m, 5);      // von Spur 0
    befehl(m, "2");                     lauf(m, 6);      // bis Spur 2
    typeString(m, "j");
    ASSERT_TRUE(bis(m, "FORMATIEREN beendet", 600)) << bild(m);
    EXPECT_EQ(bild(m).find("DEFEKT"), std::string::npos) << bild(m);
    typeString(m, "n");                 lauf(m, 20);
    typeString(m, "n");                 lauf(m, 30);


    // Die frisch formatierten Spuren stehen auf der Diskette: Spur 0-2 (Zyl. 0 beide Seiten,
    // Zyl. 1 Seite 0) mit je 5 x 1024 B, dahinter leer.
    ASSERT_TRUE(m.unmountDisk(1));
    {
        auto img = DiskImage::open(b.path(), std::nullopt, true);
        ASSERT_TRUE(img);
        for (auto [zyl, kopf] : {std::pair{0, 0}, {0, 1}, {1, 0}}) {
            const auto sek = TrackCodec::parseTrack(img->medium().peek(zyl, kopf));
            EXPECT_EQ(sek.size(), 5u) << zyl << "/" << kopf;
            if (!sek.empty()) EXPECT_EQ(sek.front().data.size(), 1024u);
        }
        EXPECT_TRUE(TrackCodec::parseTrack(img->medium().peek(2, 0)).empty());
    }

    // Schreiben und Zuruecklesen auf einer vollstaendig formatierten Diskette (das BIOS
    // verlangt fuer die Formaterkennung mehr als drei Spuren).
    ASSERT_TRUE(m.createDisk(1, c.path(), "cpa800", false)) << m.lastError();
    typeKey(m, 3);                      lauf(m, 30);     // ^C: Disketten neu anmelden
    befehl(m, "PIP B:=A:PIP.COM[V]");   lauf(m, 100);
    befehl(m, "PIP A:ZURUECK.COM=B:PIP.COM[V]"); lauf(m, 150);
    befehl(m, "DIR ZURUECK.COM");
    ASSERT_TRUE(bis(m, "ZURUECK  COM", 60)) << bild(m);
    lauf(m, 20);
    ASSERT_TRUE(m.unmountDisk(0));
    ASSERT_TRUE(m.unmountDisk(1));

    std::string err;
    auto vol = DiskVolume::open(a.path(), kBootFs, formate(), dateisysteme(), err, true);
    ASSERT_TRUE(vol) << err;
    TempDisk zurueck = TempDisk::empty("k1520_k5120_zurueck.com");
    FileRef ref;
    ref.name = "ZURUECK.COM";
    ASSERT_TRUE(vol->extract(ref, zurueck.path(), TransferOptions{})) << vol->lastError();
    EXPECT_EQ(inhalt(zurueck.path()), inhalt(inh + "/PIP.COM"));
}

/**
 * @test K5120Cpa.DasK5122SystemLaeuftAuchAufDerK5120
 * @brief Das gewoehnliche CP/A (K5122-Treiber, /HF = 1) startet unveraendert auf der K5120.
 */
TEST(K5120Cpa, DasK5122SystemLaeuftAuchAufDerK5120) {
    TempDisk disk("cpa_cpa780_k5601_noclock.img", "k1520_k5120_norm.img");
    auto mp = maschine(A5120Machine::Config::Afs::K5120);
    A5120Machine& m = *mp;
    ASSERT_TRUE(m.mountDisk(0, disk.path(), "cpa780", false)) << m.lastError();
    m.powerOn();
    ASSERT_TRUE(runSmallUntilVisible(m, "A>", kBoot)) << bild(m);
    lauf(m, 20);
    befehl(m, "DIR");
    EXPECT_TRUE(bis(m, "A: ", 60)) << bild(m);
}
