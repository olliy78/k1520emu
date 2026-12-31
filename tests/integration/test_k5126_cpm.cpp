/**
 * @file test_k5126_cpm.cpp
 * @brief Floppy-Controller K5126 (Entwurf 55 K10) am echten Gast: CP/M 2.2 des BC25.
 *
 * Start ueber das Lade-ROM 3 des BC25 (LR314, 5,25").  Die Startdiskette ist die ausgelieferte,
 * ein EIGENBAU (`disks/a5120_bc25/`, `tools/bc25/README.md`): CCP+BDOS einer 8"-Diskette, das BIOS 3.14 aus den Quellen, FORM/PIP/STAT.
 * Tastatur K7636 (das BIOS liest den parallelen Anschluss); Zeilenende ist Taste A15 (LF).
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
#include "core/peripherals/k7636/k7636.h"
#include "tests/support/fixtures.h"
#include "tests/support/keyboard.h"
#include "tests/support/machine_run.h"

using k1520test::runCycles;
using k1520test::TempDisk;
using k1520test::typeKey;
using k1520test::typeString;

namespace {

constexpr const char* kFs = "bc25_ds80_5x1024_boot";
constexpr uint32_t kZeilenende = K7636::QK_TASTE_BASE | 0x37;   // K7636: Taste A15 = LF 0AH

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

void lauf(A5120Machine& m, int mio) { runCycles(m, mio * 1'000'000LL); }

bool bis(A5120Machine& m, const std::string& text, int mio) {
    for (int i = 0; i < mio; ++i) {
        if (bild(m).find(text) != std::string::npos) return true;
        lauf(m, 1);
    }
    return bild(m).find(text) != std::string::npos;
}

void befehl(A5120Machine& m, const std::string& s) {
    typeString(m, s);
    typeKey(m, kZeilenende);
}

std::unique_ptr<A5120Machine> maschine() {
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    A5120Machine::Config cfg;
    cfg.afs = A5120Machine::Config::Afs::K5126;
    cfg.laderom = K2526::Laderom::BC25_LR3;
    cfg.tastatur = A5120Machine::Config::Tastatur::K7636;
    return std::make_unique<A5120Machine>(cfg);
}

/// Die ausgelieferten Startdisketten (tools/bc25/build.py); nur ueber eine Kopie (TempDisk) benutzen.
constexpr const char* kFixture = A5120_LIEFERDISKETTEN "/a5120_bc25/a5120_bc25cpm_k5601_system.hfe";

}  // namespace

/**
 * @test K5126Cpm.StartVerzeichnisKopieZurueck
 * @brief Lade-ROM 3 laedt CP/M von der K5126; DIR; PIP schreibt eine Datei nach B: und zurueck,
 *        beide Fassungen sind bytegleich mit dem Original.
 */
TEST(K5126Cpm, StartVerzeichnisKopieZurueck) {
    TempDisk a = TempDisk::empty("k1520_k5126_a.hfe");
    TempDisk b = TempDisk::empty("k1520_k5126_b.hfe");
    std::ofstream(a.path(), std::ios::binary) << std::ifstream(kFixture, std::ios::binary).rdbuf();
    {
        std::string err;
        auto vol = DiskVolume::create(b.path(), kFs, "", formate(), dateisysteme(), err, "");
        ASSERT_TRUE(vol) << err;
        ASSERT_TRUE(vol->flush()) << vol->lastError();
    }
    auto mp = maschine();
    A5120Machine& m = *mp;
    ASSERT_TRUE(m.mountDisk(0, a.path(), "cpa800", false)) << m.lastError();
    ASSERT_TRUE(m.mountDisk(1, b.path(), "cpa800", false)) << m.lastError();
    m.powerOn();
    ASSERT_TRUE(bis(m, "A>", 120)) << bild(m);
    EXPECT_NE(bild(m).find("57K CP/M 2.2 with BIOS"), std::string::npos) << bild(m);
    lauf(m, 10);

    befehl(m, "DIR");
    ASSERT_TRUE(bis(m, "FORM     COM", 40)) << bild(m);
    EXPECT_NE(bild(m).find("STAT     COM"), std::string::npos) << bild(m);
    lauf(m, 10);

    befehl(m, "PIP B:=A:STAT.COM[V]");
    lauf(m, 100);
    befehl(m, "PIP A:ZURUECK.COM=B:STAT.COM[V]");
    lauf(m, 100);
    befehl(m, "DIR ZURUECK.COM");
    ASSERT_TRUE(bis(m, "ZURUECK  COM", 60)) << bild(m);
    lauf(m, 20);
    ASSERT_TRUE(m.unmountDisk(0));
    ASSERT_TRUE(m.unmountDisk(1));

    const auto soll = inhalt(BC25_INHALT_DIR "/STAT.COM");
    const std::pair<const TempDisk*, const char*> ziele[] = {{&b, "STAT.COM"}, {&a, "ZURUECK.COM"}};
    for (const auto& [disk, name] : ziele) {
        std::string err;
        auto vol = DiskVolume::open(disk->path(), kFs, formate(), dateisysteme(), err, true);
        ASSERT_TRUE(vol) << err;
        TempDisk z = TempDisk::empty("k1520_k5126_zurueck.com");
        FileRef ref;
        ref.name = name;
        ASSERT_TRUE(vol->extract(ref, z.path(), TransferOptions{})) << name << ": " << vol->lastError();
        EXPECT_EQ(inhalt(z.path()), soll) << name;
    }
}

