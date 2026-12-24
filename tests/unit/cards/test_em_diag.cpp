/**
 * @file test_em_diag.cpp
 * @brief Unit-Tests: Diagnose der EM1024 — Register B0H, Schrittbetrieb (mode_diag.pld), Fehlereinbau.
 *
 * Soll: mutos8k em1024mmu/gal/mode_diag.pld (PH := DGO mit /DS; /WAIT = DGO xor PH) und
 * em1024mmu/doc (B0H: Bit 2 DGO / /WAIT, Bit 3 /SEGT, Bit 7 LED TEST).
 */
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/bus/k1520_bus.h"
#include "core/cards/em/em.h"
#include "core/cards/k3526/k3526.h"
#include "tools/z8000/z8k_asm.h"

namespace {

constexpr uint16_t kPB = 0xA9, kPAc = 0xAA, kPBc = 0xAB, kB0 = 0xB0;
constexpr uint8_t  N_STOP = 8, RESET16 = 0x10, N_TRQ8 = 0x20, DGO = 0x04;

struct Cyc {
    int st; bool read; uint16_t addr; uint16_t data;
    bool operator==(const Cyc& o) const { return st == o.st && read == o.read && addr == o.addr && data == o.data; }
};

struct Rig {
    K1520Bus bus;
    K3526    ops;
    EM       em;
    uint8_t  latch = 0;
    static EM::Config cfg() { EM::Config c; c.variante = EM::Variante::EM1024; c.mapper = true; return c; }
    Rig() : em(bus, cfg()) {
        ops.attachToBus(bus);
        em.attachToBus();
        em.powerOn();
        bus.ioWrite(kPAc, 0xCF); bus.ioWrite(kPAc, 0xFF);
        bus.ioWrite(kPBc, 0xCF); bus.ioWrite(kPBc, 0x80);
        bus.ioWrite(kPB, RESET16 | N_TRQ8 | N_STOP);
    }
    void start() { bus.ioWrite(kPB, N_TRQ8 | N_STOP); }
    void b0(uint8_t v) { latch = v; bus.ioWrite(kB0, v); }
    uint8_t b0r() { return bus.ioRead(kB0); }
    void load(const std::string& src) {
        z8k::AsmOptions o; o.seg = true;
        z8k::AsmResult a = z8k::assemble(src, o);
        for (auto& e : a.errors) ADD_FAILURE() << "asm Zeile " << e.line << ": " << e.text;
        for (auto& kv : a.image) em.poke(kv.first, kv.second);
    }
    void run(int n = 200) { for (int i = 0; i < n; ++i) em.advance(100); }
};

const char* kProg =
    "  SEG\n  ORG <<0>>%0000\n  DW %0000,%C000,%0000,%0100\n"
    "  ORG <<0>>%0100\n"
    "  LDL RR14,#<<0>>%1FF0\n"
    "  LD R1,#%1357\n"
    "  PUSH @RR14,R1\n"
    "  POP R2,@RR14\n"
    "  LD <<0>>%2000,R2\n"
    "  LDB RL3,<<0>>%2001\n"
    "  OUT %0080,R1\n"
    "  HALT\n";

}  // namespace

/** @test EMDiag/B0H_SegmentbitsLedUndRuecklesen */
TEST(EMDiag, B0H_SegmentbitsLedUndRuecklesen) {
    Rig r;
    EXPECT_EQ(r.b0r(), 0xFC);                 // Bit 4..7 offen, /SEGT = 1, /WAIT = 1
    r.b0(0x83);
    EXPECT_EQ(r.b0r(), 0xFF);
    EXPECT_TRUE(r.em.ledTest());
    EXPECT_EQ(r.em.segmentX(), 3);
    r.b0(DGO);                                // ohne mode_diag aendert DGO nichts an /WAIT
    EXPECT_EQ(r.b0r(), 0xFC);
    EXPECT_FALSE(r.em.ledTest());
}

/** @test EMDiag/B0H_WaitFolgtDgoNurMitDiagnoseGal — Erkennung ohne laufende CPU */
TEST(EMDiag, B0H_WaitFolgtDgoNurMitDiagnoseGal) {
    Rig r;
    r.em.setStepMode(true);
    r.b0(0);
    const bool w0 = r.b0r() & DGO;
    r.b0(DGO);
    const bool w1 = r.b0r() & DGO;
    EXPECT_NE(w0, w1);                        // PH steht: genau eine der beiden Lesungen zeigt WAIT
}

