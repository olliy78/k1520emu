/**
 * @file test_em_mapper.cpp
 * @brief Unit-Tests: Mapper der EM1024 (Seitenabbildung + Schutz, Entwurf 52).
 *
 * Die Zyklen werden meist direkt als Z8kBusCycle an den Rueckruf des U8001 gelegt (so wie sie
 * an den Pins erscheinen); ein Z8001-Programm prueft den ganzen Weg (CPU, Mapper, SEGT,
 * Quittung).  Soll: doc/design/52_em1024_mapper.md (Studie mutos8k-plus doc/plus/mmu_studie.md 4.7).
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/bus/k1520_bus.h"
#include "core/cards/em/em.h"
#include "core/cards/k3526/k3526.h"
#include "tools/z8000/z8k_asm.h"

namespace {

constexpr uint16_t kPA = 0xA8, kPB = 0xA9, kPAc = 0xAA, kPBc = 0xAB, kAttr = 0xAF;
constexpr uint8_t  N_STOP = 8, RESET16 = 0x10, N_TRQ8 = 0x20;
// Mapper-Register
constexpr uint8_t EN = EM::kMapEn, PROT = EM::kMapProt;
constexpr uint16_t kPortMap = 0x00C0, kPortA33 = 0x0080;

EM::Config cfgMapper(bool mapper = true) {
    EM::Config c; c.variante = EM::Variante::EM1024; c.mapper = mapper;
    return c;
}

struct Rig {
    K1520Bus bus;
    K3526    ops;
    EM       em;
    explicit Rig(EM::Config c = cfgMapper(), bool lauf = true) : em(bus, c) {
        ops.attachToBus(bus);
        em.attachToBus();
        em.powerOn();
        bus.ioWrite(kPAc, 0xCF); bus.ioWrite(kPAc, 0xFF);
        bus.ioWrite(kPBc, 0xCF); bus.ioWrite(kPBc, 0x80);
        portB(RESET16 | N_TRQ8);
        for (int p = 0; p < 16; ++p) attr(p, 0x0F);
        if (lauf) {                                   // RESET16 weg; der U8001 laeuft nur, wenn advance() ruft
            portB(N_TRQ8 | N_STOP);
            io(kPortA33, 0x00C0);                     // Segmentweiche Modus 2 (A33 = C0)
        }
    }
    void portB(uint8_t v) { bus.ioWrite(kPB, v); }
    void attr(int page, uint8_t stored) { bus.ioWrite(uint16_t((page << 12) | kAttr), stored); }

    // ── Zyklen des U8001, direkt an die Karte ───────────────────────────────
    Z8kBusCycle cyc(Z8kStatus st, bool system, uint8_t seg, uint16_t addr, bool word = true, bool read = true) const {
        Z8kBusCycle c; c.st = st; c.system = system; c.seg = seg; c.addr = addr; c.word = word; c.read = read;
        return c;
    }
    uint16_t rd(Z8kStatus st, bool system, uint8_t seg, uint16_t addr, bool word = true) {
        return em.u8001().read(cyc(st, system, seg, addr, word, true));
    }
    void wr(Z8kStatus st, bool system, uint8_t seg, uint16_t addr, uint16_t v, bool word = true) {
        em.u8001().write(cyc(st, system, seg, addr, word, false), v);
    }
    void io(uint16_t port, uint16_t v) { wr(Z8kStatus::Io, true, 0, port, v); }
    uint16_t ioRd(uint16_t port) { return rd(Z8kStatus::Io, true, 0, port); }
    void sio(uint16_t port, uint16_t v) { wr(Z8kStatus::SpecialIo, true, 0, port, v); }
    uint16_t sioRd(uint16_t port) { return rd(Z8kStatus::SpecialIo, true, 0, port); }
    void mapReg(uint8_t v) { sio(0x0000, v); }

    /// Eintrag programmieren: Systembetrieb, Wortschreiben ins Tabellenfenster <<64+seg>>(page<<12 | instr<<11);
    /// der Kontext kommt aus dem Register (danach wiederhergestellt).
    void prog(unsigned ctx, bool instr, unsigned seg, unsigned page, uint8_t phys, uint8_t prot = EM::kProtV | EM::kProtW) {
        const uint8_t keep = em.mapperReg();
        mapReg(uint8_t(ctx));
        wr(Z8kStatus::MemData, true, uint8_t(64 + seg), uint16_t((page << 12) | (instr ? 0x800 : 0)),
           uint16_t((phys << 8) | prot));
        mapReg(keep);
    }
    void setW(uint32_t cell, uint16_t v) { em.poke(cell, uint8_t(v >> 8)); em.poke(cell + 1, uint8_t(v)); }
    uint16_t w(uint32_t cell) const { return uint16_t(em.peek(cell) << 8 | em.peek(cell + 1)); }
};

}  // namespace

// ─── Option und Grundstellung ────────────────────────────────────────────────

/**
 * @test EMMapper/OptionAus_PortC0SchreibtA33UndA35
 * @brief Ohne Mapper-Option dekodiert die Karte wie bisher nur AD7: ein OUT nach %00C0 schreibt
 *   A33/A35 (kein Mapper-Register, kein Fehlerlatch); die EM1024 bleibt bitgleich.
 */
TEST(EMMapper, OptionAus_PortC0SchreibtA33UndA35) {
    Rig r(cfgMapper(false));
    EXPECT_FALSE(r.em.mapperPresent());
    r.io(kPortMap, 0x5AD0);
    r.sio(0x0000, 0x0010);                        // Spezial-E/A: nicht dekodiert
    EXPECT_EQ(r.em.steuer16(), 0xD0);
    EXPECT_EQ(r.em.steuer16(), 0xD0);
    EXPECT_EQ(r.em.status16(), 0x5A);
    EXPECT_EQ(r.em.mapperReg(), 0);
    // Normalbetrieb: keine Abbildung, auch wenn Bit 4 in A33 steht.
    r.io(kPortA33, 0x00C0);
    r.wr(Z8kStatus::MemData, false, 3, 0x1234, 0xBEEF);
    EXPECT_EQ(r.w((3u << 16) | 0x1234), 0xBEEF);
    // IN von %00C0: Status-8 wie bisher (AD7), kein Mapper-Lesewort.
    r.bus.ioWrite(0xAC, 0x77);
    EXPECT_EQ(r.ioRd(kPortMap) >> 8, 0x77);
}

/**
 * @test EMMapper/OptionNurAmEM1024
 * @brief Config::mapper wirkt nur bei EM1024; EM256 ignoriert sie.
 */
TEST(EMMapper, OptionNurAmEM1024) {
    EM::Config c; c.variante = EM::Variante::EM256; c.mapper = true;
    Rig r(c);
    EXPECT_FALSE(r.em.mapperPresent());
}

/**
 * @test EMMapper/IODekodierung_SpezialEA
 * @brief Mit Mapper: Standard-E/A (Status 2, AD7 = 1) schreibt A33/A35 EXAKT wie bisher, auch bei AD6 = 1;
 *   das Mapper-Register liegt im Spezial-E/A (Status 3, jede Portadresse, nur Schreiben dekodiert AD0..7;
 *   Bits 5 und 7 reserviert).  Standard-E/A beruehrt den Mapper nie, Spezial-E/A nie A33/A35.
 *   Lesen (SIN, jede Adresse): nur das Fehlerwort.
 */
TEST(EMMapper, IODekodierung_SpezialEA) {
    Rig r;
    r.io(0x00C0, 0x4AA0);                         // Standard-E/A mit AD7 = AD6 = 1: A33/A35 wie bisher
    EXPECT_EQ(r.em.steuer16(), 0xA0);
    EXPECT_EQ(r.em.status16(), 0x4A);
    EXPECT_EQ(r.em.mapperReg(), 0);
    r.io(0xFFFF, 0x00C0);                         // A33 zurueck auf Modus 2 (Byte-Adresse ungerade, nur AD7 zaehlt)
    EXPECT_EQ(r.em.steuer16(), 0xC0);
    r.sio(0x0000, 0x0035);                        // Spezial-E/A: Mapper-Register
    EXPECT_EQ(r.em.mapperReg(), 0x15);            // Bit 5 reserviert
    EXPECT_EQ(r.em.steuer16(), 0xC0);             // A33 unberuehrt
    EXPECT_EQ(r.em.status16(), 0x00);
    r.sio(0x1234, 0xFFFF);                        // beliebige Portadresse
    EXPECT_EQ(r.em.mapperReg(), 0x5F);            // Bit 5 und 7 reserviert
    r.io(0x0040, 0x0001);                         // Standard-E/A AD7 = 0: nichts
    EXPECT_EQ(r.em.mapperReg(), 0x5F);
    r.wr(Z8kStatus::SpecialIo, true, 0, 0x0000, 0x0020, false);   // SOUTB: Byte auf beiden Haelften
    EXPECT_EQ(r.em.mapperReg(), 0x00);
    r.wr(Z8kStatus::SpecialIo, true, 0, 0x0001, 0x2121, false);
    EXPECT_EQ(r.em.mapperReg(), 0x21 & 0x5F);
    // Lesen: Standard-E/A weiter Status-8 (AD7); Spezial-E/A liefert Register/Latch.
    r.bus.ioWrite(0xAC, 0x5C);
    EXPECT_EQ(r.ioRd(0x00C0) >> 8, 0x5C);
    // SIN: jede Adresse liefert dasselbe Wort, das Fehlerlatch (kein Register-Ruecklesen, keine Lesewahl).
    for (uint16_t a : {0x0000, 0x0002, 0x0004, 0x0006, 0x1234, 0xFFFF}) EXPECT_EQ(r.sioRd(a), 0x0000) << a;
}

