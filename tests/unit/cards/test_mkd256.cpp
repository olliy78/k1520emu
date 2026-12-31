/**
 * @file test_mkd256.cpp
 * @brief MKD256 (Entwurf 55 §3.3): Tor 88H, Steuerwoerter des CP/A-Treibers, Datenlesen gegen
 *        Befehlsholen, Schreiben gegen K3526 und K7024, echter Z80-LDIR ueber ganze Seiten.
 */
#include <gtest/gtest.h>
#include <cstring>
#include <filesystem>
#include <vector>

#include "core/cards/k3526/k3526.h"
#include "core/cards/k7024/k7024.h"
#include "core/cards/mkd256/mkd256.h"
#include "core/primitives/z80.h"

namespace {

const uint8_t kLesen[8]     = {0x46, 0x4A, 0x52, 0x62, 0x86, 0x8A, 0x92, 0xA2};   // PagSW0/4
const uint8_t kSchreiben[8] = {0x45, 0x49, 0x51, 0x61, 0x85, 0x89, 0x91, 0xA1};   // PagSW8

struct Rig {
    K1520Bus bus;
    K3526    ram;
    K7024    bild;
    Mkd256   karte;
    Z80      cpu;

    explicit Rig(int bloecke = 2) : bild(bus), karte(bloecke) {
        bus.unregisterMem(&bild);                  // wie in der Maschine: RAM zuerst
        ram.attachToBus(bus);
        bild.attachToBus(bus);
        std::string f;
        EXPECT_TRUE(karte.attachToBus(bus, f)) << f;
        karte.powerOn();
        ram.fill(0x00);
        cpu.readByte  = [this](uint16_t a) { return bus.memRead(a, cpu.m1); };
        cpu.writeByte = [this](uint16_t a, uint8_t d) { bus.memWrite(a, d); };
        cpu.readPort  = [this](uint16_t p) { return bus.ioRead(p); };
        cpu.writePort = [this](uint16_t p, uint8_t d) { bus.ioWrite(p, d); };
    }
    void steuer(uint8_t w) { bus.ioWrite(0x88, w); }
    uint8_t daten(uint16_t a) { return bus.memRead(a, false); }
    uint8_t befehl(uint16_t a) { return bus.memRead(a, true); }
    void schreib(uint16_t a, uint8_t v) { bus.memWrite(a, v); }
    uint8_t haupt(uint16_t a) { return ram.rawPtr()[a]; }
    void lauf(uint16_t ab, const std::vector<uint8_t>& prog) {
        for (size_t i = 0; i < prog.size(); ++i) schreib(uint16_t(ab + i), prog[i]);
        cpu.reset();
        cpu.PC = ab;
        for (long i = 0; i < 2'000'000 && !cpu.halted; ++i) cpu.step();
        ASSERT_TRUE(cpu.halted);
    }
};

}  // namespace

TEST(Mkd256, ToreNurSchreibendUndNachNetzEinAus) {
    Rig r;
    EXPECT_EQ(r.karte.typ(), "mkd512");
    EXPECT_EQ(r.karte.kapazitaet(), 512u * 1024u);
    EXPECT_EQ(r.bus.ioOwner(0x88), &r.karte);
    EXPECT_EQ(r.bus.ioOwner(0x89), nullptr);
    EXPECT_EQ(r.bus.ioRead(0x88), 0xFF);
    r.schreib(0x1234, 0x11);
    EXPECT_EQ(r.haupt(0x1234), 0x11);
    EXPECT_EQ(r.karte.peek(0x1234), 0x00);
    EXPECT_EQ(Mkd256(1).kapazitaet(), 256u * 1024u);
}

TEST(Mkd256, SchreibenNurSchreibzyklen) {
    Rig r;
    r.schreib(0x2000, 0x55);
    r.steuer(0x45);
    r.schreib(0x2000, 0xAA);
    r.schreib(0x0000, 0x01);
    r.schreib(0xFFFF, 0x02);
    EXPECT_EQ(r.haupt(0x2000), 0x55) << "/MEMDI";
    EXPECT_EQ(r.haupt(0xFFFF), 0x00);
    EXPECT_EQ(r.karte.peek(0x2000), 0xAA);
    EXPECT_EQ(r.karte.peek(0x0000), 0x01);
    EXPECT_EQ(r.karte.peek(0xFFFF), 0x02);
    EXPECT_EQ(r.daten(0x2000), 0x55) << "Lesen aus dem Hauptspeicher";
    EXPECT_EQ(r.befehl(0x2000), 0x55);
}

