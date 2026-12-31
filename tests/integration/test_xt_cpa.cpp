/**
 * @file test_xt_cpa.cpp
 * @brief XT-Festplattenadapter im A5120 (Entwurf 55 K9): Stecken/Portkonflikte und das CP/A mit
 *        BIOS-Treiber `bioshd` (tests/fixtures/karten/OSHDXT.COM) samt HDFORMAT.
 *
 * Die Platte ist klein (40 Zylinder, 1,3 MB): HDFORMAT nimmt die Geometrie aus HDPARAM.DAT, dort
 * wird nur die Zylinderzahl geaendert.  HDFORMAT.COM/HDPARAM.DAT sind reine Testeingaben.
 */
#include <gtest/gtest.h>

#include <filesystem>

#include "core/util/gzip_datei.h"
#include "tests/support/ramfloppy_cpa.h"

using namespace k1520test;
using namespace k1520test::rfcpa;

namespace {

const std::string kFix = std::string(KARTEN_FIXTURE_DIR) + "/";
constexpr const char* kScpx = "scpx_ds80_16x256_boot";

struct Platte {
    std::string pfad;
    explicit Platte(const std::string& name) : pfad(tempPath(name)) { weg(); }
    ~Platte() { weg(); }
    void weg() { std::filesystem::remove(pfad); std::filesystem::remove(pfad + ".lock"); }
};

/// Autostart "DIR *.COM" des neuen Systems abwarten: @p zeigt steht in seiner Ausgabe.
void starteHd(A5120Machine& m, const std::string& zeigt) {
    wipeVram(m);
    starte(m, "OSHDXT", zeigt);
}

/// Sprungziel des BDOS-Vektors = Ende der TPA.
unsigned bdos(A5120Machine& m) { return m.bus().memRead(6) | (m.bus().memRead(7) << 8); }

/// HDFORMAT.COM (Turbo Pascal 3) bricht mit "Not enough memory" ab, wenn (0006H) darunter liegt.
constexpr unsigned kHdformatEnde = 0xCD42;

/// Antwort auf eine Frage von HDFORMAT.
void antworte(A5120Machine& m, const std::string& frage, const std::string& antwort) {
    ASSERT_TRUE(runUntilVramContains(m, frage, kStart)) << vramLines(m);
    runCycles(m, 3'000'000);
    wipeVram(m);
    tippe(m, antwort);
}

}  // namespace

TEST(XtMaschine, Portkonflikt) {
    {
        A5120Machine m;                              // AUP zuerst
        ASSERT_TRUE(m.installAup()) << m.aupFehler();
        EXPECT_FALSE(m.installXtAdapter());
        EXPECT_NE(m.xtFehler().find("40H belegt"), std::string::npos) << m.xtFehler();
        EXPECT_EQ(m.xtAdapter(), nullptr);
    }
    {
        A5120Machine m;                              // XT zuerst
        ASSERT_TRUE(m.installXtAdapter()) << m.xtFehler();
        EXPECT_FALSE(m.installXtAdapter());
        EXPECT_FALSE(m.installAup());
        EXPECT_NE(m.aupFehler().find("XT-Festplattenadapter"), std::string::npos) << m.aupFehler();
    }
    {
        A5120Machine m;
        m.powerOn();
        m.reset();
        EXPECT_FALSE(m.installXtAdapter());          // zu spaet
        EXPECT_NE(m.xtFehler().find("vor dem ersten"), std::string::npos) << m.xtFehler();
    }
}

TEST(XtCpa, OhneKarte) {
    Aufbau a("xt_ohne.img", "OSHDXT.COM", nullptr, 1);
    a.kaltstart();
    starte(*a.m, "OSHDXT", "HardDisk oder Controller fehlerhaft!");
    ASSERT_TRUE(kommando(*a.m, "DIR H:") || steht(*a.m, "Bdos Err"));
    EXPECT_TRUE(runUntilVramContains(*a.m, "Bdos Err On H: Select", kBefehl)) << vramLines(*a.m);
}

