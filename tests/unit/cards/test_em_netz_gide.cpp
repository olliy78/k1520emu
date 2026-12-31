/**
 * @file test_em_netz_gide.cpp
 * @brief GIDE und Uhr der EM1024/MMU am Netzmodell (Entwurf 53, N5): die Karte GIDE des Emulators fuehrt, die Platine
 *   laeuft als Schatten mit.  Verglichen werden gelesene Bytes, jeder Zyklus am IDE-Stecker und LH.
 */
#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <random>
#include <vector>

#include "core/bus/k1520_bus.h"
#include "core/cards/em_netz/schatten.h"
#include "core/cards/gide/gide.h"
#include "core/cards/k3526/k3526.h"
#include "core/util/os_compat.h"

using emnetz::Pegel;
using k1520::AtaGeraet;
using k1520::Gide;

namespace {

struct Rig {
    std::filesystem::path dir;
    std::unique_ptr<emnetz::Schatten> schatten;        // ueberlebt Karte und GIDE
    emnetz::Befunde befunde;
    K1520Bus bus;
    K3526 ops;
    std::unique_ptr<EM> em;
    std::unique_ptr<Gide> gide;

    Rig() {
        static int n = 0;
        dir = std::filesystem::temp_directory_path() / ("k1520_netzgide_" + std::to_string(k1520::os::processId()) + "_" + std::to_string(n++));
        std::filesystem::create_directories(dir);
        EM::Config c; c.variante = EM::Variante::EM1024; c.mapper = true;
        em = std::make_unique<EM>(bus, c);
        ops.attachToBus(bus);
        em->attachToBus();
        Gide::Config gc; gc.basis = 0xD0;
        gide = std::make_unique<Gide>(gc);
        gide->attachToBus(bus);
        Gide::RtcConfig rc;
        rc.zeitquelle = [] { return int64_t(1'798'000'000); };
        gide->rtcAnlegen(rc);
        std::string f;
        const auto pfad = (dir / "platte.img").string();
        EXPECT_TRUE(AtaGeraet::abbildAnlegen(pfad, 256, &f)) << f;
        EXPECT_TRUE(gide->platte().abbildOeffnen(pfad, AtaGeraet::Geometrie(), &f)) << f;
        schatten = std::make_unique<emnetz::Schatten>(*em, emnetz::Zeitoption::ausUmgebung());
        schatten->beimEnde = [this](const emnetz::Befunde& b) { befunde = b; };
        gide->setSpiegel(schatten.get());
        em->powerOn();
        gide->powerOn();
    }
    ~Rig() {
        ende();
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    void ende() { gide.reset(); em.reset(); }

    void out(unsigned off, uint8_t v, uint8_t hoch = 0) { bus.ioWrite(uint16_t(hoch << 8 | 0xD0 | off), v); }
    uint8_t in(unsigned off, uint8_t hoch = 0) { return bus.ioRead(uint16_t(hoch << 8 | 0xD0 | off)); }
    bool warteDrq() {
        for (int i = 0; i < 100; ++i) if ((in(0xF) & 0x88) == 0x08) return true;
        return false;
    }
    void taskFile(uint8_t sektor) { out(0xA, 1); out(0xB, sektor); out(0xC, 0); out(0xD, 0); out(0xE, 0xA0); }
};

}  // namespace

/**
 * @test EmNetzGide/TaskFileUndSteuerregister
 * @brief Jedes Register mit allen Werten: richtige Gruppe, richtige Adresse, richtiges Byte, D4H bleibt still.
 */
TEST(EmNetzGide, TaskFileUndSteuerregister) {
    Rig r;
    for (int w = 0; w < 256; ++w)
        for (unsigned off : {4u, 7u, 9u, 0xAu, 0xBu, 0xCu, 0xDu, 0xEu}) {
            r.out(off, uint8_t(w), uint8_t(w * 7));
            r.in(off, uint8_t(~w));
        }
    r.out(6, 0x02);
    r.in(6); r.in(0xF);
    r.ende();
    EXPECT_TRUE(r.befunde.gut()) << r.befunde.bericht();
    EXPECT_GT(r.befunde.ide, 3500u);
}

/**
 * @test EmNetzGide/SektorSchreibenUndLesen
 * @brief 16-Bit-Weg in beiden Richtungen mit Zufallsdaten; je Wort genau ein Zyklus am IDE-Stecker.
 */
TEST(EmNetzGide, SektorSchreibenUndLesen) {
    Rig r;
    std::mt19937 z(5);
    for (uint8_t sektor = 1; sektor <= 8; ++sektor) {
        std::vector<uint8_t> soll(512), ist(512);
        for (auto& b : soll) b = uint8_t(z() >> 24);
        r.taskFile(sektor);
        r.out(0xF, 0x30);
        ASSERT_TRUE(r.warteDrq());
        // B laeuft bei OTIR/INIR mit: A8..A15 aendern sich von Byte zu Byte
        for (int i = 0; i < 512; ++i) r.out(8, soll[size_t(i)], uint8_t(255 - i));
        r.in(0xF);
        r.taskFile(sektor);
        r.out(0xF, 0x20);
        ASSERT_TRUE(r.warteDrq());
        for (int i = 0; i < 512; ++i) ist[size_t(i)] = r.in(8, uint8_t(255 - i));
        EXPECT_EQ(ist, soll);
    }
    r.ende();
    EXPECT_TRUE(r.befunde.gut()) << r.befunde.bericht();
}

/**
 * @test EmNetzGide/UhrAlleRegister
 * @brief Alle 16 Register, alle Werte, mit wechselnden A12..A15; gestellt wird unter HOLD.
 */
TEST(EmNetzGide, UhrAlleRegister) {
    Rig r;
    r.out(5, 1, 0xD);                                     // HOLD
    for (unsigned reg = 0; reg < 16; ++reg)
        for (unsigned w = 0; w < 256; w += 3) {
            if (reg == 0xD) w |= 1;
            r.out(5, uint8_t(w), uint8_t(w << 4 | reg));
            r.in(5, uint8_t(~w << 4 | reg));
        }
    r.ende();
    EXPECT_TRUE(r.befunde.gut()) << r.befunde.bericht();
    EXPECT_EQ(r.befunde.ide, 0u);
}

/**
 * @test EmNetzGide/ZufaelligeFolgen
 * @brief 40000 gemischte Zugriffe auf GIDE, Uhr, PIO, Latch B0H, Speicher und M1-Zyklen; Worte werden auch halb abgebrochen.
 *   Ausgenommen ist der Richtungswechsel mitten im Wort: die Karte GIDE hat einen Merker, die Platine zwei.
 */
TEST(EmNetzGide, ZufaelligeFolgen) {
    Rig r;
    std::mt19937 z(20261223);
    bool letztesLesen = false;
    r.in(0xF);                                             // LH ist nach Netz-Ein erst nach einem Task-File-Zugriff bestimmt
    for (int i = 0; i < 40000; ++i) {
        const unsigned w = z();
        const uint8_t d = uint8_t(w >> 24), h = uint8_t(w >> 16);
        const bool lesen = w & 1;
        switch (w >> 1 & 15) {
            case 0: case 1: case 2: case 3: case 4: case 5: {
                const bool l = r.gide->lh() ? letztesLesen : lesen;
                if (l) r.in(8, h); else r.out(8, d, h);
                letztesLesen = l;
                break;
            }
            case 6: case 7: case 8: {
                const unsigned off = 9 + (w >> 8 & 0xFF) % 7;
                if (lesen) r.in(off, h); else r.out(off, d, h);
                break;
            }
            case 9: if (lesen) r.in(5, h); else r.out(5, d, h); break;
            case 10: if (lesen) r.in(6, h); else r.out(6, d & 0x02, h); break;
            case 11: r.taskFile(uint8_t(1 + d % 16)); r.out(0xF, lesen ? 0x20 : 0x30); r.in(0xF); r.in(0xF); break;
            case 12: if (lesen) r.bus.ioRead(0x00B0); else r.bus.ioWrite(0x00B0, d & 3); break;
            case 13: r.bus.memRead(uint16_t(h << 8 | 0xD0 | (d & 0x0F))); break;      // Adresse wie ein GIDE-Tor
            case 14: r.em->onU880M1(); break;
            default: r.in(4 + (d & 3), h); break;
        }
    }
    r.ende();
    EXPECT_TRUE(r.befunde.gut()) << r.befunde.bericht();
    EXPECT_GT(r.befunde.ide, 15000u);
}

/**
 * @test EmNetzGide/NurEigeneTore
 * @brief Alle 256 Tore an der Platine: /IORD, /IOWR, Uhr und Bustreiber nur dort, wo sie hingehoeren.  Speicherzyklen und
 *   Interruptquittungen mit denselben Adressen loesen nichts aus und kippen LH nicht.
 */
TEST(EmNetzGide, NurEigeneTore) {
    emnetz::Adapter a;
    auto* ide = a.platine().teil<emnetz::IdeAttrappe>("X3");
    auto* uhr = a.platine().teil<emnetz::Rtc72421>("U604");
    ASSERT_TRUE(ide && uhr);
    for (unsigned tor = 0; tor < 256; ++tor) {
        const bool em = (tor >= 0xA8 && tor <= 0xAF) || tor == 0xB0;
        const bool platte = tor >= 0xD6 && tor <= 0xDF, rtc = tor == 0xD5;
        for (bool schreiben : {false, true}) {
            a.u880(true, true, 0x00D9, 0);                 // Task-File: LH = 0
            ide->erwarte(tor < 0xD8, tor & 7, 0xA55A);
            for (unsigned r = 0; r < 16; ++r) uhr->schreibe(r, 5);
            const unsigned vorher = uhr->schreibzyklen();
            const auto t = a.u880(true, schreiben, uint16_t(0x0300 | tor), 0x3C);
            // Das erste Schreiben auf D8H geht nur in den Zwischenspeicher
            EXPECT_EQ(ide->zyklen().size(), platte && !(schreiben && tor == 0xD8) ? 1u : 0u) << std::hex << tor << " " << schreiben;
            EXPECT_EQ(uhr->schreibzyklen() - vorher, rtc && schreiben ? 1u : 0u) << std::hex << tor;
            if (!schreiben && !em) EXPECT_EQ(t.wert.bekannt != 0, platte || rtc) << std::hex << tor;
            if (!em) EXPECT_NE(t.rdy, Pegel::L) << std::hex << tor;
        }
    }
    for (int lh = 0; lh < 2; ++lh) {
        a.u880(true, true, 0x00D9, 0);
        if (lh) a.u880(true, false, 0x00D8, 0);
        const Pegel soll = emnetz::pegel(lh != 0);
        ASSERT_EQ(a.pegel("U601", "19"), soll);
        ide->erwarte(0, 0, 0);
        const unsigned vorher = uhr->schreibzyklen();
        for (unsigned tor = 0xD0; tor < 0xE0; ++tor) {
            a.u880(false, false, uint16_t(0x1200 | tor), 0);          // laesst die Adresse stehen
            a.quittung();
            a.m1();
            EXPECT_EQ(a.pegel("U601", "19"), soll) << std::hex << tor;
        }
        EXPECT_TRUE(ide->zyklen().empty());
        EXPECT_EQ(uhr->schreibzyklen(), vorher);
    }
}

/**
 * @test EmNetzGide/ResetMittenImWort
 * @brief /RESET kommt am IDE-Stecker an.  Das GAL loescht LH dabei nicht (die Karte GIDE schon); der erste Zugriff auf das
 *   Task-File bringt beide wieder zusammen, und ohne ihn liefert keine Platte Daten.
 */
TEST(EmNetzGide, ResetMittenImWort) {
    Rig r;
    auto& a = r.schatten->adapter();
    EXPECT_EQ(a.pegel("X3", "1"), Pegel::H);
    // Der Puls braucht eine Breite: mit Zeiten (EM_NETZ_ZEIT) waere er sonst kuerzer als /MR es verlangt
    const auto halte = [&a] { a.platine().netz.laufe(a.platine().netz.zeit() + 5000); a.platine().netz.beruhige(); };
    a.platine().treibe("X1", "A20", Pegel::L); halte();
    EXPECT_EQ(a.pegel("X3", "1"), Pegel::L);
    a.platine().treibe("X1", "A20", Pegel::H); halte();

    r.taskFile(1); r.out(0xF, 0x20); ASSERT_TRUE(r.warteDrq());
    r.in(8);
    ASSERT_TRUE(r.gide->lh());
    r.em->reset(); r.gide->reset();
    EXPECT_FALSE(r.gide->lh());
    EXPECT_EQ(a.pegel("U601", "19"), Pegel::H);
    r.in(0xF);                                             // jeder Treiber fragt zuerst den Status ab
    EXPECT_EQ(a.pegel("U601", "19"), Pegel::L);
    r.taskFile(1); r.out(0xF, 0x20); ASSERT_TRUE(r.warteDrq());
    for (int i = 0; i < 512; ++i) r.in(8);
    r.ende();
    EXPECT_TRUE(r.befunde.gut()) << r.befunde.bericht();
}