TEST(Mkd256, LesenNurDatenzyklen) {
    Rig r;
    r.karte.poke(0x2000, 0x77);
    r.schreib(0x2000, 0x55);
    r.steuer(0x46);
    EXPECT_EQ(r.daten(0x2000), 0x77);
    EXPECT_EQ(r.befehl(0x2000), 0x55) << "/M1 bleibt im Hauptspeicher";
    r.schreib(0x2000, 0x66);
    EXPECT_EQ(r.haupt(0x2000), 0x66);
    EXPECT_EQ(r.karte.peek(0x2000), 0x77);
    r.steuer(0x00);
    EXPECT_EQ(r.daten(0x2000), 0x66);
}

TEST(Mkd256, AlleSeitenDesTreibers) {
    Rig r;
    for (int i = 0; i < 8; ++i) {
        r.steuer(kSchreiben[i]);
        r.schreib(0x0123, uint8_t(0x10 + i));
        r.schreib(0xF800, uint8_t(0x20 + i));
    }
    for (int i = 0; i < 8; ++i) {
        EXPECT_EQ(r.karte.peek(i * 0x10000 + 0x0123), 0x10 + i);
        r.steuer(kLesen[i]);
        EXPECT_EQ(r.daten(0x0123), 0x10 + i);
        EXPECT_EQ(r.daten(0xF800), 0x20 + i);
    }
}

TEST(Mkd256, Ohne2BlockAntwortetDieKarteDortNicht) {
    Rig r(1);
    r.schreib(0x0100, 0x5A);
    for (int i = 4; i < 8; ++i) {
        r.steuer(kLesen[i]);
        EXPECT_EQ(r.daten(0x0100), 0x5A) << i;
        r.steuer(kSchreiben[i]);
        r.schreib(0x0100, 0x5A);
        EXPECT_EQ(r.haupt(0x0100), 0x5A) << i;
    }
    for (uint32_t a = 0; a < 256 * 1024; a += 0x100) ASSERT_EQ(r.karte.peek(a), 0x00);
}

TEST(Mkd256, MehrereOderKeineBitsSchaltenNichts) {
    Rig r;
    r.karte.poke(0x0100, 0x99);
    r.schreib(0x0100, 0x5A);
    for (uint8_t w : {0x42, 0x41, 0x06, 0x05, 0x4E, 0x4D, 0xC6, 0xC5, 0x03}) {
        r.steuer(w);
        EXPECT_EQ(r.daten(0x0100), 0x5A) << int(w);
        r.schreib(0x0100, 0x5A);
        EXPECT_EQ(r.haupt(0x0100), 0x5A) << int(w);
        EXPECT_EQ(r.karte.peek(0x0100), 0x99) << int(w);
    }
}

TEST(Mkd256, BildBleibtBytegleich) {
    Rig r;
    for (int a = 0xF800; a <= 0xFFFF; ++a) r.schreib(uint16_t(a), uint8_t(a * 7));
    std::vector<uint8_t> vorher;
    for (int z = 0; z < 24; ++z)
        for (int s = 0; s < 80; ++s) vorher.push_back(r.bild.vramRead(z, s));
    r.steuer(0x45);
    for (int a = 0xF800; a <= 0xFFFF; ++a) r.schreib(uint16_t(a), 0x99);
    r.steuer(0x00);
    size_t i = 0;
    for (int z = 0; z < 24; ++z)
        for (int s = 0; s < 80; ++s) ASSERT_EQ(r.bild.vramRead(z, s), vorher[i++]) << z << "/" << s;
    EXPECT_EQ(r.karte.peek(0xF800), 0x99);
}