/**
 * @test EMMapper/Reset16_LoeschtRegisterNichtSram
 * @brief RESET16 loescht das Register (wie A33) und den SEGT-Latch; die SRAMs behalten ihren Inhalt,
 *   Netz-Ein setzt das Anfangsmuster (Seite FF, Schutz 00).
 */
TEST(EMMapper, Reset16_LoeschtRegisterNichtSram) {
    Rig r;
    EXPECT_EQ(r.em.mapperEntry(0x123), 0xFF);     // Anfangsmuster
    EXPECT_EQ(r.em.mapperProt(0x123), 0x00);
    r.prog(1, false, 1, 0, 0x30);
    const unsigned idx = EM::mapperIndex(1, false, 1, 0);
    r.mapReg(uint8_t(EN | PROT | 1));
    r.wr(Z8kStatus::MemData, false, 1, 0x0000, 1);                 // V = 1, W = 1: ok
    r.em.poke(0x30000, 0);
    r.prog(1, false, 1, 1, 0x31, EM::kProtV);                       // Seite 1 ohne W
    r.wr(Z8kStatus::MemData, false, 1, 0x1000, 1);                  // Verstoss -> SEGT
    ASSERT_TRUE(r.em.segtPending());
    EXPECT_TRUE(r.em.u8001().segtLine());
    r.portB(RESET16 | N_TRQ8);                                      // RESET16 an
    EXPECT_EQ(r.em.mapperReg(), 0);
    EXPECT_FALSE(r.em.segtPending());
    EXPECT_FALSE(r.em.u8001().segtLine());
    EXPECT_EQ(r.em.mapperEntry(idx), 0x30);                         // SRAM bleibt
    EXPECT_EQ(r.em.mapperProt(idx), EM::kProtV | EM::kProtW);
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0911);                      // Latch bleibt (RESET16 loescht ihn nicht)
    r.em.powerOn();                                                 // Netz-Ein: Muster
    EXPECT_EQ(r.em.mapperEntry(idx), 0xFF);
    EXPECT_EQ(r.em.mapperFaultWord(), 0);
}

// ─── Abbildung ───────────────────────────────────────────────────────────────

/**
 * @test EMMapper/MapEn0_ReichtDurch
 * @brief MAPEN = 0 (auch mit Kontext, PROTEN und beliebigem SRAM-Inhalt): Zelle = Segment * 64K + Offset
 *   wie bei der EM1024 ohne Mapper; die SRAMs werden nicht gelesen.
 */
TEST(EMMapper, MapEn0_ReichtDurch) {
    Rig r;
    r.prog(3, false, 2, 5, 0x77);                                   // Eintrag existiert, MAPEN bleibt 0
    r.mapReg(uint8_t(PROT | 3));
    r.wr(Z8kStatus::MemData, false, 2, 0x5ABC, 0xCAFE);
    EXPECT_EQ(r.w((2u << 16) | 0x5ABC), 0xCAFE);
    EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 2, 0x5ABC), 0xCAFE);
    EXPECT_FALSE(r.em.segtPending());                               // kein Schutz bei MAPEN = 0
    EXPECT_EQ(r.em.cellFor16(r.cyc(Z8kStatus::MemData, false, 2, 0x5ABC)), (2u << 16) | 0x5ABC);
}

/**
 * @test EMMapper/Abbildung_IDGetrennt_Seitenoffset
 * @brief Normalbetrieb, MAPEN = 1: Index = Kontext | I/D | Segment | A15..A12; Zelle = Seite << 12 | A11..A0.
 *   Befehlsholen (Status 1100/1101) und Daten (1000/1001/1010/1011) landen auf verschiedenen Seiten;
 *   zwei Kontexte sehen verschiedene Seiten; ein anderes Segment ist ein anderer Eintrag.
 */
TEST(EMMapper, Abbildung_IDGetrennt_Seitenoffset) {
    Rig r;
    r.prog(1, true,  1, 2, 0x10);     // Kontext 1, I, Segment 1, Seite 2 -> phys 0x10000
    r.prog(1, false, 1, 2, 0x20);     // D                                 -> phys 0x20000
    r.prog(2, false, 1, 2, 0x40);     // Kontext 2, D                      -> phys 0x40000
    r.setW(0x10000 | 0x0ABC, 0x1111);
    r.setW(0x20000 | 0x0ABC, 0x2222);
    r.setW(0x40000 | 0x0ABC, 0x4444);
    r.setW((1u << 16) | 0x2ABC, 0x9999);                            // ungemappt (Segment 1 direkt)
    r.mapReg(uint8_t(EN | 1));
    EXPECT_EQ(r.rd(Z8kStatus::MemInstrFirst, false, 1, 0x2ABC), 0x1111);
    EXPECT_EQ(r.rd(Z8kStatus::MemInstr,      false, 1, 0x2ABC), 0x1111);
    for (Z8kStatus st : {Z8kStatus::MemData, Z8kStatus::MemStack, Z8kStatus::MemDataEpu, Z8kStatus::MemStackEpu})
        EXPECT_EQ(r.rd(st, false, 1, 0x2ABC), 0x2222) << int(st);
    r.mapReg(uint8_t(EN | 2));
    EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 1, 0x2ABC), 0x4444);
    // Schreiben geht an die abgebildete Zelle, nicht an Segment 1 direkt.
    r.wr(Z8kStatus::MemData, false, 1, 0x2ABE, 0xA5A5);
    EXPECT_EQ(r.w(0x40000 | 0x0ABE), 0xA5A5);
    EXPECT_EQ(r.w((1u << 16) | 0x2ABE), 0xFFFF);
    // Byte-Zugriffe: gerade = oberes Byte, ungerade = unteres.
    r.wr(Z8kStatus::MemData, false, 1, 0x2AC1, 0x0042, false);
    EXPECT_EQ(r.em.peek(0x40000 | 0x0AC1), 0x42);
    // cellFor16 (Debugger) zeigt dieselbe Zelle ohne Nebenwirkung.
    EXPECT_EQ(r.em.cellFor16(r.cyc(Z8kStatus::MemData, false, 1, 0x2ABC)), 0x40ABCu);
    // Anderes Segment (nicht programmiert) = Anfangsmuster: Seite FF.
    r.setW(0xFF000 | 0x0122, 0x0FF0);
    EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 5, 0x0122), 0x0FF0);
    // Segment kommt aus der Segmentweiche: Modus 0 (A33 Bit 5/6) liefert hier Segment 0, nicht SN.
    r.prog(2, false, 0, 0, 0x55);
    r.setW(0x55000 | 0x0010, 0x5555);
    r.io(kPortA33, 0x0000);                                         // Modus 0, SG = 0
    EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 9, 0x0010), 0x5555);
}

/**
 * @test EMMapper/NichtSpeicher_NieAbgebildet
 * @brief Refresh, E/A und Quittungen laufen nie durch den Mapper, auch nicht mit MAPEN = 1; Status 1110/1111 ebenso.
 */
TEST(EMMapper, NichtSpeicher_NieAbgebildet) {
    Rig r;
    r.prog(0, false, 1, 0, 0x30);
    r.prog(0, true,  1, 0, 0x30);
    r.mapReg(uint8_t(EN | PROT));                                   // Kontext 0, Schutz an
    r.setW(0x30100, 0x7777);
    for (int st : {0, 1, 2, 3, 6, 7, 14, 15})
        for (bool system : {false, true}) {
            r.rd(Z8kStatus(st), system, 1, 0x9100);                 // Seite 9 ungueltig: waere ein Verstoss
            if (st == 2) r.wr(Z8kStatus(st), system, 1, 0x9100, 0x00C0);
            EXPECT_FALSE(r.em.segtPending()) << st;
            EXPECT_EQ(r.em.cellFor16(r.cyc(Z8kStatus(st), system, 1, 0x0100)), 0x10100u) << st;
        }
    EXPECT_EQ(r.w(0x30100), 0x7777);
}

