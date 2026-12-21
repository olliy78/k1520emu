/**
 * @file test_k6313_esc.cpp
 * @brief K6313 (Entwurf 49 WP8h-a, Merkposten drucker.md Nr. 37): Schriftarten und Steuerfolgen gegen das Orakel `tests/support/k6313_orakel_esc.h`
 *        (Zeichengenerator im ROM + Datenweg der Firmware) und gegen die Massangaben des Handbuchs (Zeilenabstand, Formularlaenge).
 *        EPSON-Befehlssatz am 33538013 (Fassung kurz), ISO-Befehlssatz am 30835007 (Fassung lang).
 */
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "tests/support/k6313_lauf.h"
#include "tests/support/k6313_orakel.h"
#include "tests/support/k6313_orakel_esc.h"

using namespace k6313test;
using Typ = PrinterMachine::Config::Typ;

#ifndef K6313_ABZUG_DIR
#error "K6313_ABZUG_DIR fehlt (tests/integration/CMakeLists.txt)"
#endif

namespace {
std::vector<std::string> alleZeichen()
{
    std::string alle;
    for (int c = 0x21; c <= 0x7E; ++c) alle += static_cast<char>(c);
    std::vector<std::string> z;
    for (size_t k = 0; k < alle.size(); k += 32) z.push_back(alle.substr(k, 32));
    return z;
}

PrinterMachine::Config konfig(const std::string& name)
{
    PrinterMachine::Config c;
    c.k6313.rom_extern = rom(K6313_ABZUG_DIR, name);
    return c;
}

/// Alle 94 Zeichen in drei Zeilen (vorwaerts, rueckwaerts, vorwaerts), jede Zeile beginnt mit @p vorsatz; Punkt fuer Punkt gegen das Orakel.
/// Rueckgabe: Ursprung in x der drei Zeilen.
std::array<int, 3> pruefeSchrift(const std::string& abzug, const std::string& vorsatz, const Schrift& s)
{
    const auto r = rom(K6313_ABZUG_DIR, abzug);
    Lauf l(konfig(abzug));
    l.bereit();
    const auto zeilen = alleZeichen();
    std::string t;
    for (auto& z : zeilen) t += vorsatz + z + "\r\n";
    l.sende(1, t);
    l.fahre(100'000'000);
    const Blattmodell& bl = l.m->druck().blatt(0);
    const auto b = baender(bl);
    std::array<int, 3> ox{};
    EXPECT_EQ(b.size(), 3u) << abzug << " " << vorsatz;
    for (size_t k = 0; k < zeilen.size() && k < b.size(); ++k)
        EXPECT_EQ(vergleicheHuelle(bl, erwartet3(r, zeilen[k], s), b[k].first, b[k].second, &ox[k]), "") << abzug << " Zeile " << k;
    return ox;
}
}  // namespace

// ─── EPSON-Befehlssatz (33538013, DIL 13-2 ON) ───────────────────────────────

TEST(K6313Esc, PicaAlle94ZeichenInDreiZeilen)
{
    const auto ox = pruefeSchrift("33538013", "", Schrift{});
    EXPECT_NEAR(ox[0], ox[2], 1) << "Vorwaertszeilen haben denselben Ursprung";
    EXPECT_NEAR(ox[0], ox[1], 3) << "Rueckwaertszeile: Abgleich des Kopfmodells [?]";
}

TEST(K6313Esc, FettEscE)
{
    // ESC E: Spalte i := g[i] AND g[i-1] (sub_1A52) - jeder Punkt wird um eine Spalte nach rechts verbreitert, auch Nadel 9
    const auto ox = pruefeSchrift("33538013", "\x1b" "E", Schrift{Modus::Fett, false});
    EXPECT_NEAR(ox[0], ox[2], 1);
    EXPECT_NEAR(ox[0], ox[1], 6) << "Rueckwaertszeile: Versatz gegen die Vorwaertszeile ~ +5 Pixel [?]";
}

TEST(K6313Esc, BreitEscW1)
{
    // ESC W 1: verbreiterte Spalten im Abstand von zwei Spalten, Zeichenabstand 24 Spalten
    const auto ox = pruefeSchrift("33538013", "\x1b" "W1", Schrift{Modus::Breit, false});
    EXPECT_NEAR(ox[0], ox[2], 1);
    EXPECT_NEAR(ox[0], ox[1], 3);
}

