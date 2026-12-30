/**
 * @file test_oss.cpp
 * @brief OSS 062-8471 im CP/A-Umfang (Entwurf 55 §3.4): Tore EEH/EFH, 00H/3CH, Fenster
 *        4000H-FFFFH, /MEMDI gegen K3526 und K7024, Reset, echter Z80-LDIR, Save-State.
 */
#include <gtest/gtest.h>
#include <filesystem>
#include <vector>

#include "core/cards/k3526/k3526.h"
#include "core/cards/k7024/k7024.h"
#include "core/cards/oss/oss.h"
#include "core/primitives/z80.h"

namespace {

struct Rig {
    K1520Bus bus;
    K3526    ram;
    K7024    bild;
    OssKarte oss;
    Z80      cpu;

    Rig() : bild(bus) {
        bus.unregisterMem(&bild);                  // wie in der Maschine: RAM zuerst
        ram.attachToBus(bus);
        bild.attachToBus(bus);
        std::string f;
        EXPECT_TRUE(oss.attachToBus(bus, f)) << f;
        oss.powerOn();
        ram.fill(0x00);
        cpu.readByte  = [this](uint16_t a) { return bus.memRead(a, cpu.m1); };
        cpu.writeByte = [this](uint16_t a, uint8_t d) { bus.memWrite(a, d); };
        cpu.readPort  = [this](uint16_t p) { return bus.ioRead(p); };
        cpu.writePort = [this](uint16_t p, uint8_t d) { bus.ioWrite(p, d); };
    }
    void steuer(uint8_t wort, uint8_t port = 0xEE) { bus.ioWrite(port, wort); }
    uint8_t lies(uint16_t a, bool m1 = false) { return bus.memRead(a, m1); }
    void schreib(uint16_t a, uint8_t v) { bus.memWrite(a, v); }
    uint8_t hauptspeicher(uint16_t a) { return ram.rawPtr()[a]; }
};

}  // namespace

TEST(Oss, NachNetzEinAusUndUndefiniert) {
    EXPECT_EQ(OssKarte().peek(0), OssKarte::kFuellung) << "schon vor dem ersten Netz-Ein";
    Rig r;
    EXPECT_EQ(r.oss.typ(), "oss");
    EXPECT_EQ(r.oss.kapazitaet(), 48u * 1024u);
    EXPECT_EQ(r.oss.peek(0), OssKarte::kFuellung);
    EXPECT_EQ(r.oss.peek(48 * 1024 - 1), OssKarte::kFuellung);
    r.schreib(0x4000, 0x11);
    EXPECT_EQ(r.hauptspeicher(0x4000), 0x11);
    EXPECT_EQ(r.lies(0x4000), 0x11);
}

TEST(Oss, FensterGrenzenUndUmschalten) {
    Rig r;
    r.schreib(0x3FFF, 0x01);
    r.schreib(0x4000, 0x02);
    r.schreib(0xF7FF, 0x03);
    r.steuer(0x3C);
    r.schreib(0x3FFF, 0x11);
    r.schreib(0x4000, 0x12);
    r.schreib(0xF7FF, 0x13);
    r.schreib(0xFFFF, 0x14);
    EXPECT_EQ(r.hauptspeicher(0x3FFF), 0x11) << "unter 4000H bleibt der Hauptspeicher";
    EXPECT_EQ(r.hauptspeicher(0x4000), 0x02) << "/MEMDI";
    EXPECT_EQ(r.hauptspeicher(0xF7FF), 0x03);
    EXPECT_EQ(r.hauptspeicher(0xFFFF), 0x00);
    EXPECT_EQ(r.oss.peek(0), 0x12);
    EXPECT_EQ(r.oss.peek(0xF7FF - 0x4000), 0x13);
    EXPECT_EQ(r.oss.peek(0xFFFF - 0x4000), 0x14);
    EXPECT_EQ(r.lies(0x3FFF), 0x11);
    EXPECT_EQ(r.lies(0x4000), 0x12);
    EXPECT_EQ(r.lies(0x4000, true), 0x12) << "auch Befehlsholen";
    EXPECT_EQ(r.lies(0xFFFF), 0x14);
    r.steuer(0x00);
    EXPECT_EQ(r.lies(0x4000), 0x02);
    r.schreib(0x4000, 0x22);
    EXPECT_EQ(r.hauptspeicher(0x4000), 0x22);
    EXPECT_EQ(r.oss.peek(0), 0x12);
}

TEST(Oss, BildBleibtHeil) {
    Rig r;
    r.schreib(0xF800, 0x41);
    r.steuer(0x3C);
    r.schreib(0xF800, 0x99);
    EXPECT_EQ(r.bild.vramRead(0, 0), 0x41);
    EXPECT_EQ(r.lies(0xF800), 0x99);
    r.steuer(0x00);
    EXPECT_EQ(r.lies(0xF800), 0x41);
}