// ─── Programmieren ───────────────────────────────────────────────────────────

/**
 * @test EMMapper/Tabellenfenster_SchreibenUndLesen
 * @brief Systembetrieb, Segment 64 + s (SN6 = 1): Zugriffe gehen in die SRAMs statt in den Speicher,
 *   unabhaengig von MAPEN.  Gerades Byte = Seite, ungerades = Schutz, Wort = beide.  I/D aus Offsetbit
 *   A11, Seite aus A15..A12, Kontext aus dem Register.  Stapelzyklen in Segmenten ohne SN6, Interrupts,
 *   Normalbetrieb bleiben Speicher; der Speicher hinter dem Fenster bleibt unberuehrt.
 */
TEST(EMMapper, Tabellenfenster_SchreibenUndLesen) {
    Rig r;
    r.em.poke((1u << 16) | 0x3800, 0xEE);                           // Speicher in Segment 1
    r.mapReg(4);                                                    // Kontext 4, MAPEN = 0
    r.wr(Z8kStatus::MemData, true, 64 + 1, 0x3800, 0xA205);         // Wort: I, Seite 3 -> 0xA2, Schutz 05
    const unsigned idxI = EM::mapperIndex(4, true, 1, 0x3000);
    EXPECT_EQ(idxI, (4u << 9) | 0x100 | (1u << 4) | 3);
    EXPECT_EQ(r.em.mapperEntry(idxI), 0xA2);
    EXPECT_EQ(r.em.mapperProt(idxI), 0x05);
    EXPECT_EQ(r.em.peek((1u << 16) | 0x3800), 0xEE);                // Speicher unberuehrt
    EXPECT_EQ(r.em.peek((1u << 16) | 0x3801), 0xFF);
    const unsigned idxD = EM::mapperIndex(4, false, 1, 0x3000);
    r.wr(Z8kStatus::MemData, true, 65, 0x3000, 0x3300, false);      // gerades Byte kommt aus v >> 8
    EXPECT_EQ(r.em.mapperEntry(idxD), 0x33);
    EXPECT_EQ(r.em.mapperProt(idxD), 0x00);                         // Anfangsmuster, noch nicht geschrieben
    r.wr(Z8kStatus::MemData, true, 65, 0x3001, 0x0003, false);      // ungerade -> Schutz
    EXPECT_EQ(r.em.mapperProt(idxD), 0x03);
    EXPECT_EQ(r.em.mapperEntry(idxD), 0x33);
    EXPECT_EQ(r.rd(Z8kStatus::MemData, true, 65, 0x3800), 0xA205);
    EXPECT_EQ(r.rd(Z8kStatus::MemData, true, 65, 0x3000), 0x3303);
    EXPECT_EQ(r.rd(Z8kStatus::MemStack, true, 65, 0x3000), 0x3303);
    // SN4/SN5 werden im Fenster ignoriert: Segment 64 + 16 + 32 + 1 = 113 zeigt dieselbe Tabelle.
    EXPECT_EQ(r.rd(Z8kStatus::MemData, true, 113, 0x3800), 0xA205);
    // Anderer Kontext im Register -> andere Eintraege.
    r.mapReg(5);
    EXPECT_EQ(r.rd(Z8kStatus::MemData, true, 65, 0x3800), 0xFF00);  // Anfangsmuster
    // Ohne SN6 ist es Speicher; Stapelzyklen (Push/Trap-Rahmen im Segment 0) bleiben unberuehrt.
    r.wr(Z8kStatus::MemStack, true, 1, 0x3800, 0x1234);
    EXPECT_EQ(r.w((1u << 16) | 0x3800), 0x1234);
    r.wr(Z8kStatus::MemStack, true, 0, 0x0FF0, 0x4321);
    EXPECT_EQ(r.w(0x0FF0), 0x4321);
    EXPECT_EQ(r.em.mapperEntry(EM::mapperIndex(5, true, 1, 0x3000)), 0xFF);
    // Normalbetrieb: SN6 ohne Bedeutung, kein Schreiben in die SRAMs; Segment 65 wirkt wie Segment 1 (SN & 15).
    r.wr(Z8kStatus::MemData, false, 65, 0x3800, 0xDEAD);
    EXPECT_EQ(r.em.mapperEntry(EM::mapperIndex(5, true, 1, 0x3000)), 0xFF);
    EXPECT_EQ(r.w((1u << 16) | 0x3800), 0xDEAD);
    // Das Fenster geht auch bei MAPEN = 1 (Systembetrieb wird nie abgebildet).
    r.mapReg(uint8_t(EN | 6));
    r.wr(Z8kStatus::MemData, true, 66, 0xF000, 0x0101);
    EXPECT_EQ(r.em.mapperEntry(EM::mapperIndex(6, false, 2, 0xF000)), 0x01);
}

/**
 * @test EMMapper/Tabellenfenster_NurMitOption
 * @brief Ohne Mapper bleibt ein Segment >= 16 wie bei der EM1024 bisher (spiegelt auf SN & 15); mit Mapper
 *   ist der Systembetrieb ab SN6 = 1 das Fenster, SN4/SN5 allein (16..63) spiegeln weiter.  Bit 5 des
 *   Registers ist reserviert.
 */
TEST(EMMapper, Tabellenfenster_NurMitOption) {
    Rig o(cfgMapper(false));
    o.wr(Z8kStatus::MemData, true, 65, 0x0100, 0x4242);
    EXPECT_EQ(o.w((1u << 16) | 0x0100), 0x4242);                   // wie bisher: SN & 15
    EXPECT_EQ(o.rd(Z8kStatus::MemData, true, 65, 0x0100), 0x4242);
    Rig r;
    r.wr(Z8kStatus::MemData, true, 17, 0x0100, 0x4343);             // SN4 ohne SN6: Speicher, gespiegelt
    EXPECT_EQ(r.w((1u << 16) | 0x0100), 0x4343);
    r.mapReg(EM::kMapEn | 0x2F);
    EXPECT_EQ(r.em.mapperReg(), uint8_t(EM::kMapEn | 0x0F));
}

// ─── Schutz ──────────────────────────────────────────────────────────────────

/**
 * @test EMMapper/Schutz_V_W_X_SegtUndLatch
 * @brief PROTEN = 1: V = 0 unterdrueckt (Lesen liefert FFFFH, Schreiben nicht ausgefuehrt) und setzt SEGT;
 *   W = 0 sperrt nur Schreiben; X = 1 fuehrt den Zugriff aus und setzt trotzdem SEGT.  Der Fehlerlatch
 *   haelt den ERSTEN Verstoss (Index, Offset, R/W, I/D, Grund) bis zur Quittung (Status 0100), die SEGT
 *   zuruecknimmt.  Mit PROTEN = 0 gibt es keine Pruefung.
 */
