/**
 * @file test_nanos_raf.cpp
 * @brief NANOS-RAF 256K (Entwurf 55 §3.2): Tore, Fenster F700H, Baenke, Sperren, mehrere
 *        Karten, Reset, /MEMDI gegen K3526 und K7024, echter Z80-LDIR.
 */
#include <gtest/gtest.h>
#include <array>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "core/cards/k3526/k3526.h"
#include "core/cards/k7024/k7024.h"
#include "core/cards/nanos_raf/nanos_raf.h"
#include "core/primitives/z80.h"

namespace {

/// Bus mit K3526, K7024 und NANOS; Zugriffe wie von der CPU.
struct Rig {
    K1520Bus bus;
    K3526    ram;
    K7024    bild;
    NanosRaf raf;
    Z80      cpu;

    explicit Rig(int karten = 1, uint8_t basis = NanosRaf::kBasis) : bild(bus), raf(karten, basis) {
        // Wie in der Maschine: RAM zuerst, Bildspeicher darueber.
        bus.unregisterMem(&bild);
        ram.attachToBus(bus);
        bild.attachToBus(bus);
        std::string f;
        EXPECT_TRUE(raf.attachToBus(bus, f)) << f;
        raf.powerOn();
        ram.fill(0x00);
        cpu.readByte  = [this](uint16_t a) { return bus.memRead(a, cpu.m1); };
        cpu.writeByte = [this](uint16_t a, uint8_t d) { bus.memWrite(a, d); };
        cpu.readPort  = [this](uint16_t p) { return bus.ioRead(p); };
        cpu.writePort = [this](uint16_t p, uint8_t d) { bus.ioWrite(p, d); };
    }
    void out(int karte, int rel, uint8_t v = 0) { bus.ioWrite(uint16_t(raf.basis() + 8 * karte + rel), v); }
    void seite(int k, uint8_t s) { out(k, 0, s); }
    void bank(int k, uint8_t b)  { out(k, 2, uint8_t(b << 6 | 0x3F)); }   // wie CP/A
    void ein(int k) { out(k, 5); out(k, 7); }
    void aus(int k) { out(k, 4); }
    uint8_t lies(uint16_t a) { return bus.memRead(a); }
    void schreib(uint16_t a, uint8_t v) { bus.memWrite(a, v); }
    uint8_t hauptspeicher(uint16_t a) { return ram.rawPtr()[a]; }
    static uint32_t adr(int karte, int bank, int seite, int off) {
        return uint32_t(karte) * 0x40000 + uint32_t(bank) * 0x10000 + uint32_t(seite) * 256 + off;
    }
};

}  // namespace

TEST(NanosRaf, NachNetzEinAusUndLeer) {
    Rig r(2);
    EXPECT_EQ(r.raf.typ(), "nanos2");
    EXPECT_EQ(r.raf.kapazitaet(), 512u * 1024u);
    r.schreib(0xF700, 0x11);
    EXPECT_EQ(r.hauptspeicher(0xF700), 0x11) << "Speicher aus: Hauptspeicher";
    EXPECT_EQ(r.raf.peek(0), 0x00);
    EXPECT_EQ(r.lies(0xF700), 0x11);
}

TEST(NanosRaf, ToreNurSchreibend) {
    Rig r;
    for (int p = 0; p < 8; ++p) {
        EXPECT_EQ(r.bus.ioOwner(uint8_t(0xC0 + p)), &r.raf);
        EXPECT_EQ(r.bus.ioRead(uint16_t(0xC0 + p)), 0xFF);
    }
    EXPECT_EQ(r.bus.ioOwner(0xC8), nullptr);
    // +1 und +3 ohne Funktion: nichts schaltet ein.
    r.out(0, 1, 0xFF);
    r.out(0, 3, 0xFF);
    r.schreib(0xF700, 0x22);
    EXPECT_EQ(r.hauptspeicher(0xF700), 0x22);
}

TEST(NanosRaf, FensterNurF700BisF7FF) {
    Rig r;
    r.ein(0);
    r.schreib(0xF6FF, 0x01);
    r.schreib(0xF700, 0x02);
    r.schreib(0xF7FF, 0x03);
    r.schreib(0xF800, 0x41);
    EXPECT_EQ(r.hauptspeicher(0xF6FF), 0x01);
    EXPECT_EQ(r.hauptspeicher(0xF700), 0x00) << "Hauptspeicher ueber /MEMDI gesperrt";
    EXPECT_EQ(r.hauptspeicher(0xF7FF), 0x00);
    EXPECT_EQ(r.hauptspeicher(0xF800), 0x41);
    EXPECT_EQ(r.bild.vramRead(0, 0), 0x41) << "K7024 liegt ausserhalb des Fensters";
    EXPECT_EQ(r.raf.peek(0), 0x02);
    EXPECT_EQ(r.raf.peek(0xFF), 0x03);
    EXPECT_EQ(r.lies(0xF700), 0x02);
    EXPECT_EQ(r.lies(0xF7FF), 0x03);
    EXPECT_EQ(r.lies(0xF6FF), 0x01);
}