/**
 * @test K5126Cpm.FormatierenUndBeschreiben
 * @brief FORM.COM des BC25 formatiert eine LEERdiskette in B: (1024 B, doppelseitig, alle 160
 *        Spuren, U8272 Format Track ueber den 8257); danach geht eine Datei bytegleich hinueber.
 *
 * FORM verlangt am Interleave fest CR (0DH); die K7636 hat keinen solchen Code, und das BIOS
 * uebersetzt ET1 (FFH) nicht [?: welche Tastatur das BC25 hatte, ist nicht belegt].  Deshalb
 * vergleicht die TESTKOPIE von FORM.COM dort mit LF (ein Byte, 0DH -> 0AH bei Adresse 0308H);
 * am Formatierweg aendert das nichts.
 */
TEST(K5126Cpm, FormatierenUndBeschreiben) {
    TempDisk a = TempDisk::empty("k1520_k5126_fa.hfe");
    TempDisk b = TempDisk::empty("k1520_k5126_fb.hfe");
    TempDisk formt = TempDisk::empty("k1520_k5126_formt.com");
    std::ofstream(a.path(), std::ios::binary) << std::ifstream(kFixture, std::ios::binary).rdbuf();
    {
        auto f = inhalt(BC25_INHALT_DIR "/FORM.COM");
        ASSERT_GT(f.size(), 0x20Bu);
        ASSERT_EQ(static_cast<uint8_t>(f[0x20A]), 0xFE);   // cp 0dh
        ASSERT_EQ(static_cast<uint8_t>(f[0x20B]), 0x0D);
        f[0x20B] = 0x0A;
        std::ofstream(formt.path(), std::ios::binary).write(f.data(), static_cast<std::streamsize>(f.size()));
        std::string err;
        auto vol = DiskVolume::open(a.path(), kFs, formate(), dateisysteme(), err, false);
        ASSERT_TRUE(vol) << err;
        FileRef ref;
        ref.name = "FORMT.COM";
        ASSERT_TRUE(vol->insert(formt.path(), ref, TransferOptions{})) << vol->lastError();
        ASSERT_TRUE(vol->flush()) << vol->lastError();
    }
    auto mp = maschine();
    A5120Machine& m = *mp;
    ASSERT_TRUE(m.mountDisk(0, a.path(), "cpa800", false)) << m.lastError();
    ASSERT_TRUE(m.createDisk(1, b.path(), "", false)) << m.lastError();   // echte Leerdiskette
    m.powerOn();
    ASSERT_TRUE(bis(m, "A>", 120)) << bild(m);
    lauf(m, 10);

    befehl(m, "FORMT");
    ASSERT_TRUE(bis(m, "F O R M A T", 40)) << bild(m);
    lauf(m, 10);
    typeString(m, "B");
    ASSERT_TRUE(bis(m, "DD 1024 double sided", 40)) << bild(m);
    lauf(m, 10);
    const std::string s = bild(m);
    const size_t p = s.find(" - DD 1024 double sided");
    ASSERT_NE(p, std::string::npos) << s;
    typeString(m, std::string(1, s[p - 1]));
    ASSERT_TRUE(bis(m, "INTERLEAVE", 40)) << bild(m);
    lauf(m, 5);
    typeKey(m, kZeilenende);
    ASSERT_TRUE(bis(m, "PLACE DISK", 40)) << bild(m);
    lauf(m, 5);
    typeKey(m, kZeilenende);
    ASSERT_TRUE(bis(m, "(y/n)", 40)) << bild(m);
    lauf(m, 5);
    typeString(m, "y");
    ASSERT_TRUE(bis(m, "ONCE MORE", 900)) << bild(m);
    EXPECT_NE(bild(m).find("BAD TRACKS"), std::string::npos) << bild(m);
    EXPECT_NE(bild(m).find("- NO -"), std::string::npos) << bild(m);
    lauf(m, 5);
    typeString(m, "n");
    lauf(m, 40);

    // Alle 160 Spuren tragen 5 Sektoren zu 1024 B mit den Kennungen 1..5.
    ASSERT_TRUE(m.unmountDisk(1));
    {
        auto img = DiskImage::open(b.path(), std::nullopt, true);
        ASSERT_TRUE(img);
        int gute = 0;
        for (int zyl = 0; zyl < 80; ++zyl)
            for (int kopf = 0; kopf < 2; ++kopf) {
                const auto sek = TrackCodec::parseTrack(img->medium().peek(zyl, kopf));
                bool ok = sek.size() == 5;
                for (const auto& x : sek) ok = ok && x.data.size() == 1024u && x.id >= 1 && x.id <= 5 && x.data_crc_ok;
                gute += ok ? 1 : 0;
            }
        EXPECT_EQ(gute, 160);
    }

    ASSERT_TRUE(m.mountDisk(1, b.path(), "cpa800", false)) << m.lastError();
    typeKey(m, 3);                     lauf(m, 30);      // ^C: Disketten neu anmelden
    befehl(m, "PIP B:=A:PIP.COM[V]");  lauf(m, 150);
    befehl(m, "DIR B:");
    ASSERT_TRUE(bis(m, "PIP      COM", 40)) << bild(m);
    lauf(m, 20);
    ASSERT_TRUE(m.unmountDisk(1));
    std::string err;
    auto vol = DiskVolume::open(b.path(), kFs, formate(), dateisysteme(), err, true);
    ASSERT_TRUE(vol) << err;
    TempDisk z = TempDisk::empty("k1520_k5126_fz.com");
    FileRef ref;
    ref.name = "PIP.COM";
    ASSERT_TRUE(vol->extract(ref, z.path(), TransferOptions{})) << vol->lastError();
    EXPECT_EQ(inhalt(z.path()), inhalt(BC25_INHALT_DIR "/PIP.COM"));
}

