/**
 * @file test_em_netz_mapperprogramm.cpp
 * @brief Netzmodell N4 (Entwurf 53): ein Z8001-Programm prueft den Mapper, waehrend das Netzmodell mitlaeuft.
 *
 * MUTOS 8000 schaltet den Mapper nicht ein.  Dieses Programm fuellt alle 8192 Eintraege ueber das Tabellenfenster,
 * liest sie zurueck und startet dann ein Normalprogramm, das in vier Betriebsarten (Kontext, Schutz an/aus) alle Seiten
 * der Segmente 1..14 schreibt und liest.  Verstoesse nimmt eine Segmenttrap-Routine auf (Fehlerwort je Trap).
 */
#include <gtest/gtest.h>

#include <map>
#include <string>

#include "core/bus/k1520_bus.h"
#include "core/cards/em/em.h"
#include "core/cards/em_netz/schatten.h"
#include "core/cards/k3526/k3526.h"
#include "tools/z8000/z8k_asm.h"

namespace {

constexpr uint16_t kPB = 0xA9, kPAc = 0xAA, kPBc = 0xAB, kAttr = 0xAF;
constexpr uint8_t  N_STOP = 8, RESET16 = 0x10, N_TRQ8 = 0x20;

// Systemdaten in Segment 0
constexpr uint32_t kFehler = 0x0E00, kEintraege = 0x0E02, kLauf = 0x0E04, kTraps = 0x0E06, kSumme = 0x0E08, kLetztes = 0x0E0A;
constexpr uint32_t kFalsch = 0x0E0C;                 // Vergleichsfehler des Normalprogramms (R9 beim SC)

void lade(EM& em, const std::string& src, uint32_t ziel, uint32_t quelle) {
    z8k::AsmOptions o; o.seg = true;
    z8k::AsmResult a = z8k::assemble(src, o);
    for (auto& e : a.errors) ADD_FAILURE() << "asm Zeile " << e.line << ": " << e.text;
    for (auto& kv : a.image) em.poke(ziel + (kv.first - quelle), kv.second);
}

/// Physische Seite einer virtuellen Datenseite v = Segment << 4 | Seite: ungerade Faktoren permutieren, 0 bleibt 0.
uint8_t phys(unsigned v, unsigned faktor) { return uint8_t(v * faktor); }

// Tabelleninhalt je Eintrag: R1 = Zaehler * 9E37H (alle 16 Bit wechseln); Schleife ueber Kontext, Segment, Offset.
std::string tabellenlauf(const std::string& m, const std::string& rumpf) {
    return "  LD R1,#%0000\n  LD R7,#%0000\n"                       // Muster, Kontext
           + m + "K: SOUT %0000,R7\n  LD R2,#%4000\n"             // Segment 64
           + m + "S: LD R3,#%0000\n"
           + m + "O: ADD R1,#%9E37\n" + rumpf +
           "  ADD R3,#%0800\n  JR NZ," + m + "O\n"
           "  ADD R2,#%0100\n  CP R2,#%5000\n  JR NZ," + m + "S\n"
           "  INC R7,#1\n  CP R7,#%0010\n  JP NZ," + m + "K\n";
}

void pruefeTabellenSeitenSchutz(uint32_t saat) {
    K1520Bus bus; K3526 ops;
    EM::Config cfg; cfg.variante = EM::Variante::EM1024; cfg.mapper = true; cfg.einschalt_saat = saat;
    std::string bericht; bool ende = false, gut = false; uint64_t zyklen = 0; std::string abbruch;
    std::unique_ptr<emnetz::Schatten> schatten;       // ueberlebt die Karte
    {
        EM em(bus, cfg);
        ops.attachToBus(bus);
        em.attachToBus();
        ASSERT_TRUE(emnetz::Schatten::passt(em));
        schatten = std::make_unique<emnetz::Schatten>(em, emnetz::Zeitoption::ausUmgebung());
        schatten->beimEnde = [&](const emnetz::Befunde& b) {
            ende = true; gut = b.gut(); bericht = b.bericht(); zyklen = b.zyklen; abbruch = b.abgebrochen;
        };
        em.powerOn();
        bus.ioWrite(kPAc, 0xCF); bus.ioWrite(kPAc, 0xFF);
        bus.ioWrite(kPBc, 0xCF); bus.ioWrite(kPBc, 0x80);
        bus.ioWrite(kPB, RESET16 | N_TRQ8);
        for (int p = 0; p < 16; ++p) bus.ioWrite(uint16_t(p << 12 | kAttr), 0x0F);

        const std::string sys =
            "  SEG\n  ORG <<0>>%0100\n"
            "  LDL RR14,#<<0>>%0FF0\n"
            "  LD R0,#%0000\n  LDCTL PSAPSEG,R0\n  LD R0,#%0400\n  LDCTL PSAPOFF,R0\n"
            "  LD R0,#%00C0\n  OUT %0080,R0\n"                      // Segmentweiche Modus 2
            "  LD R8,#%0000\n  LD R9,#%0000\n"
            // 1. alle Eintraege schreiben, 2. zuruecklesen
            + tabellenlauf("W", "  LD @RR2,R1\n  INC R9,#1\n")
            + tabellenlauf("L", "  LD R4,@RR2\n  CP R4,R1\n  JR EQ,LG\n  INC R8,#1\nLG:\n") +
            "  LD <<0>>%0E00,R8\n  LD <<0>>%0E02,R9\n"
            // 3. Datenseiten der Kontexte 5 und 10; Kontext 5 -> Faktor 35H, Kontext 10 -> Faktor 8BH
            "  LD R7,#%0005\n  LD R6,#%0035\n  CALR FUELLE\n"
            "  LD R7,#%000A\n  LD R6,#%008B\n  CALR FUELLE\n"
            "  LD R0,#%0000\n  LD <<0>>%0E04,R0\n  LD <<0>>%0E06,R0\n  LD <<0>>%0E08,R0\n  LD <<0>>%0E0C,R0\n"
            "  JP NAECHST\n"
            // FUELLE: I- und D-Eintraege von Segment 1..15, Seite = v * R6; Schutz nach Seitennummer
            "FUELLE: SOUT %0000,R7\n  LD R2,#%4100\n  LD R5,R6\n"
            "  SLL R5,#4\n"                                          // v = 10H
            "FS: LD R3,#%0000\n"
            "FO: LDB RH1,RL5\n  LDB RL1,#%03\n"                     // V | W
            "  CP R3,#%3000\n  JR NZ,F1\n  LDB RL1,#%01\nF1:\n"     // Seite 3: nur lesbar
            "  CP R3,#%7000\n  JR NZ,F2\n  LDB RL1,#%00\nF2:\n"     // Seite 7: ungueltig
            "  CP R3,#%B000\n  JR NZ,F3\n  LDB RL1,#%07\nF3:\n"     // Seite 11: Warnung
            "  LD @RR2,R1\n"
            "  LDB RL1,#%03\n  LD R4,R3\n  ADD R4,#%0800\n  LD R3,R4\n  LD @RR2,R1\n"  // I-Eintrag, immer erlaubt
            "  ADD R3,#%0800\n  ADD R5,R6\n"
            "  CP R3,#%0000\n  JR NZ,FO\n"
            "  ADD R2,#%0100\n  CP R2,#%5000\n  JR NZ,FS\n"
            // Systemtext (Segment 0, Seite 0) 1:1: bei MAPEN wird auch er ueber den Kontext geholt
            // und seine Daten, Stapel 0FF0H
            "  LD R1,#%0003\n  LD <<64>>%0800,R1\n  LD <<64>>%0000,R1\n  RET\n"
            // Naechster Lauf: Mapperregister aus LISTE, 0 = Ende
            "NAECHST: LD R1,<<0>>%0E04\n  LD R0,LISTE(R1)\n  INC R1,#2\n  LD <<0>>%0E04,R1\n"
            "  CP R0,#%0000\n  JR EQ,FERTIG\n  SOUT %0000,R0\n"
            "  LDL RR2,#<<15>>%0000\n  LD R4,#%8000\n  LD R5,#%0000\n"
            "  PUSHL @RR14,RR2\n  PUSH @RR14,R4\n  PUSH @RR14,R5\n  IRET\n"
            "FERTIG: SOUT %0000,R0\n  HALT\n"
            "LISTE: DW %0015,%001A,%0055,%005A,%0000\n"
            // SC vom Normalprogramm: Rahmen verwerfen
            "  ORG <<0>>%0300\n  LD R0,<<0>>%0E0C\n  ADD R0,R9\n  LD <<0>>%0E0C,R0\n"
            "  LDL RR14,#<<0>>%0FF0\n  JP NAECHST\n"
            // SEGT: Fehlerwort aufsummieren, zaehlen, weiter
            "  ORG <<0>>%0340\n  PUSH @RR14,R0\n  PUSH @RR14,R1\n"
            "  SIN R0,%0000\n  LD <<0>>%0E0A,R0\n  LD R1,<<0>>%0E08\n  ADD R1,R0\n  LD <<0>>%0E08,R1\n"
            "  LD R1,<<0>>%0E06\n  INC R1,#1\n  LD <<0>>%0E06,R1\n"
            "  POP R1,@RR14\n  POP R0,@RR14\n  IRET\n"
            "  ORG <<0>>%0400+%1A\n  DW %C000,%0000,%0300\n"        // PSA SC
            "  ORG <<0>>%0400+%22\n  DW %C000,%0000,%0340\n";       // PSA SEGT
        lade(em, sys, 0, 0);

        // Normalprogramm (segmentiert), virtuell <<15>>0: je Seite Wort, beide Bytes, Ruecklesen.
        const std::string usr =
            "  SEG\n  ORG <<15>>%0000\n"
            "  LD R9,#%0000\n  LD R2,#%0100\n"
            "US: LD R3,#%0124\n"
            "UO: LD R1,R2\n  XOR R1,R3\n"
            "  LD @RR2,R1\n"
            "  LD R4,@RR2\n  CP R4,R1\n  JR EQ,U1\n  INC R9,#1\nU1:\n"
            "  LDL RR6,RR2\n  INC R7,#2\n  LDB @RR6,RL1\n  INC R7,#1\n  LDB @RR6,RH1\n"
            "  LDB RL5,@RR6\n  CPB RL5,RH1\n  JR EQ,U2\n  INC R9,#1\nU2:\n"
            "  ADD R3,#%1000\n  JR NC,UO\n"
            "  ADD R2,#%0100\n  CP R2,#%0F00\n  JR NZ,US\n"
            "  SC #1\n";
        for (unsigned f : {0x35u, 0x8Bu}) lade(em, usr, uint32_t(phys(0xF0, f)) << 12, 0xF0000);

        em.poke(0x00002, 0xC0); em.poke(0x00003, 0x00); em.poke(0x00004, 0x00); em.poke(0x00005, 0x00);
        em.poke(0x00006, 0x01); em.poke(0x00007, 0x00);
        bus.ioWrite(kPB, N_TRQ8 | N_STOP);
        for (int i = 0; i < 2'000'000 && !em.u8001().halted(); ++i) { em.onU880M1(); em.advance(16); }
        ASSERT_TRUE(em.u8001().halted()) << "pc=" << std::hex << em.u8001().pc << " seg=" << int(em.u8001().pcSeg);

        auto w = [&](uint32_t a) { return unsigned(em.peek(a) << 8 | em.peek(a + 1)); };
        EXPECT_EQ(w(kFehler), 0u);
        EXPECT_EQ(w(kEintraege), 8192u);
        EXPECT_EQ(w(kLauf), 10u);                    // vier Laeufe und das Ende
        // Unabhaengige Rechnung.  Mit Schutz, je Segment 1..14 und Lauf: Seite 3 = 3 Schreibverstoesse,
        // Seite 7 = 3 Schreib- und 2 Leseverstoesse, Seite 11 = 5 Warnungen.
        EXPECT_EQ(w(kTraps), 2u * 14u * 13u);
        unsigned summe = 0;
        for (int lauf = 0; lauf < 2; ++lauf)
            for (unsigned s = 1; s < 15; ++s) {
                summe += 3 * (0x0903 | s << 4);
                summe += 3 * (0x0107 | s << 4) + 2 * (0x0307 | s << 4);
                summe += 3 * (0x390B | s << 4) + 2 * (0x3B0B | s << 4);
            }
        EXPECT_EQ(w(kSumme), summe & 0xFFFF);
        // Speicherinhalt nach dem letzten ungeschuetzten bzw. geschuetzten Schreiben
        std::map<uint8_t, bool> gesehen;
        for (unsigned v = 0x10; v < 0xF0; ++v) {
            const uint8_t p = phys(v, 0x8B);
            const unsigned seite = v & 15;
            if (seite == 3 || seite == 7) continue;  // im letzten Lauf gesperrt
            const uint16_t soll = uint16_t(((v >> 4) << 8) ^ ((seite << 12) | 0x124));
            EXPECT_EQ(w(uint32_t(p) << 12 | 0x124), soll) << "virtuell " << std::hex << v;
            EXPECT_EQ(w(uint32_t(p) << 12 | 0x126), unsigned(uint8_t(soll) << 8 | soll >> 8)) << "Bytes, virtuell " << std::hex << v;
            gesehen[p] = true;
        }
        EXPECT_EQ(gesehen.size(), 14u * 14u);
        ::testing::Test::RecordProperty("vergleichsfehler", int(w(kFalsch)));
        // Gesperrte Seiten: Seite 3 liest die alten Werte, Seite 7 FFFFH; ohne Schutz kein Fehler
        EXPECT_GT(w(kFalsch), 0u);
        EXPECT_LE(w(kFalsch), 2u * 14u * 4u);
    }
    ASSERT_TRUE(ende);
    EXPECT_TRUE(gut) << bericht;
    EXPECT_EQ(abbruch, "");
    EXPECT_GT(zyklen, 100000u);
    std::printf("%s", bericht.c_str());
}

}  // namespace