TEST(NanosRaf, SeiteUndBank) {
    Rig r;
    r.ein(0);
    for (int b = 0; b < 4; ++b) {
        r.bank(0, uint8_t(b));
        for (int s : {0x00, 0x01, 0xF7, 0xFF}) {
            r.seite(0, uint8_t(s));
            r.schreib(0xF705, uint8_t(b * 16 + (s & 0x0F)));
        }
    }
    for (int b = 0; b < 4; ++b)
        for (int s : {0x00, 0x01, 0xF7, 0xFF})
            EXPECT_EQ(r.raf.peek(Rig::adr(0, b, s, 5)), uint8_t(b * 16 + (s & 0x0F))) << b << "/" << s;
    // LDBB-Bits 0-5 ohne Wirkung (EPOS schreibt 0, CP/A 3FH).
    r.out(0, 2, 0x40);
    r.seite(0, 0x01);
    EXPECT_EQ(r.lies(0xF705), 0x11);
}

TEST(NanosRaf, LeseUndSchreibsperre) {
    Rig r;
    r.schreib(0xF710, 0x55);                    // Hauptspeicher
    r.out(0, 5);                                // RAMEN ohne READEN
    r.schreib(0xF710, 0xAA);
    EXPECT_EQ(r.hauptspeicher(0xF710), 0x55);
    EXPECT_EQ(r.raf.peek(0x10), 0xAA);
    EXPECT_EQ(r.lies(0xF710), 0x55) << "[?] ohne READEN antwortet der Hauptspeicher";
    r.out(0, 7);
    EXPECT_EQ(r.lies(0xF710), 0xAA);
    r.out(0, 6);                                // READDI
    EXPECT_EQ(r.lies(0xF710), 0x55);
    r.out(0, 7);
    r.out(0, 4);                                // RAMDI: auch mit READEN ganz aus
    EXPECT_EQ(r.lies(0xF710), 0x55);
    r.schreib(0xF710, 0x66);
    EXPECT_EQ(r.hauptspeicher(0xF710), 0x66);
    EXPECT_EQ(r.raf.peek(0x10), 0xAA);
    // READEN ohne RAMEN: nichts.
    r.out(0, 7);
    EXPECT_EQ(r.lies(0xF710), 0x66);
}

TEST(NanosRaf, ResetSchaltetAusUndErhaelt) {
    Rig r;
    r.bank(0, 2);
    r.seite(0, 3);
    r.ein(0);
    r.schreib(0xF700, 0x77);
    r.raf.reset();
    EXPECT_EQ(r.lies(0xF700), 0x00) << "Karte aus: Hauptspeicher";
    EXPECT_EQ(r.raf.peek(Rig::adr(0, 2, 3, 0)), 0x77);
    r.ein(0);
    EXPECT_EQ(r.lies(0xF700), 0x00) << "Latches Seite/Bank auf 0";
    r.bank(0, 2);
    r.seite(0, 3);
    EXPECT_EQ(r.lies(0xF700), 0x77);
    r.raf.powerOn();
    EXPECT_EQ(r.raf.peek(Rig::adr(0, 2, 3, 0)), 0x00);
}

TEST(NanosRaf, VierKartenGetrennt) {
    Rig r(4);
    EXPECT_EQ(r.raf.kapazitaet(), 1024u * 1024u);
    for (int k = 0; k < 4; ++k) {
        r.ein(k);
        r.schreib(0xF700, uint8_t(0x10 + k));
        r.aus(k);
    }
    for (int k = 0; k < 4; ++k) {
        EXPECT_EQ(r.raf.peek(Rig::adr(k, 0, 0, 0)), 0x10 + k);
        r.ein(k);
        EXPECT_EQ(r.lies(0xF700), 0x10 + k);
        r.aus(k);
    }
    // Zwei zugleich ein: beide werden geschrieben, gelesen wird die erste.
    r.ein(1);
    r.ein(2);
    r.schreib(0xF701, 0x99);
    EXPECT_EQ(r.raf.peek(Rig::adr(1, 0, 0, 1)), 0x99);
    EXPECT_EQ(r.raf.peek(Rig::adr(2, 0, 0, 1)), 0x99);
    EXPECT_EQ(r.raf.peek(Rig::adr(0, 0, 0, 1)), 0x00);
    EXPECT_EQ(r.lies(0xF700), 0x11);
}

TEST(NanosRaf, AndereBasis) {
    Rig r(2, 0x40);
    r.ein(1);
    r.schreib(0xF700, 0x5A);
    EXPECT_EQ(r.raf.peek(0x40000), 0x5A);
    EXPECT_EQ(r.bus.ioOwner(0x4F), &r.raf);
    EXPECT_EQ(r.bus.ioOwner(0xC0), nullptr);
}

