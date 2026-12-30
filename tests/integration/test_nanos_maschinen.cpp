/**
 * @file test_nanos_maschinen.cpp
 * @brief NANOS-RAF in den Maschinen (Entwurf 55 K2): Stecken, Portkonflikte mit allen Karten in
 *        beiden Reihenfolgen, nicht unterstuetzte Maschinen, Reset/Netz-Ein, Save-State, EM daneben.
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "core/machines/a5120/a5120.h"
#include "core/machines/k8915/k8915.h"
#include "core/machines/prg710/prg710.h"
#include "tests/support/temp_path.h"

namespace {

std::unique_ptr<A5120Machine> a5120(bool em = false) {
    A5120Machine::Config c;
    if (em) c.em = A5120Machine::Config::Em::em256;
    return std::make_unique<A5120Machine>(c);
}

void ein(A5120Machine& m, uint8_t basis = 0xC0) {
    m.bus().ioWrite(uint16_t(basis + 5), 0);
    m.bus().ioWrite(uint16_t(basis + 7), 0);
}
void aus(A5120Machine& m, uint8_t basis = 0xC0) { m.bus().ioWrite(uint16_t(basis + 4), 0); }

/// Jede Karte mit Toren, die sich mit einer NANOS auf @c basis ueberschneiden.
struct Gegner {
    const char* name;
    int         nanos_basis;
    const char* nanos;
    std::function<bool(A5120Machine&, std::string&)> stecke;
};

std::vector<Gegner> gegner() {
    return {
        {"Netz C0H", -1, "nanos1", [](A5120Machine& m, std::string& f) {
             k1520::GunNet::Config c; c.basis = 0xC0;
             const bool ok = m.installGunNet(c); f = m.gunNetFehler(); return ok; }},
        {"USB CCH", -1, "nanos2", [](A5120Machine& m, std::string& f) {
             k1520::GunUsb::Config c; c.basis = 0xCC;
             const bool ok = m.installGunUsb(c); f = m.gunUsbFehler(); return ok; }},
        {"Sound D0H", -1, "nanos3", [](A5120Machine& m, std::string& f) {
             k1520::SoundK1520::Config c; c.basis = 0xD0;
             const bool ok = m.installSound(c); f = m.soundFehler(); return ok; }},
        {"GIDE D0H", -1, "nanos3", [](A5120Machine& m, std::string& f) {
             k1520::Gide::Config c; c.basis = 0xD0;
             const bool ok = m.installGide(c); f = m.gideFehler(); return ok; }},
        {"GIDE D0H/4", -1, "nanos4", [](A5120Machine& m, std::string& f) {
             k1520::Gide::Config c; c.basis = 0xD0;
             const bool ok = m.installGide(c); f = m.gideFehler(); return ok; }},
        {"RAF 88H", 0x88, "nanos1", [](A5120Machine& m, std::string& f) {
             const bool ok = m.installRaf(RAF::Typ::RAF512); f = m.rafFehler(); return ok; }},
        {"K6022 E0H", 0xE0, "nanos1", [](A5120Machine& m, std::string& f) {
             const bool ok = m.installK6022(); f = m.k6022Fehler(); return ok; }},
        {"K5020 30H", 0x30, "nanos1", [](A5120Machine& m, std::string& f) {
             const bool ok = m.installK5020(); f = m.k5020Fehler(); return ok; }},
        {"AUP 40H", 0x40, "nanos1", [](A5120Machine& m, std::string& f) {
             const bool ok = m.installAup(); f = m.aupFehler(); return ok; }},
    };
}

}  // namespace

TEST(NanosMaschine, SteckenUndAblehnen) {
    auto m = a5120();
    ASSERT_TRUE(m->installRamFloppy("nanos1")) << m->ramFloppyFehler();
    EXPECT_EQ(m->ramFloppy()->typ(), "nanos1");
    EXPECT_EQ(m->ramFloppy()->basis(), 0xC0);
    EXPECT_FALSE(m->installRamFloppy("nanos1"));
    EXPECT_NE(m->ramFloppyFehler().find("bereits"), std::string::npos) << m->ramFloppyFehler();

    auto spaet = a5120();
    spaet->powerOn();
    spaet->run(100);
    EXPECT_FALSE(spaet->installRamFloppy("nanos1"));
    EXPECT_NE(spaet->ramFloppyFehler().find("vor dem ersten"), std::string::npos);
    EXPECT_EQ(spaet->ramFloppy(), nullptr);

    auto falsch = a5120();
    EXPECT_FALSE(falsch->installRamFloppy("nanos9"));
    EXPECT_NE(falsch->ramFloppyFehler().find("Unbekannte"), std::string::npos);
}

TEST(NanosMaschine, NurA5120) {
    K8915Machine k;
    EXPECT_FALSE(k.installRamFloppy("nanos1"));
    EXPECT_NE(k.ramFloppyFehler().find("A5120"), std::string::npos) << k.ramFloppyFehler();
    Prg710Machine p;
    EXPECT_FALSE(p.installRamFloppy("nanos1"));
    EXPECT_EQ(p.ramFloppy(), nullptr);
    const BusDevice* d = p.bus().ioOwner(0xC0);          // am PRG 710 der ATP-Zusatz
    if (d) EXPECT_STRNE(d->deviceName(), "NANOS-RAF");
}

TEST(NanosMaschine, PortkonflikteInBeidenReihenfolgen) {
    for (const auto& g : gegner()) {
        SCOPED_TRACE(g.name);
        std::string f;
        {   // NANOS zuerst: die andere Karte wird abgelehnt.
            auto m = a5120();
            ASSERT_TRUE(m->installRamFloppy(g.nanos, g.nanos_basis)) << m->ramFloppyFehler();
            EXPECT_FALSE(g.stecke(*m, f));
            EXPECT_FALSE(f.empty());
        }
        {   // Andere zuerst: NANOS wird abgelehnt, nichts bleibt angemeldet.
            auto m = a5120();
            ASSERT_TRUE(g.stecke(*m, f)) << f;
            EXPECT_FALSE(m->installRamFloppy(g.nanos, g.nanos_basis));
            EXPECT_NE(m->ramFloppyFehler().find("belegt"), std::string::npos) << m->ramFloppyFehler();
            EXPECT_EQ(m->ramFloppy(), nullptr);
            m->powerOn();
            m->run(1000);                           // kein halb angemeldetes Geraet
            const int frei = g.nanos_basis < 0 ? 0xC1 : g.nanos_basis + 1;
            const BusDevice* d = m->bus().ioOwner(uint8_t(frei));
            if (d) EXPECT_STRNE(d->deviceName(), "NANOS-RAF");
        }
    }
}

TEST(NanosMaschine, BisZweiKartenNebenGide) {
    auto m = a5120();
    k1520::Gide::Config c; c.basis = 0xD0;
    ASSERT_TRUE(m->installGide(c));
    EXPECT_TRUE(m->installRamFloppy("nanos2")) << m->ramFloppyFehler();   // C0H..CFH
}

TEST(NanosMaschine, ResetErhaeltNetzEinVerwirft) {
    auto m = a5120();
    ASSERT_TRUE(m->installRamFloppy("nanos1"));
    m->powerOn();
    ein(*m);
    m->bus().memWrite(0xF700, 0x5A);
    m->reset();
    EXPECT_EQ(m->ramFloppy()->peek(0), 0x5A);
    m->bus().memWrite(0xF700, 0x11);            // Karte aus: Hauptspeicher
    EXPECT_EQ(m->ramFloppy()->peek(0), 0x5A);
    m->powerOn();
    EXPECT_EQ(m->ramFloppy()->peek(0), 0x00);
}

TEST(NanosMaschine, Em256DanebenUndMemdi) {
    auto m = a5120(true);
    ASSERT_TRUE(m->installRamFloppy("nanos1")) << m->ramFloppyFehler();
    m->powerOn();
    m->bus().ioWrite(0x40AF, 0x0C);
    ein(*m);
    m->bus().memWrite(0xF700, 0x42);
    EXPECT_EQ(m->ramFloppy()->peek(0), 0x42);
    EXPECT_EQ(m->bus().memRead(0xF700), 0x42);
    aus(*m);
    EXPECT_NE(m->bus().memRead(0xF700), 0x42);
    EXPECT_EQ(m->em()->attribute(4), 0x0C);
}

TEST(NanosMaschine, SaveStateRundreise) {
    auto a = a5120();
    ASSERT_TRUE(a->installRamFloppy("nanos2"));
    a->powerOn();
    a->bus().ioWrite(0xC8, 0x12);                // Karte 2, Seite 12H
    ein(*a, 0xC8);
    a->bus().memWrite(0xF703, 0x99);
    const std::string pfad = k1520test::tempPath("k1520_nanos_state.bin");
    ASSERT_TRUE(a->saveState(pfad));

    auto b = a5120();
    ASSERT_TRUE(b->installRamFloppy("nanos2"));
    b->powerOn();
    ASSERT_TRUE(b->loadState(pfad)) << b->stateError();
    EXPECT_EQ(b->bus().memRead(0xF703), 0x99) << "Latches und Inhalt";
    std::remove(pfad.c_str());
}

TEST(NanosMaschine, SaveStatePasstNichtDannNichtsVeraendert) {
    auto a = a5120();
    ASSERT_TRUE(a->installRamFloppy("nanos1"));
    a->powerOn();
    a->memWriteDebug(0x8000, 0x11);
    const std::string pfad = k1520test::tempPath("k1520_nanos_state_ab.bin");
    ASSERT_TRUE(a->saveState(pfad));

    auto ohne = a5120();
    ohne->powerOn();
    ohne->memWriteDebug(0x8000, 0x22);
    EXPECT_FALSE(ohne->loadState(pfad));
    EXPECT_NE(ohne->stateError().find("nanos1"), std::string::npos) << ohne->stateError();
    EXPECT_EQ(ohne->memReadDebug(0x8000), 0x22);

    auto andere = a5120();
    ASSERT_TRUE(andere->installRamFloppy("nanos4"));
    andere->powerOn();
    andere->memWriteDebug(0x8000, 0x33);
    EXPECT_FALSE(andere->loadState(pfad));
    EXPECT_EQ(andere->memReadDebug(0x8000), 0x33);
    std::remove(pfad.c_str());
}

/// Ohne Karte bleibt die Zustandsdatei bei Version 9 (bitgleich); ein solcher Stand laedt auch in
/// eine Maschine mit Karte (Inhalt bleibt, Speicher aus).
TEST(NanosMaschine, StandOhneKarteBleibtAlt) {
    auto a = a5120();
    a->powerOn();
    const std::string pfad = k1520test::tempPath("k1520_nanos_state_alt.bin");
    ASSERT_TRUE(a->saveState(pfad));
    {
        std::ifstream f(pfad, std::ios::binary);
        std::vector<char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        ASSERT_GT(d.size(), 8u);
        EXPECT_EQ(int(d[7]), 9);
    }
    auto b = a5120();
    ASSERT_TRUE(b->installRamFloppy("nanos1"));
    b->powerOn();
    b->ramFloppy()->poke(0, 0x77);
    ein(*b);
    ASSERT_TRUE(b->loadState(pfad)) << b->stateError();
    EXPECT_EQ(b->ramFloppy()->peek(0), 0x77);
    EXPECT_NE(b->bus().memRead(0xF700), 0x77) << "Speicher aus";
    std::remove(pfad.c_str());
}
