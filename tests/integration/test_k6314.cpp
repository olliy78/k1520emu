/**
 * @file test_k6314.cpp
 * @brief K6314 (WP11, Entwurf 49 §13): Breitversion des K6313.  Dieselbe Steuerplatine (Karte `K6313Ccb`, `Config::k6314` stellt nur Wagenweg und
 *        Blattbreite ein); die Firmware traegt 136/163/233 statt 80/96/132 Zeichen je Zeile (Manual Teil 2, Datenblatt; ROM 4.35-3-80/08 ab 1274H).
 *
 * Orakel wie beim K6313 (`tests/support/k6313_orakel.h`): erwartet wird, was der Zeichengenerator **im ROM** verlangt.
 *
 * Selbsttest K6314 (ROM 4.35: Unterprogramm 0409H, 16-KiB-Abzug 4.08: 0425H) `[F]`: **136 Zeichen** je Zeile (`LD B,88H`), Umlauf 21H...7FH
 * (CP 80H -> zurueck auf 20H, vorher INC), am K6313 dagegen 80 Zeichen je Zeile aus dem Umlauf 21H...7EH (`CP 7FH`).
 */
#include <gtest/gtest.h>
#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <vector>

#include "core/machines/printer/printer_machine.h"
#include "tests/support/k6313_lauf.h"
#include "tests/support/k6313_orakel.h"

using namespace k6313test;
using Typ = PrinterMachine::Config::Typ;

#ifndef K6314_ABZUG_DIR
#error "K6314_ABZUG_DIR fehlt (tests/integration/CMakeLists.txt)"
#endif
#ifndef K6313_ABZUG_DIR
#error "K6313_ABZUG_DIR fehlt (tests/integration/CMakeLists.txt)"
#endif

namespace {

const std::vector<uint8_t>& abzug(const std::string& name)
{
    static std::map<std::string, std::vector<uint8_t>> m;
    auto it = m.find(name);
    if (it == m.end()) it = m.emplace(name, rom(K6314_ABZUG_DIR, name)).first;
    return it->second;
}

PrinterMachine::Config konfig(const std::string& name)
{
    PrinterMachine::Config c;
    c.k6313.rom_extern = abzug(name);
    return c;
}

/// Etikett aus der Kennung am ROM-Ende (`F ZS x nn PS` -> `x nn F ZS PS`, Dateiname = Etikett ohne Trennzeichen).
std::string etikett(const std::vector<uint8_t>& r)
{
    const size_t o = r.size() == 10240 ? 0x27F8 : 0x3FF8;
    const std::string k(r.begin() + static_cast<std::ptrdiff_t>(o), r.begin() + static_cast<std::ptrdiff_t>(o) + 8);
    return std::string{k[3]} + k.substr(4, 2) + k[0] + k.substr(1, 2) + k.substr(6, 2);
}

/// Selbsttestzeile des K6314: 136 Zeichen aus dem Umlauf 21H...7FH (95 Zeichen).
std::string selbsttestZeile(size_t n = 136)
{
    std::string t;
    for (size_t i = 0; i < n; ++i) t += static_cast<char>(0x21 + i % 95);
    return t;
}

/// Zeilenbreite eines Bandes in Zeichen (48 Pixel je Pica-Zeichen) aus den Punkten.
int breiteInZeichen(const Blattmodell& bl, int ya, int yb)
{
    int mn = 1 << 30, mx = 0;
    for (int y = ya; y < yb; ++y)
        for (int x = 0; x < bl.breite(); ++x)
            if (bl.punkt(x, y)) { mn = std::min(mn, x); mx = std::max(mx, x); }
    return (mx - mn + ZEICHEN / 2) / ZEICHEN + 1;
}

/// Selbsttest mit LINE FEED vor beim Netz-Ein: Kennungszeile (Etikett) und die Zeilen zu 136 Zeichen Punkt fuer Punkt gegen das Orakel.
void selbsttest(const std::string& name, Typ typ = Typ::K6314_V24, bool neue_platine = false)
{
    // neue Platine (6.xx, wie 5.35-3-85/00 am K6313, Merkposten drucker.md Nr. 37 (d)): die Firmware schlaegt beim Anlauf zweimal an (Polaritaet der
    // Nadelfreigabe /PC ist dort umgekehrt, vom Emulator nicht nachgebildet) - die erste Zeile traegt Fremdpunkte; ab der zweiten Zeile stimmt alles,
    // die Ursprungslage schwankt um eine Spalte
    const int tol = neue_platine ? 4 : 2;
    const auto& r = abzug(name);
    Lauf l(konfig(name), typ);
    l.st().setTaste(2, true);
    const uint64_t z = l.m->totalCycles() + 80'000'000;
    while (l.m->druck().kopf().anschlaege() == 0 && l.m->totalCycles() < z) l.m->run(2000);
    ASSERT_GT(l.m->druck().kopf().anschlaege(), 0u) << name << ": der Selbsttest druckt nichts";
    l.fahre(40'000'000);
    const Blattmodell& bl = l.m->druck().blatt(0);
    const auto b = baender(bl);
    ASSERT_GE(b.size(), 4u) << name;
    EXPECT_FALSE(static_cast<SchrittWagen&>(l.m->druck().wagen()).blockiert()) << name << ": Wagen am Anschlag";
    int x0 = 0, x1 = 0, x2 = 0, x3 = 0;
    if (!neue_platine) EXPECT_EQ(vergleiche(bl, r, etikett(r), b[0].first, b[0].second, &x0), "") << name << " Kennungszeile";
    EXPECT_EQ(breiteInZeichen(bl, b[1].first, b[1].second), 136) << name << ": Zeilenbreite";
    EXPECT_EQ(vergleiche(bl, r, selbsttestZeile(), b[1].first, b[1].second, &x1), "") << name << " Zeile 1";
    EXPECT_EQ(vergleiche(bl, r, selbsttestZeile(), b[2].first, b[2].second, &x2), "") << name << " Zeile 2 (Gegenrichtung)";
    EXPECT_EQ(vergleiche(bl, r, selbsttestZeile(), b[3].first, b[3].second, &x3), "") << name << " Zeile 3";
    if (!neue_platine) EXPECT_NEAR(x0, x1, tol);
    EXPECT_NEAR(x1, x2, tol);
    EXPECT_NEAR(x2, x3, tol);
    EXPECT_EQ(b[2].first - b[1].first, 36) << name;
}

std::string zeichen(size_t n, int von = 0x21)
{
    std::string t;
    for (size_t i = 0; i < n; ++i) t += static_cast<char>(von + i % 94);   // 21H...7EH
    return t;
}

}  // namespace