TEST(K6313Esc, BreitEscSoGiltNurFuerEineZeile)
{
    // SO (0EH) schaltet Breit ein, LF hebt es auf [Handbuch]: die Zeile mit SO ist breit, die naechste Pica
    const auto r = rom(K6313_ABZUG_DIR, "33538013");
    Lauf l(konfig("33538013"));
    l.bereit();
    l.sende(1, std::string("\x0e") + "BREIT\r\nNORMAL\r\n");
    l.fahre(80'000'000);
    const Blattmodell& bl = l.m->druck().blatt(0);
    const auto b = baender(bl);
    ASSERT_EQ(b.size(), 2u);
    EXPECT_EQ(vergleicheHuelle(bl, erwartet3(r, "BREIT", Schrift{Modus::Breit, false}), b[0].first, b[0].second), "");
    EXPECT_EQ(vergleicheHuelle(bl, erwartet3(r, "NORMAL", Schrift{}), b[1].first, b[1].second), "");
}

TEST(K6313Esc, UnterstreichenEscMinus1ErsetztDieEigeneNadel9)
{
    // ESC - 1: Nadel 9 auf den geraden Spalten der Zelle; die eigene Nadel 9 des Zeichens (g j p q y , ; _) entfaellt: _ (nur ungerade Spalten) und q (Spalte 7) verlieren ihre Punkte
    const auto ox = pruefeSchrift("33538013", "\x1b-1", Schrift{Modus::Normal, true});
    EXPECT_NEAR(ox[0], ox[2], 1);
    EXPECT_NEAR(ox[0], ox[1], 3);
}

TEST(K6313Esc, EliteEscMUndPicaEscP)
{
    // ESC M: 1/12 Zoll = 40 Pixel je Zeichen, die 9 Spalten im Abstand 8/3 Pixel (Punkte ueberlappen)
    const auto ox = pruefeSchrift("33538013", "\x1b" "M", Schrift{Modus::Elite, false});
    EXPECT_NEAR(ox[0], ox[2], 1);
    EXPECT_NEAR(ox[0], ox[1], 4) << "Rueckwaertszeile ~ +3 Pixel [?]";
    pruefeSchrift("33538013", "\x1b" "M\x1b" "P", Schrift{});   // ESC P hebt ESC M auf
}

TEST(K6313Esc, KomprimiertEscSiUndDc2)
{
    // ESC SI: 1/17 Zoll = 28 Pixel je Zeichen, Spaltenabstand 2 Pixel
    const auto ox = pruefeSchrift("33538013", "\x0f", Schrift{Modus::Komprimiert, false});
    EXPECT_NEAR(ox[0], ox[2], 1);
    EXPECT_NEAR(ox[0], ox[1], 6) << "Rueckwaertszeile ~ +5 Pixel [?]";
    pruefeSchrift("33538013", "\x0f\x12", Schrift{});   // DC2 hebt SI auf
}

// ─── ISO-Befehlssatz (30835007, ISO 6429-artig; Handbuch "ISO-Befehlssatz") ──

TEST(K6313Esc, IsoBreitBdeEsc1mGiltFuerEineZeile)
{
    const auto ox = pruefeSchrift("30835007", "\x1b[1m", Schrift{Modus::Breit, false});
    EXPECT_NEAR(ox[0], ox[2], 1);
    // LF hebt BDE auf: die zweite Zeile ohne Vorsatz ist Pica
    const auto r = rom(K6313_ABZUG_DIR, "30835007");
    Lauf l(konfig("30835007"));
    l.bereit();
    l.sende(1, std::string("\x1b[1m") + "BREIT\r\nNORMAL\r\n");
    l.fahre(80'000'000);
    const Blattmodell& bl = l.m->druck().blatt(0);
    const auto b = baender(bl);
    ASSERT_EQ(b.size(), 2u);
    EXPECT_EQ(vergleicheHuelle(bl, erwartet3(r, "NORMAL", Schrift{}), b[1].first, b[1].second), "");
}

TEST(K6313Esc, IsoUnterstreichenUdlEsc4m)
{
    pruefeSchrift("30835007", "\x1b[4m", Schrift{Modus::Normal, true});
}

