/**
 * @file test_zyklus.cpp
 * @brief Zyklusart am Bus (Befehl / Lesen / Schreiben) und /MEMDI an den Bildspeichern.
 *
 * Entwurf 55 §5.1 und §7a.2/§7a.4: Z80 meldet /M1 (Z80::m1), K1520Bus gibt die Zyklusart an die
 * MemdiDriver, K7024 und K7023 verwerfen Schreibzyklen bei aktivem /MEMDI.
 */
#include <gtest/gtest.h>
#include <array>
#include <string>
#include <utility>
#include <vector>
#include "core/bus/k1520_bus.h"
#include "core/cards/em/em.h"
#include "core/cards/k2526/k2526.h"
#include "core/cards/k7023/k7023.h"
#include "core/cards/k7024/k7024.h"
#include "core/primitives/z80.h"

namespace {

/// 64-KB-Hauptspeicher (hoert nicht auf /MEMDI: die Kartentreiber hier liefern nur Lesedaten).
class Ram : public MemDevice {
public:
    std::array<uint8_t, 0x10000> m{};
    uint8_t memRead(uint16_t a) override { return m[a]; }
    void    memWrite(uint16_t a, uint8_t d) override { m[a] = d; }
};

/// Protokolliert jede Anfrage; zieht fuer die Zyklusarten in `zieht` im Bereich [von, bis].
class Protokoll : public MemdiDriver {
public:
    std::vector<std::pair<uint16_t, Zyklus>> log;
    bool zieht[3] = {false, false, false};
    uint16_t von = 0x0000, bis = 0xFFFF;
    uint8_t fill = 0x00;
    int writes = 0;
    bool drivesMemdi(uint16_t a, Zyklus z) override {
        log.emplace_back(a, z);
        return zieht[int(z)] && a >= von && a <= bis;
    }
    uint8_t memRead(uint16_t) override { return fill; }
    void    memWrite(uint16_t, uint8_t) override { ++writes; }
    /// Zyklusfolge als Text: M = Befehl, R = Lesen, W = Schreiben.
    std::string folge() const {
        std::string s;
        for (auto& e : log) s += "MRW"[int(e.second)];
        return s;
    }
};

struct Rig {
    K1520Bus  bus;
    Ram       ram;    ///< 0000H-7FFFH
    Ram       hoch;   ///< 8000H-FFFFH
    Protokoll prot;
    Z80       cpu;
    Rig() {
        bus.registerMem(&ram, 0x0000, 0x8000);
        bus.registerMem(&hoch, 0x8000, 0x8000);
        bus.addMemdiDriver(&prot);
        cpu.readByte  = [this](uint16_t a) { return bus.memRead(a, cpu.m1); };
        cpu.writeByte = [this](uint16_t a, uint8_t d) { bus.memWrite(a, d); };
        cpu.readPort  = [](uint16_t) -> uint8_t { return 0xFF; };
        cpu.writePort = [](uint16_t, uint8_t) {};
        cpu.PC = 0x0100;
        cpu.SP = 0x7000;
    }
    void code(std::initializer_list<uint8_t> b) {
        uint16_t a = cpu.PC;
        for (uint8_t v : b) ram.m[a++] = v;
    }
    std::string schritt() {
        prot.log.clear();
        cpu.step();
        EXPECT_FALSE(cpu.m1) << "m1 bleibt gesetzt";
        return prot.folge();
    }
    std::string befehl(std::initializer_list<uint8_t> b) {
        cpu.PC = 0x0100;
        code(b);
        return schritt();
    }
};

}  // namespace

// ─── Zyklusart je Befehlsklasse (Z80 + Bus) ──────────────────────────────────

TEST(Zyklus, EinfacherOpcodeUndOperanden) {
    Rig r;
    EXPECT_EQ(r.befehl({0x00}), "M");                    // NOP
    EXPECT_EQ(r.befehl({0x3E, 0x55}), "MR");             // LD A,n
    EXPECT_EQ(r.befehl({0x01, 0x34, 0x12}), "MRR");      // LD BC,nn
    r.cpu.HL = 0x4000;
    EXPECT_EQ(r.befehl({0x7E}), "MR");                   // LD A,(HL)
    EXPECT_EQ(r.befehl({0x77}), "MW");                   // LD (HL),A
}

TEST(Zyklus, PraefixeZweitesByteIstM1) {
    Rig r;
    EXPECT_EQ(r.befehl({0xCB, 0x00}), "MM");             // RLC B
    EXPECT_EQ(r.befehl({0xED, 0x44}), "MM");             // NEG
    EXPECT_EQ(r.befehl({0xDD, 0x21, 0x00, 0x40}), "MMRR"); // LD IX,nn
    EXPECT_EQ(r.befehl({0xFD, 0x21, 0x00, 0x40}), "MMRR"); // LD IY,nn
    EXPECT_EQ(r.befehl({0xDD, 0xDD, 0x23}), "MMM");      // DD DD INC IX
}

