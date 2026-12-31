/**
 * @test K5126.* -- Floppy-Controller K5126 (Entwurf 55 K10): Tore samt FDC-Spiegel, PIO
 *       (Laufwerkswahl, Takt, TC, INT, Index), Byteweg der DMA, Fehlerfaelle, /RESET mitten in
 *       der Uebertragung, Zustand.  5,25"-Diskette 5 x 1024 MFM.
 */
#include <gtest/gtest.h>
#include "core/cards/k5126/k5126.h"
#include "core/peripherals/floppy_drive/disk_image.h"
#include "core/peripherals/floppy_drive/drive_profile.h"
#include <vector>

namespace {
using k1520::K5126;
constexpr uint32_t CPU_HZ = 2457600;
constexpr uint16_t ZIEL = 0x4000;

struct Ram : MemDevice {
    std::vector<uint8_t> m = std::vector<uint8_t>(0x10000, 0);
    uint8_t memRead(uint16_t a) override { return m[a]; }
    void memWrite(uint16_t a, uint8_t d) override { m[a] = d; }
};

uint8_t pat(int c, int h, int r, int i) { return static_cast<uint8_t>(c * 31 + h * 17 + r * 7 + i); }

struct Rig {
    K1520Bus bus;
    Ram ram;
    FloppyDriveV2 d0{builtinDriveProfile("K5601")}, d1{builtinDriveProfile("K5601")},
                  d2{builtinDriveProfile("K5601")}, d3{builtinDriveProfile("K5601")};
    K5126 k{bus, {&d0, &d1, &d2, &d3}, CPU_HZ};

    Rig()
    {
        bus.registerMem(&ram, 0x0000, 0xFF00);
        k.attachToBus();
        EXPECT_TRUE(d0.mount(DiskImage::createBlank(80, 2), false));
        for (int c = 0; c < 2; ++c)
            for (int h = 0; h < 2; ++h) formatiere(c, h);
        pioEinrichten();
    }
    void formatiere(int cyl, int head)
    {
        std::vector<LogicalSector> secs;
        for (int r = 1; r <= 5; ++r) {
            LogicalSector s;
            s.cyl = static_cast<uint8_t>(cyl); s.head = static_cast<uint8_t>(head);
            s.id = static_cast<uint8_t>(r); s.size = 1024;
            for (int i = 0; i < 1024; ++i) s.data.push_back(pat(cyl, head, r, i));
            secs.push_back(std::move(s));
        }
        ASSERT_TRUE(d0.writeTrackAt(static_cast<uint8_t>(cyl), static_cast<uint8_t>(head),
                                    TrackCodec::buildTrack(secs, Encoding::MFM)));
    }
    void out(uint8_t p, uint8_t v) { bus.ioWrite(p, v); }
    uint8_t in(uint8_t p) { return bus.ioRead(p); }
    /// Wie das Lade-ROM LR314: B Bitbetrieb (Maske 3BH), A Ausgabe; Mini, Laufwerk 0.
    void pioEinrichten()
    {
        out(0x13, 0xCF); out(0x13, 0x3B); out(0x11, 0x0F);
        out(0x12, 0x04); out(0x10, 0x0F);
        out(0x12, 0x04);                       // DS0 = DS1 = 0, Indexsperre
    }
    void takte(int n) { for (int t = 0; t < n; t += 8) k.takt(8); }
    void cmd(std::initializer_list<uint8_t> b)
    {
        for (uint8_t x : b) { ASSERT_EQ(in(0x14) & 0xC0, 0x80); out(0x15, x); }
    }
    std::vector<uint8_t> ergebnis()
    {
        std::vector<uint8_t> r;
        while ((in(0x14) & 0xC0) == 0xC0) r.push_back(in(0x15));
        return r;
    }
    void dma(uint16_t adr, uint16_t zaehler, uint8_t art = 0x61)
    {
        out(0x60, adr & 0xFF); out(0x60, adr >> 8);
        out(0x61, zaehler & 0xFF); out(0x61, zaehler >> 8);
        out(0x68, art);
    }
    void lies(uint8_t r, uint8_t eot, uint16_t anzahl)
    {
        dma(ZIEL, static_cast<uint16_t>(0x4000 | (anzahl - 1)));
        cmd({0x46, 0x00, 0x00, 0x00, r, 0x03, eot, 0x35, 0xFF});
        takte(2000000);
    }
    bool gleich(uint16_t ab, int c, int h, int r)
    {
        for (int i = 0; i < 1024; ++i)
            if (ram.m[ab + i] != pat(c, h, r, i)) return false;
        return true;
    }
};
}  // namespace

