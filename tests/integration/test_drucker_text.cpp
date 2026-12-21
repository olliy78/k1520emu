/**
 * @file test_drucker_text.cpp
 * @brief Textprotokoll der Drucker (Entwurf 49 §16): was die Firmware aus dem Zeichengenerator liest, kommt als Text mit seiner
 *        Lage heraus - je Familie (SD 1157, K6316, K6313, K6314, K6311) und Druckrichtung.
 */
#include <gtest/gtest.h>
#include <algorithm>
#include <string>
#include <vector>

#include "core/machines/printer/printer_machine.h"

using Typ = PrinterMachine::Config::Typ;

namespace {
struct Lauf {
    std::unique_ptr<PrinterMachine> m;
    int kanal = 1;
    explicit Lauf(Typ t)
    {
        PrinterMachine::Config c;
        c.typ = t;
        m = std::make_unique<PrinterMachine>(c);
        kanal = std::string(PrinterMachine::katalogInterface(c)) == "v24" ? 1 : 0;
    }
    void fahre(uint64_t takte)
    {
        const uint64_t z = m->totalCycles() + takte;
        while (m->totalCycles() < z) m->run(2000);
    }
    void sende(const std::string& t)
    {
        auto& w = m->serialHub()->wandler(kanal);
        w.anbinden();
        fahre(30'000'000);   // Anlauf (Wagen in die Heimat) abwarten
        for (char ch : t) {
            const uint8_t b = static_cast<uint8_t>(ch);
            int g = 0;
            while (w.fernFrei() == 0 && g++ < 5000) fahre(3000);
            w.fernGib(&b, 1);
            fahre(3000);
        }
        fahre(400'000'000);
    }
    std::vector<std::string> texte() const
    {
        std::vector<std::string> v;
        for (const auto& s : m->druck().text().stuecke()) v.push_back(s.text);
        return v;
    }
    /// Zeilen wie die Ausgabe sie baut: Stuecke gleicher Hoehe nach x geordnet aneinander (SD 1157 liest zeichenweise).
    std::vector<std::string> zeilen() const
    {
        auto st = m->druck().text().stuecke();
        std::stable_sort(st.begin(), st.end(), [](const auto& a, const auto& b) { return a.y0 != b.y0 ? a.y0 < b.y0 : a.x0 < b.x0; });
        std::vector<std::string> v;
        int y = -1;
        for (const auto& s : st) {
            if (v.empty() || s.y0 != y) v.emplace_back();
            v.back() += s.text;
            y = s.y0;
        }
        return v;
    }
};

std::string alle(const std::vector<std::string>& v)
{
    std::string s;
    for (const auto& x : v) s += "[" + x + "]";
    return s;
}

class DruckerText : public ::testing::TestWithParam<Typ> {};
}  // namespace

TEST_P(DruckerText, ZeilenKommenAlsTextInLeserichtungHeraus)
{
    Lauf l(GetParam());
    ASSERT_TRUE(l.m->druck().text().aktiv()) << "Zeichengenerator nicht gefunden";
    l.sende("LLAB CD\r\nXYZW 12\r\nHELLO\r\n");
    const auto t = l.zeilen();
    ASSERT_EQ(t.size(), 3u) << alle(l.texte());
    EXPECT_EQ(t[0], "LLAB CD") << alle(l.texte());
    EXPECT_EQ(t[1], "XYZW 12") << alle(l.texte());   // rueckwaerts gedruckt (je nach Firmware)
    EXPECT_EQ(t[2], "HELLO") << alle(l.texte());
    // Lage: drei Zeilen untereinander
    const auto& st = l.m->druck().text().stuecke();
    EXPECT_LT(st.front().y0, st.back().y0);
    for (const auto& s : st) EXPECT_LT(s.x0, s.x1);
}

INSTANTIATE_TEST_SUITE_P(Familien, DruckerText,
                         ::testing::Values(Typ::Sd1157_264, Typ::K6316_V24, Typ::K6316_Ifss, Typ::K6313_V24, Typ::K6313_Ifss,
                                           Typ::K6314_V24, Typ::K6311_V24, Typ::K6311_Ifss));

TEST(DruckerTextLeeren, BlattLeerenLeertAuchDenText)
{
    Lauf l(Typ::K6311_V24);
    l.sende("ABC\r\n");
    ASSERT_FALSE(l.m->druck().text().stuecke().empty());
    l.m->druck().blattLeeren();
    EXPECT_TRUE(l.m->druck().text().stuecke().empty());
}

TEST(DruckerTextNational, K6313DeutschLiefertUmlauteAusDenAuslandszellen)
{
    Lauf l(Typ::K6313_V24);
    l.sende("\x1bR\x02@[\\]{|}~\r\n");   // EPSON: ESC R 2 = deutsch
    const auto t = l.zeilen();
    ASSERT_EQ(t.size(), 1u) << alle(l.texte());
    EXPECT_EQ(t[0], "\xC2\xA7\xC3\x84\xC3\x96\xC3\x9C\xC3\xA4\xC3\xB6\xC3\xBC\xC3\x9F") << alle(l.texte());   // §ÄÖÜäöüß
}