TEST(EMMapper, Schutz_V_W_X_SegtUndLatch) {
    Rig r;
    r.prog(1, false, 1, 0, 0x30, EM::kProtV | EM::kProtW);                  // ok
    r.prog(1, false, 1, 1, 0x31, EM::kProtV);                               // nur lesbar
    r.prog(1, false, 1, 2, 0x32, 0x00);                                     // ungueltig
    r.prog(1, false, 1, 3, 0x33, EM::kProtV | EM::kProtW | EM::kProtX);     // Warnzone
    r.prog(1, true,  1, 0, 0x34, EM::kProtV);                               // Code: nur lesbar
    for (uint32_t p = 0x30; p <= 0x34; ++p) r.setW(p << 12, 0x1000 + uint16_t(p));
    // PROTEN = 0: keine Pruefung, auch nicht fuer Seite 2.
    r.mapReg(uint8_t(EN | 1));
    r.wr(Z8kStatus::MemData, false, 1, 0x2000, 0xAAAA);
    EXPECT_EQ(r.w(0x32000), 0xAAAA);
    EXPECT_FALSE(r.em.segtPending());
    r.setW(0x32000, 0x1032);
    r.mapReg(uint8_t(EN | PROT | 1));
    // ok
    r.wr(Z8kStatus::MemData, false, 1, 0x0010, 0x0BAD);
    EXPECT_EQ(r.w(0x30010), 0x0BAD);
    EXPECT_FALSE(r.em.segtPending());
    // W = 0: Lesen ok, Schreiben gesperrt + SEGT + Latch.
    EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 1, 0x1000), 0x1031);
    EXPECT_FALSE(r.em.segtPending());
    r.wr(Z8kStatus::MemData, false, 1, 0x1002, 0x7777);
    EXPECT_EQ(r.w(0x31002), 0xFFFF);                                        // nicht geschrieben
    EXPECT_TRUE(r.em.segtPending());
    EXPECT_TRUE(r.em.u8001().segtLine());
    // Fehlerwort: unten Segment<<4 | A15..A12, oben Bit 8 = 1, 9 = R/W (1 = Lesen), 10 = I, 11..13 = PV PW PX.
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0911);                              // Schreiben, D, PV = 1, PW = 0, Seg 1, Seite 1
    EXPECT_EQ(r.sioRd(0x0000), 0x0911);
    EXPECT_EQ(r.sioRd(0x7776), 0x0911);                                     // jede Adresse
    // Weiterer Verstoss vor der Quittung: der LETZTE gewinnt.
    EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 1, 0x2004), 0xFFFF);          // V = 0: Lesen liefert FFFFH (auf der Platine undefiniert)
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0312);                              // Lesen, PV = PW = PX = 0, Seite 2
    EXPECT_TRUE(r.em.segtPending());
    // Quittung (Status 0100) nimmt SEGT zurueck, Latch bleibt lesbar.
    EXPECT_EQ(r.rd(Z8kStatus::SegTrapAck, true, 0, 0), 0xFFFF);
    EXPECT_FALSE(r.em.segtPending());
    EXPECT_FALSE(r.em.u8001().segtLine());
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0312);
    // V = 0, Schreiben: nicht ausgefuehrt.
    r.wr(Z8kStatus::MemData, false, 1, 0x2000, 0x5555);
    EXPECT_EQ(r.w(0x32000), 0x1032);
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0112);
    r.rd(Z8kStatus::SegTrapAck, true, 0, 0);
    // Programm-Seite, nur lesbar: Befehlsholen ok, Schreiben (I) verletzt W.
    EXPECT_EQ(r.rd(Z8kStatus::MemInstrFirst, false, 1, 0x0000), 0x1034);
    EXPECT_FALSE(r.em.segtPending());
    r.wr(Z8kStatus::MemInstr, false, 1, 0x0000, 0x1111);
    EXPECT_EQ(r.w(0x34000), 0x1034);
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0D10);                              // Schreiben, I, PV
    r.rd(Z8kStatus::SegTrapAck, true, 0, 0);
    // X = 1: ausgefuehrt und SEGT.
    r.wr(Z8kStatus::MemData, false, 1, 0x3000, 0x2468);
    EXPECT_EQ(r.w(0x33000), 0x2468);
    EXPECT_TRUE(r.em.segtPending());
    EXPECT_EQ(r.em.mapperFaultWord(), 0x3913);                              // PV PW PX
    r.rd(Z8kStatus::SegTrapAck, true, 0, 0);
    EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 1, 0x3000), 0x2468);          // Lesen in der Warnzone: Wert + SEGT
    EXPECT_TRUE(r.em.segtPending());
    EXPECT_EQ(r.em.mapperFaultWord(), 0x3B13);
}

/**
 * @test EMMapper/Schutz_U880_Unberuehrt
 * @brief Systembetrieb wird nicht geprueft (auch mit V = 0); der U880 greift ueber das Fenster direkt
 *   auf den Speicher, ohne Abbildung und ohne Schutz.
 */
TEST(EMMapper, Schutz_U880_Unberuehrt) {
    Rig r;
    r.mapReg(uint8_t(EN | PROT | 7));                                       // alle Eintraege V = 0
    // U880-Fenster (Seite 4 = 4000H, A15-8 = 1, A14-8 = 0 -> Zelle 8000H in Segment 0): die Karte
    // greift ohne Abbildung zu.  (Die Zugriffe gehen direkt an die Karte; der Bus-Weg setzt den
    // 8-Bit-Mode voraus, in dem das Mapper-Register von RESET16 geloescht waere.)
    r.attr(4, 0x4);
    r.em.memWrite(0x4123, 0x5A);
    EXPECT_EQ(r.em.peek(0x8123), 0x5A);
    EXPECT_EQ(r.em.memRead(0x4123), 0x5A);
    EXPECT_FALSE(r.em.segtPending());
    EXPECT_EQ(r.em.mapperReg(), uint8_t(EN | PROT | 7));                    // Register nicht angefasst
}

// ─── Save-State ──────────────────────────────────────────────────────────────

/**
 * @test EMMapper/SaveState_Rundlauf_UndAbweisung
 * @brief serialize/deserialize traegt Register, SEGT-Latch, Fehlerlatch und beide SRAMs; eine EM1024
 *   ohne Mapper und eine mit Mapper weisen die Bloecke der jeweils anderen ab.  Ohne Mapper bleibt
 *   der Block um genau die Mapper-Zugabe kuerzer.
 */
TEST(EMMapper, SaveState_Rundlauf_UndAbweisung) {
    Rig r;
    r.prog(9, true, 3, 0xC, 0x7E, 0x07);
    r.mapReg(uint8_t(EN | PROT | 9));
    r.prog(9, false, 3, 0xC, 0x7F, EM::kProtV);
    r.mapReg(uint8_t(EN | PROT | 9));
    r.wr(Z8kStatus::MemData, false, 3, 0xC123, 1);                          // W = 0 -> SEGT, Latch
    ASSERT_TRUE(r.em.segtPending());
    std::vector<uint8_t> blob;
    r.em.serialize(blob);

    Rig b(cfgMapper(), false);
    const uint8_t* p = blob.data();
    ASSERT_TRUE(b.em.deserialize(p, blob.data() + blob.size()));
    EXPECT_EQ(p, blob.data() + blob.size());
    EXPECT_EQ(b.em.mapperReg(), uint8_t(EN | PROT | 9));
    EXPECT_TRUE(b.em.segtPending());
    EXPECT_TRUE(b.em.u8001().segtLine());                                   // Pegel aus dem Latch wiederhergestellt
    EXPECT_EQ(b.em.mapperFaultWord(), r.em.mapperFaultWord());
    EXPECT_EQ(b.em.mapperFaultWord(), 0x093C);                              // Schreiben, D, PV, Seg 3, Seite C
    EXPECT_EQ(b.em.mapperEntry(EM::mapperIndex(9, true, 3, 0xC000)), 0x7E);
    EXPECT_EQ(b.em.mapperProt(EM::mapperIndex(9, true, 3, 0xC000)), 0x07);
    EXPECT_EQ(b.em.mapperEntry(EM::mapperIndex(9, false, 3, 0xC000)), 0x7F);

    Rig ohne(cfgMapper(false), false);                                      // gleiche Variante, ohne Mapper
    p = blob.data();
    EXPECT_FALSE(ohne.em.deserialize(p, blob.data() + blob.size()));
    std::vector<uint8_t> blob0;
    ohne.em.serialize(blob0);
    EXPECT_EQ(blob.size(), blob0.size() + 4 + 2 * 8192);                    // Register, SEGT, Fehlerwort (u16) + 2 SRAMs
    p = blob0.data();
    EXPECT_FALSE(b.em.deserialize(p, blob0.data() + blob0.size()));
}

// ─── Z8001-Programm ──────────────────────────────────────────────────────────

namespace {
const char* kKopf =
    "  SEG\n"
    "  ORG <<0>>%0100\n"
    "  LDL RR14,#<<0>>%0FF0\n"
    "  LD R0,#%0000\n  LDCTL PSAPSEG,R0\n"
    "  LD R0,#%0400\n  LDCTL PSAPOFF,R0\n";

void ladeAssembler(Rig& r, const std::string& src, bool seg, uint32_t zielBasis, uint32_t quellBasis) {
    z8k::AsmOptions o; o.seg = seg;
    z8k::AsmResult a = z8k::assemble(src, o);
    for (auto& e : a.errors) ADD_FAILURE() << "asm Zeile " << e.line << ": " << e.text;
    for (auto& kv : a.image) r.em.poke(zielBasis + (kv.first - quellBasis), kv.second);
}
}  // namespace

/**
 * @test EMMapper/Z8001_Normalbetrieb_CodeUndDatenGetrennt_SegtBeiSchreibschutz
 * @brief Systemprogramm (Segment 0) programmiert Kontext 1, schaltet MAPEN | PROTEN ein und springt per IRET
 *   in ein nichtsegmentiertes Normalprogramm in Segment 1.  Der Code liegt auf der Seite 0x20 (I), die Daten
 *   auf 0x30 (D), eine zweite Datenseite 0x31 ist schreibgeschuetzt.  Das Normalprogramm liest eine
 *   Konstante mit LDR (Programmraum!), schreibt Daten und trifft dann die Schutzseite: der U8001 nimmt den
 *   Segmenttrap am Befehlsende (PSA-Eintrag SEGT), die Routine liest den Fehlerlatch ueber E/A.
 */