/**
 * @test K5126Cpm.AchtZollStartUndKopie
 * @brief Lade-ROM 1 (8") an der K5126 mit zwei 8"-Laufwerken (MF6400-DS): Zylinder 0 FM und MFM,
 *        Daten 16 x 512; DIR, eine Datei nach B: und bytegleich.
 */
TEST(K5126Cpm, AchtZollStartUndKopie) {
    constexpr const char* kFs8 = "bc25_ds81_16x512_boot";
    TempDisk a = TempDisk::empty("k1520_k5126_8a.hfe");
    TempDisk b = TempDisk::empty("k1520_k5126_8b.hfe");
    std::ofstream(a.path(), std::ios::binary)
        << std::ifstream(A5120_LIEFERDISKETTEN "/a5120_bc25/a5120_bc25cpm_mf6400ds_system.hfe",
                        std::ios::binary).rdbuf();
    {
        std::string err;
        auto vol = DiskVolume::create(b.path(), kFs8, "", formate(), dateisysteme(), err, "");
        ASSERT_TRUE(vol) << err;
        ASSERT_TRUE(vol->flush()) << vol->lastError();
    }
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    A5120Machine::Config cfg;
    cfg.afs = A5120Machine::Config::Afs::K5126;
    cfg.laderom = K2526::Laderom::BC25_LR1;
    cfg.tastatur = A5120Machine::Config::Tastatur::K7636;
    cfg.drive_profiles = {"MF6400-DS", "MF6400-DS", "none", "none"};
    auto mp = std::make_unique<A5120Machine>(cfg);
    A5120Machine& m = *mp;
    ASSERT_TRUE(m.mountDisk(0, a.path(), "ds81_1t26x128fm-1t26x256-16x512", false)) << m.lastError();
    ASSERT_TRUE(m.mountDisk(1, b.path(), "ds81_1t26x128fm-1t26x256-16x512", false)) << m.lastError();
    m.powerOn();
    ASSERT_TRUE(bis(m, "A>", 160)) << bild(m);
    EXPECT_NE(bild(m).find("57K CP/M 2.2 with BIOS 1.14"), std::string::npos) << bild(m);
    lauf(m, 10);
    befehl(m, "DIR");
    ASSERT_TRUE(bis(m, "FORM     COM", 40)) << bild(m);
    lauf(m, 10);
    befehl(m, "PIP B:=A:STAT.COM[V]");
    lauf(m, 100);
    befehl(m, "DIR B:");
    ASSERT_TRUE(bis(m, "STAT     COM", 60)) << bild(m);
    lauf(m, 20);
    ASSERT_TRUE(m.unmountDisk(1));
    std::string err;
    auto vol = DiskVolume::open(b.path(), kFs8, formate(), dateisysteme(), err, true);
    ASSERT_TRUE(vol) << err;
    TempDisk z = TempDisk::empty("k1520_k5126_8z.com");
    FileRef ref;
    ref.name = "STAT.COM";
    ASSERT_TRUE(vol->extract(ref, z.path(), TransferOptions{})) << vol->lastError();
    EXPECT_EQ(inhalt(z.path()), inhalt(BC25_INHALT_DIR "/STAT.COM"));
}