TEST(K6314, TypUndKartenparameter)
{
    Lauf l(konfig("43538009"), Typ::K6314_V24);
    EXPECT_TRUE(l.st().config().k6314);
    EXPECT_FALSE(l.st().config().k6311);
    EXPECT_GE(l.st().config().wagen.pos_max, 400 + 2176) << "der Wagenweg reicht fuer 136 Pica-Zeichen (2176 Einheiten ab der Startlage)";
    EXPECT_GE(l.m->druck().blatt(0).breite(), (400 + 2176) * 3) << "das Blatt ist breit genug";
    EXPECT_EQ(std::string(PrinterMachine::typName(Typ::K6314_V24)), "K6314 (V.24)");
    PrinterMachine::Config c14i;
    c14i.typ = Typ::K6314_Ifss;
    EXPECT_EQ(std::string(PrinterMachine::katalogGeraet(Typ::K6314_Ifss)), "k6314");
    EXPECT_EQ(std::string(PrinterMachine::katalogInterface(c14i)), "ifss");
    // der K6313 bleibt wie er war
    PrinterMachine::Config c;
    c.k6313.rom_extern = rom(K6313_ABZUG_DIR, "33538013");
    Lauf k(c, Typ::K6313_V24);
    EXPECT_FALSE(k.st().config().k6314);
    EXPECT_EQ(k.st().config().wagen.pos_max, 1800);
}

TEST(K6314, ErreichtDieGrundstellung)
{
    for (const char* n : {"43538009", "43538008"}) {
        Lauf l(konfig(n), Typ::K6314_V24);
        l.fahre(30'000'000);
        EXPECT_TRUE(l.st().lampe(1)) << n << " ON LINE";
        EXPECT_FALSE(l.st().lampe(3)) << n << " ERR";
        EXPECT_FALSE(static_cast<SchrittWagen&>(l.m->druck().wagen()).blockiert()) << n;
        EXPECT_EQ(l.st().cpu().SP > 0x3800 && l.st().cpu().SP <= 0x3C00, true) << n << " Stapel";
    }
}