TEST(K5126, ToreUndSpiegelDesFdc)
{
    Rig r;
    for (int p = 0x10; p <= 0x17; ++p) EXPECT_EQ(r.bus.ioOwner(p), &r.k) << p;
    for (int p = 0x60; p <= 0x6F; ++p) EXPECT_EQ(r.bus.ioOwner(p), &r.k) << p;
    EXPECT_EQ(r.bus.ioOwner(0x18), nullptr);
    EXPECT_EQ(r.in(0x14), 0x80);
    EXPECT_EQ(r.in(0x16), 0x80);
    r.out(0x17, 0x1F);                      // ungueltiger Befehl ueber den Spiegel
    EXPECT_EQ(r.in(0x15), 0x80);
}

TEST(K5126, LeseSektorByteweisePerDma)
{
    Rig r;
    r.dma(ZIEL, 0x4000 | 1023);
    r.cmd({0x46, 0x00, 0x00, 0x00, 0x02, 0x03, 0x05, 0x35, 0xFF});
    int gestohlen = 0;
    for (int i = 0; i < 100000; ++i) gestohlen += r.k.takt(8);
    EXPECT_EQ(gestohlen, 1024 * K5126::kBusTakte);
    EXPECT_EQ(r.k.dmaBytes(), 1024u);
    EXPECT_TRUE(r.gleich(ZIEL, 0, 0, 2));
    EXPECT_EQ(r.ram.m[ZIEL + 1024], 0);
    const auto e = r.ergebnis();
    ASSERT_EQ(e.size(), 7u);
    EXPECT_EQ(e[0] & 0xC0, 0x00) << "TC der DMA beendet normal";
    EXPECT_EQ(r.in(0x68) & 0x01, 0x01);
}

TEST(K5126, ZaehlerGroesserAlsDieSpurEndetMitEndOfCylinder)
{
    Rig r;
    r.lies(1, 5, 12288);                    // wie das Lade-ROM: EN erwartet
    const auto e = r.ergebnis();
    ASSERT_EQ(e.size(), 7u);
    EXPECT_EQ(e[0] & 0xC0, 0x40);
    EXPECT_EQ(e[1], 0x80);
    for (int s = 1; s <= 5; ++s) EXPECT_TRUE(r.gleich(ZIEL + (s - 1) * 1024, 0, 0, s)) << s;
    // Stand des DMA-Kanals lesen (INIR des Lade-ROMs): naechste freie Adresse
    r.out(0x68, 0x00);
    const uint16_t adr = static_cast<uint16_t>(r.in(0x60) | (r.in(0x60) << 8));
    EXPECT_EQ(adr, ZIEL + 5 * 1024);
}

TEST(K5126, SchreibeSektorAusDemSpeicher)
{
    Rig r;
    for (int i = 0; i < 1024; ++i) r.ram.m[ZIEL + i] = static_cast<uint8_t>(i * 3 + 1);
    r.dma(ZIEL, 0x8000 | 1023);
    r.cmd({0x45, 0x00, 0x00, 0x00, 0x03, 0x03, 0x05, 0x35, 0xFF});
    r.takte(400000);
    const auto e = r.ergebnis();
    ASSERT_EQ(e.size(), 7u);
    ASSERT_EQ(e[0] & 0xC0, 0x00);
    r.ram.m.assign(0x10000, 0);
    r.lies(3, 3, 1024);
    for (int i = 0; i < 1024; ++i) ASSERT_EQ(r.ram.m[ZIEL + i], static_cast<uint8_t>(i * 3 + 1)) << i;
}

TEST(K5126, OhneDmaFreigabeKeinByte)
{
    Rig r;
    r.dma(ZIEL, 0x4000 | 1023, 0x00);
    r.cmd({0x46, 0x00, 0x00, 0x00, 0x01, 0x03, 0x05, 0x35, 0xFF});
    r.takte(400000);
    EXPECT_EQ(r.k.dmaBytes(), 0u);
    EXPECT_EQ(r.ram.m[ZIEL], 0);
    EXPECT_EQ(r.in(0x14), 0x10) << "FDC haengt in der Ausfuehrung";
}

TEST(K5126, InterruptDesFdcErscheintAnPioB0)
{
    Rig r;
    EXPECT_FALSE(r.in(0x12) & K5126::B_INT);
    r.cmd({0x0F, 0x00, 0x01});              // SEEK
    r.takte(100000);
    EXPECT_TRUE(r.in(0x12) & K5126::B_INT);
    EXPECT_EQ(r.d0.currentCylinder(), 1);
    r.cmd({0x08});
    EXPECT_EQ(r.ergebnis(), (std::vector<uint8_t>{0x20, 0x01}));
    EXPECT_FALSE(r.in(0x12) & K5126::B_INT);
}