/**
 * @test K5126Maschine.PortkonflikteUndSavestate
 * @brief Die DMA belegt 60H-6FH: GIDE und Soundkarte dort werden mit Meldung abgewiesen.  Ein
 *        Zwischenstand mit K5126 laedt in eine K5126-Maschine (CP/M arbeitet weiter), ein Stand
 *        ohne die Karte laedt ebenfalls.
 */
TEST(K5126Maschine, PortkonflikteUndSavestate) {
    TempDisk a = TempDisk::empty("k1520_k5126_sa.hfe");
    std::ofstream(a.path(), std::ios::binary) << std::ifstream(kFixture, std::ios::binary).rdbuf();
    auto mp = maschine();
    A5120Machine& m = *mp;
    k1520::Gide::Config gide;
    gide.basis = 0x60;
    EXPECT_FALSE(m.installGide(gide));
    EXPECT_NE(m.gideFehler().find("belegt (K5126)"), std::string::npos) << m.gideFehler();   // 64H
    k1520::SoundK1520::Config ton;
    ton.basis = 0x60;
    EXPECT_FALSE(m.installSound(ton));
    EXPECT_NE(m.soundFehler().find("60H"), std::string::npos) << m.soundFehler();

    ASSERT_TRUE(m.mountDisk(0, a.path(), "cpa800", false)) << m.lastError();
    m.powerOn();
    ASSERT_TRUE(bis(m, "A>", 120)) << bild(m);
    lauf(m, 10);
    TempDisk stand = TempDisk::empty("k1520_k5126.state");
    ASSERT_TRUE(m.saveState(stand.path()));

    auto zp = maschine();
    A5120Machine& z = *zp;
    ASSERT_TRUE(z.mountDisk(0, a.path(), "cpa800", false)) << z.lastError();
    z.powerOn();
    ASSERT_TRUE(z.loadState(stand.path())) << z.stateError();
    // Die Tastatur steht nicht im Zwischenstand (K7636, auch ohne diese Karte): die frisch
    // eingeschaltete liefert erst ihr Typzeichen - eine Leerzeile raeumt es ab.
    lauf(z, 5);
    typeKey(z, kZeilenende);
    lauf(z, 10);
    befehl(z, "DIR");
    EXPECT_TRUE(bis(z, "STAT     COM", 40)) << bild(z);

    // Stand einer K5122-Maschine (ohne Karte) laedt in die K5126-Maschine.
    k1520::logging::Logger::instance().setBaseLevel(k1520::logging::Level::ERROR);
    A5120Machine alt{A5120Machine::Config{}};
    alt.powerOn();
    lauf(alt, 1);
    TempDisk ohne = TempDisk::empty("k1520_k5122.state");
    ASSERT_TRUE(alt.saveState(ohne.path()));
    EXPECT_TRUE(z.loadState(ohne.path())) << z.stateError();
}
