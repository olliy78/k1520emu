/**
 * @test I8257.* -- DMA-Controller 8257: alle vier Kanaele, First/Last-Flipflop, Betriebsart
 *       (Freigaben, feste/rotierende Prioritaet, TC-Stopp, Autoload), Status, Update-Flag,
 *       Pruefen/Schreiben/Lesen, TC und MARK, Reset, Zustand.
 */
#include <gtest/gtest.h>
#include "core/primitives/i8257.h"

namespace {
using Art = I8257::Art;
constexpr uint16_t SCHREIB = 0x4000, LES = 0x8000;

void paar(I8257& d, uint8_t reg, uint16_t w)
{
    d.write(reg, static_cast<uint8_t>(w));
    d.write(reg, static_cast<uint8_t>(w >> 8));
}
void kanal(I8257& d, int k, uint16_t adr, uint16_t zaehler)
{
    paar(d, static_cast<uint8_t>(2 * k), adr);
    paar(d, static_cast<uint8_t>(2 * k + 1), zaehler);
}
uint16_t lies(I8257& d, uint8_t reg)
{
    const uint8_t l = d.read(reg);
    return static_cast<uint16_t>(l | (d.read(reg) << 8));
}
}  // namespace

TEST(I8257, RegisterAllerKanaeleUeberDasFlipflop)
{
    I8257 d;
    for (int k = 0; k < 4; ++k) kanal(d, k, 0x1100 * (k + 1) + k, 0x4000 + 0x22 * k + 5);
    for (int k = 0; k < 4; ++k) {
        EXPECT_EQ(d.adresse(k), 0x1100 * (k + 1) + k) << k;
        EXPECT_EQ(lies(d, static_cast<uint8_t>(2 * k)), 0x1100 * (k + 1) + k) << k;
        EXPECT_EQ(lies(d, static_cast<uint8_t>(2 * k + 1)), 0x4000 + 0x22 * k + 5) << k;
    }
}

TEST(I8257, BetriebsartUndResetSetzenDasFlipflopZurueck)
{
    I8257 d;
    d.write(0, 0xAA);                   // halbes Paar
    EXPECT_TRUE(d.flipflopOben());
    d.write(8, 0x00);
    EXPECT_FALSE(d.flipflopOben());
    paar(d, 0, 0x1234);
    EXPECT_EQ(d.adresse(0), 0x1234);
    d.write(0, 0x55);
    d.reset();
    EXPECT_FALSE(d.flipflopOben());
    EXPECT_EQ(d.betriebsart(), 0);
}

TEST(I8257, OhneFreigabeKeinZyklus)
{
    I8257 d;
    I8257::Zyklus z;
    kanal(d, 0, 0x8000, SCHREIB | 3);
    d.setDrq(0, true);
    EXPECT_EQ(d.anstehend(), -1);
    EXPECT_FALSE(d.zyklus(z));
    d.write(8, 0x02);                   // nur Kanal 1
    EXPECT_FALSE(d.zyklus(z));
    d.write(8, 0x01);
    EXPECT_EQ(d.anstehend(), 0);
}

TEST(I8257, SchreibenZaehltAdresseHochUndMeldetTcImLetztenZyklus)
{
    I8257 d;
    I8257::Zyklus z;
    kanal(d, 1, 0xFFFE, SCHREIB | 2);   // 3 Byte
    d.write(8, 0x02);
    d.setDrq(1, true);
    const uint16_t adr[3] = {0xFFFE, 0xFFFF, 0x0000};
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(d.zyklus(z)) << i;
        EXPECT_EQ(z.kanal, 1);
        EXPECT_EQ(z.art, Art::Schreiben);
        EXPECT_EQ(z.adresse, adr[i]);
        EXPECT_EQ(z.tc, i == 2);
    }
    EXPECT_EQ(d.status(), 0x02);
    EXPECT_EQ(d.zaehler(1), SCHREIB | 0x3FFF);   // Art bleibt, Zaehler laeuft unter
    // Ohne TC-Stopp bleibt der Kanal frei.
    EXPECT_EQ(d.anstehend(), 1);
}

TEST(I8257, ArtAusDenZaehlerbits)
{
    I8257 d;
    I8257::Zyklus z;
    const uint16_t bits[3] = {0x0000, SCHREIB, LES};
    const Art art[3] = {Art::Pruefen, Art::Schreiben, Art::Lesen};
    for (int i = 0; i < 3; ++i) {
        d.reset();
        kanal(d, 0, 0, bits[i] | 1);
        d.write(8, 0x01);
        d.setDrq(0, true);
        ASSERT_TRUE(d.zyklus(z));
        EXPECT_EQ(z.art, art[i]) << i;
    }
}

TEST(I8257, StatusLesenLoeschtTc)
{
    I8257 d;
    I8257::Zyklus z;
    for (int k = 0; k < 4; ++k) kanal(d, k, 0, SCHREIB | 0);
    d.write(8, 0x0F);
    for (int k = 0; k < 4; ++k) {
        d.setDrq(k, true);
        ASSERT_TRUE(d.zyklus(z));
        EXPECT_EQ(z.kanal, k);
        d.setDrq(k, false);
    }
    EXPECT_EQ(d.read(8), 0x0F);
    EXPECT_EQ(d.read(8), 0x00);
}