TEST(EMMapper, Z8001_Normalbetrieb_CodeUndDatenGetrennt_SegtBeiSchreibschutz) {
    Rig r(cfgMapper(), false);
    // Systemprogramm: Tabelle aufbauen, Mapper einschalten, in den Normalbetrieb springen.
    std::string sys = std::string(kKopf) +
        "  LD R0,#%00C0\n  OUT %0080,R0\n"                    // Segmentweiche Modus 2
        "  LD R0,#%0001\n  SOUT %0000,R0\n"                    // Kontext 1 (Tabellenfenster = Segment 64 + s)
        "  LD R1,#%0003\n  LD <<64>>%0800,R1\n"               // I  seg 0 Seite 0 1:1 (eigener Systemtext)
        "  LD <<64>>%0000,R1\n"                               // D  seg 0 Seite 0 1:1 (Stapel und Daten des Systems)
        "  LD R1,#%2003\n  LD <<65>>%0800,R1\n"               // I  seg 1 Seite 0 -> 0x20, V W
        "  LD R1,#%3003\n  LD <<65>>%0000,R1\n"               // D  seg 1 Seite 0 -> 0x30, V W
        "  LD R1,#%3103\n  LD <<65>>%1000,R1\n"               // D  seg 1 Seite 1 -> 0x31, V W (zunaechst)
        "  LD R1,#%3101\n  LD <<65>>%1000,R1\n"               // ... dann nur V (schreibgeschuetzt)
        "  LD R0,#%0051\n  SOUT %0000,R0\n"                    // MAPEN | PROTEN | Kontext 1
        "  LDL RR2,#<<1>>%0000\n  LD R4,#%0000\n  LD R5,#%0000\n"
        "  PUSHL @RR14,RR2\n  PUSH @RR14,R4\n  PUSH @RR14,R5\n"   // PC, FCW (normal, nichtsegmentiert), Kennung
        "  IRET\n"
        // Segmenttrap-Routine: Fehlerlatch lesen, Mapper aus, anhalten.
        "  ORG <<0>>%0300\n"
        "  SIN R3,%0000\n  LD <<0>>%0080,R3\n"
        "  SIN R3,%7776\n  LD <<0>>%0082,R3\n"
        "  LD R0,#%0000\n  SOUT %0000,R0\n"
        "  HALT\n"
        "  ORG <<0>>%0400+%22\n  DW %C000,%0000,%0300\n";    // PSA SEGT (Z8001: Eintrag * 2 + 2)
    ladeAssembler(r, sys, true, 0, 0);
    // Normalprogramm (nichtsegmentiert), virtuelle Adresse 0 von Segment 1 -> Seite 0x20.
    const std::string usr =
        "  NONSEG\n  ORG %0000\n"
        "  LDR R6,KONST\n"                                    // PC-relativ, Programmraum -> Code-Seite
        "  LD R1,#%1234\n"
        "  LD %0100,R1\n"                                     // Datenseite 0x30
        "  LD R2,%0100\n"
        "  LD %0102,R2\n"
        "  LD R7,%0200\n  LD %0108,R7\n"                      // Daten: 0x30200 (vorbelegt 0xD0D0)
        "  LD %0106,R6\n"                                    // die LDR-Konstante
        "  LD %1000,R1\n"                                     // Schutzseite: SEGT nach diesem Befehl
        "  LD %0104,R1\n"                                     // darf NICHT mehr laufen
        "L: JR L\n"
        "KONST: DW %C0C0\n";
    ladeAssembler(r, usr, false, 0x20000, 0);
    r.setW(0x30200, 0xD0D0);
    r.setW(0x31000, 0xEEEE);
    r.setW(0x20F00, 0xFA11);                                  // Code-Seite hinten: nichts
    // Das virtuelle Segment 1 (ungemappt) darf nicht ausgefuehrt werden: ein Fangprogramm dort.
    r.setW(0x10000, 0xBEEF);
    r.setW(0x00002, 0xC000); r.setW(0x00004, 0x0000); r.setW(0x00006, 0x0100);   // Resetvektor Segment 0
    r.portB(N_TRQ8 | N_STOP);                                 // RESET16 weg
    for (int i = 0; i < 3000 && !r.em.u8001().halted(); ++i) { r.em.onU880M1(); r.em.advance(8); }
    ASSERT_TRUE(r.em.u8001().halted()) << "pc=" << r.em.u8001().pc << " seg=" << int(r.em.u8001().pcSeg);
    // Daten auf Seite 0x30, nicht in Segment 1 direkt, nicht auf Seite 0x20.
    EXPECT_EQ(r.w(0x30100), 0x1234);
    EXPECT_EQ(r.w(0x30102), 0x1234);
    EXPECT_EQ(r.w(0x30106), 0xC0C0);                          // LDR las die Code-Seite (Programmraum), nicht die Daten-Seite
    EXPECT_EQ(r.w(0x30108), 0xD0D0);                          // normales LD las die Daten-Seite
    EXPECT_EQ(r.w(0x30104), 0xFFFF);                          // der Befehl nach dem schreibenden lief nicht (Anfangsfuellung)
    EXPECT_NE(r.w(0x10100), 0x1234);
    EXPECT_NE(r.w(0x20100), 0x1234);
    EXPECT_EQ(r.w(0x31000), 0xEEEE);                          // Schreiben unterdrueckt
    // Fehlerlatch aus der Trap-Routine: Schreiben, W = 0, SEGT anstehend beim ersten Lesen.
    // (Die CPU quittiert vor der Routine: SEGT ist beim Lesen schon zurueckgenommen.)
    EXPECT_EQ(r.w(0x0080), 0x0911);
    EXPECT_EQ(r.w(0x0082), 0x0911);                                          // andere Portadresse, dasselbe Wort
    EXPECT_FALSE(r.em.u8001().segtLine());
    EXPECT_EQ(r.em.u8001().lastException().kind, Z8kException::SegmentTrap);
}

/**
 * @test EMMapper/Schutz_XWarnung_UeberschreibtGesperrtenNicht
 * @brief Eine reine X-Warnung laedt das Fehlerlatch nur ohne anstehende SEGT; ein gesperrter Zugriff
 *   laedt es immer.
 */
TEST(EMMapper, Schutz_XWarnung_UeberschreibtGesperrtenNicht) {
    Rig r;
    r.prog(1, false, 1, 1, 0x31, EM::kProtV);                               // nur lesbar
    r.prog(1, false, 1, 3, 0x33, EM::kProtV | EM::kProtW | EM::kProtX);     // Warnzone
    r.mapReg(uint8_t(EN | PROT | 1));
    r.wr(Z8kStatus::MemData, false, 1, 0x1000, 1);                          // gesperrt
    ASSERT_EQ(r.em.mapperFaultWord(), 0x0911);
    r.wr(Z8kStatus::MemData, false, 1, 0x3000, 2);                          // X-Warnung bei anstehender SEGT
    EXPECT_EQ(r.w(0x33000), 0x0002);                                        // ausgefuehrt
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0911);                              // Latch unveraendert
    r.rd(Z8kStatus::SegTrapAck, true, 0, 0);
    r.wr(Z8kStatus::MemData, false, 1, 0x3000, 3);                          // X-Warnung zuerst
    EXPECT_EQ(r.em.mapperFaultWord(), 0x3913);
    r.wr(Z8kStatus::MemData, false, 1, 0x1000, 1);                          // dann gesperrt: gewinnt
    EXPECT_EQ(r.em.mapperFaultWord(), 0x0911);
    EXPECT_TRUE(r.em.segtPending());
}

// ─── Abbildung des Systembetriebs (GAL SEGSEL; Befehle Segment 0 seit 2026-12-23, alles seit 2026-12-24) ─

/**
 * @test EMMapper/Systembetrieb_AllesAbgebildetAusserFenster
 * @brief MAPEN = 1: Befehle, Daten, Stapel und EPU aller Segmente laufen auch im Systembetrieb durch den Mapper
 *   (SN4/SN5 gehen nicht ein), nur SN6 = 1 ist das Tabellenfenster; MAPEN = 0 aendert nichts.
 */