TEST(K6314, DieKennungenDerAbzuegeStimmenMitDenDateinamen)
{
    for (const char* n : {"43538006", "43538007", "43538008", "43538009", "43538508", "43530806", "63538500", "4b834000", "4b834001", "4b834003", "6b834002",
                          "40835008", "46539209"}) {
        std::string e = etikett(abzug(n));
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return std::tolower(c); });
        EXPECT_EQ(e, n);
    }
    // Befund (WP11): die Datei 46539210 der K6314-Liste traegt die Kennung des K6313-Programms 3.65-3-92/11 (und 36539211 im K6313-Satz die des K6314-Programms 4.65-3-92/10)
    EXPECT_EQ(etikett(abzug("46539210")), "36539211");
    EXPECT_EQ(etikett(rom(K6313_ABZUG_DIR, "36539211")), "46539210");
}

TEST(K6314, SelbsttestDruckt136ZeichenJeZeileGegenDenZeichengenerator) { selbsttest("43538008"); }
TEST(K6314, SelbsttestDerEpsonFassung43538009) { selbsttest("43538009"); }
TEST(K6314, SelbsttestDerVerwandtenAbzuege)
{
    for (const char* n : {"43538006", "43538007", "43538508", "43530806", "4b834000", "4b834001"}) selbsttest(n);
}
TEST(K6314, SelbsttestDes16KiBAbzugs40835008)
{
    // Speicherplan "lang" (ROM 0000H-3FFFH, RAM F000H): dieselbe Zeile zu 136 Zeichen
    selbsttest("40835008");
    selbsttest("40835008", Typ::K6314_Ifss);
}
TEST(K6314, SelbsttestDerNeuenPlatine63538500AbDerZweitenZeile) { selbsttest("63538500", Typ::K6314_V24, true); }
TEST(K6314, SelbsttestAnDerIfssKassetteWieAmV24) { selbsttest("43538009", Typ::K6314_Ifss); }

namespace {
/// Text ueber den Wandler (V.24: 1, IFSS: 0) in die SIO, danach das Blatt lesen.
std::vector<std::pair<int, int>> druckeText(Lauf& l, const std::string& t, int idx = 1)
{
    l.bereit(idx);
    l.sende(idx, t + "\r\n");
    l.fahre(120'000'000);
    return baender(l.m->druck().blatt(0));
}
}  // namespace

TEST(K6314, EineTextzeileMit136ZeichenDrucktOhneUmbruch)
{
    const std::string t = zeichen(136);
    Lauf l(konfig("43538009"), Typ::K6314_V24);
    const auto b = druckeText(l, t);
    ASSERT_EQ(b.size(), 1u) << "136 Zeichen = eine Zeile, kein Umbruch";
    const Blattmodell& bl = l.m->druck().blatt(0);
    EXPECT_EQ(breiteInZeichen(bl, b[0].first, b[0].second), 136);
    EXPECT_EQ(vergleiche(bl, abzug("43538009"), t, b[0].first, b[0].second), "");
    EXPECT_FALSE(static_cast<SchrittWagen&>(l.m->druck().wagen()).blockiert());
}

TEST(K6314, DieZeile137BrichtUmWieDieFirmwareEsTut)
{
    // Messung (ROM 4.35-3-80/09, Auto-Umbruch der Firmware, [F]): das 137. Zeichen beginnt eine neue Zeile
    const std::string t = zeichen(137);
    Lauf l(konfig("43538009"), Typ::K6314_V24);
    const auto b = druckeText(l, t);
    ASSERT_EQ(b.size(), 2u) << "136 Zeichen + 1 Zeichen";
    const Blattmodell& bl = l.m->druck().blatt(0);
    EXPECT_EQ(vergleiche(bl, abzug("43538009"), t.substr(0, 136), b[0].first, b[0].second), "");
    EXPECT_EQ(vergleiche(bl, abzug("43538009"), t.substr(136), b[1].first, b[1].second), "");
}

TEST(K6314, DasK6313DruecktDagegenNurDieHalbeBreite)
{
    // Gegenprobe: dieselbe Zeile am K6313 (33538013) bricht nach 80 Zeichen um
    PrinterMachine::Config c;
    c.k6313.rom_extern = rom(K6313_ABZUG_DIR, "33538013");
    Lauf l(c, Typ::K6313_V24);
    const auto b = druckeText(l, zeichen(136));
    ASSERT_EQ(b.size(), 2u);
    EXPECT_EQ(breiteInZeichen(l.m->druck().blatt(0), b[0].first, b[0].second), 80);
}