TEST(Oss, BeideTore) {
    Rig r;
    EXPECT_EQ(r.bus.ioOwner(0xEE), &r.oss);
    EXPECT_EQ(r.bus.ioOwner(0xEF), &r.oss);
    EXPECT_EQ(r.bus.ioOwner(0xED), nullptr);
    EXPECT_EQ(r.bus.ioOwner(0xF0), nullptr);
    r.steuer(0x3C, 0xEF);
    r.schreib(0x4000, 0x55);
    EXPECT_EQ(r.hauptspeicher(0x4000), 0x00);
    r.steuer(0x00, 0xEF);
    EXPECT_EQ(r.lies(0x4000), 0x00);
}

TEST(Oss, AndereSteuerwoerterSchaltenAus) {
    Rig r;
    for (uint8_t w : {0x3A, 0x78, 0x3D, 0xFF}) {
        r.steuer(0x3C);
        r.steuer(w);
        r.schreib(0x4000, w);
        EXPECT_EQ(r.hauptspeicher(0x4000), w) << int(w);
        EXPECT_EQ(r.oss.peek(0), OssKarte::kFuellung) << int(w);
    }
}

TEST(Oss, ResetSchaltetAusUndVerliertDenInhalt) {
    Rig r;
    r.steuer(0x3C);
    r.schreib(0x8000, 0x77);
    r.oss.reset();
    EXPECT_EQ(r.lies(0x8000), 0x00) << "Karte aus: Hauptspeicher";
    EXPECT_EQ(r.oss.peek(0x4000), OssKarte::kFuellung);
}

/// Wie der Treiber: Programm und Puffer unter 4000H, LDIR auf die Karte und zurueck.
TEST(Oss, EchterZ80LdirVonUnter4000) {
    Rig r;
    for (int i = 0; i < 128; ++i) r.schreib(uint16_t(0x80 + i), uint8_t(i * 3 + 1));
    const std::vector<uint8_t> prog = {
        0x3E, 0x3C, 0xD3, 0xEE,
        0x21, 0x80, 0x00, 0x11, 0x00, 0x40, 0x01, 0x80, 0x00, 0xED, 0xB0,   // 0080 -> 4000
        0x21, 0x00, 0x40, 0x11, 0x00, 0x02, 0x01, 0x80, 0x00, 0xED, 0xB0,   // 4000 -> 0200
        0x3E, 0x00, 0xD3, 0xEE,
        0x76};
    for (size_t i = 0; i < prog.size(); ++i) r.schreib(uint16_t(0x20 + i), prog[i]);
    r.cpu.reset();
    r.cpu.PC = 0x20;
    for (int i = 0; i < 10000 && !r.cpu.halted; ++i) r.cpu.step();
    ASSERT_TRUE(r.cpu.halted);
    for (int i = 0; i < 128; ++i) {
        EXPECT_EQ(r.oss.peek(i), uint8_t(i * 3 + 1)) << i;
        EXPECT_EQ(r.hauptspeicher(uint16_t(0x200 + i)), uint8_t(i * 3 + 1)) << i;
        EXPECT_EQ(r.hauptspeicher(uint16_t(0x4000 + i)), 0x00) << i;
    }
}

TEST(Oss, SaveStateUndKeineAblage) {
    Rig r;
    r.steuer(0x3C);
    r.schreib(0x4001, 0xAB);
    std::vector<uint8_t> block;
    r.oss.saveState(block);
    EXPECT_EQ(RamFloppyKarte::blockTyp(block), "oss");
    Rig b;
    std::string f;
    ASSERT_TRUE(b.oss.loadState(block, f)) << f;
    EXPECT_EQ(b.lies(0x4001), 0xAB) << "Steuerwort und Inhalt";

    EXPECT_FALSE(r.oss.standbyFaehig());
    const auto pfad = std::filesystem::temp_directory_path() / "k1520_oss_ablage.bin";
    std::filesystem::remove(pfad);
    EXPECT_FALSE(r.oss.speichereInhalt(pfad.string()));
    EXPECT_FALSE(std::filesystem::exists(pfad));
    EXPECT_FALSE(r.oss.ladeInhalt(pfad.string()));
}

TEST(Oss, ErzeugenUndBelegteTore) {
    std::string f;
    EXPECT_NE(ramFloppyErzeugen("oss", -1, f), nullptr);
    EXPECT_NE(ramFloppyErzeugen("oss", 0xEE, f), nullptr);
    EXPECT_EQ(ramFloppyErzeugen("oss", 0xC0, f), nullptr);
    K1520Bus bus;
    struct Fremd : BusDevice { const char* deviceName() const override { return "Fremd"; } } fremd;
    bus.registerIO(&fremd, 0xEF, 1);
    auto k = ramFloppyErzeugen("oss", -1, f);
    EXPECT_FALSE(k->attachToBus(bus, f));
    EXPECT_NE(f.find("EFH belegt (Fremd)"), std::string::npos) << f;
    EXPECT_EQ(bus.ioOwner(0xEE), nullptr);
}