TEST(K6313Esc, IsoZeichenbreite1_12Und1_17Zoll)
{
    pruefeSchrift("30835007", "\x1b[1 K", Schrift{Modus::Elite, false});         // CPI96
    pruefeSchrift("30835007", "\x1b[2 K", Schrift{Modus::Elite, false});         // zweite Schreibweise
    pruefeSchrift("30835007", "\x1b[4 K", Schrift{Modus::Komprimiert, false});   // CPI137
    pruefeSchrift("30835007", "\x1b[3 K", Schrift{Modus::Komprimiert, false});
    pruefeSchrift("30835007", "\x1b[1 K\x1b[0 K", Schrift{});                    // CPI80 hebt auf
}

// ─── Zeilenabstand, Vorschub, Formularlaenge ─────────────────────────────────

namespace {
/// Lage der Punktzeilen '.' (eine Nadelzeile hoch, die Zeilen verschmelzen nicht): Abstaende zwischen den Baendern.
std::vector<int> abstaende(const std::string& abzug, const std::string& text, PrinterMachine::Config c = {}, uint64_t takte = 150'000'000)
{
    c.k6313.rom_extern = rom(K6313_ABZUG_DIR, abzug);
    Lauf l(c);
    l.bereit();
    l.sende(1, text);
    l.fahre(takte);
    std::vector<int> d;
    const auto b = baender(l.m->druck().blatt(0));
    for (size_t k = 1; k < b.size(); ++k) d.push_back(b[k].first - b[k - 1].first);
    return d;
}
}  // namespace

TEST(K6313Esc, ZeilenabstandEpsonEsc0Esc1Esc2Esc3UndEscJ)
{
    // Vorgabe 1/6 Zoll = 36 Schritte (216 je Zoll); der erste Abstand gehoert noch dem Vorgabewert (LF nach der ersten Zeile)
    EXPECT_EQ(abstaende("33538013", ".\r\n.\r\n"), (std::vector<int>{36}));
    EXPECT_EQ(abstaende("33538013", "\x1b" "0.\r\n.\r\n.\r\n"), (std::vector<int>{27, 27})) << "ESC 0: 1/8 Zoll";
    EXPECT_EQ(abstaende("33538013", "\x1b" "1.\r\n.\r\n.\r\n"), (std::vector<int>{21, 21})) << "ESC 1: 7/72 Zoll";
    EXPECT_EQ(abstaende("33538013", "\x1b" "0\x1b" "2.\r\n.\r\n.\r\n"), (std::vector<int>{36, 36})) << "ESC 2: 1/6 Zoll";
    EXPECT_EQ(abstaende("33538013", std::string("\x1b" "3\x28.\r\n.\r\n.\r\n")), (std::vector<int>{40, 40})) << "ESC 3 n: n/216 Zoll (n = 40)";
    EXPECT_EQ(abstaende("33538013", std::string("\x1b" "A\x06\x1b" "2.\r\n.\r\n.\r\n")), (std::vector<int>{18, 18})) << "ESC A n, ESC 2: n/72 Zoll (n = 6)";
    EXPECT_EQ(abstaende("33538013", std::string(".\r\n\x1b" "J\x14.\r\n.\r\n")), (std::vector<int>{56, 36})) << "ESC J n: einmalig n/216 Zoll mehr (n = 20)";
}

TEST(K6313Esc, ZeilenabstandUeberDil11_2EinAchtelZoll)
{
    PrinterMachine::Config c;
    c.k6313.dil |= 1u << K6313Ccb::dilIndex(11, 2);   // 11-2 ON: 1/8 Zoll (hardware.md §5.1; Auswertung 0459H)
    EXPECT_EQ(abstaende("33538013", ".\r\n.\r\n.\r\n", c), (std::vector<int>{27, 27}));
}

