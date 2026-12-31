// Festplattencontroller 045-8767 (Entwurf 55a, AP K12): Tore 70H-7FH mit der Programmierfolge des
// BIOS SCPX 8915 8.3 (CTC-Vektor, DMA-Programm, Latch 72H) gegen WD1010, DMA und CTC.
#include "core/bus/k1520_bus.h"
#include "core/cards/hdc8767/hdc8767.h"
#include "core/util/os_compat.h"

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <string>

using k1520::Hdc8767;

namespace {

struct Hdc8767Karte : ::testing::Test {
    K1520Bus bus;
    Hdc8767 hdc;
    std::array<uint8_t, 65536> ram{};
    uint64_t t = 0;
    std::filesystem::path dir, abbild;

    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        dir = std::filesystem::temp_directory_path() /
              ("k1520_hdc_" + std::to_string(k1520::os::processId()) + "_" + info->name());
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        abbild = dir / "platte.img";
        hdc.setzeSpeicher([this](uint16_t a) { return ram[a]; },
                          [this](uint16_t a, uint8_t d) { ram[a] = d; });
        hdc.attachToBus(bus);
        hdc.ctc().setIEI(true);
    }
    void TearDown() override {
        hdc.auswerfen();
        std::filesystem::remove_all(dir);
    }
    void einlegen(bool formatiert = true, uint16_t zyl = 4) {
        std::string f;
        ASSERT_TRUE(Hdc8767::abbildAnlegen(abbild.string(), zyl, formatiert, &f)) << f;
        ASSERT_TRUE(hdc.abbildOeffnen(abbild.string(), &f)) << f;
    }
    void out(int port, int v) { bus.ioWrite(uint8_t(port), uint8_t(v)); }
    int in(int port) { return bus.ioRead(uint8_t(port)); }

    /// Ein "Befehlstakt": DMA oder CPU, dann die Zeit.
    void lauf() {
        int n = 20;
        if (hdc.dmaBusAnforderung()) n = hdc.dmaSchritt();
        else hdc.cpuZyklus();
        t += n;
        hdc.takt(n, t);
    }
    bool bisInterrupt(uint64_t max = 30'000'000) {
        const uint64_t a = t;
        while (t - a < max) {
            lauf();
            if (hdc.ctc().hasInterrupt()) return true;
        }
        return false;
    }
    void quittieren() {
        EXPECT_EQ(hdc.ctc().getVector(), 0xE0);
        hdc.ctc().onRETI();
    }
    void anlauf() {                                       // wie BIOS D890
        for (int b : {0xE0, 0xD7, 0x01}) out(0x74, b);
        for (int b : {0x83, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x14, 0x80,
                      0x81, 0x8A, 0xC7})
            out(0x73, b);
        out(0x79, 0xFF);
    }
    /// wie BIOS DA2C..DA4A: Register, DMA, Latch 72H, Kommando
    void uebertrage(int kommando, uint16_t adresse, int zyl, int kopf, int sektor, int anzahl) {
        out(0x7A, anzahl); out(0x7B, sektor); out(0x7C, zyl & 0xFF); out(0x7D, zyl >> 8);
        const int sdh = 0x20 | kopf;
        out(0x7E, sdh);
        for (int b : {0x83, 0x7E, adresse & 0xFF, adresse >> 8, 0x00, 0x04, 0xCF, 0x87}) out(0x73, b);
        out(0x72, (sdh & 0x1F) | (kommando == 0x2C ? 0x80 : 0x00));
        out(0x7F, kommando);
    }
};

TEST_F(Hdc8767Karte, TorbelegungUndBelegtGrund) {
    EXPECT_EQ(in(0x78), 0xFF);
    EXPECT_EQ(in(0x7F) & 0x40, 0) << "ohne Abbild nicht bereit";
    einlegen();
    EXPECT_EQ(in(0x7F), 0x50);
    Hdc8767 zweite;
    EXPECT_NE(zweite.belegtGrund(bus).find("E/A-Tor 70H belegt (HDC 045-8767)"), std::string::npos)
        << zweite.belegtGrund(bus);
}

TEST_F(Hdc8767Karte, SchreibenUndZurueckLesenUeberDma) {
    einlegen();
    anlauf();
    for (int i = 0; i < 1024; ++i) ram[0x4000 + i] = uint8_t(i * 7 + (i >> 8));
    uebertrage(0x34, 0x4000, 2, 3, 4, 2);
    ASSERT_TRUE(bisInterrupt());
    quittieren();
    EXPECT_EQ(in(0x7F) & 0x81, 0);
    EXPECT_EQ(hdc.zaehler().sektoren_geschrieben, 2u);
    uebertrage(0x2C, 0x6000, 2, 3, 4, 2);
    ASSERT_TRUE(bisInterrupt());
    for (int i = 0; i < 1024; ++i) ASSERT_EQ(ram[0x6000 + i], ram[0x4000 + i]) << i;
    EXPECT_EQ(ram[0x6400], 0) << "nicht mehr als zwei Sektoren";
    EXPECT_EQ(hdc.zaehler().dma_bytes, 2048u);
}