/**
 * @test EmNetzMapperprogramm/TabellenSeitenSchutz
 * @brief Tabellen vollstaendig, danach vier Laeufe: Kontext 5 und 10 ohne, dann mit Schutz.
 */
TEST(EmNetzMapperprogramm, TabellenSeitenSchutz) { pruefeTabellenSeitenSchutz(0); }

/**
 * @test EmNetzMapperprogramm/TabellenSeitenSchutz_ZufaelligerEinschaltzustand
 * @brief Dasselbe Programm mit zufaelligem Einschaltzustand: es fuellt alles selbst, also gleiches Ergebnis.
 */
TEST(EmNetzMapperprogramm, TabellenSeitenSchutz_ZufaelligerEinschaltzustand) { pruefeTabellenSeitenSchutz(20261223); }

/**
 * @test EmNetzMapperprogramm/FensterMusterGeradeUndUngerade
 * @brief U880 schreibt je Segment 512 Bytes durch das Fenster; Soll steht im Speicher der Karte und kommt zurueck.
 */
TEST(EmNetzMapperprogramm, FensterMusterGeradeUndUngerade) {
    K1520Bus bus; K3526 ops;
    EM::Config cfg; cfg.variante = EM::Variante::EM1024; cfg.mapper = true;
    std::unique_ptr<emnetz::Schatten> schatten;
    std::string bericht; bool gut = false; uint64_t zyklen = 0;
    {
        EM em(bus, cfg);
        ops.attachToBus(bus);
        em.attachToBus();
        schatten = std::make_unique<emnetz::Schatten>(em, emnetz::Zeitoption::ausUmgebung());
        schatten->beimEnde = [&](const emnetz::Befunde& b) { gut = b.gut(); bericht = b.bericht(); zyklen = b.zyklen; };
        em.powerOn();
        bus.ioWrite(kPBc, 0xCF); bus.ioWrite(kPBc, 0x80);
        bus.ioWrite(uint16_t(0x4 << 12 | kAttr), 0x08);            // Seite 4: frei, beschreibbar, A14 = 1, A15 = 0
        for (int seg = 0; seg < 4; ++seg) {
            bus.ioWrite(kPB, uint8_t(RESET16 | N_TRQ8 | N_STOP | seg));   // /RAMEN = 0
            const auto wert = [seg](int i) { return uint8_t(i / 2 * 0x5B + (i & 1) * 0x33 + seg * 0x11); };
            for (int i = 0; i < 512; ++i) bus.memWrite(uint16_t(0x4000 + i), wert(i));
            for (int i = 0; i < 512; ++i) {
                ASSERT_EQ(bus.memRead(uint16_t(0x4000 + i)), wert(i)) << seg << ":" << i;
                ASSERT_EQ(em.peek(uint32_t(seg) << 16 | uint32_t(0x4000 + i)), wert(i)) << seg << ":" << i;
            }
        }
    }
    EXPECT_TRUE(gut) << bericht;
    EXPECT_GE(zyklen, 4096u);
}