TEST(K6313Esc, FormularvorschubFfBisZumNaechstenFormularanfang)
{
    // FF: Papiervorschub zum Anfang des naechsten Formulars; Formatlaenge durch DIL 12-1/12-2: 12 Zoll (OFF OFF), 11 (ON OFF), 6 (OFF ON), 5,5 (ON ON)
    struct F { bool a, b; int zoll216; };
    for (const F& f : {F{false, false, 12 * 216}, F{true, false, 11 * 216}, F{false, true, 6 * 216}, F{true, true, 1188}}) {
        PrinterMachine::Config c;
        c.k6313.dil &= ~((1u << K6313Ccb::dilIndex(12, 1)) | (1u << K6313Ccb::dilIndex(12, 2)));
        if (f.a) c.k6313.dil |= 1u << K6313Ccb::dilIndex(12, 1);
        if (f.b) c.k6313.dil |= 1u << K6313Ccb::dilIndex(12, 2);
        const auto d = abstaende("33538013", ".\r\n\x0c.\r\n.\r\n", c, 300'000'000);
        ASSERT_EQ(d.size(), 2u) << f.zoll216;
        EXPECT_EQ(d[0], f.zoll216) << "Formatlaenge 12-1=" << f.a << " 12-2=" << f.b;
        EXPECT_EQ(d[1], 36);
    }
}

TEST(K6313Esc, IsoZeilenabstandUndVertikalpositionierung)
{
    EXPECT_EQ(abstaende("30835007", ".\r\n.\r\n.\r\n"), (std::vector<int>{36, 36})) << "LF: 1/6 Zoll";
    // VPRV ESC [ n e: Papiervorschub um n/12 Zoll (18 Schritte je 1/12 Zoll), zusaetzlich zum LF der Zeile davor
    EXPECT_EQ(abstaende("30835007", ".\r\n\x1b[12e.\r\n.\r\n"), (std::vector<int>{36 + 216, 36}));
    EXPECT_EQ(abstaende("30835007", ".\r\n\x1b[3e.\r\n.\r\n"), (std::vector<int>{36 + 54, 36}));
    // VPA ESC [ n d: absolut, n/12 Zoll vom Formularanfang; der Anfang liegt eine Zeile (36 Schritte) vor der ersten Druckzeile
    EXPECT_EQ(abstaende("30835007", ".\r\n\x1b[30d.\r\n.\r\n"), (std::vector<int>{30 * 18 - 36, 36}));
    EXPECT_EQ(abstaende("30835007", ".\r\n\x0c.\r\n.\r\n", {}, 300'000'000), (std::vector<int>{12 * 216, 36})) << "FF: 12 Zoll";
}

TEST(K6313Esc, GegenprobeDasOrakelUnterscheidetDieSchriftarten)
{
    // Das Huellenorakel (+-1 Pixel) darf eine falsche Schriftart nicht durchlassen
    const auto r = rom(K6313_ABZUG_DIR, "33538013");
    const std::string text = "HAGEDORN";
    struct M { const char* vorsatz; Schrift ist; };
    const M faelle[] = {{"", Schrift{}}, {"\x1b" "E", Schrift{Modus::Fett, false}}, {"\x1b" "W1", Schrift{Modus::Breit, false}}, {"\x1b" "M", Schrift{Modus::Elite, false}},
                        {"\x0f", Schrift{Modus::Komprimiert, false}}, {"\x1b-1", Schrift{Modus::Normal, true}}};
    for (const M& m : faelle) {
        Lauf l(konfig("33538013"));
        l.bereit();
        l.sende(1, std::string(m.vorsatz) + text + "\r\n");
        l.fahre(60'000'000);
        const Blattmodell& bl = l.m->druck().blatt(0);
        const auto b = baender(bl);
        ASSERT_EQ(b.size(), 1u);
        EXPECT_EQ(vergleicheHuelle(bl, erwartet3(r, text, m.ist), b[0].first, b[0].second), "") << m.vorsatz;
        for (const M& n : faelle) {
            if (n.vorsatz == m.vorsatz) continue;
            EXPECT_NE(vergleicheHuelle(bl, erwartet3(r, text, n.ist), b[0].first, b[0].second), "") << "Gegenprobe: " << m.vorsatz << " gegen " << n.vorsatz;
        }
    }
}

// ─── Hexdump (FORM FEED + LINE FEED vor beim Netz-Ein, Handbuch 1.4.5) ───────