TEST(EMMapper, Systembetrieb_AllesAbgebildetAusserFenster) {
    Rig r;
    for (int seg : {0, 1, 15}) {
        r.prog(0, true,  uint8_t(seg), 2, uint8_t(0x40 + seg));     // I
        r.prog(0, false, uint8_t(seg), 2, uint8_t(0x80 + seg));     // D
        r.setW(uint32_t(0x40 + seg) << 12 | 0xABC, uint16_t(0x1100 + seg));
        r.setW(uint32_t(0x80 + seg) << 12 | 0xABC, uint16_t(0x2200 + seg));
        r.setW(uint32_t(seg) << 16 | 0x2ABC, uint16_t(0x0A00 + seg));   // Segment direkt
    }
    const Z8kStatus befehl[] = {Z8kStatus::MemInstr, Z8kStatus::MemInstrFirst};
    const Z8kStatus daten[] = {Z8kStatus::MemData, Z8kStatus::MemStack, Z8kStatus::MemDataEpu, Z8kStatus::MemStackEpu};
    for (bool an : {false, true}) {
        r.mapReg(an ? EN : 0);
        for (int seg : {0, 1, 15})
            for (int sn45 : {0x00, 0x10, 0x20, 0x30}) {             // SN4/SN5 nicht dekodiert
                const uint8_t sn = uint8_t(seg | sn45);
                for (Z8kStatus st : befehl) EXPECT_EQ(r.rd(st, true, sn, 0x2ABC), (an ? 0x1100 : 0x0A00) + seg) << int(st) << " SN " << int(sn);
                for (Z8kStatus st : daten)  EXPECT_EQ(r.rd(st, true, sn, 0x2ABC), (an ? 0x2200 : 0x0A00) + seg) << int(st) << " SN " << int(sn);
                EXPECT_EQ(r.em.cellFor16(r.cyc(daten[0], true, sn, 0x2ABC)),
                          an ? uint32_t(0x80 + seg) << 12 | 0xABCu : uint32_t(seg) << 16 | 0x2ABCu);
            }
        EXPECT_EQ(r.rd(daten[0], true, 0x40, 0x2000), 0x8003);      // Fenster: der Eintrag selbst
    }
    // LDR/LDAR-Schreiben laeuft mit Programmraumstatus, gewoehnliches Schreiben mit Datenstatus
    r.wr(befehl[0], true, 0, 0x2ABE, 0x5A5A);
    r.wr(daten[1], true, 0, 0x2ABE, 0xA5A5);
    EXPECT_EQ(r.w(0x40ABE), 0x5A5A);
    EXPECT_EQ(r.w(0x80ABE), 0xA5A5);
    // der Index haengt an der Segmentweiche (Modus 0, SG = 1), das Fenster an SN6
    r.io(kPortA33, 0x0020);
    EXPECT_EQ(r.rd(daten[0], true, 0, 0x2ABC), 0x2201);
}

/**
 * @test EMMapper/Systembetrieb_SchutzGiltMit
 * @brief PROTEN: ungueltige und schreibgeschuetzte Seiten sperren auch Zugriffe des Systembetriebs (FFFFH, SEGT, Fehlerwort),
 *   die Warnzone meldet nur.
 */
TEST(EMMapper, Systembetrieb_SchutzGiltMit) {
    Rig r;
    r.prog(0, true,  0, 3, 0x10, EM::kProtW);                       // V = 0
    r.prog(0, false, 0, 3, 0x20, 0);
    r.prog(0, false, 2, 4, 0x21, EM::kProtV);
    r.prog(0, false, 0, 5, 0x22, EM::kProtV | EM::kProtW | EM::kProtX);
    r.setW(0x10000, 0x1234); r.setW(0x20000, 0x4321); r.setW(0x21000, 0x5555);
    r.mapReg(uint8_t(EN | PROT));
    auto verstoss = [&](uint16_t wort) {
        EXPECT_TRUE(r.em.segtPending());
        EXPECT_TRUE(r.em.u8001().segtLine());
        EXPECT_EQ(r.em.mapperFaultWord(), wort);
        r.rd(Z8kStatus::SegTrapAck, true, 0, 0);
        EXPECT_FALSE(r.em.segtPending());
    };
    EXPECT_EQ(r.rd(Z8kStatus::MemInstrFirst, true, 0, 0x3000), 0xFFFF);
    verstoss(0x1703);                                               // Seite 3, Lesen, I, PW
    EXPECT_EQ(r.rd(Z8kStatus::MemData, true, 0, 0x3000), 0xFFFF);
    verstoss(0x0303);
    r.wr(Z8kStatus::MemStack, true, 0, 0x3000, 0x9999);
    verstoss(0x0103);
    EXPECT_EQ(r.w(0x20000), 0x4321);
    EXPECT_EQ(r.rd(Z8kStatus::MemData, true, 2, 0x4000), 0x5555);
    EXPECT_FALSE(r.em.segtPending());
    r.wr(Z8kStatus::MemData, true, 2, 0x4000, 0x9999);
    verstoss(0x0924);
    EXPECT_EQ(r.w(0x21000), 0x5555);
    r.wr(Z8kStatus::MemStack, true, 0, 0x5000, 0x7777);             // Warnzone: ausgefuehrt
    verstoss(0x3905);
    EXPECT_EQ(r.w(0x22000), 0x7777);
}

/**
 * @test EMMapper/Z8001_SystemTextUmzug_MapenNahtlos_TrapAusKopie
 * @brief Ein Systemprogramm kopiert seinen Text (Segment 0, Seite 0, samt PSA) nach Segment 15, schaltet
 *   MAPEN | PROTEN ein, laeuft nahtlos weiter, ueberschreibt den alten Text im Datenraum mit HALT und nimmt
 *   dann einen System-Call-Trap an: PSA und Routine kommen aus der Kopie, LDR liest sie auch.
 */
TEST(EMMapper, Z8001_SystemTextUmzug_MapenNahtlos_TrapAusKopie) {
    Rig r(cfgMapper(), false);
    const std::string sys =
        "  SEG\n  ORG <<0>>%0100\n"
        "  LDL RR14,#<<0>>%1FF0\n"                              // Stapel ausserhalb der Textseite
        "  LD R0,#%0000\n  LDCTL PSAPSEG,R0\n  LD R0,#%0400\n  LDCTL PSAPOFF,R0\n"
        "  LD R0,#%00C0\n  OUT %0080,R0\n"                      // Segmentweiche Modus 2
        "  LDL RR2,#<<15>>%0000\n  LDL RR4,#<<0>>%0000\n  LD R6,#%0800\n"
        "COPY: LD R1,@RR4\n  LD @RR2,R1\n  INC R3,#2\n  INC R5,#2\n  DEC R6,#1\n  JR NZ,COPY\n"
        "  LD R1,#%F003\n  LD <<64>>%0800,R1\n"                 // I seg 0 Seite 0 -> 0xF0, V W
        "  LD R1,#%0003\n  LD <<64>>%0000,R1\n"                 // D seg 0 Seite 0 bis 2 1:1
        "  LD R1,#%0103\n  LD <<64>>%1000,R1\n  LD R1,#%0203\n  LD <<64>>%2000,R1\n"
        "  LD R0,#%0050\n  SOUT %0000,R0\n"                     // MAPEN | PROTEN
        // ab hier kommt jeder Befehl aus der Kopie: alten Text im Datenraum mit HALT ueberschreiben
        "  LDL RR4,#<<0>>%0000\n  LD R1,#%7A00\n  LD R6,#%0800\n"
        "FUELL: LD @RR4,R1\n  INC R5,#2\n  DEC R6,#1\n  JR NZ,FUELL\n"
        "  SC #5\n"
        "  LDR R7,KONST\n  LD <<0>>%2002,R7\n"
        "  LD R7,<<0>>%0100\n  LD <<0>>%2004,R7\n"              // normales LD liest den Datenraum
        "  HALT\n"
        "KONST: DW %C0DE\n"
        "  ORG <<0>>%0300\n  LD R3,#%5C5C\n  LD <<0>>%2000,R3\n  IRET\n"
        "  ORG <<0>>%0400+%1A\n  DW %C000,%0000,%0300\n";       // PSA SC
    ladeAssembler(r, sys, true, 0, 0);
    r.setW(0x00002, 0xC000); r.setW(0x00004, 0x0000); r.setW(0x00006, 0x0100);
    r.portB(N_TRQ8 | N_STOP);
    for (int i = 0; i < 20000 && !r.em.u8001().halted(); ++i) { r.em.onU880M1(); r.em.advance(16); }
    ASSERT_TRUE(r.em.u8001().halted()) << "pc=" << r.em.u8001().pc << " seg=" << int(r.em.u8001().pcSeg);
    EXPECT_EQ(r.w(0x2000), 0x5C5C);                             // Trap ueber die PSA der Kopie
    EXPECT_EQ(r.w(0x2002), 0xC0DE);                             // LDR: Programmraum = Kopie
    EXPECT_EQ(r.w(0x2004), 0x7A00);                             // Daten: Segment 0 selbst, ueberschrieben
    EXPECT_EQ(r.w(0x0100), 0x7A00);
    EXPECT_NE(r.w(0xF0100), 0x7A00);                            // die Kopie blieb
    EXPECT_FALSE(r.em.segtPending());
    EXPECT_EQ(r.em.u8001().lastException().kind, Z8kException::SystemCall);
}

