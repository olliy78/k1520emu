/**
 * @file test_k8915_hdc.cpp
 * @brief K8915 mit Festplatte (Entwurf 55a, AP K12): SCPX 8915 BIOS 8.3 und INTE12 auf dem echten Gast.
 *
 * Diskette ist die ausgelieferte Nachbildung `disks/k8915_scpx8915/k8915_scpx8915_83_hd_system.hfe`
 * (immer als Kopie, der Emulator schreibt zurueck); ihr Autostart `prinst` endet am Prompt.
 */
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/filesystem/disk_volume.h"
#include "core/filesystem/fs_catalog.h"
#include "core/machines/k8915/k8915.h"
#include "core/peripherals/floppy_drive/format_catalog.h"
#include "tests/support/screen.h"
#include "tests/support/temp_path.h"

#ifndef K8915_HD_DISKETTE
#error "K8915_HD_DISKETTE fehlt - k1520_add_test(... DEFS)"
#endif

using k1520test::vramLines;
using k1520test::vramText;
namespace fs = std::filesystem;

namespace {

constexpr int      kSchritt = 100'000;
constexpr uint32_t kReturn = 0x01000004, kEsc = 0x01000000;

struct Temp {
    std::string pfad;
    explicit Temp(const std::string& name) : pfad(k1520test::tempPath("k1520_hdc_" + name)) {
        std::error_code ec;
        fs::remove(pfad, ec);
    }
    ~Temp() {
        std::error_code ec;
        fs::remove(pfad, ec);
        fs::remove(pfad + ".lock", ec);
    }
};

struct Diskette : Temp {
    Diskette() : Temp("a.hfe") { fs::copy_file(K8915_HD_DISKETTE, pfad); }
    /// Datei von der Diskette holen (ausserhalb des Emulators).
    std::string hole(const std::string& name) const {
        std::string f, err;
        const FormatCatalog formate = FormatCatalog::loadDefault(&f);
        const FsCatalog     katalog = FsCatalog::loadDefault(formate, &f);
        auto vol = DiskVolume::open(pfad, "", formate, katalog, err);
        EXPECT_TRUE(vol) << err;
        if (!vol) return {};
        Temp ziel("aus_" + name);
        EXPECT_TRUE(vol->extract(FileRef{0, name}, ziel.pfad, TransferOptions{})) << name << " " << vol->lastError();
        std::ifstream in(ziel.pfad, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }
};

std::string letzteZeile(K8915Machine& m) {
    const std::string t = vramText(m);
    std::string letzte;
    for (size_t z = 0; z + 80 <= t.size(); z += 80) {
        std::string zeile = t.substr(z, 80);
        while (!zeile.empty() && (zeile.back() == ' ' || zeile.back() == '\0')) zeile.pop_back();
        if (!zeile.empty()) letzte = zeile;
    }
    return letzte;
}

bool bis(K8915Machine& m, const std::string& text, long long frist) {
    for (long long t = 0; t < frist; t += m.run(kSchritt))
        if (vramText(m).find(text) != std::string::npos) return true;
    return false;
}

/// Kommando tippen und bis zum naechsten Prompt laufen.
bool befehl(K8915Machine& m, const std::string& cmd, long long frist = 900'000'000) {
    for (char c : cmd) m.keyboard().sendeZeichen(static_cast<uint8_t>(c));
    m.keyboard().sendeZeichen(0x0D);
    bool echo = false;
    for (long long t = 0; t < frist; t += m.run(kSchritt)) {
        const bool prompt = letzteZeile(m) == "A>";
        echo = echo || !prompt;
        if (echo && prompt && !m.keyboard().sendetNoch()) return true;   // F150H (Puffer der V5.3) gilt fuer 8.3 nicht
    }
    return false;
}

/// Die letzte Kommandoausgabe (ab dem letzten "A>kommando").
std::string ausgabe(K8915Machine& m, const std::string& cmd) {
    const std::string t = vramText(m);
    const size_t p = t.rfind("A>" + cmd);
    return p == std::string::npos ? std::string() : t.substr(p);
}

void starte(K8915Machine& m, const Diskette& d) {
    ASSERT_TRUE(m.mountDisk(0, d.pfad, "cpa800", false)) << m.lastError();
    m.powerOn();
    ASSERT_TRUE(bis(m, "Disk on A: ready", 100'000'000)) << vramLines(m);
    m.keyboard().sendeZeichen(0x0D);
    ASSERT_TRUE(bis(m, "INIT: 7FH", 200'000'000)) << "Autostart prinst\n" << vramLines(m);
    for (long long t = 0; t < 30'000'000 && letzteZeile(m) != "A>"; t += m.run(kSchritt)) {}
    ASSERT_EQ(letzteZeile(m), "A>") << vramLines(m);
}

void taste(K8915Machine& m, uint32_t k) {
    m.keyPress(k, false, false);
    m.run(150'000);
    m.keyRelease(k);
    m.run(3'000'000);
}

std::string lies(const std::string& pfad, uint64_t offset, size_t n) {
    std::ifstream in(pfad, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(offset));
    std::string s(n, '\0');
    in.read(&s[0], static_cast<std::streamsize>(n));
    return s;
}

/**
 * Datei NAME aus dem Abbild des Laufwerks ab Spur @p spur_ab holen (Verzeichnis am Laufwerksanfang,
 * 16-K-Bloecke zu 32 Sektoren, 16-Bit-Blocknummern): prueft die Abbildung Spur -> Zylinder/Kopf.
 */
std::string ausPlatte(const std::string& abbild, unsigned spur_ab, const std::string& name11, size_t laenge) {
    const uint64_t start = uint64_t(spur_ab) * 17 * 512;
    const std::string dir = lies(abbild, start, 16384);
    for (size_t e = 0; e + 32 <= dir.size(); e += 32) {
        if (dir[e] != 0 || dir.compare(e + 1, 11, name11) != 0) continue;
        std::string daten;
        for (int i = 0; i < 8 && daten.size() < laenge; ++i) {
            const unsigned b = uint8_t(dir[e + 16 + 2 * i]) | uint8_t(dir[e + 17 + 2 * i]) << 8;
            if (b) daten += lies(abbild, start + uint64_t(b) * 16384, 16384);
        }
        daten.resize(laenge);
        return daten;
    }
    return "nicht im Verzeichnis";
}

void neuePlatte(const std::string& pfad, uint16_t zyl, bool formatiert) {
    std::string f;
    ASSERT_TRUE(k1520::Hdc8767::abbildAnlegen(pfad, zyl, formatiert, &f)) << f;
}

}  // namespace

TEST(K8915Hdc, OhneKarteMeldetDerZugriffAufFBadSector) {
    Diskette d;
    K8915Machine m;
    ASSERT_NO_FATAL_FAILURE(starte(m, d));
    for (char c : std::string("dir f:")) m.keyboard().sendeZeichen(static_cast<uint8_t>(c));
    m.keyboard().sendeZeichen(0x0D);
    EXPECT_TRUE(bis(m, "SCPX ERR ON F: BAD SECTOR", 100'000'000)) << vramLines(m);
}

TEST(K8915Hdc, PortkonflikteInBeidenReihenfolgen) {
    k1520::Gide::Config gide;       gide.basis = 0x70;    // Tore 74H..7FH
    k1520::SoundK1520::Config ton;  ton.basis = 0x70;
    k1520::GunUsb::Config usb;      usb.basis = 0x70;
    k1520::GunNet::Config netz;     netz.basis = 0x70;

    { K8915Machine m; ASSERT_TRUE(m.installGide(gide)) << m.gideFehler();
      EXPECT_FALSE(m.installHdc("")); EXPECT_NE(m.hdcFehler().find("belegt"), std::string::npos); }
    { K8915Machine m; ASSERT_TRUE(m.installSound(ton)) << m.soundFehler(); EXPECT_FALSE(m.installHdc("")); }
    { K8915Machine m; ASSERT_TRUE(m.installGunUsb(usb)) << m.gunUsbFehler(); EXPECT_FALSE(m.installHdc("")); }
    { K8915Machine m; ASSERT_TRUE(m.installGunNet(netz)) << m.gunNetFehler(); EXPECT_FALSE(m.installHdc("")); }

    { K8915Machine m; ASSERT_TRUE(m.installHdc("")); EXPECT_FALSE(m.installGide(gide)); EXPECT_NE(m.gideFehler().find("belegt"), std::string::npos) << m.gideFehler(); }
    { K8915Machine m; ASSERT_TRUE(m.installHdc("")); EXPECT_FALSE(m.installSound(ton)); }
    { K8915Machine m; ASSERT_TRUE(m.installHdc("")); EXPECT_FALSE(m.installGunUsb(usb)); }
    { K8915Machine m; ASSERT_TRUE(m.installHdc("")); EXPECT_FALSE(m.installGunNet(netz)); }
    // Die K5020 (D0H) stoert nicht.
    { K8915Machine m; ASSERT_TRUE(m.installK5020()); EXPECT_TRUE(m.installHdc("")) << m.hdcFehler(); }
}

TEST(K8915Hdc, KarteNurAmV3UndNurVorDemLauf) {
    K8915Machine::Config gen2;
    gen2.generation = K8915Machine::Generation::Gen2;
    K8915Machine g(gen2);
    EXPECT_FALSE(g.installHdc());
    EXPECT_NE(g.hdcFehler().find("nur K8915 V3"), std::string::npos) << g.hdcFehler();
    K8915Machine m;
    m.run(1000);
    EXPECT_FALSE(m.installHdc());
    EXPECT_NE(m.hdcFehler().find("vor dem ersten"), std::string::npos) << m.hdcFehler();
    EXPECT_EQ(m.hdc(), nullptr);
}

TEST(K8915Hdc, AlleLaufwerkePipHinUndZurueckBytegleichAuchNachNeuaufbau) {
    Diskette d;
    Temp platte("platte.img");
    ASSERT_NO_FATAL_FAILURE(neuePlatte(platte.pfad, 1024, true));
    const std::string tp = d.hole("PASCAL.COM"), dump = d.hole("DUMP.COM");
    ASSERT_GT(tp.size(), 30'000u) << "ueber mehrere Koepfe und Zylinder";
    {
        K8915Machine m;
        ASSERT_TRUE(m.installHdc(platte.pfad)) << m.hdcFehler();
        ASSERT_NO_FATAL_FAILURE(starte(m, d));
        for (char lw = 'f'; lw <= 'm'; ++lw) {
            const std::string l(1, lw);
            ASSERT_TRUE(befehl(m, "dir " + l + ":")) << vramLines(m);
            EXPECT_NE(ausgabe(m, "dir " + l + ":").find("NO FILE"), std::string::npos) << vramLines(m);
            ASSERT_TRUE(befehl(m, "pip " + l + ":=a:dump.com[v]")) << vramLines(m);
        }
        ASSERT_TRUE(befehl(m, "pip f:=a:pascal.com[v]")) << vramLines(m);
        ASSERT_TRUE(befehl(m, "pip m:=a:pascal.com[v]")) << vramLines(m);
        ASSERT_TRUE(befehl(m, "pip a:x1.com=f:pascal.com[v]")) << vramLines(m);
        ASSERT_TRUE(befehl(m, "era a:dump.com")) << vramLines(m);
        ASSERT_TRUE(befehl(m, "pip a:=m:dump.com[v]")) << vramLines(m);
        EXPECT_EQ(vramText(m).find("ERR"), std::string::npos) << vramLines(m);
        EXPECT_EQ(m.hdc()->zaehler().fehler, 0u);
        ASSERT_TRUE(m.flushDisks());
    }   // Destruktor schreibt die Platte zurueck
    EXPECT_EQ(d.hole("X1.COM"), tp);
    EXPECT_EQ(d.hole("DUMP.COM"), dump);
    EXPECT_EQ(ausPlatte(platte.pfad, 0, "PASCAL  COM", tp.size()), tp) << "Laufwerk F:";
    EXPECT_EQ(ausPlatte(platte.pfad, 7 * 640, "PASCAL  COM", tp.size()), tp) << "Laufwerk M:";
    for (unsigned lw = 1; lw < 7; ++lw)
        EXPECT_EQ(ausPlatte(platte.pfad, lw * 640, "DUMP    COM", dump.size()), dump) << lw;

    K8915Machine m;
    ASSERT_TRUE(m.installHdc(platte.pfad)) << m.hdcFehler();
    ASSERT_NO_FATAL_FAILURE(starte(m, d));
    ASSERT_TRUE(befehl(m, "pip a:x2.com=m:pascal.com[v]")) << vramLines(m);
    ASSERT_TRUE(m.flushDisks());
    EXPECT_EQ(d.hole("X2.COM"), tp);
}

// Die leere Platte (00H) ist unformatiert; INTE12 formatiert, beschreibt und prueft sie (ein Laufwerk =
// 128 Zylinder).  Start am Gast mit ESC O M - "CTRL-ENTER" (90H) gibt die nachgebildete K7672 nicht aus.
TEST(K8915Hdc, Inte12FormatiertDieLeerePlatte) {
    Diskette d;
    Temp platte("leer.img");
    ASSERT_NO_FATAL_FAILURE(neuePlatte(platte.pfad, 128, false));
    K8915Machine m;
    ASSERT_TRUE(m.installHdc(platte.pfad)) << m.hdcFehler();
    ASSERT_NO_FATAL_FAILURE(starte(m, d));
    EXPECT_FALSE(m.hdc()->spurFormatiert(0, 0));
    for (char c : std::string("inte12")) m.keyboard().sendeZeichen(static_cast<uint8_t>(c));
    m.keyboard().sendeZeichen(0x0D);
    ASSERT_TRUE(bis(m, "Start mit CTRL-ENTER", 100'000'000)) << vramLines(m);
    for (uint32_t k : {uint32_t('1'), kReturn, uint32_t('5'), uint32_t('1'), uint32_t('2'), uint32_t('8'),
                       kReturn, uint32_t('0'), uint32_t('j'), uint32_t('n'), uint32_t('n'), kEsc,
                       uint32_t('O'), uint32_t('M')})
        taste(m, k);
    // fertig: alle 640 Spuren formatiert und kein Zugriff mehr ueber 100 M Takte
    uint64_t alt = 0;
    for (int i = 0; i < 100; ++i) {
        for (long long t = 0; t < 100'000'000; t += m.run(kSchritt)) {}
        const uint64_t n = m.hdc()->zaehler().kommandos;
        if (n == alt && n > 640) break;
        alt = n;
    }
    EXPECT_EQ(m.hdc()->zaehler().spuren_formatiert, 640u) << vramLines(m);
    EXPECT_EQ(m.hdc()->zaehler().fehler, 0u) << vramLines(m);
    EXPECT_GE(m.hdc()->zaehler().sektoren_geschrieben, 640u * 17);
    EXPECT_TRUE(m.hdc()->spurFormatiert(127, 4));
    m.hdc()->flush();
    EXPECT_EQ(lies(platte.pfad, 0, 16384), std::string(16384, '\xE5')) << "leeres Verzeichnis F:";
}