namespace {
std::string hexText(const std::string& daten)
{
    std::string h;
    for (char c : daten) { char b[8]; std::snprintf(b, sizeof b, "%02X ", static_cast<uint8_t>(c)); h += b; }
    return h;
}

/// Hexdump-Lauf: Tasten LF vor (2) + FF (4) beim Netz-Ein, @p daten senden, dann ON/OFF LINE (der Rest des Druckpuffers wird gedruckt).
std::unique_ptr<Lauf> hexdumpLauf(const std::string& abzug, const std::string& daten)
{
    auto l = std::make_unique<Lauf>(konfig(abzug));
    l->st().setTaste(2, true);
    l->st().setTaste(4, true);
    l->fahre(30'000'000);
    l->st().setTaste(2, false);
    l->st().setTaste(4, false);
    l->m->serialHub()->wandler(1).anbinden();
    l->fahre(1'000'000);
    l->sende(1, daten);
    l->fahre(20'000'000);
    l->st().setTaste(1, true);
    l->fahre(3'000'000);
    l->st().setTaste(1, false);
    l->fahre(60'000'000);
    return l;
}
}  // namespace

TEST(K6313Esc, IsoHexdumpBeispielDesHandbuchsESC4mHexDump)
{
    // ISO-Ergaenzung S. 1: "ESC [ 4 m HEX - DUMP CR LF" ergibt im Hexdump "1B 5B 34 6D 48 45 58 20 2D 20 44 55 4D 50 0D 0A"; gedruckt wird in 12 Zeichen je Zoll (Elite-Teilung)
    const auto r = rom(K6313_ABZUG_DIR, "30835007");
    const std::string daten = "\x1b[4mHEX - DUMP\r\n";
    auto l = hexdumpLauf("30835007", daten);
    const Blattmodell& bl = l->m->druck().blatt(0);
    const auto b = baender(bl);
    ASSERT_EQ(b.size(), 1u);
    EXPECT_EQ(hexText(daten), "1B 5B 34 6D 48 45 58 20 2D 20 44 55 4D 50 0D 0A ");
    EXPECT_EQ(vergleicheHuelle(bl, erwartet3(r, hexText(daten), Schrift{Modus::Elite, false}), b[0].first, b[0].second), "");
    EXPECT_NE(vergleicheHuelle(bl, erwartet3(r, hexText(daten), Schrift{}), b[0].first, b[0].second), "") << "Gegenprobe: nicht Pica";
}

TEST(K6313Esc, EpsonHexdumpDrucktZweiunddreissigByteJeZeile)
{
    // Handbuch: "Der Druck erfolgt nur, wenn der Druckpuffer voll ist" - 128 Byte = vier Zeilen zu 32 Byte (Elite-Teilung)
    const auto r = rom(K6313_ABZUG_DIR, "33538013");
    std::string daten;
    for (int i = 0; i < 47; ++i) daten += i % 10 == 0 ? "HEX-DUMP " : "0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ ";
    daten += "\r\n";
    auto l = hexdumpLauf("33538013", daten);
    const Blattmodell& bl = l->m->druck().blatt(0);
    const auto b = baender(bl);
    ASSERT_GE(b.size(), 4u);
    for (size_t k = 0; k < 4; ++k)
        EXPECT_EQ(vergleicheHuelle(bl, erwartet3(r, hexText(daten.substr(32 * k, 32)), Schrift{Modus::Elite, false}), b[k].first, b[k].second), "") << "Zeile " << k;
}


// ─── Summer und /PC-Freigabe (WP8h-d/e) ──────────────────────────────────────