TEST(K5126, LaufwerkswahlKommtVonDerPioUndNichtAusDemBefehl)
{
    Rig r;
    EXPECT_EQ(r.k.gewaehlt(), 0);
    r.out(0x12, 0x84);                      // DS0 (B7) = 1 → Laufwerk 1 (leer)
    EXPECT_EQ(r.k.gewaehlt(), 1);
    r.cmd({0x04, 0x00});
    EXPECT_EQ(r.ergebnis().at(0) & 0x20, 0) << "Laufwerk 1 ohne Diskette ist nicht bereit";
    r.out(0x12, 0x04);
    r.cmd({0x04, 0x00});
    EXPECT_EQ(r.ergebnis().at(0) & 0x20, 0x20);
    r.out(0x12, 0x44);
    EXPECT_EQ(r.k.gewaehlt(), 2);
}

TEST(K5126, TaktVonPioA6UndTcVonPioA4)
{
    Rig r;
    EXPECT_TRUE(r.k.mini());
    EXPECT_EQ(r.k.fdc().datenrate(), 250u);
    r.out(0x10, 0x4F);
    EXPECT_FALSE(r.k.mini());
    EXPECT_EQ(r.k.fdc().datenrate(), 500u);
    r.out(0x10, 0x0F);
    // TC von Hand beendet eine laufende Uebertragung mitten im Sektor
    r.dma(ZIEL, 0x4000 | 4095, 0x00);       // DMA gesperrt
    r.cmd({0x46, 0x00, 0x00, 0x00, 0x01, 0x03, 0x05, 0x35, 0xFF});
    r.takte(20000);
    r.out(0x10, 0x1F);
    r.out(0x10, 0x0F);
    EXPECT_EQ(r.in(0x14), 0xD0) << "Ergebnisphase nach TC";
}

TEST(K5126, IndexImpulsAnAstbUndSperre)
{
    Rig r;
    r.out(0x11, 0x01 | 0x80 | 0x06);        // Interrupt frei (Steuerwort 87H)
    r.out(0x11, 0x83);
    EXPECT_FALSE(r.k.pio().hasInterrupt());
    r.takte(CPU_HZ / 2);                    // B2 = 1: gesperrt
    EXPECT_FALSE(r.k.pio().hasInterrupt());
    r.out(0x12, 0x00);
    r.k.pio().setIEI(true);
    r.takte(CPU_HZ / 2);                    // 300 U/min: 2,5 Umdrehungen
    EXPECT_TRUE(r.k.pio().hasInterrupt());
}

TEST(K5126, ResetMittenInDerUebertragung)
{
    Rig r;
    r.dma(ZIEL, 0x4000 | 1023);
    r.cmd({0x46, 0x00, 0x00, 0x00, 0x01, 0x03, 0x05, 0x35, 0xFF});
    while (r.k.dmaBytes() < 100) r.k.takt(8);
    r.k.reset();
    const uint64_t bytes = r.k.dmaBytes();
    r.takte(400000);
    EXPECT_EQ(r.k.dmaBytes(), bytes);
    EXPECT_EQ(r.k.dma().betriebsart(), 0);
    EXPECT_EQ(r.in(0x14), 0x80);
    r.pioEinrichten();
    r.lies(1, 1, 1024);
    EXPECT_TRUE(r.gleich(ZIEL, 0, 0, 1));
}

TEST(K5126, FehlenderSektorMeldetNoData)
{
    Rig r;
    r.lies(9, 9, 1024);
    const auto e = r.ergebnis();
    ASSERT_EQ(e.size(), 7u);
    EXPECT_EQ(e[0] & 0xC0, 0x40);
    EXPECT_TRUE(e[1] & 0x04);
    EXPECT_EQ(r.k.dmaBytes(), 0u);
}

TEST(K5126, ZustandMittenInDerUebertragung)
{
    Rig r;
    r.dma(ZIEL, 0x4000 | 1023);
    r.cmd({0x46, 0x00, 0x00, 0x00, 0x04, 0x03, 0x05, 0x35, 0xFF});
    while (r.k.dmaBytes() < 500) r.k.takt(8);
    std::vector<uint8_t> s;
    r.k.serialize(s);
    r.k.reset();
    const uint8_t* p = s.data();
    ASSERT_TRUE(r.k.deserialize(p, s.data() + s.size()));
    EXPECT_EQ(p, s.data() + s.size());
    r.takte(400000);
    EXPECT_TRUE(r.gleich(ZIEL, 0, 0, 4));
}