TEST(XtCpa, FormatierenBeschreibenUndWiederoeffnen) {
    Platte hd("k1520_xt_cpa.img.gz");
    std::string f;
    ASSERT_TRUE(k1520::XtAdapter::abbildAnlegen(hd.pfad, {40, 4}, &f)) << f;

    // 1. Leere Platte: der BIOS-Treiber findet keinen MasterBootRecord.
    {
        Aufbau a("xt_leer.img", "OSHDXT.COM", nullptr, 1);
        ASSERT_TRUE(a.m->installXtAdapter(hd.pfad)) << a.m->xtFehler();
        a.kaltstart();
        starte(*a.m, "OSHDXT", "Formatieren der HardDisk notwendig!");
        EXPECT_TRUE(steht(*a.m, "Kein MasterBootRecord auf der HardDisk oder fehlerhaft!")) << vramLines(*a.m);
        EXPECT_LT(bdos(*a.m), kHdformatEnde);
    }

    // 2. HDFORMAT spricht den Controller selbst an und braucht keinen BIOS-Treiber, aber mehr TPA, als
    //    die CP/A-Systeme lassen: formatiert wird unter SCPX 1.7.
    {
        TempDisk scpx("scpx17_cpa780_k5601.hfe", "xt_scpx.hfe");
        std::string param = readFileBytes(kFix + "HDPARAM.DAT");
        const size_t i = param.find("612 cyls");
        ASSERT_NE(i, std::string::npos);
        param.replace(i, 3, "40");
        const std::string q = tempPath("HDPARAM.DAT");
        std::ofstream(q, std::ios::binary) << param;
        ASSERT_TRUE(aufDiskette(scpx.path(), q, "HDPARAM.DAT", kScpx));
        ASSERT_TRUE(aufDiskette(scpx.path(), kFix + "HDFORMAT.COM", "HDFORMAT.COM", kScpx));
        std::filesystem::remove(q);

        A5120Machine m;
        ASSERT_TRUE(m.installXtAdapter(hd.pfad)) << m.xtFehler();
        ASSERT_TRUE(m.mountDisk(0, scpx.path(), "cpa780", false)) << m.lastError();
        m.powerOn();
        ASSERT_TRUE(runSmallUntilVisible(m, "A>", kBootBudget)) << vramLines(m);
        ASSERT_TRUE(bisPrompt(m, kBefehl)) << vramLines(m);
        EXPECT_GE(bdos(m), kHdformatEnde);
        wipeVram(m);
        tippe(m, "HDFORMAT");
        ASSERT_NO_FATAL_FAILURE(antworte(m, "Sind diese Parameter richtig?", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte(m, "physisch formatiert werden?", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte(m, "wirklich formatiert werden", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte(m, "MasterBootSektor geschrieben werden?", "j"));
        ASSERT_NO_FATAL_FAILURE(antworte(m, "benutzt werden? (>=0)", "1"));      // DOS: Zylinder 0
        ASSERT_NO_FATAL_FAILURE(antworte(m, "benutzt werden? (>=0)", "39"));     // CP/M
        ASSERT_TRUE(runUntilVramContains(m, "HardDisk ist nach Kaltstart bereit!", kStart)) << vramLines(m);
        EXPECT_FALSE(steht(m, "Fehler!")) << vramLines(m);
        ASSERT_TRUE(bisPrompt(m, kBefehl)) << vramLines(m);
    }

    // 3. Unter dem CP/A mit Treiber H: beschreiben und bytegleich zurueckholen.
    std::string daten;
    {
        Aufbau a("xt_cpa.img", "OSHDXT.COM", nullptr);
        daten = a.daten;
        ASSERT_TRUE(a.m->installXtAdapter(hd.pfad)) << a.m->xtFehler();
        a.kaltstart();
        starteHd(*a.m, "OSHDXT");
        ASSERT_FALSE(steht(*a.m, "HardDisk")) << vramLines(*a.m);
        ASSERT_TRUE(kommando(*a.m, "PIP H:=A:TEST.BIN[OV]")) << vramLines(*a.m);
        ASSERT_TRUE(kommando(*a.m, "PIP A:ZUR.BIN=H:TEST.BIN[OV]")) << vramLines(*a.m);
        ASSERT_TRUE(a.m->flushDisks());
        const std::string zur = vonDiskette(a.disk.path(), "ZUR.BIN");
        ASSERT_EQ(zur.size(), daten.size()) << zur.substr(0, 200) << vramLines(*a.m);
        EXPECT_TRUE(zur == daten) << "Rueckkopie nicht bytegleich";
    }

    // 4. Neue Maschine, dasselbe Abbild neu geoeffnet.
    std::vector<uint8_t> img;
    ASSERT_TRUE(k1520::gzip::laden(hd.pfad, img));
    ASSERT_EQ(img.size(), size_t(40) * 4 * 17 * 512);
    EXPECT_EQ(img[510], 0x55);
    EXPECT_EQ(img[511], 0xAA);
    EXPECT_EQ(img[0x1BE + 16 + 4], 0xF5) << "CP/M-Partition";

    Aufbau b("xt_cpa2.img", "OSHDXT.COM", nullptr, 1);
    ASSERT_TRUE(b.m->installXtAdapter(hd.pfad)) << b.m->xtFehler();
    b.kaltstart();
    starteHd(*b.m, "OSHDXT");
    ASSERT_FALSE(steht(*b.m, "HardDisk")) << vramLines(*b.m);
    ASSERT_TRUE(kommando(*b.m, "PIP A:ZUR2.BIN=H:TEST.BIN[OV]")) << vramLines(*b.m);
    ASSERT_TRUE(b.m->flushDisks());
    const std::string zur = vonDiskette(b.disk.path(), "ZUR2.BIN");
    ASSERT_EQ(zur.size(), daten.size()) << zur.substr(0, 200) << vramLines(*b.m);
    EXPECT_TRUE(zur == daten) << "nach dem Wiederoeffnen nicht bytegleich";
    EXPECT_GT(b.m->xtAdapter()->zaehler().sektoren_gelesen, 0u);
    EXPECT_EQ(b.m->xtAdapter()->zaehler().fehler, 0u);
}