/** @test EMDiag/Schrittbetrieb_ZyklenfolgeWieFreierLauf */
TEST(EMDiag, Schrittbetrieb_ZyklenfolgeWieFreierLauf) {
    std::vector<Cyc> frei;
    {
        Rig r;
        r.load(kProg);
        r.em.setAccessHook([&](const EM::Zugriff& z) {
            if (z.by16) frei.push_back(Cyc{int(z.cycle.st), z.read, z.cycle.addr, 0});
        });
        r.start();
        r.run();
    }
    ASSERT_GT(frei.size(), 20u);

    Rig r;
    r.load(kProg);
    r.em.setStepMode(true);
    r.start();
    r.run(5);
    std::vector<Cyc> schritt;
    uint8_t dgo = 0;
    for (size_t i = 0; i < frei.size(); ++i) {
        ASSERT_TRUE(r.em.standing().valid) << "Zyklus " << i;
        EXPECT_EQ(r.b0r() & DGO, 0) << "Zyklus " << i;
        const auto& s = r.em.standing();
        schritt.push_back(Cyc{int(s.cycle.st), s.cycle.read, s.cycle.addr, 0});
        const bool vorher = r.em.peek(0x2000) != 0xFF;
        r.run(3);                             // ohne DGO-Wechsel geschieht nichts
        EXPECT_EQ(r.em.stepCount(), i);
        EXPECT_EQ(vorher, r.em.peek(0x2000) != 0xFF);
        dgo ^= DGO;
        r.b0(dgo);
        r.run(3);
    }
    EXPECT_EQ(schritt, frei);
    EXPECT_EQ(r.em.peek(0x2000), 0x13);
    EXPECT_EQ(r.em.peek(0x2001), 0x57);
    EXPECT_EQ(r.em.status16(), 0x13);         // das OUT wirkte genau beim Freigeben
    EXPECT_EQ(r.em.u8001().Rg[2], 0x1357);
    EXPECT_EQ(r.em.u8001().Rg[3] & 0xFF, 0x57);
}

/** @test EMDiag/SegtStehtAufB0H */
TEST(EMDiag, SegtStehtAufB0H) {
    Rig r;
    r.start();
    r.bus.ioWrite(kPB, N_TRQ8 | N_STOP);
    auto wr = [&](Z8kStatus st, bool sys, uint8_t seg, uint16_t addr, uint16_t v) {
        Z8kBusCycle c; c.st = st; c.system = sys; c.seg = seg; c.addr = addr; c.read = false;
        r.em.u8001().write(c, v);
    };
    wr(Z8kStatus::SpecialIo, true, 0, 0, EM::kMapEn | EM::kMapProt);
    EXPECT_TRUE(r.b0r() & 0x08);
    wr(Z8kStatus::MemData, false, 0, 0x2000, 1);     // Eintrag nach Netz-Ein: V = 0
    EXPECT_FALSE(r.b0r() & 0x08);
}

/** @test EMDiag/Fehlereinbau_DatenbitUndB0H */
TEST(EMDiag, Fehlereinbau_DatenbitUndB0H) {
    Rig r;
    r.bus.ioWrite(uint16_t(0x8000 | 0xAF), 0x0C);        // Seite 8 frei, beschreibbar
    r.bus.ioWrite(kPB, RESET16 | N_TRQ8 | N_STOP);        // /RAMEN = 0
    r.bus.memWrite(0x8001, 0xFF);
    EXPECT_EQ(r.bus.memRead(0x8001), 0xFF);
    ASSERT_TRUE(r.em.setFault("dbit", 3));
    EXPECT_EQ(r.bus.memRead(0x8001), 0xF7);
    r.bus.memWrite(0x8000, 0xFF);
    EXPECT_EQ(r.bus.memRead(0x8000), 0xFF);               // Bit 3 ist die ungerade Haelfte
    ASSERT_TRUE(r.em.setFault("b0h", 0x10));
    EXPECT_EQ(r.b0r(), 0xEC);
    r.em.clearFaults();
    EXPECT_EQ(r.bus.memRead(0x8001), 0xFF);
    EXPECT_FALSE(r.em.setFault("gibtsnicht", 0));
}

/** @test EMDiag/Fehlereinbau_SystemtermVonMapact
 *  @brief Heil bildet der Systembetrieb alles ab ausser dem Tabellenfenster; `mapsys` n setzt einen anderen Systemterm ein. */
TEST(EMDiag, Fehlereinbau_SystemtermVonMapact) {
    Rig r;
    r.start();
    r.bus.ioWrite(kPB, N_TRQ8 | N_STOP);
    auto cyc = [&](Z8kStatus st, uint8_t seg, uint16_t addr, bool rd) {
        Z8kBusCycle c; c.st = st; c.system = true; c.seg = seg; c.addr = addr; c.read = rd;
        return c;
    };
    auto wr = [&](Z8kStatus st, uint8_t seg, uint16_t addr, uint16_t v) { r.em.u8001().write(cyc(st, seg, addr, false), v); };
    wr(Z8kStatus::Io, 0, 0x0080, 0x00C0);                       // Segmentweiche Modus 2
    for (uint8_t s : {0, 1, 8})
        for (uint16_t a : {0x2000, 0x2800}) wr(Z8kStatus::MemData, uint8_t(64 + s), a, 0x4201);   // (D und I, s, Seite 2) -> 42H
    wr(Z8kStatus::SpecialIo, 0, 0, EM::kMapEn);
    // abgebildet?  Spalten: Befehl Segment 0, Befehl 1 und 8, Daten Segment 0, Daten 1 und 8
    const bool soll[5][4] = {{true, true, true, true}, {false, false, false, false}, {true, false, false, false},
                             {true, true, false, false}, {true, false, true, false}};
    for (int f = -1; f < 4; ++f) {
        r.em.clearFaults();
        if (f >= 0) { ASSERT_TRUE(r.em.setFault("mapsys", uint32_t(f))); }
        for (int daten = 0; daten < 2; ++daten)
            for (uint8_t s : {0, 1, 8}) {
                const auto st = daten ? Z8kStatus::MemData : Z8kStatus::MemInstr;
                EXPECT_EQ(r.em.cellFor16(cyc(st, s, 0x2000, true)),
                          soll[f + 1][2 * daten + (s != 0)] ? 0x42000u : uint32_t(s) << 16 | 0x2000u) << f << " " << daten << " " << int(s);
            }
    }
}