/// Wie der Treiber: LDIR ueber eine ganze Seite, Programm im Hauptspeicher.  Beim Lesen
/// liegt das Programm auch unter dem Karteninhalt -- Befehlsholen muss trotzdem oben bleiben,
/// die Operanden (LD A,n) kommen von der Karte.
TEST(Mkd256, EchterZ80LdirUeberVolleSeiten) {
    Rig r;
    // Schreiben: die ganze Seite auf sich selbst (Quelle Hauptspeicher, Ziel Karte).
    for (int a = 0; a < 0x10000; ++a) r.schreib(uint16_t(a), uint8_t(a * 3 + (a >> 8)));
    r.lauf(0x0100, {0x3E, 0x49, 0xD3, 0x88,                     // Seite 1 schreiben
                    0x21, 0x00, 0x00, 0x11, 0x00, 0x00, 0x01, 0x00, 0x00, 0xED, 0xB0,
                    0xAF, 0xD3, 0x88, 0x76});
    for (int a = 0; a < 0x10000; ++a) ASSERT_EQ(r.karte.peek(0x10000 + a), r.haupt(uint16_t(a))) << a;

    // Lesen: LDIR 1 KB von Karte 8000H nach 9000H.  Ab dem OUT kommen auch die Operanden von
    // der Karte, sie muessen dort unter denselben Adressen stehen.
    const std::vector<uint8_t> prog = {0x3E, 0x4A, 0xD3, 0x88,
                                       0x21, 0x00, 0x80, 0x11, 0x00, 0x90, 0x01, 0x00, 0x04,
                                       0xED, 0xB0, 0xAF, 0xD3, 0x88, 0x76};
    for (size_t i = 0; i < prog.size(); ++i) r.karte.poke(0x10000 + 0x0100 + i, prog[i]);
    for (int i = 0; i < 0x400; ++i) r.karte.poke(0x10000 + 0x8000 + i, uint8_t(~i));
    r.ram.fill(0x00);
    r.lauf(0x0100, prog);
    for (int i = 0; i < 0x400; ++i) ASSERT_EQ(r.haupt(uint16_t(0x9000 + i)), uint8_t(~i)) << i;
}

TEST(Mkd256, OperandenVonDerKarteBefehleAusDemHauptspeicher) {
    Rig r;
    // Hauptspeicher: LD A,46H / OUT (88H),A / LD A,11H / LD B,A / XOR A / OUT (88H),A / HALT
    r.karte.poke(0x0105, 0x22);                 // Operand von LD A,11H auf der Karte
    r.karte.poke(0x0104, 0x00);                 // dort liegt kein LD: der Opcode kommt von oben
    r.karte.poke(0x0109, 0x88);                 // Operand von OUT (n),A
    r.lauf(0x0100, {0x3E, 0x46, 0xD3, 0x88, 0x3E, 0x11, 0x47, 0xAF, 0xD3, 0x88, 0x76});
    EXPECT_EQ(r.cpu.BC >> 8, r.karte.peek(0x0105));
}

TEST(Mkd256, ResetSaveStateUndAblage) {
    Rig r;
    r.steuer(0x89);
    r.schreib(0x4321, 0xAB);
    std::vector<uint8_t> block;
    r.karte.saveState(block);
    EXPECT_EQ(RamFloppyKarte::blockTyp(block), "mkd512");
    r.karte.reset();
    EXPECT_EQ(r.karte.peek(5 * 0x10000 + 0x4321), 0xAB) << "Inhalt bleibt";
    r.schreib(0x4321, 0x01);
    EXPECT_EQ(r.haupt(0x4321), 0x01) << "Karte aus";

    Rig b;
    std::string f;
    ASSERT_TRUE(b.karte.loadState(block, f)) << f;
    b.schreib(0x4322, 0xCD);
    EXPECT_EQ(b.karte.peek(5 * 0x10000 + 0x4322), 0xCD) << "Steuerwort wieder da";
    EXPECT_EQ(b.karte.peek(5 * 0x10000 + 0x4321), 0xAB);
    Rig c(1);
    EXPECT_FALSE(c.karte.loadState(block, f));
    EXPECT_TRUE(c.karte.standbyFaehig());
}

TEST(Mkd256, ErzeugenUndBelegteTore) {
    std::string f;
    EXPECT_NE(ramFloppyErzeugen("mkd256", -1, f), nullptr);
    EXPECT_NE(ramFloppyErzeugen("mkd512", 0x88, f), nullptr);
    EXPECT_EQ(ramFloppyErzeugen("mkd256", 0x80, f), nullptr);
    K1520Bus bus;
    struct Fremd : BusDevice { const char* deviceName() const override { return "Fremd"; } } fremd;
    bus.registerIO(&fremd, 0x88, 1);
    EXPECT_FALSE(ramFloppyErzeugen("mkd256", -1, f)->attachToBus(bus, f));
    EXPECT_NE(f.find("88H belegt (Fremd)"), std::string::npos) << f;
}