TEST(Zyklus, DdCbUndFdCbNurZweiM1) {
    Rig r;
    r.cpu.IX = 0x4000;
    r.cpu.IY = 0x4000;
    EXPECT_EQ(r.befehl({0xDD, 0xCB, 0x05, 0x06}), "MMRRRW");  // RLC (IX+5): d, op sind kein M1
    EXPECT_EQ(r.befehl({0xFD, 0xCB, 0x05, 0x46}), "MMRRR");   // BIT 0,(IY+5)
}

TEST(Zyklus, LdirUeberMehrereDurchlaeufe) {
    Rig r;
    r.cpu.HL = 0x4000;
    r.cpu.DE = 0x5000;
    r.cpu.BC = 3;
    r.code({0xED, 0xB0});
    for (int i = 0; i < 3; ++i) EXPECT_EQ(r.schritt(), "MMRW") << i;
    EXPECT_EQ(r.cpu.PC, 0x0102);
}

TEST(Zyklus, Im2VektorIstDatenlesenUndPushPop) {
    Rig r;
    r.cpu.IM = 2;
    r.cpu.I = 0x40;
    r.cpu.IFF1 = r.cpu.IFF2 = true;
    r.prot.log.clear();
    r.cpu.interrupt(0x10);
    EXPECT_EQ(r.prot.folge(), "WWRR");
    EXPECT_FALSE(r.cpu.m1);
    EXPECT_EQ(r.befehl({0xC5}), "MWW");                  // PUSH BC
    EXPECT_EQ(r.befehl({0xC1}), "MRR");                  // POP BC
    EXPECT_EQ(r.befehl({0xDD, 0xE5}), "MMWW");           // PUSH IX
}

TEST(Zyklus, AbbruchVorDemBefehlLaesstM1Frei) {
    Rig r;
    r.cpu.traceCallback = [&](const Z80& c) { EXPECT_FALSE(c.m1); };
    r.cpu.abortBeforeExecute = [] { return true; };
    r.prot.log.clear();
    EXPECT_EQ(r.cpu.step(), 0);
    EXPECT_TRUE(r.prot.log.empty());
    EXPECT_FALSE(r.cpu.m1);
}

/// Ein Treiber, der nur DATEN lesen uebernimmt (MKD256 „Lesen"): LDIR laeuft aus dem
/// Hauptspeicher weiter und liest die Quelle von der Karte.
TEST(Zyklus, NurLesenZiehtLaesstDenBefehlsstromImHauptspeicher) {
    Rig r;
    r.cpu.HL = 0x4000;
    r.cpu.DE = 0x5000;
    r.cpu.BC = 4;
    // Operanden sind kein /M1 und kommen deshalb ebenfalls von der Karte; LDIR hat keine.
    r.code({0xED, 0xB0, 0x76});
    for (int i = 0; i < 4; ++i) r.ram.m[0x4000 + i] = 0x11;
    r.prot.zieht[int(Zyklus::Lesen)] = true;
    r.prot.fill = 0xA5;
    for (int i = 0; i < 4; ++i) r.cpu.step();
    EXPECT_EQ(r.cpu.BC, 0);
    EXPECT_EQ(r.cpu.PC, 0x0102);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(r.ram.m[0x5000 + i], 0xA5) << i;
    r.cpu.step();
    EXPECT_TRUE(r.cpu.halted);
}

TEST(Zyklus, MehrereTreiberDerErsteGewinnt) {
    Rig r;
    Protokoll zweiter;
    r.bus.addMemdiDriver(&zweiter);
    zweiter.fill = 0x22;
    r.prot.fill = 0x11;
    for (bool& b : zweiter.zieht) b = true;
    EXPECT_EQ(r.bus.memRead(0x4000), 0x22);              // nur der zweite zieht
    for (bool& b : r.prot.zieht) b = true;
    zweiter.log.clear();
    EXPECT_EQ(r.bus.memRead(0x4000), 0x11);
    r.bus.memWrite(0x4000, 1);
    EXPECT_EQ(r.prot.writes, 1);
    EXPECT_EQ(zweiter.writes, 0);
    EXPECT_TRUE(zweiter.log.empty());
    r.prot.zieht[int(Zyklus::Schreiben)] = false;        // je Zyklusart einzeln
    r.bus.memWrite(0x4000, 1);
    EXPECT_EQ(zweiter.writes, 1);
}