TEST_F(Hdc8767Karte, AbbildNachDemTrennenEnthaeltDieDaten) {
    einlegen();
    anlauf();
    ram.fill(0x5A);
    uebertrage(0x34, 0x4000, 1, 2, 16, 1);
    ASSERT_TRUE(bisInterrupt());
    hdc.auswerfen();
    std::ifstream f(abbild, std::ios::binary);
    f.seekg(((1 * 5 + 2) * 17 + 16) * 512);
    EXPECT_EQ(f.get(), 0x5A);
}

TEST_F(Hdc8767Karte, LeeresAbbildIstUnformatiertBisWriteFormat) {
    einlegen(false);
    anlauf();
    EXPECT_FALSE(hdc.spurFormatiert(0, 0));
    uebertrage(0x2C, 0x4000, 0, 0, 0, 1);
    ASSERT_TRUE(bisInterrupt());
    EXPECT_NE(in(0x7F) & 0x01, 0);
    quittieren();
    hdc.reset();
    hdc.ctc().setIEI(true);                               // am Bus setzt das die Kette
    anlauf();
    // Write Format: 17 Sektoren, Tabelle ueber Tor 70H (CPU), Rest mit Latch-BRDY beendet
    out(0x7A, 17); out(0x7B, 0x1E); out(0x7C, 0); out(0x7D, 0); out(0x7E, 0x20);
    out(0x72, 0x00);
    out(0x7F, 0x50);
    for (int i = 0; i < 17; ++i) { out(0x70, 0); out(0x70, i); }
    out(0x72, 0x20);                                      // steigende Flanke Bit 5 = BRDY
    ASSERT_TRUE(bisInterrupt());
    quittieren();
    EXPECT_EQ(in(0x7F) & 0x01, 0);
    EXPECT_TRUE(hdc.spurFormatiert(0, 0));
    EXPECT_FALSE(hdc.spurFormatiert(0, 1));
    uebertrage(0x2C, 0x4000, 0, 0, 0, 1);
    ASSERT_TRUE(bisInterrupt());
    EXPECT_EQ(in(0x7F) & 0x01, 0);
    EXPECT_EQ(ram[0x4000], 0xFF);
}

TEST_F(Hdc8767Karte, PufferLesbarUeberTor70) {
    einlegen();
    out(0x7A, 1); out(0x7B, 0); out(0x7C, 0); out(0x7D, 0); out(0x7E, 0x20);
    out(0x72, 0);
    out(0x7F, 0x20);
    for (int i = 0; i < 100000 && !(in(0x7F) & 0x08); ++i) lauf();
    ASSERT_NE(in(0x7F) & 0x08, 0);
    EXPECT_EQ(in(0x70), 0xE5);
    out(0x72, 0x20);
    EXPECT_EQ(in(0x7F) & 0x0A, 0) << "BRDY beendet das Kommando";
}

TEST_F(Hdc8767Karte, SchreibschutzMeldetAbbruch) {
    einlegen();
    anlauf();
    hdc.setSchreibschutz(true);
    uebertrage(0x34, 0x4000, 0, 0, 0, 1);
    ASSERT_TRUE(bisInterrupt());
    EXPECT_NE(in(0x7F) & 0x01, 0);
    EXPECT_EQ(in(0x79), 0x04);
    EXPECT_EQ(hdc.zaehler().sektoren_geschrieben, 0u);
}

// Anlaufmessung des BIOS (D8C5/D98C): Zeitgeber K2 (256 x 206 T) gegen K3 (5 MHz / 4096) - 26 Schritte.
TEST_F(Hdc8767Karte, AnlaufmessungDerCtcErgibt26) {
    out(0x76, 0xA7); out(0x76, 0xCE);
    out(0x77, 0x47); out(0x77, 0xFF);
    int letzte = -1, differenz = -1;
    for (int n = 0; n < 4; ++n) {
        while (!hdc.ctc().hasInterrupt()) { t += 4; hdc.takt(4, t); }
        const int z = in(0x77);
        hdc.ctc().getVector();
        hdc.ctc().onRETI();
        if (letzte >= 0) differenz = (letzte - z + 256) % 256;
        letzte = z;
        if (n > 0) {
            EXPECT_GE(differenz, 26);
            EXPECT_LE(differenz, 27);
        }
    }
}

TEST_F(Hdc8767Karte, UnpassendesAbbildWirdAbgewiesen) {
    { std::ofstream o(abbild, std::ios::binary); o.seekp(100 * 512 - 1); o.put('\0'); }
    std::string f;
    EXPECT_FALSE(hdc.abbildOeffnen(abbild.string(), &f));
    EXPECT_NE(f.find("Abbild passt nicht"), std::string::npos) << f;
    EXPECT_FALSE(hdc.mediumVorhanden());
    EXPECT_FALSE(Hdc8767::abbildAnlegen((dir / "x.img").string(), 2000, false, &f));
}

}  // namespace