/// Wie der Treiber: LDIR 128 Byte vom Hauptspeicher ins Fenster und zurueck.
TEST(NanosRaf, EchterZ80Ldir) {
    Rig r;
    for (int i = 0; i < 128; ++i) r.bus.memWrite(uint16_t(0x4000 + i), uint8_t(i * 3 + 1));
    // LD C,0C0H ; OUT (C),H(=2) ; ... ausgefuehrt ueber OUT (n),A.
    const std::vector<uint8_t> prog = {
        0x3E, 0x02, 0xD3, 0xC0,                    // Seite 2
        0x3E, 0x7F, 0xD3, 0xC2,                    // Bank 1
        0xD3, 0xC5, 0xD3, 0xC7,                    // RAMEN, READEN
        0x21, 0x00, 0x40, 0x11, 0x80, 0xF7, 0x01, 0x80, 0x00, 0xED, 0xB0,   // 4000 -> F780
        0x21, 0x80, 0xF7, 0x11, 0x00, 0x50, 0x01, 0x80, 0x00, 0xED, 0xB0,   // F780 -> 5000
        0xD3, 0xC4,                                // RAMDI
        0x76};
    for (size_t i = 0; i < prog.size(); ++i) r.bus.memWrite(uint16_t(0x100 + i), prog[i]);
    r.cpu.reset();
    r.cpu.PC = 0x100;
    for (int i = 0; i < 10000 && !r.cpu.halted; ++i) r.cpu.step();
    ASSERT_TRUE(r.cpu.halted);
    for (int i = 0; i < 128; ++i) {
        EXPECT_EQ(r.raf.peek(Rig::adr(0, 1, 2, 0x80 + i)), uint8_t(i * 3 + 1)) << i;
        EXPECT_EQ(r.hauptspeicher(uint16_t(0x5000 + i)), uint8_t(i * 3 + 1)) << i;
        EXPECT_EQ(r.hauptspeicher(uint16_t(0xF780 + i)), 0x00) << i;
    }
}

TEST(NanosRaf, ErzeugenUndBelegteTore) {
    std::string f;
    EXPECT_EQ(ramFloppyErzeugen("nanos5", -1, f), nullptr);
    EXPECT_NE(f.find("nanos1|nanos2|nanos3|nanos4"), std::string::npos) << f;
    EXPECT_EQ(ramFloppyErzeugen("nanos1", 0xC1, f), nullptr);
    EXPECT_EQ(ramFloppyErzeugen("nanos4", 0xF0, f), nullptr) << "Karte 4 ragte ueber FFH";
    ASSERT_NE(ramFloppyErzeugen("nanos4", 0xE0, f), nullptr);
    // Belegtes Tor der letzten Karte: nichts wird angemeldet.
    K1520Bus bus;
    struct Fremd : BusDevice { const char* deviceName() const override { return "Fremd"; } } fremd;
    bus.registerIO(&fremd, 0xD8 + 6, 1);
    auto k = ramFloppyErzeugen("nanos4", -1, f);
    EXPECT_FALSE(k->attachToBus(bus, f));
    EXPECT_NE(f.find("DEH belegt (Fremd)"), std::string::npos) << f;
    EXPECT_EQ(bus.ioOwner(0xC0), nullptr);
}

TEST(NanosRaf, SaveStateUndAblage) {
    Rig r(2);
    r.bank(1, 3);
    r.seite(1, 0x42);
    r.ein(1);
    r.schreib(0xF701, 0xAB);
    std::vector<uint8_t> block;
    r.raf.saveState(block);
    EXPECT_EQ(RamFloppyKarte::blockTyp(block), "nanos2");

    Rig b(2);
    std::string f;
    ASSERT_TRUE(b.raf.loadState(block, f)) << f;
    EXPECT_EQ(b.lies(0xF701), 0xAB) << "Latches und Inhalt";

    Rig c(1);
    EXPECT_FALSE(c.raf.loadState(block, f));
    EXPECT_NE(f.find("nanos2"), std::string::npos) << f;
    auto kurz = block;
    kurz.pop_back();
    EXPECT_FALSE(b.raf.loadState(kurz, f));

    std::vector<uint8_t> nur_latch;
    r.raf.saveState(nur_latch, false);
    EXPECT_LT(nur_latch.size(), 64u);
    b.raf.poke(0x40000 + 0x30000 + 0x4201, 0x0F);
    ASSERT_TRUE(b.raf.loadState(nur_latch, f)) << f;
    EXPECT_EQ(b.lies(0xF701), 0x0F) << "Inhalt bleibt";

    const auto pfad = (std::filesystem::temp_directory_path() / "k1520_nanos_ablage.bin").string();
    ASSERT_TRUE(r.raf.speichereInhalt(pfad));
    Rig d(2);
    EXPECT_TRUE(d.raf.ladeInhalt(pfad));
    EXPECT_EQ(d.raf.peek(Rig::adr(1, 3, 0x42, 1)), 0xAB);
    Rig e(1);
    EXPECT_FALSE(e.raf.ladeInhalt(pfad)) << "falsche Groesse";
    std::remove(pfad.c_str());
}