/**
 * @test EMMapper/SinSout_ImNormalbetrieb_PrivilegierterBefehlstrap
 * @brief SOUT und SIN sind privilegiert: im Normalbetrieb loesen sie den Privileged-Instruction-Trap aus
 *   und aendern das Mapper-Register nicht.
 */
TEST(EMMapper, SinSout_ImNormalbetrieb_PrivilegierterBefehlstrap) {
    Rig r(cfgMapper(), false);
    std::string sys = std::string(kKopf) +
        "  LD R0,#%00C0\n  OUT %0080,R0\n"
        "  LD R0,#%0003\n  SOUT %0000,R0\n"                     // Kontext 3
        "  LDL RR2,#<<1>>%0000\n  LD R4,#%0000\n  LD R5,#%0000\n"
        "  PUSHL @RR14,RR2\n  PUSH @RR14,R4\n  PUSH @RR14,R5\n  IRET\n"
        "  ORG <<0>>%0300\n  LD R3,#%1111\n  LD <<0>>%0080,R3\n  HALT\n"
        "  ORG <<0>>%0400+%12\n  DW %C000,%0000,%0300\n";           // PSA PRIV (Z8001: %08 * 2 + 2)
    ladeAssembler(r, sys, true, 0, 0);
    ladeAssembler(r, "  NONSEG\n  ORG %0000\n  LD R0,#%0010\n  SOUT %0000,R0\n  SIN R1,%0000\n  HALT\n", false, 0x10000, 0);
    r.setW(0x00002, 0xC000); r.setW(0x00004, 0x0000); r.setW(0x00006, 0x0100);
    r.portB(N_TRQ8 | N_STOP);
    for (int i = 0; i < 3000 && !r.em.u8001().halted(); ++i) { r.em.onU880M1(); r.em.advance(8); }
    ASSERT_TRUE(r.em.u8001().halted());
    EXPECT_EQ(r.em.u8001().lastException().kind, Z8kException::Privileged);
    EXPECT_EQ(r.w(0x0080), 0x1111);                                          // Trap-Routine lief
    EXPECT_EQ(r.em.mapperReg(), 0x03);                                       // SOUT im Normalbetrieb ohne Wirkung
}

// ─── Einschaltzustand ────────────────────────────────────────────────────────

namespace {
/// Alles, was nach Netz-Ein unbestimmt ist; die Tabellen ueber das Fenster aller 16 Kontexte gelesen.
struct Einschaltbild {
    std::vector<uint8_t> dram, attr;
    std::vector<uint16_t> tab;
    uint8_t a35 = 0; uint16_t fehler = 0;
    bool operator==(const Einschaltbild& o) const {
        return dram == o.dram && attr == o.attr && tab == o.tab && a35 == o.a35 && fehler == o.fehler;
    }
};
Einschaltbild bild(Rig& r) {
    Einschaltbild b;
    for (uint32_t i = 0; i < r.em.size(); ++i) b.dram.push_back(r.em.peek(i));
    for (int s = 0; s < 16; ++s) b.attr.push_back(r.em.attribute(s));
    b.a35 = r.em.status16(); b.fehler = r.em.mapperFaultWord();
    const uint8_t keep = r.em.mapperReg();
    for (unsigned ctx = 0; ctx < 16; ++ctx) {
        r.mapReg(uint8_t(ctx));
        for (unsigned seg = 0; seg < 16; ++seg)
            for (unsigned o = 0; o < 0x10000; o += 0x800)
                b.tab.push_back(r.rd(Z8kStatus::MemData, true, uint8_t(64 + seg), uint16_t(o)));
    }
    r.mapReg(keep);
    return b;
}
struct Einschalten : Rig {      // Rig programmiert A22 und A33/A35: noch einmal einschalten
    explicit Einschalten(uint32_t saat, bool mapper = true) : Rig(mit(saat, mapper)) { em.powerOn(); }
    static EM::Config mit(uint32_t saat, bool mapper) { EM::Config c = cfgMapper(mapper); c.einschalt_saat = saat; return c; }
};
}  // namespace

/**
 * @test EMMapper/Einschaltzustand_VorgabeFestesMuster
 * @brief Ohne Saat bleibt alles beim festen Muster (Seite FF, Schutz 00, Speicher FF, A22 = F).
 */
TEST(EMMapper, Einschaltzustand_VorgabeFestesMuster) {
    Einschalten r(0);
    const Einschaltbild b = bild(r);
    ASSERT_EQ(b.tab.size(), 8192u);
    EXPECT_EQ(std::count(b.tab.begin(), b.tab.end(), 0xFF00), 8192);
    EXPECT_EQ(std::count(b.dram.begin(), b.dram.end(), 0xFF), long(b.dram.size()));
    EXPECT_EQ(std::count(b.attr.begin(), b.attr.end(), 0x0F), 16);
    EXPECT_EQ(b.a35, 0); EXPECT_EQ(b.fehler, 0);
}

/**
 * @test EMMapper/Einschaltzustand_ZufallWiederholbar
 * @brief Gleiche Saat = gleiche Werte, andere Saat = andere; feste Bits des Fehlerworts bleiben fest,
 *   und was ein Reset setzt, ist weiter definiert (MAPEN = 0, keine SEGT).
 */
TEST(EMMapper, Einschaltzustand_ZufallWiederholbar) {
    Einschalten a(1), b(1), c(2);
    EXPECT_EQ(a.em.mapperReg(), 0); EXPECT_FALSE(a.em.segtPending());
    const Einschaltbild ba = bild(a), bb = bild(b), bc = bild(c);
    EXPECT_TRUE(ba == bb);
    EXPECT_NE(ba.dram, bc.dram); EXPECT_NE(ba.tab, bc.tab); EXPECT_NE(ba.attr, bc.attr);
    EXPECT_EQ(ba.fehler & 0xC100, 0x0100); EXPECT_EQ(bc.fehler & 0xC100, 0x0100);
    // Beide Tabellen sind wirklich durchgemischt: jedes Bit rund zur Haelfte 1.
    for (int bit = 0; bit < 16; ++bit) {
        const auto n = std::count_if(ba.tab.begin(), ba.tab.end(), [bit](uint16_t v) { return v >> bit & 1; });
        EXPECT_GT(n, 3700) << bit; EXPECT_LT(n, 4500) << bit;
    }
}

/**
 * @test EMMapper/Einschaltzustand_ResetBehaeltTabellen
 * @brief Ein Reset loescht weder Tabellen noch Speicher (wie die SRAMs der Platine).
 */
TEST(EMMapper, Einschaltzustand_ResetBehaeltTabellen) {
    Einschalten r(7);
    const Einschaltbild vor = bild(r);
    r.em.reset();
    EXPECT_TRUE(bild(r) == vor);
}

/**
 * @test EMMapper/Einschaltzustand_VergessenerEintragFaelltAuf
 * @brief Wofuer der Schalter da ist: mit festem Muster meldet der Schutz jeden vergessenen Eintrag, mit
 *   Zufallswerten trifft ein Teil still eine falsche Seite.
 */
TEST(EMMapper, Einschaltzustand_VergessenerEintragFaelltAuf) {
    for (uint32_t saat : {0u, 3u}) {
        Rig r(Einschalten::mit(saat, true));
        r.mapReg(uint8_t(EM::kMapEn | EM::kMapProt | 1));
        int still = 0;
        for (unsigned seg = 0; seg < 16; ++seg)
            for (unsigned p = 0; p < 16; ++p) {
                r.rd(Z8kStatus::MemData, false, uint8_t(seg), uint16_t(p << 12));
                if (r.em.segtPending()) r.rd(Z8kStatus::SegTrapAck, true, 0, 0);
                else ++still;
            }
        if (saat) EXPECT_GT(still, 20); else EXPECT_EQ(still, 0);
    }
}

// ─── 4 MB (RAM-Platine, GAL MAPCTL voll4m; mutos8k em1024mmu/doc/ram4m.md) ────
// Diese Faelle laufen als em_netz_schatten_mapper auch gegen das Netzmodell voll4m (Vergleich nach jedem Zyklus und
// am Ende ueber den ganzen Speicher).