TEST(I8257, TcStoppSperrtDenKanal)
{
    I8257 d;
    I8257::Zyklus z;
    kanal(d, 3, 0, LES | 0);
    d.write(8, 0x08 | I8257::BA_TC_STOPP);
    d.setDrq(3, true);
    ASSERT_TRUE(d.zyklus(z));
    EXPECT_TRUE(z.tc);
    EXPECT_EQ(d.betriebsart() & 0x0F, 0);
    EXPECT_FALSE(d.zyklus(z));
}

TEST(I8257, FestePrioritaetKanal0Zuerst)
{
    I8257 d;
    I8257::Zyklus z;
    for (int k = 0; k < 4; ++k) { kanal(d, k, 0, SCHREIB | 100); d.setDrq(k, true); }
    d.write(8, 0x0F);
    for (int i = 0; i < 3; ++i) { ASSERT_TRUE(d.zyklus(z)); EXPECT_EQ(z.kanal, 0); }
}

TEST(I8257, RotierendePrioritaet)
{
    I8257 d;
    I8257::Zyklus z;
    for (int k = 0; k < 4; ++k) { kanal(d, k, 0, SCHREIB | 100); d.setDrq(k, true); }
    d.write(8, 0x0F | I8257::BA_ROTIEREND);
    for (int i = 0; i < 9; ++i) { ASSERT_TRUE(d.zyklus(z)); EXPECT_EQ(z.kanal, i % 4) << i; }
}

TEST(I8257, AutoloadLaedtKanal2AusKanal3)
{
    I8257 d;
    I8257::Zyklus z;
    d.write(8, I8257::BA_AUTOLOAD);
    kanal(d, 2, 0x1000, SCHREIB | 1);       // laedt Kanal 3 mit
    EXPECT_EQ(d.adresse(3), 0x1000);
    EXPECT_EQ(d.zaehler(3), SCHREIB | 1);
    kanal(d, 3, 0x2000, LES | 0);           // Folgeblock
    d.write(8, I8257::BA_AUTOLOAD | I8257::BA_TC_STOPP | 0x04);
    d.setDrq(2, true);
    ASSERT_TRUE(d.zyklus(z));
    ASSERT_TRUE(d.zyklus(z));
    EXPECT_TRUE(z.tc);
    EXPECT_EQ(d.status(), 0x04 | I8257::ST_UPDATE);
    EXPECT_EQ(d.betriebsart() & 0x04, 0x04) << "TC-Stopp gilt fuer Kanal 2 mit Autoload nicht";
    EXPECT_EQ(d.read(8), 0x14);
    EXPECT_EQ(d.status(), I8257::ST_UPDATE) << "Lesen loescht das Update-Flag nicht";
    ASSERT_TRUE(d.zyklus(z));
    EXPECT_EQ(z.adresse, 0x2000);
    EXPECT_EQ(z.art, Art::Lesen);
    EXPECT_TRUE(z.tc);
}

TEST(I8257, AutoloadAbschaltenLoeschtDasUpdateFlag)
{
    I8257 d;
    I8257::Zyklus z;
    d.write(8, I8257::BA_AUTOLOAD | 0x04);
    kanal(d, 2, 0, SCHREIB | 0);
    d.setDrq(2, true);
    ASSERT_TRUE(d.zyklus(z));
    ASSERT_TRUE(d.status() & I8257::ST_UPDATE);
    d.write(8, 0x04);
    EXPECT_FALSE(d.status() & I8257::ST_UPDATE);
}

TEST(I8257, MarkAlle128Zyklen)
{
    I8257 d;
    I8257::Zyklus z;
    kanal(d, 0, 0, SCHREIB | 299);
    d.write(8, 0x01);
    d.setDrq(0, true);
    for (int i = 0; i < 300; ++i) {
        ASSERT_TRUE(d.zyklus(z));
        EXPECT_EQ(z.mark, ((299 - i) % 128) == 0) << i;
    }
}

TEST(I8257, ZustandRundlauf)
{
    I8257 d;
    kanal(d, 2, 0x4711, LES | 5);
    d.write(8, 0x04 | I8257::BA_ROTIEREND);
    d.write(1, 0x33);
    d.setDrq(2, true);
    std::vector<uint8_t> s;
    d.serialize(s);
    I8257 e;
    const uint8_t* p = s.data();
    ASSERT_TRUE(e.deserialize(p, s.data() + s.size()));
    EXPECT_EQ(p, s.data() + s.size());
    EXPECT_EQ(e.adresse(2), 0x4711);
    EXPECT_EQ(e.betriebsart(), d.betriebsart());
    EXPECT_TRUE(e.flipflopOben());
    EXPECT_EQ(e.anstehend(), 2);
    const uint8_t* q = s.data();
    EXPECT_FALSE(e.deserialize(q, s.data() + 3));
}
