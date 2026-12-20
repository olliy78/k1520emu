/**
 * @file test_k6311.cpp
 * @brief K6311 (Entwurf 49 WP8e/WP8f): ROM 12128062 auf der Karte `K6313Ccb` (Variante `k6311`).  **Es gibt keinen Schaltplan des K6311**: die
 *        Hardware ist nur aus dem ROM erschlossen [?] (doc/printer/k6313/firmware_diff.md §6, Merkposten drucker.md Nr. 34/35).  Diese Tests
 *        pruefen den Anlauf, die serielle Einrichtung und (WP8f) das **Druckbild Punkt fuer Punkt gegen den Zeichengenerator im ROM**
 *        (`tests/support/k6311_orakel.h`): Text ueber V.24 in beiden Druckrichtungen, alle 94 Zeichen, Selbsttest, Zeichensatzbyte 27F7H,
 *        Zeilenvorschub/Formularvorschub, Tasten und Papierende.  Die Zuordnung der E/A-Bits ist erschlossen [?], das Druckbild nicht.
 */
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/machines/printer/printer_machine.h"
#include "tests/support/k6311_orakel.h"

using Typ = PrinterMachine::Config::Typ;

#ifndef K6311_ABZUG_DIR
#error "K6311_ABZUG_DIR fehlt (tests/integration/CMakeLists.txt)"
#endif

