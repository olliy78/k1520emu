/**
 * @file test_blatt_raster.cpp
 * @brief Rasterer des Blatts (Merkposten drucker.md Nr. 49): je Anschlag ein runder Punkt, Erkennung wie
 *        `app/printertool/ausgabe.anschlaege` (Stempel, Ueberlappung, Rand), Deckung und Bitpacken.
 */

#include <gtest/gtest.h>
#include <vector>

#include "core/peripherals/druckwerk/blatt_raster.h"

namespace {
struct Bits {
    int breite, hoehe;
    size_t stride;
    std::vector<uint8_t> d;
    Bits(int b, int h) : breite(b), hoehe(h), stride(static_cast<size_t>((b + 7) / 8)), d(stride * h, 0) {}
    void setze(int x, int y) { d[static_cast<size_t>(y) * stride + (x >> 3)] |= static_cast<uint8_t>(0x80u >> (x & 7)); }
    void stempel(int x, int y, int fw, int fh)
    {
        for (int dy = 0; dy < fh; ++dy)
            for (int k = 0; k < fw; ++k) setze(x + k, y + dy);
    }
};
}  // namespace

TEST(BlattRaster, EinStempelEinRunderPunktAnSeinerMitte)
{
    Bits b(64, 16);
    b.stempel(10, 4, 4, 2);                 // K6313-Stempel 4 x 2, Mitte (12, 5)
    RasterAusschnitt a;
    a.sx = a.sy = 1.0;
    a.durchmesser = 6.0;
    a.breite = 64;
    a.hoehe = 16;
    std::vector<uint8_t> aus(64 * 16, 0);
    EXPECT_EQ(rastereBlatt(b.d.data(), b.stride, b.breite, b.hoehe, 4, 2, a, aus.data(), 64), 1u);
    EXPECT_EQ(aus[5 * 64 + 12], 255) << "Mitte gedeckt";
    EXPECT_EQ(aus[5 * 64 + 20], 0) << "weit daneben frei";
    EXPECT_EQ(aus[5 * 64 + 9], aus[5 * 64 + 14]) << "rund um die Mitte (12, 5): links und rechts gleich";
}

TEST(BlattRaster, UeberlappendeStempelBleibenGetrenntRestpixelZaehlenEinzeln)
{
    // Wie test_anschlaege_ein_punkt_je_stempel_auch_ueberlappend_und_am_rand (Python): zwei Stempel, um 2 Pixel versetzt,
    // ergeben einen 6 Pixel breiten Lauf = jede Stempellage, die passt (x = 10, 11, 12), also drei Punkte; ein einzelnes Pixel
    // ohne ganzen Stempel einen vierten.
    Bits b(64, 8);
    b.stempel(10, 2, 4, 2);
    b.stempel(12, 2, 4, 2);
    b.setze(40, 2);
    RasterAusschnitt a;
    a.durchmesser = 2.0;
    a.breite = 64;
    a.hoehe = 8;
    std::vector<uint8_t> aus(64 * 8, 0);
    EXPECT_EQ(rastereBlatt(b.d.data(), b.stride, b.breite, b.hoehe, 4, 2, a, aus.data(), 64), 4u);
}

TEST(BlattRaster, AusschnittUndMassstab)
{
    // Punkt in Blattpixel (100, 50) +- Stempel; Raster ab (90, 40), Massstab 2: Mitte bei ((101-90)*2, (50.5-40)*2) = (22, 21)
    Bits b(200, 100);
    b.stempel(100, 50, 2, 1);
    RasterAusschnitt a;
    a.ox = 90;
    a.oy = 40;
    a.sx = a.sy = 2.0;
    a.durchmesser = 4.0;
    a.breite = a.hoehe = 40;
    std::vector<uint8_t> aus(40 * 40, 0);
    EXPECT_EQ(rastereBlatt(b.d.data(), b.stride, b.breite, b.hoehe, 2, 1, a, aus.data(), 40), 1u);
    EXPECT_EQ(aus[21 * 40 + 22], 255);
    EXPECT_EQ(aus[21 * 40 + 30], 0);
    // ausserhalb des Ausschnitts: nichts gemalt, nichts gezaehlt
    std::vector<uint8_t> leer(40 * 40, 0);
    a.ox = 0;
    a.oy = 0;
    EXPECT_EQ(rastereBlatt(b.d.data(), b.stride, b.breite, b.hoehe, 2, 1, a, leer.data(), 40), 0u);
}

TEST(BlattRaster, DeckungZuBitsMitSchwelle)
{
    const uint8_t deckung[] = {0, 127, 128, 255, 0, 0, 0, 0, 200};
    uint8_t bits[2] = {0xFF, 0xFF};
    deckungZuBits(deckung, sizeof deckung, 9, 1, 128, bits, 2);
    EXPECT_EQ(bits[0], 0x30);   // Pixel 2 und 3
    EXPECT_EQ(bits[1], 0x80);   // Pixel 8
}