TEST(K6314, TextUeberV24UndIfssGegenDenZeichengenerator)
{
    for (const char* n : {"43538009", "43538508", "43530806", "4b834000", "4b834001", "40835008"}) {
        for (Typ ty : {Typ::K6314_V24, Typ::K6314_Ifss}) {
            SCOPED_TRACE(std::string(n) + (ty == Typ::K6314_V24 ? " V.24" : " IFSS"));
            Lauf l(konfig(n), ty);
            const std::string tx = "HELLO 123 ROBOTRON K6314";
            const auto b = druckeText(l, tx, ty == Typ::K6314_V24 ? 1 : 0);
            ASSERT_GE(b.size(), 1u) << "nichts gedruckt";
            EXPECT_EQ(vergleiche(l.m->druck().blatt(0), abzug(n), tx, b[0].first, b[0].second), "");
        }
    }
}

TEST(K6314, DerAbzug43530809MitDefektemRomKommtNieOnline)
{
    // Befund (WP11): Liste "4. ROM defekt (Glasbruch)"; der Abzug kommt nie ONLINE (ERR), darum nicht im Katalog.
    // (4b834003, ISO V.24/IFSS/IFSP: nach dem Anbinden des V.24 ERR, am IFSS ONLINE ohne Textausgabe - ebenfalls nicht aufgenommen.)
    Lauf l(konfig("43530809"), Typ::K6314_V24);
    l.fahre(30'000'000);
    EXPECT_FALSE(l.st().lampe(1)) << "ON LINE";
    EXPECT_TRUE(l.st().lampe(3)) << "ERR";
}

namespace {
/// Hexdump (FORM FEED + LINE FEED vor beim Netz-Ein gehalten, Manual 1.4.5): 100 Bytes 'A' ueber V.24; liefert x-Ausdehnung je Zeile.
std::vector<std::pair<int, int>> hexdump(Lauf& l)
{
    l.st().setTaste(2, true);
    l.st().setTaste(4, true);
    l.fahre(30'000'000);
    l.st().setTaste(2, false);
    l.st().setTaste(4, false);
    l.m->serialHub()->wandler(1).anbinden();
    l.fahre(1'000'000);
    l.sende(1, std::string(100, 'A'));
    l.fahre(150'000'000);
    const Blattmodell& bl = l.m->druck().blatt(0);
    std::vector<std::pair<int, int>> r;
    for (auto& q : baender(bl)) {
        int mn = 1 << 30, mx = 0;
        for (int y = q.first; y < q.second; ++y)
            for (int x = 0; x < bl.breite(); ++x)
                if (bl.punkt(x, y)) { mn = std::min(mn, x); mx = std::max(mx, x); }
        r.push_back({mn, mx});
    }
    return r;
}
}  // namespace

TEST(K6314, HexdumpBleibtBeimK6314BeiDerAchtZollZeileDesK6313)
{
    // Messung [F]: im Hexdump (Tasten FF + LF vor beim Netz-Ein) druckt das K6314 wie das K6313 32 Bytes je Zeile in Elite-Teilung (96 Zeichen =
    // 8 Zoll): die Firmware setzt dort (IX+41).4 (ROM 4.35 bei 00F2H/00F9H) und waehlt statt 1632 Spalten die K6313-Zeilenlaenge 960 (04CEH-04D4H).
    // 100 Bytes = 3 Zeilen (32 + 32 + 32, Rest im Puffer) - dieselbe Ausdehnung wie am K6313 33538013, nicht die halbe Seite des Breitgeraets.
    PrinterMachine::Config c14, c13;
    c14.k6313.rom_extern = abzug("43538009");
    c13.k6313.rom_extern = rom(K6313_ABZUG_DIR, "33538013");
    Lauf l14(c14, Typ::K6314_V24), l13(c13, Typ::K6313_V24);
    const auto h14 = hexdump(l14), h13 = hexdump(l13);
    ASSERT_EQ(h14.size(), 3u);
    ASSERT_EQ(h13.size(), 3u);
    for (size_t i = 0; i < 3; ++i) {
        EXPECT_NEAR(h14[i].first, h13[i].first, 4) << "Zeile " << i;
        EXPECT_NEAR(h14[i].second, h13[i].second, 4) << "Zeile " << i;
        EXPECT_LT(h14[i].second, 4100) << "nicht breiter als 8 Zoll ab dem Rand";
    }
}
