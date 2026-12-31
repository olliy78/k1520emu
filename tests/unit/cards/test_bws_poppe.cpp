/**
 * @file test_bws_poppe.cpp
 * @brief Farb-BWS von Heiko Poppe (Entwurf 55 K7): Register, Reset, Bank, /MEMDI, Zeichengenerator,
 *        Pseudografik, Farben, Vorrang gegen EM und RAM-Floppys.
 */
#include <gtest/gtest.h>

#include <array>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "core/bus/k1520_bus.h"
#include "core/cards/bws_poppe/bws_poppe.h"
#include "core/cards/bws_poppe/chargen_bws_poppe.h"
#include "core/cards/k3526/k3526.h"
#include "core/cards/ramfloppy/ramfloppy.h"

namespace {

/// Bus mit 64 KB RAM und der Karte; @p raf optional VOR der Karte angemeldet.
struct Aufbau {
    K1520Bus bus;
    K3526    ram;
    std::unique_ptr<RamFloppyKarte> raf;
    BwsPoppe bws;

    explicit Aufbau(bool start64 = false, const char* floppy = nullptr)
        : bws(BwsPoppe::Config{start64}) {
        ram.attachToBus(bus);
        bws.attachToBus(bus);
        if (floppy) {
            std::string f;
            raf = ramFloppyErzeugen(floppy, -1, f);
            EXPECT_TRUE(raf && raf->attachToBus(bus, f)) << f;
            raf->powerOn();
        }
    }
    void    out(uint8_t port, uint8_t d) { bus.ioWrite(port, d); }
    uint8_t in(uint8_t port) { return bus.ioRead(port); }
    void    schreibe(int a, uint8_t d) { bus.memWrite(uint16_t(0xF800 + a), d); }
    uint8_t lies(int a) { return bus.memRead(uint16_t(0xF800 + a)); }

    /// Zelle (col, row) im Bildpuffer: Zeilen der Zelle, je ein Bitmuster (1 = Farbe @p an).
    /// Jede andere Farbe als @p an / @p aus ist ein Fehler (0x100).
    std::vector<int> zelle(int col, int row, uint8_t an, uint8_t aus) {
        const int b = bws.format80() ? 8 : 6, h = bws.format80() ? 10 : 8, w = bws.fbWidth();
        std::vector<int> z;
        for (int y = 0; y < h; ++y) {
            int m = 0;
            for (int x = 0; x < b; ++x) {
                const uint8_t p = bws.framebuffer()[(row * h + y) * w + col * b + x];
                if (p == an) m |= 0x80 >> x;
                else if (p != aus) m |= 0x100;
            }
            z.push_back(m);
        }
        return z;
    }
    /// Farbbyte der Zelle 0..n setzen (Bank wechseln, schreiben, zurueck).
    void faerbe(int a, uint8_t farbe) {
        out(0xF2, 1);
        schreibe(a, farbe);
        out(0xF2, 0);
    }
};

}  // namespace