TEST(K6313Esc, SummerBelUndPapierendeAusDerFirmwareabfolge)
{
    // ROM 0554H: BEL = 360 Flanken, Papierende (0559H) = 3600 Flanken; die Summer-ISR 058EH toggelt D104 B6 je CTC-D102-Kanal-3-Ablauf (97H/80H: 16 * 128 = 2048 Takte).
    // 3600 * 2048 Takte / 2,4576 MHz = 3,0 s - das "3 s lang" des Handbuchs (Papierende), 360 * 2048 = 0,3 s fuer BEL.
    Lauf l(konfig("33538013"));
    l.bereit();
    EXPECT_EQ(l.st().summerFlanken(), 0u);
    l.sende(1, "\x07");
    const uint64_t t0 = l.m->totalCycles();
    l.fahre(1'500'000);   // 0,61 s: BEL (0,3 s) ist vorbei
    const uint64_t bel = l.st().summerFlanken();
    EXPECT_NEAR(static_cast<double>(bel), 360.0, 4.0) << "Takte seit BEL: " << (l.m->totalCycles() - t0);
    l.st().setPapierDa(false);
    l.fahre(10'000'000);   // 4 s
    const uint64_t pe = l.st().summerFlanken() - bel;
    EXPECT_NEAR(static_cast<double>(pe), 3600.0, 40.0);
    // BEL laesst sich ueber DIL 6-2 sperren ("Summer wirksam" OFF / "nicht wirksam" ON)
    PrinterMachine::Config c = konfig("33538013");
    c.k6313.dil |= 1u << K6313Ccb::dilIndex(6, 2);
    Lauf s(c);
    s.bereit();
    s.sende(1, "\x07");
    s.fahre(3'000'000);
    EXPECT_EQ(s.st().summerFlanken(), 0u) << "DIL 6-2 ON: Summer nicht wirksam";
}

TEST(K6313Esc, DieNadelfreigabePcHatAmAltenUndAmNeuenRomEntgegengesetztePolaritaet)
{
    // D104 B2 (/PC) gibt am Plan die Nadelendstufen frei [S:4, ?]; die Firmware 33538013 schlaegt nur mit B2 = 1, 53538500 (neue Platine) nur mit B2 = 0.
    // Der Emulator modelliert /PC nicht (Polaritaet je Platine unbekannt [?]); 53538500 schlaegt deshalb beim Netz-Ein zweimal an (Fremdpunkte, Merkposten Nr. 37 (d)).
    struct F { const char* abzug; int freigabe; };
    for (const F& f : {F{"33538013", 1}, F{"53538500", 0}}) {
        Lauf l(konfig(f.abzug));
        uint64_t z = 0, letzte = 0;
        int mit = 0, ohne = 0;
        bool gesendet = false;
        while (z < 40'000'000) {
            l.m->run(20);
            z += 20;
            const uint64_t a = l.m->druck().kopf().anschlaege();
            if (a != letzte) {
                letzte = a;
                if (z > 1'000'000) (((l.st().portAusgabe(104, 1) >> 2) & 1) == f.freigabe ? mit : ohne)++;
            }
            if (z > 30'000'000 && !gesendet) { l.m->serialHub()->wandler(1).anbinden(); l.sende(1, "!!\r\n!!\r\n"); gesendet = true; }
        }
        EXPECT_GT(mit, 0) << f.abzug;
        EXPECT_EQ(ohne, 0) << f.abzug << ": kein Nadelanschlag mit der anderen Stellung von /PC";
    }
}

TEST(K6313Esc, NeuePlatine53538500DruckStimmtAbDerZweitenZeileMitDemOrakelUeberein)
{
    // Die erste Zeile nach dem Netz-Ein traegt Fremdpunkte (Nadelanschlaege beim Anlauf bei x ~ 1190, /PC nicht modelliert); die 94 Zeichenzeilen
    // zu je zwei Zeichen (21H-5CH, 60 Zeilen) stimmen Punkt fuer Punkt (Huellenorakel, senkrecht exakt)
    const auto r = rom(K6313_ABZUG_DIR, "53538500");
    Lauf l(konfig("53538500"));
    l.bereit();
    std::string t;
    for (int c = 0x21; c <= 0x5C; ++c) { t += static_cast<char>(c); t += static_cast<char>(c); t += "\r\n"; }   // 60 Zeilen: vor dem Formularvorschub bei 12 Zoll
    l.sende(1, t);
    l.fahre(300'000'000);
    const Blattmodell& bl = l.m->druck().blatt(0);
    const auto b = baender(bl);
    EXPECT_GE(b.size(), 58u);
    // Zeile k (0-basiert) liegt auf Papierlage 1 + 36 k (rand_oben_y 36): die Zeichen duerfen mehrere Baender bilden, deshalb feste Zeilenlage statt Baender
    for (int k = 0; k < 60; ++k) {
        const int c = 0x21 + k;
        const std::string m = vergleicheHuelleOy(bl, erwartet3(r, std::string(2, static_cast<char>(c)), Schrift{}), 37 + 36 * k);
        if (k == 0) EXPECT_NE(m, "") << "Zeile 0 traegt die Fremdpunkte des Anlaufs (Grenze, siehe Merkposten Nr. 37)";
        else EXPECT_EQ(m, "") << "Zeichen " << c;
    }
}

