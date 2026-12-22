/**
 * @file test_em_netz_bausteine.cpp
 * @brief Unit-Tests: die Bausteinmodelle des Netzmodells gegen die Funktionstabellen der Datenblaetter.
 *
 * Soll: 74HCT/ABT245, 244/240, 573, 574, 273, 74ACT74, 74HCT646, statisches RAM, RTC 72421, GAL22V10
 * (AR, Register mit Q-Rueckfuehrung, Ausgangsfreigabe), U855 — je die Zeilen der Funktionstabelle, dazu
 * unbestimmte Steuerpegel.  Die Netze stehen in der Reihenfolge, die bausteine.h je Klasse nennt.
 */
#include <gtest/gtest.h>

#include <memory>

#include "core/cards/em_netz/bausteine.h"
#include "core/cards/em_netz/gal22v10.h"
#include "core/cards/em_netz/u855.h"

using namespace emnetz;

namespace {

/** Ein Baustein mit n offenen Netzen und je einem Aussentreiber. */
struct Pruefplatz {
    Netzwerk netz;
    std::vector<int> n, t;
    explicit Pruefplatz(int anzahl) {
        for (int i = 0; i < anzahl; ++i) {
            n.push_back(netz.neuesNetz("P" + std::to_string(i)));
            t.push_back(netz.neuerTreiber(n.back(), "a" + std::to_string(i)));
        }
    }
    void ruhe() {
        ASSERT_TRUE(netz.beruhige());
        ASSERT_EQ(netz.anzahlKonflikte(), 0);
    }
    void stelle(int pin, int wert) {             // 0, 1, -1 = loslassen
        if (wert < 0) netz.loslassen(t[static_cast<size_t>(pin)]);
        else netz.treibe(t[static_cast<size_t>(pin)], pegel(wert != 0));
    }
    void byte(int ab, int wert, int bits = 8) {
        for (int k = 0; k < bits; ++k) stelle(ab + k, wert < 0 ? -1 : (wert >> k & 1));
    }
    /// -1 = ein Bit ist unbestimmt
    int lies(int ab, int bits = 8) const {
        int w = 0;
        for (int k = 0; k < bits; ++k) {
            const Pegel p = netz.pegel(n[static_cast<size_t>(ab + k)]);
            if (p == Pegel::U) return -1;
            w |= (p == Pegel::H) << k;
        }
        return w;
    }
    Pegel pin(int i) const { return netz.pegel(n[static_cast<size_t>(i)]); }
};

TEST(EmNetzBausteine, Treiber245) {
    Pruefplatz p(18);
    p.netz.neu<Treiber245>("U", p.n);
    constexpr int DIR = 0, OE = 1, A = 2, B = 10;
    p.stelle(OE, 0); p.stelle(DIR, 1); p.byte(A, 0x5A); p.ruhe();
    EXPECT_EQ(p.lies(B), 0x5A);
    p.byte(A, -1); p.stelle(DIR, 0); p.byte(B, 0xC3); p.ruhe();
    EXPECT_EQ(p.lies(A), 0xC3);
    p.stelle(OE, 1); p.byte(B, -1); p.ruhe();
    EXPECT_EQ(p.lies(A), -1);
    EXPECT_EQ(p.lies(B), -1);
}

TEST(EmNetzBausteine, Treiber244Und240) {
    for (const bool inv : {false, true}) {
        Pruefplatz p(18);
        p.netz.neu<Treiber244>("U", p.n, inv);
        p.stelle(0, 0); p.stelle(9, 1);
        p.byte(1, 0x5, 4); p.byte(10, 0x3, 4); p.ruhe();
        EXPECT_EQ(p.lies(5, 4), inv ? 0xA : 0x5);
        EXPECT_EQ(p.lies(14, 4), -1) << "zweite Haelfte hochohmig";
        p.stelle(9, 0); p.ruhe();
        EXPECT_EQ(p.lies(14, 4), inv ? 0xC : 0x3);
        p.stelle(0, -1); p.ruhe();
        EXPECT_EQ(p.lies(5, 4), -1) << "Freigabe unbestimmt";
    }
}

TEST(EmNetzBausteine, Latch573) {
    Pruefplatz p(18);
    p.netz.neu<Latch573>("U", p.n);
    constexpr int OE = 0, LE = 1, D = 2, Q = 10;
    p.stelle(OE, 0); p.stelle(LE, 1); p.byte(D, 0x12); p.ruhe();
    EXPECT_EQ(p.lies(Q), 0x12);
    p.byte(D, 0x34); p.ruhe();
    EXPECT_EQ(p.lies(Q), 0x34) << "transparent";
    p.stelle(LE, 0); p.ruhe();
    p.byte(D, 0x56); p.ruhe();
    EXPECT_EQ(p.lies(Q), 0x34) << "gehalten";
    p.stelle(OE, 1); p.ruhe();
    EXPECT_EQ(p.lies(Q), -1);
    p.stelle(OE, 0); p.ruhe();
    EXPECT_EQ(p.lies(Q), 0x34);
}

TEST(EmNetzBausteine, Register574Und273) {
    for (const bool mr : {false, true}) {
        Pruefplatz p(18);
        p.netz.neu<Register8>("U", p.n, mr);
        constexpr int ST = 0, CLK = 1, D = 2, Q = 10;
        p.stelle(ST, mr ? 1 : 0); p.stelle(CLK, 0); p.byte(D, 0x9C); p.ruhe();
        EXPECT_EQ(p.lies(Q), -1) << "vor dem ersten Takt unbestimmt";
        p.stelle(CLK, 1); p.ruhe();
        EXPECT_EQ(p.lies(Q), 0x9C);
        p.byte(D, 0x11); p.ruhe();
        p.stelle(CLK, 0); p.ruhe();
        EXPECT_EQ(p.lies(Q), 0x9C) << "fallende Flanke tut nichts";
        p.stelle(ST, mr ? 0 : 1); p.ruhe();
        if (mr) EXPECT_EQ(p.lies(Q), 0x00) << "/MR loescht ohne Takt";
        else EXPECT_EQ(p.lies(Q), -1) << "/OE = H: hochohmig";
    }
}

TEST(EmNetzBausteine, Flipflop74) {
    Pruefplatz p(12);
    p.netz.neu<Flipflop74>("U", p.n);
    constexpr int R = 0, D = 1, C = 2, S = 3, Q = 4, NQ = 5;
    p.stelle(R, 1); p.stelle(S, 0); p.stelle(C, 0); p.stelle(D, 0); p.ruhe();
    EXPECT_EQ(p.pin(Q), Pegel::H); EXPECT_EQ(p.pin(NQ), Pegel::L);
    p.stelle(S, 1); p.stelle(R, 0); p.ruhe();
    EXPECT_EQ(p.pin(Q), Pegel::L); EXPECT_EQ(p.pin(NQ), Pegel::H);
    p.stelle(S, 0); p.ruhe();
    EXPECT_EQ(p.pin(Q), Pegel::H); EXPECT_EQ(p.pin(NQ), Pegel::H);
    p.stelle(S, 1); p.stelle(R, 1); p.stelle(D, 1); p.ruhe();
    p.stelle(C, 1); p.ruhe();
    EXPECT_EQ(p.pin(Q), Pegel::H);
    p.stelle(D, 0); p.stelle(C, 0); p.ruhe();
    EXPECT_EQ(p.pin(Q), Pegel::H) << "gehalten";
    p.stelle(C, 1); p.ruhe();
    EXPECT_EQ(p.pin(Q), Pegel::L);
    p.stelle(D, 1); p.stelle(C, 0); p.ruhe();
    p.stelle(C, -1); p.ruhe();
    EXPECT_EQ(p.pin(Q), Pegel::U) << "unbestimmter Takt: D koennte uebernommen sein";
}

TEST(EmNetzBausteine, Treiber646) {
    Pruefplatz p(22);
    p.netz.neu<Treiber646>("U", p.n);
    constexpr int OE = 0, DIR = 1, SAB = 2, SBA = 3, CPAB = 4, CPBA = 5, A = 6, B = 14;
    p.stelle(OE, 1); p.stelle(DIR, 1); p.stelle(SAB, 0); p.stelle(SBA, 0); p.stelle(CPAB, 0); p.stelle(CPBA, 0);
    p.byte(A, 0x21); p.byte(B, 0x43); p.ruhe();
    p.stelle(CPAB, 1); p.stelle(CPBA, 1); p.ruhe();             // Speichern auch bei /OE = H
    p.byte(B, -1); p.byte(A, 0x65); p.stelle(OE, 0); p.ruhe();
    EXPECT_EQ(p.lies(B), 0x65) << "A -> B direkt";
    p.stelle(SAB, 1); p.ruhe();
    EXPECT_EQ(p.lies(B), 0x21) << "A -> B aus dem Register";
    p.stelle(OE, 1); p.ruhe();
    p.byte(A, -1); p.byte(B, 0x87); p.stelle(DIR, 0); p.stelle(OE, 0); p.ruhe();
    EXPECT_EQ(p.lies(A), 0x87) << "B -> A direkt";
    p.stelle(SBA, 1); p.ruhe();
    EXPECT_EQ(p.lies(A), 0x43) << "B -> A aus dem Register";
}

TEST(EmNetzBausteine, Sram) {
    constexpr int AB = 4;                                       // kleines RAM 16 x 8
    Pruefplatz p(AB + 3 + 8);
    Sram& r = p.netz.neu<Sram>("U", p.n, AB);
    constexpr int CE = AB, OE = AB + 1, WE = AB + 2, DQ = AB + 3;
    p.stelle(CE, 1); p.stelle(OE, 1); p.stelle(WE, 1); p.byte(0, 5, AB); p.ruhe();
    EXPECT_EQ(p.lies(DQ), -1);
    p.stelle(CE, 0); p.stelle(OE, 0); p.ruhe();
    EXPECT_EQ(p.lies(DQ), -1) << "ungeschriebene Zelle";
    p.stelle(OE, 1); p.stelle(WE, 0); p.byte(DQ, 0xAB); p.ruhe();
    EXPECT_FALSE(r.bekannt(5)) << "erst das Ende des Impulses schreibt";
    p.byte(0, 5, AB); p.stelle(WE, 1); p.ruhe();
    ASSERT_TRUE(r.bekannt(5));
    EXPECT_EQ(r.lese(5), 0xAB);
    p.byte(DQ, -1); p.stelle(OE, 0); p.ruhe();
    EXPECT_EQ(p.lies(DQ), 0xAB);
    p.stelle(CE, 1); p.ruhe();
    EXPECT_EQ(p.lies(DQ), -1) << "/CE = H: hochohmig";
    // /CE-gesteuertes Schreiben
    p.stelle(OE, 1); p.stelle(WE, 0); p.byte(DQ, 0x3C); p.byte(0, 9, AB); p.ruhe();
    p.stelle(CE, 0); p.ruhe();
    p.stelle(CE, 1); p.ruhe();
    EXPECT_EQ(r.lese(9), 0x3C);
    // Schreiben mit unbestimmter Adresse wird gezaehlt
    p.stelle(0, -1); p.stelle(CE, 0); p.ruhe();
    p.stelle(CE, 1); p.ruhe();
    EXPECT_EQ(r.unklareSchreibzyklen(), 1u);
}

TEST(EmNetzBausteine, Rtc72421Register) {
    Pruefplatz p(12);
    p.netz.neu<Rtc72421>("U", p.n);
    constexpr int CS0 = 0, CS1 = 1, RD = 2, WR = 3, A = 4, D = 8;
    p.stelle(CS0, 1); p.stelle(CS1, 1); p.stelle(RD, 1); p.stelle(WR, 1); p.byte(A, 3, 4); p.ruhe();
    p.stelle(CS0, 0); p.stelle(WR, 0); p.byte(D, 0x9, 4); p.ruhe();
    p.stelle(WR, 1); p.ruhe();
    p.byte(D, -1, 4); p.stelle(RD, 0); p.ruhe();
    EXPECT_EQ(p.lies(D, 4), 0x9);
    p.stelle(CS1, 0); p.ruhe();
    EXPECT_EQ(p.lies(D, 4), -1);
}

// ─── GAL22V10 ────────────────────────────────────────────────────────────────
// Von Hand geschrieben (Bit n = Pin n):  Pin 23 = Pin2 & /Pin3 + Pin4 (aktiv H), Freigabe Pin5;
// Pin 22 = registriert, D = /Q (Teiler), aktiv L, AR = Pin6;  Pin 21 = Rueckfuehrung von Pin 23 (kombinatorisch).
constexpr uint32_t P(int pin) { return 1u << pin; }
const GalTerm T23[] = {{P(2), P(3), 0, 0}, {P(4), 0, 0, 0}};
const GalTerm T22[] = {{0, 0, 0, P(22)}};
const GalTerm T21[] = {{P(23), 0, 0, 0}};
const GalAusgang GAL_AUS[] = {
    {23, false, true, {P(5), 0, 0, 0}, T23, 2},
    {22, true, false, {0, 0, 0, 0}, T22, 1},
    {21, false, true, {0, 0, 0, 0}, T21, 1},
};
const GalProgramm GAL_PROG = {"probe", GAL_AUS, 3, true, {P(6), 0, 0, 0}};

TEST(EmNetzBausteine, Gal22V10) {
    Pruefplatz p(22);                                           // Pins 1..11, 13..23
    Gal22V10& g = p.netz.neu<Gal22V10>("U", p.n, GAL_PROG);
    const auto idx = [](int pin) { return pin < 12 ? pin - 1 : pin - 2; };
    for (int pin = 1; pin <= 6; ++pin) p.stelle(idx(pin), 0);
    p.stelle(idx(5), 1); p.ruhe();
    EXPECT_EQ(p.pin(idx(23)), Pegel::L);
    EXPECT_EQ(p.pin(idx(22)), Pegel::H) << "Einschalten: Q = 0, aktiv L";
    p.stelle(idx(2), 1); p.ruhe();
    EXPECT_EQ(p.pin(idx(23)), Pegel::H);
    EXPECT_EQ(p.pin(idx(21)), Pegel::H) << "Rueckfuehrung ueber den Pin";
    p.stelle(idx(3), 1); p.ruhe();
    EXPECT_EQ(p.pin(idx(23)), Pegel::L);
    p.stelle(idx(2), -1); p.stelle(idx(3), 0); p.ruhe();
    EXPECT_EQ(p.pin(idx(23)), Pegel::U);
    p.stelle(idx(4), 1); p.ruhe();
    EXPECT_EQ(p.pin(idx(23)), Pegel::H) << "ein wahrer Term entscheidet";
    for (int i = 1; i <= 3; ++i) {
        p.stelle(idx(1), 1); p.ruhe();
        EXPECT_EQ(g.zustand(22), pegel(i % 2 == 1)) << "Takt " << i;
        EXPECT_EQ(p.pin(idx(22)), pegel(i % 2 == 0));
        p.stelle(idx(1), 0); p.ruhe();
    }
    p.stelle(idx(6), 1); p.ruhe();
    EXPECT_EQ(g.zustand(22), Pegel::L) << "AR ohne Takt";
    p.stelle(idx(5), 0); p.ruhe();
    EXPECT_EQ(p.pin(idx(23)), Pegel::U) << "nicht freigegeben, kein anderer Treiber";
}

// ─── U855 ────────────────────────────────────────────────────────────────────
struct PioPlatz {
    static constexpr int CE = 0, CD = 1, BA = 2, IORQ = 3, RD = 4, M1 = 5, IEI = 6, IEO = 7, INT = 8, D = 9, PA = 17, PB = 25;
    Pruefplatz p{33};
    U855& pio;
    PioPlatz() : pio(p.netz.neu<U855>("U", p.n)) {
        for (int i : {CE, IORQ, RD, M1, IEI}) p.stelle(i, 1);
        p.netz.setzePull(p.n[INT], Pegel::H);
        p.ruhe();
    }
    void schreibe(int ba, int cd, int wert) {
        p.stelle(BA, ba); p.stelle(CD, cd); p.byte(D, wert); p.stelle(CE, 0); p.ruhe();
        p.stelle(IORQ, 0); p.ruhe();
        p.stelle(IORQ, 1); p.ruhe();
        p.stelle(CE, 1); p.byte(D, -1); p.ruhe();
    }
    int lies(int ba) {
        p.stelle(BA, ba); p.stelle(CD, 0); p.stelle(CE, 0); p.ruhe();
        p.stelle(RD, 0); p.stelle(IORQ, 0); p.ruhe();
        const int w = p.lies(D);
        p.stelle(IORQ, 1); p.stelle(RD, 1); p.stelle(CE, 1); p.ruhe();
        return w;
    }
    void hole(int befehl) {                          // Holezyklus: /M1 mit /RD
        p.stelle(M1, 0); p.byte(D, befehl); p.ruhe();
        p.stelle(RD, 0); p.ruhe();
        p.stelle(RD, 1); p.ruhe();
        p.stelle(M1, 1); p.byte(D, -1); p.ruhe();
    }
};

TEST(EmNetzBausteine, U855Modus3AusgaengeEingaengeUndReset) {
    PioPlatz z;
    EXPECT_EQ(z.p.lies(z.PB), -1) << "nach dem Einschalten Eingaenge";
    z.schreibe(1, 0, 0xA5);                          // Datum vor der Betriebsart: nur gemerkt
    EXPECT_EQ(z.p.lies(z.PB), -1);
    z.schreibe(1, 1, 0xCF); z.schreibe(1, 1, 0x80);  // Port B Modus 3, nur b7 Eingang
    EXPECT_EQ(z.p.lies(z.PB, 7), 0x25);
    EXPECT_EQ(z.p.pin(z.PB + 7), Pegel::U);
    z.p.stelle(z.PB + 7, 1); z.p.ruhe();
    EXPECT_EQ(z.lies(1), 0xA5);
    EXPECT_EQ(z.p.lies(z.D), -1) << "nach dem Lesen gibt der Datenbus frei";
    EXPECT_EQ(z.p.pin(z.IEO), Pegel::H);
    z.p.stelle(z.M1, 0); z.p.ruhe();                 // /M1 allein: Ruecksetzen
    z.p.stelle(z.M1, 1); z.p.ruhe();
    EXPECT_EQ(z.p.lies(z.PB, 7), -1);
}

TEST(EmNetzBausteine, U855InterruptQuittungUndReti) {
    PioPlatz z;
    z.schreibe(0, 1, 0x40);                          // Vektor
    z.schreibe(0, 1, 0xCF); z.schreibe(0, 1, 0xFF);  // Modus 3, alles Eingaenge
    z.p.byte(z.PA, 0x00); z.p.ruhe();
    z.schreibe(0, 1, 0xB7); z.schreibe(0, 1, 0xFE);  // Freigabe, ODER, aktiv H, nur Bit 0
    EXPECT_EQ(z.p.pin(z.INT), Pegel::H);
    z.p.stelle(z.PA, 1); z.p.ruhe();
    EXPECT_EQ(z.p.pin(z.INT), Pegel::L);
    z.p.stelle(z.M1, 0); z.p.ruhe();
    z.p.stelle(z.IORQ, 0); z.p.ruhe();
    EXPECT_EQ(z.p.lies(z.D), 0x40) << "Vektor in der Quittung";
    z.p.stelle(z.IORQ, 1); z.p.ruhe();
    z.p.stelle(z.M1, 1); z.p.ruhe();
    EXPECT_EQ(z.p.pin(z.INT), Pegel::H);
    EXPECT_EQ(z.p.pin(z.IEO), Pegel::L) << "in Bedienung";
    z.hole(0xED);
    z.hole(0x4D);
    EXPECT_EQ(z.p.pin(z.IEO), Pegel::H) << "RETI";
}

}  // namespace