namespace {

EM::Config cfg4m(uint32_t saat = 0) {
    EM::Config c = cfgMapper();
    c.ram4m = true;
    c.einschalt_saat = saat;
    return c;
}
constexpr uint16_t kB0 = 0xA8 + EM::kRegSegX;
/// Schutzbyte mit den Seitenbits 8/9 (Bit 3/4)
constexpr uint8_t prot4(unsigned mb) { return uint8_t((mb << 3) | EM::kProtV | EM::kProtW); }
/// U880-Fenster: Seite 4 (4000H) als schreibbare Seite der Karte, A15/A14 = 01, im 8-Bit-Mode
void fenster(Rig& r) {
    r.portB(RESET16 | N_TRQ8);                        // 8-Bit-Mode, RAMEN
    r.attr(4, 0x08);                                  // PEN, WE; A14 = 1, A15 = 0
}

}  // namespace

/**
 * @test EMMapper4M/Seitennummer10Bit
 * @brief Schutzbyte Bit 3/4 sind Seitenbit 8/9: dieselben unteren acht Bits treffen in jedem Megabyte eigene Zellen, mit und
 *   ohne PROTEN, egal was in B0H steht.
 */
TEST(EMMapper4M, Seitennummer10Bit) {
    Rig r(cfg4m());
    ASSERT_EQ(r.em.size(), 4u << 20);
    for (unsigned mb = 0; mb < 4; ++mb) r.prog(0, false, 1, mb, 0x23, prot4(mb));
    r.mapReg(EN);
    for (unsigned mb = 0; mb < 4; ++mb) r.wr(Z8kStatus::MemData, false, 1, uint16_t(mb << 12 | 0x456), uint16_t(0xA000 + mb));
    for (unsigned mb = 0; mb < 4; ++mb) {
        const uint32_t cell = (mb << 20) | 0x23456;
        EXPECT_EQ(r.w(cell), 0xA000 + mb) << mb;
        EXPECT_EQ(r.em.cellFor16(r.cyc(Z8kStatus::MemData, false, 1, uint16_t(mb << 12 | 0x456))), cell) << mb;
        EXPECT_EQ(r.em.mapperPage(EM::mapperIndex(0, false, 1, uint16_t(mb << 12))), (mb << 8) | 0x23u) << mb;
    }
    r.bus.ioWrite(kB0, 0x18);                          // Latch auf MB 3: abgebildete Zyklen kuemmert es nicht
    r.mapReg(EN | PROT);
    for (unsigned mb = 0; mb < 4; ++mb)
        EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 1, uint16_t(mb << 12 | 0x456)), 0xA000 + mb) << mb;
    EXPECT_FALSE(r.em.segtPending());
}

/**
 * @test EMMapper4M/LatchFuerNichtAbgebildeteZyklen
 * @brief B0H Bit 3/4 = MA20/MA21 des U8001 ohne Abbildung (MAPEN = 0); das Tabellenfenster haengt nicht daran;
 *   /RESET loescht das Latch.
 */
TEST(EMMapper4M, LatchFuerNichtAbgebildeteZyklen) {
    Rig r(cfg4m());
    for (unsigned mb = 0; mb < 4; ++mb) {
        r.bus.ioWrite(kB0, uint8_t(mb << 3));
        EXPECT_EQ(r.em.megabyte(), mb);
        r.wr(Z8kStatus::MemData, false, 2, 0x1234, uint16_t(0xB000 + mb));
        EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 2, 0x1234), 0xB000 + mb);
    }
    for (unsigned mb = 0; mb < 4; ++mb) EXPECT_EQ(r.w((mb << 20) | 0x21234), 0xB000 + mb) << mb;
    r.prog(0, false, 3, 5, 0x42, prot4(2));            // Latch steht auf MB 3
    EXPECT_EQ(r.rd(Z8kStatus::MemData, true, 64 + 3, 5 << 12), (0x42 << 8) | prot4(2));
    r.em.reset();
    EXPECT_EQ(r.em.megabyte(), 0);
}

/**
 * @test EMMapper4M/U880ErreichtJedesMegabyte
 * @brief Das U880-Fenster liegt im Megabyte von B0H Bit 3/4; der U8001 findet dieselben Zellen ueber den Mapper.
 */
TEST(EMMapper4M, U880ErreichtJedesMegabyte) {
    Rig r(cfg4m(), false);
    fenster(r);
    for (unsigned mb = 0; mb < 4; ++mb) {
        r.bus.ioWrite(kB0, uint8_t(mb << 3));
        r.bus.memWrite(0x4100, uint8_t(0x30 + mb));
    }
    for (unsigned mb : {2u, 0u, 3u, 1u}) {
        r.bus.ioWrite(kB0, uint8_t(mb << 3));
        EXPECT_EQ(r.bus.memRead(0x4100), 0x30 + mb) << mb;
        EXPECT_EQ(r.em.cellFor(0x4100) >> 20, mb);
    }
    // PIO B1:B0 = 00 (Segment 0): Zelle mb:0:4100H
    for (unsigned mb = 0; mb < 4; ++mb) EXPECT_EQ(r.em.peek((mb << 20) | 0x04100), 0x30 + mb) << mb;
    r.portB(N_TRQ8 | N_STOP);
    r.io(kPortA33, 0x00C0);
    for (unsigned mb = 0; mb < 4; ++mb) r.prog(0, false, 1, mb, 0x04, prot4(mb));
    r.mapReg(EN);
    for (unsigned mb = 0; mb < 4; ++mb)
        EXPECT_EQ(r.rd(Z8kStatus::MemData, false, 1, uint16_t(mb << 12 | 0x100), false) >> 8, 0x30 + mb) << mb;
}

/**
 * @test EMMapper4M/MitEinemMegabyteSpiegelung
 * @brief Gegenprobe: ohne die RAM-Platine haben Schutzbyte Bit 3/4 und B0H Bit 3/4 keine Wirkung.
 */
TEST(EMMapper4M, MitEinemMegabyteSpiegelung) {
    Rig r;
    ASSERT_EQ(r.em.size(), 1u << 20);
    r.prog(0, false, 1, 0, 0x23, prot4(3));
    r.mapReg(EN);
    r.wr(Z8kStatus::MemData, false, 1, 0x0456, 0x1111);
    EXPECT_EQ(r.w(0x23456), 0x1111);
    r.mapReg(0);
    r.bus.ioWrite(kB0, 0x18);
    EXPECT_EQ(r.em.megabyte(), 0);
    r.wr(Z8kStatus::MemData, false, 2, 0x1234, 0x2222);
    EXPECT_EQ(r.w(0x21234), 0x2222);
}

/**
 * @test EMMapper4M/SaveStateMitLatch
 * @brief Der Zustand traegt 4 MB und das Latch; 1-MB- und 4-MB-Karte weisen den Block der anderen ab.
 */
TEST(EMMapper4M, SaveStateMitLatch) {
    Rig r(cfg4m());
    r.em.poke(0x3FFFFF, 0x5A);
    r.bus.ioWrite(kB0, 0x10);
    std::vector<uint8_t> blob, klein;
    r.em.serialize(blob);
    Rig b(cfg4m());
    const uint8_t* p = blob.data();
    ASSERT_TRUE(b.em.deserialize(p, blob.data() + blob.size()));
    EXPECT_EQ(p, blob.data() + blob.size());
    EXPECT_EQ(b.em.peek(0x3FFFFF), 0x5A);
    EXPECT_EQ(b.em.megabyte(), 2);
    Rig eins;
    p = blob.data();
    EXPECT_FALSE(eins.em.deserialize(p, blob.data() + blob.size()));
    eins.em.serialize(klein);
    p = klein.data();
    EXPECT_FALSE(b.em.deserialize(p, klein.data() + klein.size()));
}

/**
 * @test EMMapper4M/EinschaltzustandBisOben
 * @brief --em-zufall fuellt auch die oberen 3 MB, mit derselben Saat gleich.
 */
TEST(EMMapper4M, EinschaltzustandBisOben) {
    Rig a(cfg4m(7)), b(cfg4m(7));
    for (unsigned mb = 1; mb < 4; ++mb) {
        unsigned anders = 0;
        for (uint32_t i = 0; i < 4096; ++i) {
            const uint32_t z = (mb << 20) + i * 251;
            ASSERT_EQ(a.em.peek(z), b.em.peek(z));
            anders += a.em.peek(z) != 0xFF;
        }
        EXPECT_GT(anders, 3900u) << mb;
    }
}