// ─── K2526: beide CPUs reichen /M1 an den Bus ────────────────────────────────

TEST(Zyklus, K2526MeldetM1FuerZve1UndZve2) {
    K1520Bus  bus;
    Ram       ram;
    Protokoll prot;
    bus.registerMem(&ram, 0x0000, 0x8000);
    K2526 zre(bus);
    zre.attachToBus(bus);
    bus.addMemdiDriver(&prot);
    ram.m[0x4000] = 0x3E;                                // LD A,n
    zre.cpu().PC = 0x4000;
    zre.cpuStep();
    EXPECT_EQ(prot.folge(), "MR");
    zre.zve2StartFromReset();
    zre.zve2().PC = 0x4000;
    prot.log.clear();
    zre.zve2Step();
    EXPECT_EQ(prot.folge(), "MR");
}

// ─── Bildspeicher folgt /MEMDI beim Schreiben ────────────────────────────────

namespace {

/// Vorrangspeicher ueber dem Bildbereich.
struct Vorrang {
    Protokoll p;
    Vorrang() {
        p.von = 0xF800;
        for (bool& b : p.zieht) b = true;
    }
};

}  // namespace

TEST(Zyklus, K7024VerwirftSchreibenBeiMemdi) {
    K1520Bus bus;
    K7024    k(bus);
    bus.memWrite(0xF800, 'A');
    ASSERT_EQ(k.vramRead(0, 0), 'A');                    // ohne Vorrangspeicher unveraendert
    Vorrang v;
    bus.addMemdiDriver(&v.p);
    bus.memWrite(0xF800, 'B');
    EXPECT_EQ(v.p.writes, 1);
    EXPECT_EQ(k.vramRead(0, 0), 'A');
    k.vramWrite(1, 0, 'C');                              // Debug-/Testweg an der Karte
    EXPECT_EQ(k.vramRead(1, 0), 'C');
    v.p.zieht[int(Zyklus::Schreiben)] = false;
    bus.memWrite(0xF800, 'D');
    EXPECT_EQ(k.vramRead(0, 0), 'D');
}

TEST(Zyklus, K7023VerwirftSchreibenBeiMemdi) {
    K1520Bus bus;
    K7023    k(bus);                                     // FC00H-FFFFH
    bus.memWrite(0xFC00, 'A');
    ASSERT_EQ(k.vramRead(0, 0), 'A');
    k.vramWrite(2, 0, 'X');
    ASSERT_EQ(k.vramRead(2, 0), 'X');
    Vorrang v;
    bus.addMemdiDriver(&v.p);
    bus.memWrite(0xFC00, 'B');
    EXPECT_EQ(v.p.writes, 1);
    EXPECT_EQ(k.vramRead(0, 0), 'A');
    k.vramWrite(1, 0, 'C');                              // ausserhalb eines Zyklus: kein /MEMDI
    EXPECT_EQ(k.vramRead(1, 0), 'C') << "vramWrite muss ankommen";
}

/// EM-Fenster auf F000H-FFFFH (Seite 15): das Bild wird nicht mehr mitbeschrieben.
TEST(Zyklus, EmFensterUeberDemBildSperrtDieK7024) {
    K1520Bus bus;
    EM       em(bus, EM::Config{});
    K7024    k(bus);
    em.attachToBus();
    em.powerOn();
    bus.memWrite(0xF800, 'A');
    bus.ioWrite(0xAA, 0xCF); bus.ioWrite(0xAA, 0xFF); bus.ioWrite(0xAA, 0x07);  // PIO A/B wie BIOS
    bus.ioWrite(0xAB, 0xCF); bus.ioWrite(0xAB, 0x80);
    bus.ioWrite(0xA9, 0x10 | 0x04);                       // RESET16, /RAMEN
    bus.ioWrite(0xFFAF, 0x04);                            // A22[F]: PEN, WE
    bus.ioWrite(0xA9, 0x10);                              // RAM ein
    ASSERT_TRUE(em.drivesMemdi(0xF800, Zyklus::Schreiben));
    bus.memWrite(0xF800, 'B');
    EXPECT_EQ(k.vramRead(0, 0), 'A');
    EXPECT_EQ(bus.memRead(0xF800), 'B');                  // gelesen wird der EM
    bus.ioWrite(0xA9, 0x10 | 0x04);                       // RAM aus
    EXPECT_FALSE(em.drivesMemdi(0xF800, Zyklus::Schreiben));
    bus.memWrite(0xF800, 'C');                            // ohne Fenster wieder ins Bild
    EXPECT_EQ(k.vramRead(0, 0), 'C');
}