TEST(BwsPoppe, ZeichengeneratorIstDerBeleg) {
    std::ifstream f(ZG_BELEG, std::ios::binary);
    const std::vector<uint8_t> bin((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    ASSERT_EQ(bin.size(), sizeof(CHARGEN_BWS_POPPE));
    EXPECT_TRUE(std::equal(bin.begin(), bin.end(), CHARGEN_BWS_POPPE));
}

/** OUT F1H nur Bit 1..3, OUT F2H nur Bit 0, IN F2H liest alle vier (D4..D7 offen), F1H nicht lesbar. */
TEST(BwsPoppe, RegisterUeberZweiTore) {
    Aufbau a;
    EXPECT_EQ(a.in(0xF2), 0xF2);
    a.out(0xF1, 0xFF);
    EXPECT_EQ(a.in(0xF2), 0xFE);
    a.out(0xF2, 0xFF);
    EXPECT_EQ(a.in(0xF2), 0xFF);
    a.out(0xF1, 0x00);
    EXPECT_EQ(a.in(0xF2), 0xF1) << "F1H laesst Bit 0 stehen";
    a.out(0xF2, 0x0E);
    EXPECT_EQ(a.in(0xF2), 0xF0) << "F2H schreibt nur Bit 0";
    EXPECT_EQ(a.in(0xF1), 0xFF);
}

/** JP4: 80x24 bzw. 64x32; das Register faellt zurueck, die RAMs bleiben. */
TEST(BwsPoppe, ResetNachJp4) {
    for (bool start64 : {false, true}) {
        Aufbau a(start64);
        EXPECT_EQ(a.bws.reg(), start64 ? 0x00 : 0x02);
        EXPECT_EQ(a.bws.fbWidth(), start64 ? 384 : 640);
        EXPECT_EQ(a.bws.fbHeight(), start64 ? 256 : 240);
        a.schreibe(5, 'x');
        a.faerbe(5, 0x1E);
        a.out(0xF1, 0x0E);
        a.out(0xF2, 1);
        a.bws.reset();
        EXPECT_EQ(a.bws.reg(), start64 ? 0x00 : 0x02);
        EXPECT_EQ(a.lies(5), 'x');
        EXPECT_EQ(a.bws.farbe(5, 0), 0x1E);
    }
}

TEST(BwsPoppe, BankZeichenUndFarbe) {
    Aufbau a;
    a.schreibe(0, 'A');
    a.out(0xF2, 1);
    EXPECT_EQ(a.lies(0), 0x07) << "Farb-RAM nach Netz-Ein";
    a.schreibe(0, 0x4A);
    EXPECT_EQ(a.lies(0), 0x4A);
    EXPECT_EQ(a.bws.zeichen(0, 0), 'A') << "Zeichen-RAM auch bei eingeblendetem Farb-RAM";
    a.out(0xF2, 0);
    EXPECT_EQ(a.lies(0), 'A');
}

/** /MEMDI: die Karte antwortet beim Lesen, und der Hauptspeicher schreibt NICHT mit (VHDL: ohne /RD). */
TEST(BwsPoppe, HauptspeicherBleibtUnterDerKarteUnberuehrt) {
    Aufbau a;
    a.ram.fill(0x55);
    a.schreibe(0, 'Q');
    a.schreibe(0x7FF, 'Z');
    EXPECT_EQ(a.lies(0), 'Q');
    EXPECT_EQ(a.lies(0x7FF), 'Z');
    EXPECT_EQ(a.ram.memRead(0xF800), 0x55);
    EXPECT_EQ(a.ram.memRead(0xFFFF), 0x55);
    a.bus.memWrite(0xF7FF, 0x11);
    EXPECT_EQ(a.ram.memRead(0xF7FF), 0x11) << "darunter schreibt das RAM";
}

/** Alle 256 Zeichen in beiden Formaten, beiden 64er-Saetzen, ohne und mit Pseudografik. */
TEST(BwsPoppe, AlleZeichenGegenDenZeichengenerator) {
    struct Fall { uint8_t reg; int basis; bool breit, pseudo; };
    const Fall faelle[] = {{0x02, 0x1000, true, false}, {0x06, 0x1000, true, true},
                           {0x00, 0x0000, false, false}, {0x08, 0x0800, false, false},
                           {0x0A, 0x1000, true, false}};   // Satz 2 wirkt nur in 64x32
    for (const Fall& f : faelle) {
        Aufbau a;
        a.out(0xF1, f.reg);
        for (int c = 0; c < 256; ++c) {
            a.faerbe(c, 0x4A);      // Zeichen 10, Hintergrund 4
            a.schreibe(c, uint8_t(c));
        }
        for (int c = 0; c < 256; ++c) {
            std::vector<int> soll;
            const int breite = f.breit ? 8 : 6;
            const int maske = (0xFF << (8 - breite)) & 0xFF;
            for (int y = 0; y < (f.breit ? 10 : 8); ++y) {
                int m = 0;
                if (y < 8)         m = CHARGEN_BWS_POPPE[f.basis + c * 8 + y];
                else if (f.pseudo) m = CHARGEN_BWS_POPPE[0x1800 + c * 8 + y - 8];
                soll.push_back(m & maske);
            }
            ASSERT_EQ(a.zelle(c % a.bws.cols(), c / a.bws.cols(), 0x0A, 0x04), soll)
                << "Zeichen " << c << " Register " << int(f.reg);
        }
    }
}

/** Die Zwischenzeilen-Dunkeltastung zeigt die Hintergrundfarbe; Umschalten zeichnet neu. */
TEST(BwsPoppe, PseudografikAnUndAus) {
    Aufbau a;
    int c = 0;   // ein Zeichen mit Punkten in den Zwischenzeilen
    while (c < 256 && !(CHARGEN_BWS_POPPE[0x1800 + c * 8] | CHARGEN_BWS_POPPE[0x1800 + c * 8 + 1])) ++c;
    ASSERT_LT(c, 256);
    a.faerbe(0, 0x1F);
    a.schreibe(0, uint8_t(c));
    auto z = a.zelle(0, 0, 0x0F, 0x01);
    EXPECT_EQ(z[8], 0);
    EXPECT_EQ(z[9], 0);
    a.bws.fbClearDirty();
    a.out(0xF1, 0x06);
    EXPECT_TRUE(a.bws.fbDirty());
    z = a.zelle(0, 0, 0x0F, 0x01);
    EXPECT_EQ(z[8], CHARGEN_BWS_POPPE[0x1800 + c * 8]);
    EXPECT_EQ(z[9], CHARGEN_BWS_POPPE[0x1800 + c * 8 + 1]);
}

TEST(BwsPoppe, Palette) {
    const auto& p = BwsPoppe::palette();
    EXPECT_EQ(p[0], 0x000000u);
    EXPECT_EQ(p[1], 0xC80000u) << "Bit 0 = Rot";
    EXPECT_EQ(p[2], 0x00C800u) << "Bit 1 = Gruen";
    EXPECT_EQ(p[4], 0x0000C8u) << "Bit 2 = Blau";
    EXPECT_EQ(p[8], 0x3C3C3Cu) << "Bit 3 = intensiv";
    EXPECT_EQ(p[9], 0xFF3C3Cu);
    EXPECT_EQ(p[15], 0xFFFFFFu);
    for (int i = 0; i < 16; ++i)
        for (int j = i + 1; j < 16; ++j) EXPECT_NE(p[i], p[j]);
}

TEST(BwsPoppe, ZwischenstandRundreise) {
    Aufbau a;
    a.schreibe(100, 'k');
    a.faerbe(100, 0x5C);
    a.out(0xF1, 0x0C);
    a.out(0xF2, 1);
    std::vector<uint8_t> s;
    a.bws.serialize(s);
    Aufbau b;
    ASSERT_TRUE(b.bws.deserialize(s));
    EXPECT_EQ(b.bws.reg(), 0x0D);
    EXPECT_EQ(b.bws.zeichen(36, 1), 'k');
    EXPECT_EQ(b.bws.farbe(36, 1), 0x5C);
    EXPECT_EQ(std::vector<uint8_t>(b.bws.framebuffer(), b.bws.framebuffer() + 384 * 256),
              std::vector<uint8_t>(a.bws.framebuffer(), a.bws.framebuffer() + 384 * 256));
    s.pop_back();
    EXPECT_FALSE(b.bws.deserialize(s));
}

/**
 * Vorrang: MKD256 (volle 64-KB-Seite) und OSS (bis FFFFH) duerfen das Bild nicht beschaedigen, auch
 * wenn sie NACH der Bildschirmkarte angemeldet sind; ohne eingeschaltete Floppy gehoert F800H der Karte.
 */
TEST(BwsPoppe, RamFloppysHabenVorrangVorDemBild) {
    struct Fall { const char* typ; uint8_t port, an, aus; };
    for (const Fall f : {Fall{"mkd256", 0x88, 0x47, 0x00}, Fall{"oss", 0xEE, 0x3C, 0x00}}) {
        Aufbau a(false, f.typ);
        a.schreibe(0, 'B');
        a.schreibe(0x7FF, 'W');
        a.out(f.port, f.an);
        a.schreibe(0, 0x11);
        a.schreibe(0x7FF, 0x22);
        EXPECT_EQ(a.bws.zeichen(0, 0), 'B') << f.typ;
        EXPECT_EQ(a.lies(0), 0x11) << f.typ << ": gelesen wird die Floppy";
        EXPECT_EQ(a.lies(0x7FF), 0x22) << f.typ;
        a.out(f.port, f.aus);
        EXPECT_EQ(a.lies(0), 'B') << f.typ;
        EXPECT_EQ(a.lies(0x7FF), 'W') << f.typ;
    }
}