TEST(K6313Esc, SummerIstInDerTonstreckeZuHoeren)
{
    // Entwurf 49 §17: der Pegel von D104 B6 wird mit 48 kHz in Maschinenzeit abgetastet.  BEL = 360 Flanken je 2048 Takte
    // = 600 Hz fuer 0,3 s; ausserhalb davon Stille (Hochpass: ein ruhender Pegel ergibt 0).
    Lauf l(konfig("33538013"));
    l.bereit();
    const std::string wav = (std::filesystem::temp_directory_path() / "k6313_summer_test.wav").string();
    ASSERT_TRUE(l.m->audioWavStart(wav));
    l.fahre(500'000);                      // vorher: Stille
    l.sende(1, "\x07");
    l.fahre(1'500'000);
    l.m->audioWavStop();
    std::ifstream f(wav, std::ios::binary);
    std::vector<char> roh((std::istreambuf_iterator<char>(f)), {});
    f.close();                                     // Windows: eine offene Datei laesst sich nicht loeschen
    std::error_code fehler;
    if (!std::getenv("K1520_SUMMER_WAV_BEHALTEN")) std::filesystem::remove(wav, fehler);
    ASSERT_GT(roh.size(), 44u);
    // 16-Bit-Stereo nach dem 44-Byte-Kopf.  Je 10-ms-Fenster der Effektivwert des linken Kanals: der Ton dauert 0,3 s und ist
    // LEISE (Piezo-Klang, Anwenderwunsch 2026-12-21: Spitze unter 0,2 Vollaussteuerung; vorher Rechteck 0,25).
    const size_t n = (roh.size() - 44) / 4;
    int laut = 0;
    double spitze = 0.0;
    for (size_t i = 0; i + 480 <= n; i += 480) {
        double q = 0.0;
        for (size_t k = i; k < i + 480; ++k) {
            int16_t s;
            std::memcpy(&s, roh.data() + 44 + 4 * k, 2);
            q += static_cast<double>(s) * s;
            spitze = std::max(spitze, std::abs(s) / 32768.0);
        }
        if (std::sqrt(q / 480) / 32768.0 > 0.01) ++laut;
    }
    EXPECT_NEAR(laut * 0.01, 0.3, 0.04) << "Dauer des Tons in Sekunden";
    EXPECT_GT(spitze, 0.05) << "zu hoeren";
    EXPECT_LT(spitze, 0.2) << "leise wie ein kleiner Piezo";
}

TEST(K6313Tasten, OnOffLineBringtDenDruckerNachDemPapierendeWiederOnline)
{
    // Anwenderbefund 2026-12-21: nach Papier heraus/hinein blieb der K6313 offline.  ON/OFF LINE liegt in der Matrix in Spalte 3
    // Zeile 3 (parallel zu DIL 5-1), nicht in Spalte 1 - dort fragt die Firmware sie nie ab (k6313_ccb.cpp, MATRIX).
    Lauf l(konfig("33538013"));
    l.bereit();
    ASSERT_TRUE(l.st().lampe(1)) << "ON LINE nach dem Netz-Ein";
    auto taste = [&] { l.st().setTaste(1, true); l.fahre(400'000); l.st().setTaste(1, false); l.fahre(2'500'000); };
    l.st().setPapierDa(false);
    l.fahre(10'000'000);
    EXPECT_FALSE(l.st().lampe(1)) << "Papierende: offline";
    l.st().setPapierDa(true);
    l.fahre(2'500'000);
    EXPECT_FALSE(l.st().lampe(1)) << "Papier wieder da: bleibt offline bis zur Taste";
    taste();
    EXPECT_TRUE(l.st().lampe(1)) << "ON/OFF LINE: wieder online";
    taste();
    EXPECT_FALSE(l.st().lampe(1)) << "ON/OFF LINE: offline";
    taste();
    EXPECT_TRUE(l.st().lampe(1)) << "ON/OFF LINE: online";
}