namespace {
struct Lauf {
    std::unique_ptr<PrinterMachine> m;
    explicit Lauf(PrinterMachine::Config c = {}, Typ t = Typ::K6311_V24)
    {
        c.typ = t;
        m = std::make_unique<PrinterMachine>(c);
    }
    K6313Ccb& st() { return m->k6313(); }
    void fahre(uint64_t takte)
    {
        const uint64_t z = m->totalCycles() + takte;
        while (m->totalCycles() < z) m->run(2000);
    }
    void sende(const std::string& t)
    {
        m->serialHub()->wandler(1).anbinden();
        fahre(1'000'000);
        for (char ch : t) {
            const uint8_t b = static_cast<uint8_t>(ch);
            int g = 0;
            while (m->serialHub()->wandler(1).fernFrei() == 0 && g++ < 1000) fahre(3000);
            m->serialHub()->wandler(1).fernGib(&b, 1);
            fahre(3000);
        }
    }
    uint16_t wort(uint16_t a) { return static_cast<uint16_t>(m->memReadDebug(a) | (m->memReadDebug(a + 1) << 8)); }
};

std::vector<uint8_t> abzug(const char* name)
{
    std::ifstream f(std::string(K6311_ABZUG_DIR) + "/" + name, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

k1520::serial::SerialFormat format(Lauf& l) { return l.m->serielleAnschluesse()[1]->format(); }
}  // namespace

TEST(K6311Modul, EingebettetesRomIstDerAbzug12128062)
{
    const auto r = abzug("12128062.bin");
    ASSERT_EQ(r.size(), 10240u);
    Lauf l;
    for (uint16_t a = 0; a < 0x2800; ++a) ASSERT_EQ(l.m->memReadDebug(a), r[a]) << a;
    EXPECT_STREQ(l.st().deviceName(), "K6311 CCB [?]");
}

TEST(K6311Modul, LaeuftAnBisZurLeerlaufschleifeUndRichtetDieSioEin)
{
    // Das ROM durchlaeuft Einrichtung, Wagen-/Formularmotor-Ablauf und SIO-Einrichtung (7EH/7FH) und endet in der Schleife 01AAH-01D9H
    // (Eingangspuffer 03C4H leer, SIO-Status 04CDH) [E: Trace].  Nach ~1 Mio. Takten, ein Vielfaches davon als Reserve.
    Lauf l;
    l.fahre(3'000'000);
    int in_schleife = 0;
    for (int i = 0; i < 200; ++i) {
        l.fahre(997);
        const uint16_t pc = l.m->cpuPC();
        if (pc >= 0x01AA && pc <= 0x04F0) ++in_schleife;
    }
    EXPECT_EQ(in_schleife, 200) << "die Firmware verlaesst die Leerlaufschleife nicht";
    EXPECT_TRUE(l.m->cpu().IFF1);
    EXPECT_TRUE(l.st().sioAusgabe(0).empty());
}

TEST(K6311Modul, BchBdhWerdenVomRomAlsBaudUndFormatSchalterAusgewertet)
{
    // Auswertung im ROM (00AFH-00CCH Baud, 00FAH-0161H Format) [E]; dass dort DIL-Schalter einer V.24-Platte liegen, ist [?].
    struct F { uint8_t bc, bd; uint32_t baud; uint8_t daten, par; };
    const F faelle[] = {
        {0xFF, 0x3D, 9600, 8, 0},   // Vorgabe = Werkseinstellung DTR (WP10)
        {0xBF, 0x3F, 4800, 8, 0},   // Bit 5 = 1, Bit 6 = 0, Bit 7 = 1: Zeitkonstante 2
        {0x3F, 0x3F, 2400, 8, 0},   // Bit 7 = 0 verdoppelt: 4
        {0xDF, 0x3F, 1200, 8, 0},   // Bit 5 = 0, Bit 6 = 1: 8
        {0x9F, 0x3F, 300, 8, 0},    // Bit 5 = 0, Bit 6 = 0: 32
        {0xFF, 0xFF, 9600, 7, 1},   // BDH Bit 7 = 1: 7 Bit; Bit 6 = 1 Paritaet; Bit 5 = 1 ungerade
        {0xFF, 0xDF, 9600, 7, 2},   // Bit 5 = 0: gerade
    };
    for (const F& f : faelle) {
        PrinterMachine::Config c;
        c.k6313.schalter_baud = f.bc;
        c.k6313.schalter_format = f.bd;
        Lauf l(c);
        l.fahre(3'000'000);
        const auto fm = format(l);
        EXPECT_TRUE(fm.gueltig) << std::hex << int(f.bc) << "/" << int(f.bd);
        EXPECT_EQ(fm.baud_nenn, f.baud) << std::hex << int(f.bc);
        EXPECT_EQ(fm.daten, f.daten) << std::hex << int(f.bd);
        EXPECT_EQ(fm.paritaet, f.par) << std::hex << int(f.bd);
    }
}

TEST(K6311Dil, SchalterS1UndS2LiegenWieImHandbuchAufBchUndBdh)
{
    // Manual K6311/K6312 Abschn. 7.3 (WP10): S1.2/S1.3/S1.4 = BCH Bit 7/6/5, S2.n = BDH Bit (8 - n), EIN = 0 [F: ROM 00AFH, 00FAH].
    // Tabelle 1 des Handbuchs (Baud) und S2.1-S2.3 (Datenbits/Paritaet) gegen das, was die Firmware in die SIO schreibt.
    struct F { int ein[3]; uint32_t baud; };   // S1.2, S1.3, S1.4 (1 = EIN)
    const F tab1[] = {{{0, 0, 0}, 9600}, {{0, 1, 0}, 4800}, {{1, 1, 0}, 2400}, {{0, 0, 1}, 1200},
                      {{1, 0, 1}, 600},  {{0, 1, 1}, 300},  {{1, 1, 1}, 150}};
    for (const F& f : tab1) {
        Lauf l;
        for (int k = 0; k < 3; ++k) l.st().setDil6311(1 + k, f.ein[k] != 0);
        l.m->powerOn();
        l.fahre(3'000'000);
        EXPECT_EQ(format(l).baud_nenn, f.baud) << f.ein[0] << f.ein[1] << f.ein[2];
    }
    Lauf l;                                    // Vorgabe: 9600 Bd 8N1, DTR
    EXPECT_TRUE(l.st().dil6311(4));            // S2.1 EIN = 8 Datenbits
    EXPECT_TRUE(l.st().dil6311(5));            // S2.2 EIN = ohne Paritaet
    EXPECT_TRUE(l.st().dil6311(10));           // S2.7 EIN = DTR-Protokoll (Werkseinstellung laut Handbuch)
    l.st().setDil6311(4, false);               // S2.1 AUS = 7 Bit
    l.st().setDil6311(5, false);               // S2.2 AUS = mit Paritaet
    l.m->powerOn();
    l.fahre(3'000'000);
    EXPECT_EQ(format(l).daten, 7);
    EXPECT_EQ(format(l).paritaet, 1);          // S2.3 AUS = ungerade
}

TEST(K6311Dil, DtrProtokollNimmtDtrBeiFastVollemPufferZurueckUndGibtEsLeerWieder)
{
    // Werkseinstellung DTR (S2.7 EIN): DTR an im Leerlauf (01C1H -> 04CDH), aus bei < 10 freien Plaetzen im 160-B-Ring (05A1H -> 05C7H) [F].
    // Die V.24-Leitung DTR ist am K6311 allein Kanal A (WR5 D7); die UND-Verknuepfung mit Kanal B gilt nur am K6313 (WP10).
    Lauf l;
    auto& w = l.m->serialHub()->wandler(1);
    w.anbinden();
    l.fahre(4'000'000);   // Anlauf samt Wagen-Synchronisation: DTR kommt nach ~2,5 Mio. Takten (Leerlaufschleife 01C1H)
    auto& a = l.st().serialAnschluss(true);
    ASSERT_TRUE(a.dtr()) << "bereit nach dem Anlauf";
    bool gefallen = false;
    std::string text;
    for (int i = 0; i < 6; ++i) text += std::string(70, 'A' + i) + "\r\n";
    size_t pos = 0;
    for (int n = 0; n < 4000 && pos < text.size(); ++n) {
        if (a.dtr() && w.fernFrei() > 0) {
            const uint8_t b = static_cast<uint8_t>(text[pos++]);
            w.fernGib(&b, 1);
        }
        l.fahre(1100);   // ~ eine Zeichenzeit bei 9600 Bd
        gefallen = gefallen || !a.dtr();
    }
    EXPECT_TRUE(gefallen) << "DTR faellt, sobald der Puffer fast voll ist";
    l.fahre(80'000'000);
    EXPECT_TRUE(a.dtr()) << "nach dem Leeren wieder bereit";
}

TEST(K6311Modul, RomByte27F7WirdInDreiRamZellenKopiert)
{
    // 12128062 (…802): 27F7H = 20H; 12128062_1 (…803): 30H.  Das ROM kopiert es nach 3836H, 386DH, 383BH (0074H-007DH) [E].
    // Dass es der Zeichensatz (Deutsch / UK) ist, ist nur aus der Etikettenliste geschlossen [?] und wird hier nicht geprueft.
    for (const char* name : {"12128062.bin", "12128062_1.bin"}) {
        PrinterMachine::Config c;
        c.k6313.rom_extern = abzug(name);
        ASSERT_EQ(c.k6313.rom_extern.size(), 10240u) << name;
        const uint8_t soll = c.k6313.rom_extern[0x27F7];
        Lauf l(c);
        l.fahre(200'000);
        EXPECT_EQ(l.m->memReadDebug(0x3836), soll) << name;
        EXPECT_EQ(l.m->memReadDebug(0x386D), soll) << name;
        EXPECT_EQ(l.m->memReadDebug(0x383B), soll) << name;
    }
}

TEST(K6311Modul, TextUeberV24WirdAngenommenUndAusDemEingangspufferGelesen)
{
    // Der Ringpuffer-Zeiger (384CH/384EH, Start 3977H) laeuft um genau die gesendete Zeichenzahl weiter und beide Zeiger treffen sich wieder,
    // d. h. das ROM hat jedes Zeichen aus der SIO geholt und abgearbeitet [E].  Das Druckwerk reagiert erst im naechsten Test.
    Lauf l;
    l.fahre(3'000'000);
    const uint16_t start = l.wort(0x384C);
    ASSERT_EQ(start, 0x3977);
    const std::string t = "HELLO 123\r\nZWEI\r\n";
    l.sende(t);
    l.fahre(40'000'000);
    EXPECT_EQ(l.wort(0x384C), start + t.size());
    EXPECT_EQ(l.wort(0x384E), l.wort(0x384C));
}


namespace {
std::string zeilen(const std::vector<std::string>& z)
{
    std::string t;
    for (auto& e : z) t += e + "\r\n";
    return t;
}

/// Prueft alle Baender des Blatts gegen die Zeilen; Rueckgabe "" = gleich.  Ursprung aller Zeilen: +-2 Pixel gleich (Abgleich Vor-/Rueckwaertsdruck).
std::string pruefe(Lauf& l, const std::vector<uint8_t>& rom, const std::vector<std::string>& soll, int* ursprung0 = nullptr)
{
    const Blattmodell& bl = l.m->druck().blatt(0);
    const auto b = k6311test::baender(bl);
    if (b.size() != soll.size()) return "Baender: " + std::to_string(b.size()) + " statt " + std::to_string(soll.size());
    double ox0 = -1;
    for (size_t i = 0; i < b.size(); ++i) {
        const auto e = k6311test::vergleiche(bl, rom, soll[i], b[i].first, b[i].second);
        if (!e.fehler.empty()) return "Zeile " + std::to_string(i) + " '" + soll[i].substr(0, 20) + "': " + e.fehler;
        if (ox0 < 0) ox0 = e.ursprung;
        if (std::abs(e.ursprung - ox0) > 2) return "Zeile " + std::to_string(i) + ": Ursprung " + std::to_string(e.ursprung) + " statt " + std::to_string(ox0);
    }
    if (ursprung0) *ursprung0 = static_cast<int>(ox0);
    return "";
}
}  // namespace

TEST(K6311Modul, TextUeberV24DrucktUndDeckeSichPunktFuerPunktMitDemZeichengenerator)
{
    // Zeile 1 vorwaerts, Zeile 2 rueckwaerts (die Firmware druckt bidirektional): beide stimmen mit den Zellen im ROM (2280H + 8 * (Code - 20H)) ueberein.
    const auto r = k6311test::rom(K6311_ABZUG_DIR);
    Lauf l;
    l.fahre(20'000'000);
    ASSERT_TRUE(l.st().lampe(1)) << "ON LINE";
    l.sende(zeilen({"HELLO 123", "ZWEI", "ROBOTRON K6311 0987654321"}));
    l.fahre(80'000'000);
    EXPECT_EQ(pruefe(l, r, {"HELLO 123", "ZWEI", "ROBOTRON K6311 0987654321"}), "");
    const auto b = k6311test::baender(l.m->druck().blatt(0));
    ASSERT_EQ(b.size(), 3u);
    EXPECT_EQ(b[1].first - b[0].first, 24) << "Zeilenabstand 1/6 Zoll = 8 Papierschritte zu 1/48 Zoll";
    EXPECT_EQ(b[2].first - b[1].first, 24);
}

TEST(K6311Modul, AlleDruckbarenZeichenInklusiveUnterlaengenDeckenSichMitDemZeichengenerator)
{
    // Unterlaengen (g j p q y , ;) tragen in Byte 0 der Zelle die Nadel-9-Maske (Bit k = Spalte k+1, 0 = Nadel 9 schlaegt an).
    const auto r = k6311test::rom(K6311_ABZUG_DIR);
    Lauf l;
    l.fahre(20'000'000);
    const std::string z1 = "!\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ", z2 = "[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~";
    l.sende(zeilen({z1, z2}));
    l.fahre(120'000'000);
    EXPECT_EQ(pruefe(l, r, {z1, z2}), "");
}

TEST(K6311Modul, ZeichensatzByte27F7WaehltDieNationaleTabelleUndDasDruckbildFolgt)
{
    // 12128062: 27F7H = 20H -> Tabelle 2220H = ASCII; 12128062_1: 27F7H = 30H -> Tabelle 2230H: # = 7FH (Pfund), @ = 82H (Paragraph), [ \ ] = Ae Oe Ue,
    // { | } ~ = ae oe ue ss.  Die Etikettenliste nennt ...802 "GERMAN" und ...803 "UK ASCII" - das Druckbild widerspricht ihr (Merkposten Nr. 35).
    for (const char* name : {"12128062", "12128062_1"}) {
        const auto r = k6311test::rom(K6311_ABZUG_DIR, name);
        ASSERT_EQ(r.size(), 10240u) << name;
        PrinterMachine::Config c;
        c.k6313.rom_extern = r;
        Lauf l(c);
        l.fahre(20'000'000);
        l.sende(zeilen({"#$@[\\]^`{|}~()<>"}));
        l.fahre(40'000'000);
        EXPECT_EQ(pruefe(l, r, {"#$@[\\]^`{|}~()<>"}), "") << name;
        const int zelle_hash = k6311test::zelleVon(r, '#');
        EXPECT_EQ(zelle_hash, r[0x27F7] == 0x30 ? 0x7F : 0x23) << name;
    }
}

TEST(K6311Modul, SelbsttestDruckKennungUndZeichenumlaufStimmenMitDemProgrammImRomUeberein)
{
    // ON LINE aus (Taste 1: D104 A2), dann Taste 2 (D105 A4) im Offline-Zustand: Selbsttest ab 0264H [F]: Kennungszeile aus den ROM-Bytes 27F8H-27FFH
    // (0F48H-0F5CH), danach je Zeile die Zeichen B+1...7EH, 20H... rund, 80 je Zeile, B = 20H, 21H, ...
    const auto r = k6311test::rom(K6311_ABZUG_DIR);
    Lauf l;
    l.fahre(20'000'000);
    l.st().setTaste(1, true);
    l.fahre(3'000'000);
    l.st().setTaste(1, false);
    l.fahre(6'000'000);
    ASSERT_FALSE(l.st().lampe(1)) << "OFF LINE";
    l.st().setTaste(2, true);
    l.fahre(60'000'000);
    l.st().setTaste(2, false);
    const Blattmodell& bl = l.m->druck().blatt(0);
    const auto b = k6311test::baender(bl);
    ASSERT_GE(b.size(), 8u);
    // Kennung: 27FBH-27FDH, 27F8H-27FAH, '0' + oberes Nibble von 27F7H (RLD), 27FEH-27FFH
    std::string kennung;
    for (int a : {0x27FB, 0x27FC, 0x27FD, 0x27F8, 0x27F9, 0x27FA}) kennung += static_cast<char>(r[static_cast<size_t>(a)]);
    kennung += static_cast<char>(0x30 | (r[0x27F7] >> 4));
    kennung += static_cast<char>(r[0x27FE]);
    kennung += static_cast<char>(r[0x27FF]);
    EXPECT_EQ(kennung, "121280262");
    EXPECT_EQ(k6311test::vergleiche(bl, r, kennung, b[0].first, b[0].second).fehler, "") << "Kennungszeile";
    for (int i = 1; i < 8; ++i) {
        std::string z;
        int a = 0x20 + i - 1;
        for (int n = 0; n < 80; ++n) { ++a; if (a == 0x7F) a = 0x20; z += static_cast<char>(a); }
        EXPECT_EQ(k6311test::vergleiche(bl, r, z, b[static_cast<size_t>(i)].first, b[static_cast<size_t>(i)].second).fehler, "") << "Selbsttest-Zeile " << i;
    }
}

TEST(K6311Modul, TasteOnLineSchaltetOfflineUndWiederOnline)
{
    // D104 A2 (aktiv low) ist die Taste ON LINE: die Firmware geht beim Druck offline (0226H loescht D105 A2 = Lampe), beim naechsten Druck wieder online (0180H).
    Lauf l;
    l.fahre(20'000'000);
    ASSERT_TRUE(l.st().lampe(1));
    ASSERT_FALSE(l.st().lampe(3));
    l.st().setTaste(1, true); l.fahre(3'000'000); l.st().setTaste(1, false); l.fahre(6'000'000);
    EXPECT_FALSE(l.st().lampe(1)) << "OFF LINE";
    l.st().setTaste(1, true); l.fahre(3'000'000); l.st().setTaste(1, false); l.fahre(6'000'000);
    EXPECT_TRUE(l.st().lampe(1)) << "wieder ON LINE";
    EXPECT_FALSE(l.st().lampe(3));
}

TEST(K6311Modul, TastenZeilenvorschubWirkenAufDasPapierSolangeSieGehaltenWerden)
{
    // Offline: Taste 3 (D105 A5) schiebt das Papier rueckwaerts (Dauer, Viererschritte, ROM 1126H), Taste 4 (D105 A6) vorwaerts (Dauer, 8 Schritte = 1/6 Zoll,
    // der Wagen faehrt vorher nach rechts); Zuordnung der Tasten zu Beschriftungen [?].
    for (int taste : {3, 4}) {
        Lauf l;
        l.fahre(20'000'000);
        l.st().setTaste(1, true); l.fahre(3'000'000); l.st().setTaste(1, false); l.fahre(6'000'000);
        ASSERT_FALSE(l.st().lampe(1));
        const int p0 = l.m->druck().papier(0).lage();
        l.st().setTaste(taste, true);
        l.fahre(8'000'000);
        const int p1 = l.m->druck().papier(0).lage();
        l.st().setTaste(taste, false);
        l.fahre(3'000'000);
        const int p2 = l.m->druck().papier(0).lage();
        if (taste == 3) EXPECT_LT(p1, p0 - 20) << "Papier rueckwaerts";
        else            EXPECT_GT(p1, p0 + 20) << "Papier vorwaerts";
        EXPECT_LE(std::abs(p2 - p1), 12) << "nach dem Loslassen laeuft es nicht weiter";
    }
}

TEST(K6311Modul, PapierendeSensorD104A6SchaltetDieFirmwareBeimNaechstenVorschubOfflineUndEsGehtMitPapierWeiter)
{
    // D104 A6 = 1 (Papierende [?]) tastet die Firmware je vier Papierschritte ab (1178H): sie geht offline (D105 A2 aus).  Mit Papier und ON LINE druckt sie weiter.
    const auto r = k6311test::rom(K6311_ABZUG_DIR);
    Lauf l;
    l.fahre(20'000'000);
    l.st().setPapierDa(false);
    l.sende(zeilen({"AB", "CD"}));
    l.fahre(30'000'000);
    EXPECT_FALSE(l.st().lampe(1)) << "offline nach Papierende";
    l.st().setPapierDa(true);
    l.st().setTaste(1, true); l.fahre(3'000'000); l.st().setTaste(1, false); l.fahre(20'000'000);
    EXPECT_TRUE(l.st().lampe(1)) << "wieder ON LINE";
    const uint64_t vorher = l.m->druck().kopf().anschlaege();
    l.sende(zeilen({"EF"}));
    l.fahre(30'000'000);
    EXPECT_GT(l.m->druck().kopf().anschlaege(), vorher);
    EXPECT_EQ(k6311test::vergleiche(l.m->druck().blatt(0), r, "EF", k6311test::baender(l.m->druck().blatt(0)).back().first, k6311test::baender(l.m->druck().blatt(0)).back().second).fehler, "");
}

TEST(K6311Modul, FormfeedSchiebtDasPapierUmDieFormatlaengeVonZwoelfZoll)
{
    // 0CH: 576 Papierschritte zu 1/48 Zoll = 12 Zoll (Vorgabe der Firmware) -> 1728 Rasterzeilen (1/144 Zoll)
    const auto r = k6311test::rom(K6311_ABZUG_DIR);
    Lauf l;
    l.fahre(20'000'000);
    l.sende("A\fB\r\n");
    l.fahre(60'000'000);
    const auto b = k6311test::baender(l.m->druck().blatt(0));
    ASSERT_GE(b.size(), 2u);
    EXPECT_EQ(b[1].first - b[0].first, 1728);
    EXPECT_EQ(k6311test::vergleiche(l.m->druck().blatt(0), r, "A", b[0].first, b[0].second).fehler, "");
}
TEST(K6311Modul, DerK6313BleibtUnberuehrt)
{
    // BCH/BDH lesen am K6313 weiter FFH (Centronics-PIO nicht bestueckt), die Lampen bleiben belegt
    PrinterMachine::Config c;
    c.typ = Typ::K6313_V24;
    PrinterMachine m(c);
    EXPECT_FALSE(m.istK6311());
    EXPECT_EQ(m.ioReadDebug(0xBC), 0xFF);
    EXPECT_EQ(m.ioReadDebug(0xBD), 0xFF);
    EXPECT_STREQ(m.k6313().deviceName(), "K6313 CCB");
}


// ─── IFSS (WP8g, Merkposten drucker.md Nr. 36): Abzug 13325212, nur 8 KiB, Daten ueber SIO-Kanal B ───────────────────────────────

namespace {
PrinterMachine::Config ifssKonfig()
{
    PrinterMachine::Config c;
    c.k6313.rom_extern = abzug("13325212.bin");   // 8192 Bytes: die Karte fuellt den fuenften Sockel mit FFH auf
    return c;
}
}  // namespace

TEST(K6311Modul, IfssAbzugLaeuftAufDerKarteAnUndDerFuenfteSockelBleibtUnbenutzt)
{
    PrinterMachine::Config c = ifssKonfig();
    ASSERT_EQ(c.k6313.rom_extern.size(), 8192u);
    Lauf l(c, Typ::K6311_Ifss);
    EXPECT_STREQ(l.m->serielleAnschluesse()[0]->name(), "IFSS");
    for (uint16_t a = 0x2000; a < 0x2800; ++a) ASSERT_EQ(l.m->memReadDebug(a), 0xFF) << a;
    EXPECT_EQ(l.m->memReadDebug(0x1FF8), '2') << "Kennung 25213312 am Ende des vierten Chips";
    l.fahre(5'000'000);
    int in_schleife = 0;
    for (int i = 0; i < 200; ++i) {
        l.fahre(997);
        if (l.m->cpuPC() < 0x2000) ++in_schleife;   // kein Sprung in die Luecke
    }
    EXPECT_EQ(in_schleife, 200);
    // die Firmware richtet Kanal B ein (OTIR 00A2H: WR3 = 61H, WR4 = 45H, WR5 = AAH), Kanal A bleibt unberuehrt (7CH/7EH nie benutzt [F])
    const auto fm = l.m->serielleAnschluesse()[0]->format();
    EXPECT_TRUE(fm.gueltig);
    EXPECT_EQ(fm.baud_nenn, 9600u);
    EXPECT_EQ(fm.daten, 7);
    EXPECT_EQ(fm.paritaet, 1) << "WR4 = 45H: Paritaet ungerade, ein Stoppbit";
}

TEST(K6311Modul, TextUeberIfssDrucktUndDeckeSichPunktFuerPunktMitDemZeichengenerator)
{
    const auto r = k6311test::rom(K6311_ABZUG_DIR, "13325212");
    ASSERT_EQ(r.size(), 8192u);
    Lauf l(ifssKonfig(), Typ::K6311_Ifss);
    l.fahre(20'000'000);
    auto& w = l.m->serialHub()->wandler(0);
    w.anbinden();
    l.fahre(1'000'000);
    const std::string t = zeilen({"HELLO 123", "ZWEI IFSS", "ROBOTRON K6311 0987654321"});
    for (char ch : t) {
        const uint8_t b = static_cast<uint8_t>(ch);
        int g = 0;
        while (w.fernFrei() == 0 && g++ < 1000) l.fahre(3000);
        w.fernGib(&b, 1);
        l.fahre(3000);
        uint8_t rest[64];
        while (w.fernNimm(rest, sizeof rest) > 0) {}
    }
    l.fahre(80'000'000);
    EXPECT_EQ(pruefe(l, r, {"HELLO 123", "ZWEI IFSS", "ROBOTRON K6311 0987654321"}), "");
}

TEST(K6311Modul, IfssAbzugGreiftNieInDenLeerenFuenftenSockelDasDruckbildAendertSichMitDessenInhaltNicht)
{
    // Die Auffuellung mit FFH ist eine Annahme [?] (leerer Sockel).  Begruendung: der Abzug liest dort nie.  Gegenprobe: derselbe Lauf mit dem
    // Sockel auf 00H bzw. AAH gefuellt druckt Punkt fuer Punkt dasselbe Blatt.
    auto lauf = [](uint8_t fuell) {
        PrinterMachine::Config c = ifssKonfig();
        c.k6313.rom_extern.resize(K6313Ccb::ROM_ENDE, fuell);
        Lauf l(c, Typ::K6311_Ifss);
        l.fahre(20'000'000);
        auto& w = l.m->serialHub()->wandler(0);
        w.anbinden();
        l.fahre(1'000'000);
        for (char ch : std::string("TEST 123\r\nZWEI\r\n")) {
            const uint8_t b = static_cast<uint8_t>(ch);
            int g = 0;
            while (w.fernFrei() == 0 && g++ < 1000) l.fahre(3000);
            w.fernGib(&b, 1);
            l.fahre(3000);
            uint8_t rest[64];
            while (w.fernNimm(rest, sizeof rest) > 0) {}
        }
        l.fahre(60'000'000);
        const Blattmodell& bl = l.m->druck().blatt(0);
        std::vector<uint8_t> px;
        for (int y = 0; y < bl.hoehe(); ++y)
            for (int x = 0; x < bl.breite(); ++x) px.push_back(bl.punkt(x, y) ? 1 : 0);
        return std::make_pair(px, l.m->totalCycles());
    };
    const auto a = lauf(0x00), b = lauf(0xAA);
    ASSERT_FALSE(a.first.empty());
    EXPECT_TRUE(std::count(a.first.begin(), a.first.end(), 1) > 100) << "es wurde gedruckt";
    EXPECT_EQ(a.first, b.first);
}

// ─── IFSS-Abzug 13325212: Papierschritt und Zeilenueberlauf (Merkposten drucker.md Nr. 43) ───────────────────────────────────────

namespace {
/// Rechner an der IFSS: sendet mit Flusssteuerung (DC3 haelt hoechstens ein Zeichen spaeter an, DC1/DC4 gibt frei) und sammelt, was der Drucker sendet.
struct IfssRechner {
    Lauf l;
    k1520::serial::Wandler* w;
    bool halt = false;
    std::vector<uint8_t> rx;
    IfssRechner() : l(ifssKonfig(), Typ::K6311_Ifss)
    {
        l.fahre(20'000'000);
        w = &l.m->serialHub()->wandler(0);
        // Dieser Rechner haelt selbst an (oder bewusst zu spaet, Reserve-Faelle): der Geraete-XOFF-Halt des Wandlers bliebe sonst
        // davor und verdeckte genau das Verhalten, das hier geprueft wird (Merkposten drucker.md Nr. 50).
        k1520::serial::WandlerEinstellung e = w->einstellung();
        e.geraete_xoff = false;
        w->einstellen(e);
        w->anbinden();
        l.fahre(1'000'000);
    }
    void holen()
    {
        uint8_t r[64];
        size_t n;
        while ((n = w->fernNimm(r, sizeof r)) > 0)
            for (size_t i = 0; i < n; ++i) {
                rx.push_back(r[i]);
                if (r[i] == 0x13) halt = true;
                else if (r[i] == 0x11 || r[i] == 0x14) halt = false;
            }
    }
    void byte(uint8_t b, uint64_t takte = 3000)
    {
        for (int g = 0; halt && g < 4000; ++g) { l.fahre(100000); holen(); }
        w->fernGib(&b, 1);
        l.fahre(takte);
        holen();
    }
    void text(const std::string& t) { for (char ch : t) byte(static_cast<uint8_t>(ch)); }
    bool enthalt(const std::vector<uint8_t>& f) const { return std::search(rx.begin(), rx.end(), f.begin(), f.end()) != rx.end(); }
};
}  // namespace

TEST(K6311Modul, IfssAbzugVorschubEinSechstelZollUndFormfeedZwoelfZollWieAmV24)
{
    // Der Abzug 13325212 schaltet je Papiereinheit 8 Motorschritte (12128062: 4) bei gleichem Zeilenabstand (386CH = 2 halbe Zeilen, Seitenlaenge 3869H =
    // 144 halbe Zeilen = 12 Zoll): sein Papierschritt ist 1/96 Zoll (`pv_schritt_nenner` = 2).  Mit dem Schritt des V24-Abzugs (1/48) wurde jede Zeile
    // doppelt so hoch geschaltet (Leerzeile zwischen allen Zeilen).  Beleg: ROM 0F14H/0F8FH/1037H (LD (IX+13),08H) gegen 1140H/11BCH/1264H (04H).
    const auto r = k6311test::rom(K6311_ABZUG_DIR, "13325212");
    IfssRechner s;
    s.text("A\r\nB\r\nC\fD\r\n");
    s.l.fahre(80'000'000);
    const auto b = k6311test::baender(s.l.m->druck().blatt(0));
    ASSERT_EQ(b.size(), 4u);
    EXPECT_EQ(b[1].first - b[0].first, 24) << "1/6 Zoll = 24 Rasterzeilen (1/144 Zoll)";
    EXPECT_EQ(b[2].first - b[1].first, 24);
    EXPECT_EQ(b[3].first - b[0].first, 1728) << "Formfeed = naechster Seitenanfang, 12 Zoll nach A (C steht 2 Zeilen unter A)";
    EXPECT_EQ(k6311test::vergleiche(s.l.m->druck().blatt(0), r, "A", b[0].first, b[0].second).fehler, "");
}

TEST(K6311Modul, IfssAbzugZeileUeber80SpaltenIstOperationsfehlerDc4UndDsrQuittiertIhn)
{
    // GASTVERHALTEN des Abzugs (am Geraet ebenso): der Zeilenspeicher fasst bei Pica 80 Spalten; das 81. Zeichen laeuft ueber (ROM 0D15H), die Firmware
    // schaltet selbst auf die naechste Zeile weiter (0A71H, 0621H) und setzt den Operationsfehler 3/4 ((3872H) Bit 3, 0CA4H).  Bei DC3-Ablauf meldet sie dann
    // DC4 statt DC1 (03E8H: Fehlerhalbbyte <> 0).  Handbuch 7.5.1/7.5.3: der Rechner fragt mit ESC [ 5 n (DSR), die Antwort ESC [ 4 n quittiert den Fehler
    // ((3872H) &= F6H, 03B3H-03B8H), danach gibt die Firmware mit DC1 wieder frei und druckt weiter.
    auto lauf = [](size_t laenge, bool dsr) {
        IfssRechner s;
        std::string t;
        for (int z = 0; z < 6; ++z) t += std::string(z == 2 ? laenge : 40, 'a' + z) + "\r\n";
        t += "ENDE\r\n";
        s.text(t);
        s.l.fahre(40'000'000);
        s.holen();
        struct Erg { bool dc4; bool antwort; bool frei; int baender; uint8_t fehler; } e{};
        e.dc4 = s.enthalt({0x14});
        e.fehler = s.l.m->memReadDebug(0x3872);
        if (dsr) {
            s.rx.clear();
            for (char ch : std::string("\x1b[5n")) { s.byte(static_cast<uint8_t>(ch)); s.l.fahre(300000); s.holen(); }
            s.l.fahre(5'000'000);
            s.holen();
            e.antwort = s.enthalt({0x1B, 0x5B, 0x34, 0x6E});
            e.frei = s.enthalt({0x11});
            s.text("ZWEI\r\n");
            s.l.fahre(40'000'000);
            e.fehler = s.l.m->memReadDebug(0x3872);
        }
        e.baender = static_cast<int>(k6311test::baender(s.l.m->druck().blatt(0)).size());
        return e;
    };
    const auto ok = lauf(80, false);
    EXPECT_FALSE(ok.dc4) << "80 Spalten passen";
    EXPECT_EQ(ok.fehler & 0x08, 0);
    const auto zu = lauf(83, true);
    EXPECT_TRUE(zu.dc4) << "83 Spalten: Operationsfehler 3/4 -> DC4";
    EXPECT_TRUE(zu.antwort) << "ESC [ 4 n";
    EXPECT_TRUE(zu.frei) << "danach DC1";
    EXPECT_EQ(zu.fehler & 0x0F, 0) << "Fehlerhalbbyte nach der Antwort zurueckgesetzt";
    EXPECT_EQ(zu.baender, 9) << "6 Zeilen + Umbruchrest (3 Zeichen) + ENDE + ZWEI";
}

// ─── Fluss am IFSS bei einem echten Rechner (Merkposten drucker.md Nr. 43c) ────────────────────────────────────────────────
// Zwei Emulatoren in einem Prozess (K8915/A5120 druckt `PIP LST:=` auf den k6311-ifss) schienen den Drucker nach einem DC3 zu "haengen".  Aufgeklaert:
// (1) Der Drucker sendet bei Pufferablauf DC3 (frei < 12 von 160) und danach DC1 - ausser (3872H) & 0FH <> 0, dann DC4 (Nr. 43b).  SCPX wertet nur DC1/DC3
// aus; DC4 ignoriert es, der Rechner bleibt fuer immer stehen.  Echtes Gastverhalten (Zeile > 80 Spalten, 0CA4H).
// (2) Laeuft der Puffer ueber (ISR 04FAH setzt (3872H) Bit 0, "Uebertragungsfehler"), gilt dasselbe: DC4 statt DC1.  Das passiert, wenn nach dem DC3 mehr als die
// Reserve von 12 Zeichen eintrifft - am Kabel unmoeglich, in einem Pruefstand aber, in dem die beiden Maschinenuhren auseinanderlaufen (Z80::run ueberschiesst je
// Aufruf um einige Takte, +0,1 %: nach ~10 s 12 ms = 11 Zeichen Vorsprung des Senders).  KEIN Emulationsfehler des Druckers.
namespace {
/// Sender mit Flusssteuerung wie SCPX (nur DC1 gibt frei; `dc4_frei` = nur zum Gegenversuch) und `nach_dc3` Zeichen Verzug, bis er DC3 beachtet.
struct Sender {
    IfssRechner s;
    bool dc4_frei;
    int nach_dc3;
    int seit_dc3 = 0;
    bool gesehen_dc3 = false, gesehen_dc4 = false, gesehen_dc1_nach_dc3 = false;  // gilt je DC3
    Sender(bool dc4, int verzug) : dc4_frei(dc4), nach_dc3(verzug) {}
    void sieh()
    {
        uint8_t r[64];
        size_t n;
        while ((n = s.w->fernNimm(r, sizeof r)) > 0)
            for (size_t i = 0; i < n; ++i) {
                if (r[i] == 0x13) { gesehen_dc3 = true; gesehen_dc1_nach_dc3 = false; seit_dc3 = 0; s.halt = true; }
                else if (r[i] == 0x14) { gesehen_dc4 = true; if (dc4_frei) s.halt = false; }
                else if (r[i] == 0x11) { if (gesehen_dc3) gesehen_dc1_nach_dc3 = true; s.halt = false; }
            }
    }
    /// Sendet; liefert false, wenn der Rechner stehenbleibt (angehalten und `max_warten` Takte lang keine Freigabe).
    bool sende(const std::string& t, uint64_t max_warten = 300'000'000)
    {
        for (char ch : t) {
            uint64_t gewartet = 0;
            for (;;) {
                sieh();
                if (!s.halt || seit_dc3 < nach_dc3) break;
                if (gewartet >= max_warten) return false;
                s.l.fahre(100'000);
                gewartet += 100'000;
            }
            const uint8_t b = static_cast<uint8_t>(ch);
            s.w->fernGib(&b, 1);
            if (s.halt) ++seit_dc3;
            s.l.fahre(3000);
        }
        return true;
    }
    static std::string text(size_t zeilen, size_t laenge)
    {
        std::string t;
        for (size_t z = 0; z < zeilen; ++z) t += std::string(laenge, static_cast<char>('a' + z % 20)) + "\r\n";
        return t;
    }
};
}  // namespace

TEST(K6311Modul, IfssRechnerDerNurDc1BeachtetBleibtNachDc4EinerZeileUeber80SpaltenFuerImmerStehen)
{
    // Der K8915-Fall: Zeile 2 hat 84 Spalten (Operationsfehler 3/4), danach laeuft der Puffer ueber DC3 -> der Drucker meldet DC4 statt DC1 (Gastverhalten, Nr. 43b).
    Sender r(false, 1);
    EXPECT_FALSE(r.sende(Sender::text(1, 40) + std::string(84, 'x') + "\r\n" + Sender::text(12, 70))) << "bleibt stehen";
    EXPECT_TRUE(r.gesehen_dc3);
    EXPECT_TRUE(r.gesehen_dc4) << "DC4 statt DC1";
    EXPECT_FALSE(r.gesehen_dc1_nach_dc3);
    EXPECT_TRUE(r.s.halt);
    EXPECT_EQ(r.s.l.wort(0x384C), r.s.l.wort(0x384E)) << "Puffer ist leer - der Drucker wartet auf die Abfrage ESC [ 5 n, nicht auf Daten";
    EXPECT_EQ(r.s.l.m->memReadDebug(0x3872) & 0x08, 0x08) << "Operationsfehler";
}

TEST(K6311Modul, IfssPufferReserveVonZwoelfZeichenNachDc3ReichtEinSchnellerSenderLaeuftNichtUeber)
{
    // Gegenprobe zum Fall darunter: haelt der Rechner innerhalb weniger Zeichen an (SCPX: 1-6), gibt es nur DC3/DC1, nie DC4 und nie einen Fehler.
    Sender r(false, 8);
    EXPECT_TRUE(r.sende(Sender::text(24, 70)));
    EXPECT_TRUE(r.gesehen_dc3);
    EXPECT_TRUE(r.gesehen_dc1_nach_dc3);
    EXPECT_FALSE(r.gesehen_dc4);
    r.s.l.fahre(100'000'000);
    r.sieh();
    EXPECT_EQ(r.s.l.m->memReadDebug(0x3872) & 0x0F, 0) << "kein Uebertragungsfehler";
}

TEST(K6311Modul, IfssPufferLaeuftUeberWennNachDc3MehrAlsDieReserveEintrifftDannDc4StattDc1)
{
    // Der Pruefstand-Fall: 30 Zeichen nach dem DC3 (Uhrenvorsprung des Senders, in-flight) -> ISR 04FAH: Zeichen verloren, (3872H) Bit 0, DC4 statt DC1.
    Sender r(false, 30);
    EXPECT_FALSE(r.sende(Sender::text(24, 70)));
    EXPECT_TRUE(r.gesehen_dc3);
    EXPECT_TRUE(r.gesehen_dc4);
    EXPECT_FALSE(r.gesehen_dc1_nach_dc3);
    EXPECT_EQ(r.s.l.m->memReadDebug(0x3872) & 0x01, 0x01) << "Uebertragungsfehler 3/1 (Pufferueberlauf)";
}
