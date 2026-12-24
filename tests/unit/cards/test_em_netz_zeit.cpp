/**
 * @file test_em_netz_zeit.cpp
 * @brief Unit-Tests: Netzmodell mit Laufzeiten (doc/design/53_em1024_netzmodell.md §7.1).
 *
 * Soll: Ankunftszeiten in Lang und Kurz von Hand gerechnet aus einer kleinen Zeittabelle, jede Pruefung einmal
 * verletzt und einmal genau eingehalten, Transportverzoegerung, Befundlisten.  Zeiten in Ticks (0,1 ns).
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <set>
#include <stdexcept>

#include "core/cards/em_netz/bausteine.h"
#include "core/cards/em_netz/gal22v10.h"
#include "core/cards/em_netz/u855.h"

using namespace emnetz;

namespace {

/** Eine Zeittabelle von Hand. */
struct Tabelle {
    std::deque<std::vector<Zeitwert>> werte;
    std::deque<Zeitgruppe> gruppen;
    std::vector<Teilzeit> teile;
    std::vector<Zeitgruppe> bus;
    std::vector<Netzlast> netze;
    Zeittabelle t{};

    const Zeitgruppe* gruppe(const char* name, std::vector<Zeitwert> w, uint32_t lastPf = 500) {
        werte.push_back(std::move(w));
        gruppen.push_back({name, lastPf, werte.back().data(), static_cast<int>(werte.back().size())});
        return &gruppen.back();
    }
    void teil(const char* ref, std::vector<Zeitwert> w) { teile.push_back({ref, gruppe(ref, std::move(w))}); }
    const Zeittabelle& fertig() {
        t = {teile.data(), static_cast<int>(teile.size()), bus.data(), static_cast<int>(bus.size()),
             netze.empty() ? nullptr : netze.data(), static_cast<int>(netze.size()), 1};
        return t;
    }
};

const std::vector<Zeitwert> k245 = {{"pd", 10, 40}, {"ea", 20, 60}, {"er", 15, 59}};
const std::vector<Zeitwert> k244 = {{"pd", 0, 420}, {"ea", 0, 530}, {"er", 0, 530}};
const std::vector<Zeitwert> k573 = {{"pd", 20, 120}, {"le", 30, 130}, {"ea", 15, 110}, {"er", 10, 125},
                                    {"su", 35, 35},  {"h", 15, 15},   {"tw", 40, 40}};
const std::vector<Zeitwert> k574 = {{"co", 40, 450}, {"ea", 30, 380}, {"er", 20, 370}, {"su", 250, 250}, {"h", 50, 50}, {"tw", 160, 160}};
const std::vector<Zeitwert> k273 = {{"co", 40, 420}, {"mr", 50, 430}, {"su", 250, 250}, {"h", 30, 30}, {"tw", 160, 160}, {"twr", 180, 180}};
const std::vector<Zeitwert> k74 = {{"co", 25, 86}, {"sr", 30, 114}, {"su", 35, 35}, {"h", 10, 10}, {"tw", 50, 50}, {"twr", 45, 45}};
const std::vector<Zeitwert> k646 = {{"pd", 10, 460}, {"co", 20, 550}, {"sel", 30, 580}, {"ea", 40, 560},
                                    {"er", 50, 440}, {"su", 150, 150}, {"h", 50, 50}, {"tw", 200, 200}};
const std::vector<Zeitwert> kSram = {{"aa", 100, 550}, {"ace", 100, 550}, {"oe", 50, 300}, {"ohz", 0, 200},
                                     {"wp", 450, 450},  {"dw", 250, 250},  {"dh", 30, 30},  {"as", 50, 50}};
const std::vector<Zeitwert> kRtc = {{"rd", 0, 1200}, {"er", 0, 450}, {"ds", 1000, 1000}, {"dh", 100, 100}, {"ar", 200, 200}, {"ww", 1200, 1200}};
const std::vector<Zeitwert> kAta = {{"t1", 700, 700}, {"t2", 1650, 1650}, {"t2_reg", 2900, 2900},
                                    {"t3", 600, 600}, {"t4", 300, 300},   {"data_after_iord", 1150, 1150}};
const std::vector<Zeitwert> kGal = {{"pd", 30, 150}, {"co", 20, 80}, {"ea", 30, 150}, {"er", 30, 150},
                                    {"su", 100, 100}, {"h", 0, 0},   {"tw", 80, 80}};
const std::vector<Zeitwert> kPio = {{"rd", 0, 4400}, {"rdz", 0, 1700}, {"inta", 0, 3500}, {"pd", 0, 2100},
                                    {"m1_ieo", 0, 3100}, {"iei_ieo", 0, 2200}};

constexpr uint64_t T0 = 100000;

/** Ein Baustein "U" mit n Netzen und je einem Aussentreiber; Pegel erst setzen, dann binden. */
struct Platz {
    Netzwerk netz;
    std::vector<int> n, t;
    Tabelle tab;
    explicit Platz(int anzahl) {
        for (int i = 0; i < anzahl; ++i) {
            n.push_back(netz.neuesNetz("P" + std::to_string(i)));
            t.push_back(netz.neuerTreiber(n.back(), "a" + std::to_string(i)));
        }
    }
    /// 0, 1, -1 = hochohmig; sofort (vor dem Binden)
    void stelle(int pin, int w) { um(pin, w, netz.zeit() + 1); }
    void um(int pin, int w, uint64_t zeit) {
        netz.treibeUm(t[static_cast<size_t>(pin)], w < 0 ? Pegel::U : pegel(w != 0), w < 0 ? Staerke::Keine : Staerke::Stark, zeit);
    }
    void binde(const std::vector<Zeitwert>& w, Betriebsart art = Betriebsart::Lang, uint64_t start = 0) {
        EXPECT_TRUE(netz.beruhige());
        tab.teil("U", w);
        netz.setzeZeiten(tab.fertig(), art, start);
        netz.laufe(T0 - 1000);
    }
    void ruhe() { EXPECT_TRUE(netz.beruhige()); }
    uint64_t wechsel(int pin) const { return netz.wechselZeit(n[static_cast<size_t>(pin)]); }
    Pegel pin(int i) const { return netz.pegel(n[static_cast<size_t>(i)]); }
    /// Pegel zum Zeitpunkt
    Pegel bei(int i, uint64_t zeit) { netz.laufe(zeit); return pin(i); }
    /// Verstoesse als "Pin:Art"
    std::set<std::string> befunde() const {
        std::set<std::string> s;
        for (const auto& v : netz.verstoesse()) s.insert(v.erster.pin + ":" + text(v.erster.art));
        return s;
    }
    uint32_t ist(const std::string& pin, Pruefart a) const {
        for (const auto& v : netz.verstoesse())
            if (v.erster.pin == pin && v.erster.art == a) return v.erster.ist;
        return ~0u;
    }
};
using Befunde = std::set<std::string>;
Befunde nur(const char* pin, Pruefart a) { return {std::string(pin) + ":" + text(a)}; }

const Betriebsart kBeide[] = {Betriebsart::Lang, Betriebsart::Kurz};

// ─── Ankunftszeiten ──────────────────────────────────────────────────────────

TEST(EmNetzZeit, Treiber245) {
    for (const Betriebsart art : kBeide) {
        const bool lang = art == Betriebsart::Lang;
        Platz p(18);
        p.netz.neu<Treiber245>("U", p.n);
        p.stelle(0, 1); p.stelle(1, 0); p.stelle(2, 0);      // DIR A->B, /OE, A0
        p.binde(k245, art);
        p.um(2, 1, T0); p.ruhe();
        EXPECT_EQ(p.wechsel(10), T0 + (lang ? 40 : 10));
        p.um(1, 1, T0 + 1000); p.ruhe();                     // abschalten: nur er
        EXPECT_EQ(p.pin(10), Pegel::U);
        EXPECT_EQ(p.wechsel(10), T0 + 1000 + (lang ? 59 : 15));
        p.um(1, 0, T0 + 2000); p.ruhe();
        EXPECT_EQ(p.wechsel(10), T0 + 2000 + (lang ? 60 : 20));
    }
}

TEST(EmNetzZeit, Treiber244KleinsteZeitNullWirdEinTick) {
    for (const Betriebsart art : kBeide) {
        const bool lang = art == Betriebsart::Lang;
        Platz p(18);
        p.netz.neu<Treiber244>("U", p.n);
        p.stelle(0, 0); p.stelle(1, 0);
        p.binde(k244, art);
        p.um(1, 1, T0); p.ruhe();
        EXPECT_EQ(p.wechsel(5), T0 + (lang ? 420 : 1));
        p.um(0, 1, T0 + 1000); p.ruhe();
        EXPECT_EQ(p.wechsel(5), T0 + 1000 + (lang ? 530 : 1));
    }
}

TEST(EmNetzZeit, Latch573) {
    for (const Betriebsart art : kBeide) {
        const bool lang = art == Betriebsart::Lang;
        Platz p(18);
        p.netz.neu<Latch573>("U", p.n);
        p.stelle(0, 0); p.stelle(1, 1); p.stelle(2, 0);
        p.binde(k573, art);
        p.um(2, 1, T0); p.ruhe();                            // offen: pd
        EXPECT_EQ(p.wechsel(10), T0 + (lang ? 120 : 20));
        p.um(1, 0, T0 + 1000); p.um(2, 0, T0 + 2000); p.um(1, 1, T0 + 3000); p.ruhe();
        EXPECT_EQ(p.wechsel(10), T0 + 3000 + (lang ? 130 : 30));   // le
        EXPECT_EQ(p.netz.anzahlVerstoesse(), 0u);
    }
}

TEST(EmNetzZeit, Register574Und273) {
    for (const Betriebsart art : kBeide) {
        const bool lang = art == Betriebsart::Lang;
        Platz p(18), m(18);
        p.netz.neu<Register8>("U", p.n, false);
        p.stelle(0, 0); p.stelle(1, 0); p.stelle(2, 1);
        p.binde(k574, art);
        p.um(1, 1, T0); p.ruhe();
        EXPECT_EQ(p.pin(10), Pegel::H);
        EXPECT_EQ(p.wechsel(10), T0 + (lang ? 450 : 40));
        p.um(0, 1, T0 + 1000); p.ruhe();
        EXPECT_EQ(p.wechsel(10), T0 + 1000 + (lang ? 370 : 20));

        m.netz.neu<Register8>("U", m.n, true);
        m.stelle(0, 1); m.stelle(1, 0); m.stelle(2, 1);
        m.binde(k273, art);
        m.um(1, 1, T0); m.ruhe();
        EXPECT_EQ(m.wechsel(10), T0 + (lang ? 420 : 40));
        m.um(0, 0, T0 + 1000); m.ruhe();                     // /MR
        EXPECT_EQ(m.pin(10), Pegel::L);
        EXPECT_EQ(m.wechsel(10), T0 + 1000 + (lang ? 430 : 50));
    }
}

TEST(EmNetzZeit, Flipflop74) {
    for (const Betriebsart art : kBeide) {
        const bool lang = art == Betriebsart::Lang;
        Platz p(12);
        p.netz.neu<Flipflop74>("U", p.n);
        p.stelle(0, 1); p.stelle(1, 1); p.stelle(2, 0); p.stelle(3, 0);   // /S: Q = H
        p.ruhe();
        p.stelle(3, 1); p.stelle(1, 0);
        p.binde(k74, art);
        p.um(2, 1, T0); p.ruhe();
        EXPECT_EQ(p.pin(4), Pegel::L);
        EXPECT_EQ(p.wechsel(4), T0 + (lang ? 86 : 25));
        EXPECT_EQ(p.wechsel(5), T0 + (lang ? 86 : 25));
        p.um(3, 0, T0 + 1000); p.ruhe();                     // /S
        EXPECT_EQ(p.wechsel(4), T0 + 1000 + (lang ? 114 : 30));
    }
}

TEST(EmNetzZeit, Treiber646) {
    for (const Betriebsart art : kBeide) {
        const bool lang = art == Betriebsart::Lang;
        Platz p(22);
        p.netz.neu<Treiber646>("U", p.n);
        p.stelle(0, 0); p.stelle(1, 1); p.stelle(2, 0); p.stelle(4, 0); p.stelle(6, 0);
        p.binde(k646, art);
        p.um(6, 1, T0); p.ruhe();                            // durchgereicht: pd
        EXPECT_EQ(p.wechsel(14), T0 + (lang ? 460 : 10));
        p.um(4, 1, T0 + 1000); p.um(6, 0, T0 + 2000); p.um(2, 1, T0 + 3000); p.ruhe();   // SAB: gemerkter Wert
        EXPECT_EQ(p.pin(14), Pegel::H);
        EXPECT_EQ(p.wechsel(14), T0 + 3000 + (lang ? 580 : 30));
        p.um(4, 0, T0 + 4000); p.um(4, 1, T0 + 5000); p.ruhe();                           // co
        EXPECT_EQ(p.wechsel(14), T0 + 5000 + (lang ? 550 : 20));
        p.um(0, 1, T0 + 6000); p.ruhe();
        EXPECT_EQ(p.wechsel(14), T0 + 6000 + (lang ? 440 : 50));
        EXPECT_EQ(p.netz.anzahlVerstoesse(), 0u);
    }
}

// ─── SRAM ────────────────────────────────────────────────────────────────────
// A0..A2 = 0..2, /CE 3, /OE 4, /WE 5, DQ 6..13

struct SramPlatz : Platz {
    Sram* s;
    explicit SramPlatz() : Platz(14) {
        s = &netz.neu<Sram>("U", n, 3);
        s->schreibe(0, 0x55);
        s->schreibe(1, 0x55);
    }
    void lesen(Betriebsart art, int ce = 0, int oe = 0) {
        for (int i = 0; i < 3; ++i) stelle(i, 0);
        stelle(3, ce); stelle(4, oe); stelle(5, 1);
        binde(kSram, art);
    }
    void schreibfall() {
        for (int i = 0; i < 3; ++i) stelle(i, 0);
        for (int k = 0; k < 8; ++k) stelle(6 + k, 0);
        stelle(3, 0); stelle(4, 1); stelle(5, 1);
        binde(kSram);
    }
    /// /WE von T0 bis T0 + dauer
    void impuls(uint64_t dauer = 450) { um(5, 0, T0); um(5, 1, T0 + dauer); }
};

TEST(EmNetzZeit, SramDatenNachAdresswechselUnbestimmtAuchWennGleich) {
    for (const Betriebsart art : kBeide) {
        SramPlatz p;
        p.lesen(art);
        p.um(0, 1, T0);
        EXPECT_EQ(p.bei(6, T0 + 99), Pegel::H);
        EXPECT_EQ(p.bei(6, T0 + 100), Pegel::U) << "aa.min";
        EXPECT_EQ(p.bei(6, T0 + 549), Pegel::U);
        EXPECT_EQ(p.bei(6, T0 + 550), Pegel::H) << "aa.max";
        p.um(0, 0, T0 + 2000); p.um(0, 1, T0 + 2050);        // zweiter Wechsel: Fenster verlaengert sich
        EXPECT_EQ(p.bei(6, T0 + 2100), Pegel::U);
        EXPECT_EQ(p.bei(6, T0 + 2599), Pegel::U);
        EXPECT_EQ(p.bei(6, T0 + 2600), Pegel::H);
    }
}

TEST(EmNetzZeit, SramZugriffUeberCeUndOe) {
    SramPlatz p;
    p.lesen(Betriebsart::Kurz, 1, 0);
    p.um(3, 0, T0);
    EXPECT_EQ(p.bei(6, T0 + 549), Pegel::U);
    EXPECT_EQ(p.bei(6, T0 + 550), Pegel::H) << "ace.max";
    p.um(4, 1, T0 + 1000); p.um(4, 0, T0 + 2000);
    EXPECT_EQ(p.bei(6, T0 + 2299), Pegel::U);
    EXPECT_EQ(p.bei(6, T0 + 2300), Pegel::H) << "oe.max";
}

TEST(EmNetzZeit, SramSchreibenGenauEingehalten) {
    SramPlatz p;
    p.schreibfall();
    p.um(0, 1, T0 - 50);                                     // tAS
    for (int k = 0; k < 8; ++k) p.um(6 + k, 1, T0 + 450 - 250);
    p.impuls();
    for (int k = 0; k < 8; ++k) p.um(6 + k, 0, T0 + 450 + 30);
    p.ruhe();
    EXPECT_EQ(p.befunde(), Befunde{});
    EXPECT_EQ(p.s->lese(1), 0xFF);
}

TEST(EmNetzZeit, SramSchreibfehler) {
    {
        SramPlatz p; p.schreibfall(); p.um(0, 1, T0 - 49); p.impuls(); p.ruhe();
        EXPECT_EQ(p.befunde(), nur("A0", Pruefart::AdresseSetz));
        EXPECT_EQ(p.ist("A0", Pruefart::AdresseSetz), 49u);
    }
    {
        SramPlatz p; p.schreibfall(); p.impuls(449); p.ruhe();
        EXPECT_EQ(p.befunde(), nur("/WE", Pruefart::SchreibPuls));
        EXPECT_EQ(p.ist("/WE", Pruefart::SchreibPuls), 449u);
    }
    {
        SramPlatz p; p.schreibfall(); p.impuls(); p.um(6, 1, T0 + 450 - 249); p.ruhe();
        EXPECT_EQ(p.befunde(), nur("DQ0", Pruefart::DatenSetz));
    }
    {
        SramPlatz p; p.schreibfall(); p.impuls(); p.um(6, 1, T0 + 450 + 29); p.ruhe();
        EXPECT_EQ(p.befunde(), nur("DQ0", Pruefart::DatenHalt));
    }
    {
        SramPlatz p; p.schreibfall(); p.impuls(); p.um(1, 1, T0 + 200); p.ruhe();
        EXPECT_EQ(p.befunde(), nur("A1", Pruefart::AdresseImSchreiben));
    }
}

// ─── RTC, IDE ────────────────────────────────────────────────────────────────
// /CS0 0, CS1 1, /RD 2, /WR 3, A 4..7, D 8..11

struct RtcPlatz : Platz {
    RtcPlatz(Betriebsart art = Betriebsart::Lang) : Platz(12) {
        netz.neu<Rtc72421>("U", n).schreibe(0, 5);
        stelle(0, 0); stelle(1, 1); stelle(2, 1); stelle(3, 1);
        for (int i = 4; i < 12; ++i) stelle(i, 0);
        ruhe();
        for (int i = 8; i < 12; ++i) stelle(i, -1);
        binde(kRtc, art);
    }
    void daten(int w, uint64_t zeit) { for (int k = 0; k < 4; ++k) um(8 + k, w, zeit); }
};

TEST(EmNetzZeit, RtcLesen) {
    for (const Betriebsart art : kBeide) {
        RtcPlatz p(art);
        p.um(2, 0, T0); p.ruhe();
        EXPECT_EQ(p.pin(8), Pegel::H);
        EXPECT_EQ(p.wechsel(8), T0 + (art == Betriebsart::Lang ? 1200 : 1));
        p.um(2, 1, T0 + 5000); p.ruhe();
        EXPECT_EQ(p.wechsel(8), T0 + 5000 + (art == Betriebsart::Lang ? 450 : 1));
    }
}

TEST(EmNetzZeit, RtcPruefungen) {
    const auto lauf = [](uint64_t adr, uint64_t rd, uint64_t breite, uint64_t dVor, uint64_t dNach) {
        RtcPlatz p;
        if (rd) { p.um(4, 1, T0 - adr); p.um(2, 0, T0); }
        else {
            p.daten(1, T0 + breite - dVor);
            p.um(3, 0, T0); p.um(3, 1, T0 + breite);
            p.daten(0, T0 + breite + dNach);
        }
        p.ruhe();
        return p.befunde();
    };
    EXPECT_EQ(lauf(200, 1, 0, 0, 0), Befunde{});
    EXPECT_EQ(lauf(199, 1, 0, 0, 0), nur("A0", Pruefart::AdresseSetz));
    EXPECT_EQ(lauf(0, 0, 1200, 1000, 100), Befunde{});
    EXPECT_EQ(lauf(0, 0, 1199, 1000, 100), nur("/WR", Pruefart::SchreibPuls));
    const Befunde ds = lauf(0, 0, 1200, 999, 100), dh = lauf(0, 0, 1200, 1000, 99);
    EXPECT_EQ(ds.count("D0:Daten vor Schreibende"), 1u);
    EXPECT_EQ(ds.size(), 4u);
    EXPECT_EQ(dh.count("D0:Daten nach Schreibende"), 1u);
    EXPECT_EQ(dh.size(), 4u);
}

/// /IORD 0, /IOWR 1, /CS0 2, /CS1 3, DA 4..6, D 7..22
struct IdePlatz : Platz {
    IdePlatz(Betriebsart art = Betriebsart::Lang) : Platz(23) {
        netz.neu<IdeAttrappe>("X3", n);
        stelle(0, 1); stelle(1, 1); stelle(2, 0); stelle(3, 1);
        for (int i = 4; i < 7; ++i) stelle(i, i == 4);       // Register 1
        ruhe();
        tab.bus.push_back(*tab.gruppe("ata", kAta, 0));
        netz.setzeZeiten(tab.fertig(), art);
        netz.laufe(T0 - 1000);
    }
};

TEST(EmNetzZeit, IdeLesenNachDataAfterIord) {
    for (const Betriebsart art : kBeide) {
        IdePlatz p(art);
        p.um(0, 0, T0); p.ruhe();
        EXPECT_EQ(p.pin(7), Pegel::L);                       // Register leer: Daten 0
        EXPECT_EQ(p.wechsel(7), T0 + (art == Betriebsart::Lang ? 1150 : 1));
        p.um(0, 1, T0 + 5000); p.ruhe();
        EXPECT_EQ(p.wechsel(7), T0 + 5050) << "ATA-3 t6: die Platte haelt 5 ns (IdeAttrappe, nicht aus der Tabelle)";
    }
}

TEST(EmNetzZeit, IdePruefungen) {
    const auto lauf = [](uint64_t adr, uint64_t breite, uint64_t dVor, uint64_t dNach) {
        IdePlatz p;
        p.um(5, 1, T0 - adr);
        for (int k = 0; k < 16; ++k) p.um(7 + k, 1, T0 + breite - dVor);
        p.um(1, 0, T0); p.um(1, 1, T0 + breite);
        p.um(7, 0, T0 + breite + dNach);
        p.ruhe();
        return p.befunde();
    };
    EXPECT_EQ(lauf(700, 2900, 600, 300), Befunde{});
    EXPECT_EQ(lauf(699, 2900, 600, 300), nur("DA1", Pruefart::AdresseSetz));
    EXPECT_EQ(lauf(700, 2899, 600, 300), nur("/IOWR", Pruefart::Puls));
    EXPECT_EQ(lauf(700, 2900, 599, 300).count("D0:Daten vor Schreibende"), 1u);
    EXPECT_EQ(lauf(700, 2900, 600, 299), nur("D0", Pruefart::DatenHalt));
}

// ─── Setz-, Haltezeit, Impulse ───────────────────────────────────────────────

struct Reg574 : Platz {
    Reg574() : Platz(18) {
        netz.neu<Register8>("U", n, false);
        stelle(0, 0); stelle(1, 0); stelle(2, 0);
        binde(k574);
    }
};

TEST(EmNetzZeit, SetzUndHaltezeit) {
    {
        Reg574 p; p.um(2, 1, T0 - 250); p.um(1, 1, T0); p.um(2, 0, T0 + 50); p.ruhe();
        EXPECT_EQ(p.befunde(), Befunde{});
    }
    {
        Reg574 p; p.um(2, 1, T0 - 249); p.um(1, 1, T0); p.ruhe();
        EXPECT_EQ(p.befunde(), nur("D0", Pruefart::Setz));
        EXPECT_EQ(p.ist("D0", Pruefart::Setz), 249u);
        EXPECT_EQ(p.pin(10), Pegel::H) << "weiter mit dem Nennverhalten";
        const auto v = p.netz.verstoesse().at(0).erster;
        EXPECT_EQ(v.teil, "U");
        EXPECT_EQ(v.netz, "P2");
        EXPECT_EQ(v.soll, 250u);
        EXPECT_EQ(v.zeit, T0);
    }
    {
        Reg574 p; p.um(1, 1, T0); p.um(2, 1, T0 + 49); p.ruhe();
        EXPECT_EQ(p.befunde(), nur("D0", Pruefart::Halt));
    }
    {
        Reg574 p; p.um(1, 1, T0); p.um(2, 1, T0); p.ruhe();   // Daten im selben Schritt wie die Flanke
        EXPECT_EQ(p.befunde(), nur("D0", Pruefart::Halt));
        EXPECT_EQ(p.pin(10), Pegel::L) << "uebernommen wird der Wert von vorher";
    }
}

TEST(EmNetzZeit, ImpulsbreiteZaehlenUndAbschalten) {
    Reg574 p;
    p.um(1, 1, T0); p.um(1, 0, T0 + 160); p.ruhe();
    EXPECT_EQ(p.befunde(), Befunde{});
    p.um(1, 1, T0 + 1000); p.um(1, 0, T0 + 1159); p.um(1, 1, T0 + 2000); p.um(1, 0, T0 + 2100); p.ruhe();
    ASSERT_EQ(p.befunde(), nur("CLK", Pruefart::Puls));
    EXPECT_EQ(p.netz.anzahlVerstoesse(), 2u);
    EXPECT_EQ(p.netz.verstoesse()[0].anzahl, 2u);
    EXPECT_EQ(p.netz.verstoesse()[0].erster.ist, 159u);
    EXPECT_EQ(p.netz.verstoesse()[0].kleinstes, 100u);
    p.netz.loescheBefunde();
    p.netz.setzePruefungen(false);
    p.um(1, 1, T0 + 3000); p.um(1, 0, T0 + 3010); p.ruhe();
    EXPECT_EQ(p.netz.anzahlVerstoesse(), 0u);
}

TEST(EmNetzZeit, Latch573Pruefungen) {
    const auto lauf = [](uint64_t vor, uint64_t nach, uint64_t breite) {
        Platz p(18);
        p.netz.neu<Latch573>("U", p.n);
        p.stelle(0, 0); p.stelle(1, 0); p.stelle(2, 0);
        p.binde(k573);
        p.um(1, 1, T0); p.um(2, 1, T0 + breite - vor); p.um(1, 0, T0 + breite); p.um(2, 0, T0 + breite + nach);
        p.ruhe();
        return p.befunde();
    };
    EXPECT_EQ(lauf(35, 15, 40), Befunde{});
    EXPECT_EQ(lauf(34, 15, 100), nur("D0", Pruefart::Setz));
    EXPECT_EQ(lauf(35, 14, 100), nur("D0", Pruefart::Halt));
    EXPECT_EQ(lauf(35, 15, 39), nur("LE", Pruefart::Puls));
}

TEST(EmNetzZeit, Register273Ruecksetzimpuls) {
    for (const uint64_t breite : {180u, 179u}) {
        Platz p(18);
        p.netz.neu<Register8>("U", p.n, true);
        p.stelle(0, 1); p.stelle(1, 0);
        p.binde(k273);
        p.um(0, 0, T0); p.um(0, 1, T0 + breite); p.ruhe();
        EXPECT_EQ(p.befunde(), breite == 180 ? Befunde{} : nur("/MR", Pruefart::Puls));
    }
}

TEST(EmNetzZeit, Flipflop74Pruefungen) {
    const auto lauf = [](uint64_t vor, uint64_t nach, uint64_t takt, uint64_t reset) {
        Platz p(12);
        p.netz.neu<Flipflop74>("U", p.n);
        p.stelle(0, 1); p.stelle(1, 0); p.stelle(2, 0); p.stelle(3, 1);
        p.binde(k74);
        p.um(1, 1, T0 - vor); p.um(2, 1, T0); p.um(1, 0, T0 + nach); p.um(2, 0, T0 + takt);
        p.um(0, 0, T0 + 1000); p.um(0, 1, T0 + 1000 + reset);
        p.ruhe();
        return p.befunde();
    };
    EXPECT_EQ(lauf(35, 10, 50, 45), Befunde{});
    EXPECT_EQ(lauf(34, 10, 50, 45), nur("1D", Pruefart::Setz));
    EXPECT_EQ(lauf(35, 9, 50, 45), nur("1D", Pruefart::Halt));
    EXPECT_EQ(lauf(35, 10, 49, 45), nur("1C", Pruefart::Puls));
    EXPECT_EQ(lauf(35, 10, 50, 44), nur("/1R", Pruefart::Puls));
}

TEST(EmNetzZeit, Treiber646Pruefungen) {
    const auto lauf = [](uint64_t vor, uint64_t nach, uint64_t takt) {
        Platz p(22);
        p.netz.neu<Treiber646>("U", p.n);
        p.stelle(0, 1); p.stelle(4, 0); p.stelle(6, 0);
        p.binde(k646);
        p.um(6, 1, T0 - vor); p.um(4, 1, T0); p.um(6, 0, T0 + nach); p.um(4, 0, T0 + takt);
        p.ruhe();
        return p.befunde();
    };
    EXPECT_EQ(lauf(150, 50, 200), Befunde{});
    EXPECT_EQ(lauf(149, 50, 200), nur("A0", Pruefart::Setz));
    EXPECT_EQ(lauf(150, 49, 200), nur("A0", Pruefart::Halt));
    EXPECT_EQ(lauf(150, 50, 199), nur("CPAB", Pruefart::Puls));
}

// ─── GAL ─────────────────────────────────────────────────────────────────────
constexpr uint32_t P(int pin) { return 1u << pin; }
const GalTerm kImmer{0, 0, 0, 0};
const GalTerm kMux[] = {{P(2) | P(3), 0, 0, 0}, {P(4), P(2), 0, 0}};                       // 2&3 | /2&4
const GalTerm kMuxSicher[] = {{P(2) | P(3), 0, 0, 0}, {P(4), P(2), 0, 0}, {P(3) | P(4), 0, 0, 0}};
const GalTerm kD[] = {{P(5) | P(6), 0, 0, 0}};
const GalAusgang kAus[] = {{14, false, true, kImmer, kMux, 2}, {15, true, true, kImmer, kD, 1}};
const GalAusgang kAusSicher[] = {{14, false, true, kImmer, kMuxSicher, 3}, {15, true, true, kImmer, kD, 1}};
const GalProgramm kProg{"mux", kAus, 2, false, {}};
const GalProgramm kProgSicher{"sicher", kAusSicher, 2, false, {}};

/** Netze nach Pin: nr(pin).  Mit @p takt speist Ausgang 14 den Takt eines Registers. */
struct GalPlatz : Platz {
    static int nr(int pin) { return pin < 12 ? pin - 1 : pin - 2; }
    GalPlatz(const GalProgramm& prog, bool takt = false, Betriebsart art = Betriebsart::Lang) : Platz(22) {
        netz.neu<Gal22V10>("U", n, prog);
        if (takt) {
            std::vector<int> r;
            for (int i = 0; i < 18; ++i) r.push_back(i == 1 ? n[static_cast<size_t>(nr(14))] : netz.neuesNetz("R" + std::to_string(i)));
            netz.neu<Register8>("R", r, false);
            tab.teil("R", k574);
        }
        for (int pin = 1; pin <= 6; ++pin) stelle(nr(pin), pin >= 2 && pin != 5);
        for (int pin = 14; pin <= 15; ++pin) netz.loslassen(t[static_cast<size_t>(nr(pin))]);
        binde(kGal, art);
    }
};

TEST(EmNetzZeit, GalAnkunft) {
    for (const Betriebsart art : kBeide) {
        const bool lang = art == Betriebsart::Lang;
        GalPlatz p(kProg, false, art);
        p.um(GalPlatz::nr(3), 0, T0); p.ruhe();              // 14 = 2&3 faellt
        EXPECT_EQ(p.wechsel(GalPlatz::nr(14)), T0 + (lang ? 150 : 30));
        p.um(GalPlatz::nr(5), 1, T0 + 1000); p.um(GalPlatz::nr(1), 1, T0 + 2000); p.ruhe();
        EXPECT_EQ(p.pin(GalPlatz::nr(15)), Pegel::H);
        EXPECT_EQ(p.wechsel(GalPlatz::nr(15)), T0 + 2000 + (lang ? 80 : 20));
    }
}

TEST(EmNetzZeit, GalSetzzeitNurWennDerEingangZaehlt) {
    const auto lauf = [](int pin, uint64_t vor, int sechs) {
        GalPlatz p(kProg);
        p.stelle(GalPlatz::nr(6), sechs); p.ruhe();
        p.netz.laufe(T0 - 500);
        p.um(GalPlatz::nr(pin), 1, T0 - vor); p.um(GalPlatz::nr(1), 1, T0); p.ruhe();
        return p.befunde();
    };
    EXPECT_EQ(lauf(5, 100, 1), Befunde{});
    EXPECT_EQ(lauf(5, 99, 1), nur("5", Pruefart::Setz));
    EXPECT_EQ(lauf(5, 99, 0), Befunde{}) << "Term tot: Pin 6 ist L";
    GalPlatz p(kProg);
    p.um(GalPlatz::nr(1), 1, T0); p.um(GalPlatz::nr(1), 0, T0 + 79); p.ruhe();
    EXPECT_EQ(p.befunde(), nur("1", Pruefart::Puls));
}

TEST(EmNetzZeit, GalSchaltspitze) {
    const auto lauf = [](const GalProgramm& prog, bool takt) {
        GalPlatz p(prog, takt);
        p.um(GalPlatz::nr(2), 0, T0); p.ruhe();              // 2&3 geht aus, /2&4 an
        EXPECT_EQ(p.pin(GalPlatz::nr(14)), Pegel::H);
        return p.netz.spitzen();
    };
    const auto s = lauf(kProg, true);
    ASSERT_EQ(s.size(), 1u);
    EXPECT_EQ(s[0].teil, "U");
    EXPECT_EQ(s[0].pin, "14");
    EXPECT_EQ(s[0].zeit, T0);
    EXPECT_EQ(s[0].anzahl, 1u);
    EXPECT_TRUE(lauf(kProg, false).empty()) << "speist keinen Takt";
    EXPECT_TRUE(lauf(kProgSicher, true).empty()) << "Konsensusterm deckt den Wechsel";
}

// ─── U855 ────────────────────────────────────────────────────────────────────
TEST(EmNetzZeit, U855Daisy) {
    for (const Betriebsart art : kBeide) {
        Platz p(33);                                         // IEI 6, IEO 7
        p.netz.neu<U855>("U", p.n);
        for (int i = 0; i <= 5; ++i) p.stelle(i, 1);
        p.stelle(6, 0);
        p.binde(kPio, art);
        ASSERT_EQ(p.pin(7), Pegel::L);
        p.um(6, 1, T0); p.ruhe();
        EXPECT_EQ(p.pin(7), Pegel::H);
        EXPECT_EQ(p.wechsel(7), T0 + (art == Betriebsart::Lang ? 2200 : 1));
    }
}

// ─── Kern ────────────────────────────────────────────────────────────────────
/** ODER {a, b, y}: a braucht 50 Ticks, b nur 10. */
class Oder : public Baustein {
public:
    Oder(Netzwerk& n, std::string name, std::vector<int> netze) : Baustein(n, std::move(name), std::move(netze)) {
        eingang(0);
        eingang(1);
        ausgang(2, "Y");
    }
    void auswerten() override {
        const Pegel a = lies(0), b = lies(1);
        setze(2, a == Pegel::H || b == Pegel::H ? Pegel::H : a == Pegel::L && b == Pegel::L ? Pegel::L : Pegel::U);
    }
    void wege(std::vector<Weg>& w) const override {
        w.push_back({2, 0, "a"});
        w.push_back({2, 1, "b"});
    }
};
const std::vector<Zeitwert> kOder = {{"a", 50, 50}, {"b", 10, 10}};

struct OderPlatz : Platz {
    OderPlatz() : Platz(3) {
        netz.neu<Oder>("U", n);
        netz.loslassen(t[2]);
        stelle(0, 0); stelle(1, 0);
        binde(kOder);
    }
};

TEST(EmNetzZeit, KurzerImpulsKommtDurch) {
    OderPlatz p;
    p.um(0, 1, T0); p.um(0, 0, T0 + 3);                      // kuerzer als die Laufzeit
    EXPECT_EQ(p.bei(2, T0 + 49), Pegel::L);
    EXPECT_EQ(p.bei(2, T0 + 50), Pegel::H);
    EXPECT_EQ(p.bei(2, T0 + 53), Pegel::L);
    EXPECT_EQ(p.netz.zeit(), T0 + 53);
}

TEST(EmNetzZeit, UeberholenVerdraengtDieSpaetereAenderung) {
    Platz p(18);
    p.netz.neu<Treiber245>("U", p.n);
    p.stelle(0, 1); p.stelle(1, 0); p.stelle(2, 0);
    p.binde({{"pd", 100, 100}, {"ea", 60, 60}, {"er", 15, 15}});
    p.um(2, 1, T0);                                          // B0 = H waere bei T0+100 faellig
    p.um(1, 1, T0 + 10);                                     // das Abschalten ist frueher da
    EXPECT_EQ(p.bei(10, T0 + 24), Pegel::L);
    EXPECT_EQ(p.bei(10, T0 + 25), Pegel::U);
    EXPECT_EQ(p.bei(10, T0 + 200), Pegel::U) << "die verdraengte Aenderung darf nicht mehr kommen";
}

TEST(EmNetzZeit, VorgemerkteTreiberBleibenNebeneinander) {
    Netzwerk n;
    const int a = n.neuesNetz("A");
    const int t = n.neuerTreiber(a, "t");
    n.treibeUm(t, Pegel::H, Staerke::Stark, 100);
    n.treibeUm(t, Pegel::L, Staerke::Stark, 200);
    n.laufe(100);
    EXPECT_EQ(n.pegel(a), Pegel::H);
    n.laufe(150);
    EXPECT_EQ(n.zeit(), 150u);
    n.treibe(t, Pegel::H);                                   // sofort: verdraengt das Vorgemerkte
    n.beruhige();
    EXPECT_EQ(n.pegel(a), Pegel::H);
    n.laufe(300);
    EXPECT_EQ(n.pegel(a), Pegel::H);
}

TEST(EmNetzZeit, LastzuschlagNurAufDieGroessteZeit) {
    for (const Betriebsart art : kBeide) {
        Platz p(18);
        p.netz.neu<Treiber245>("U", p.n);
        p.stelle(0, 1); p.stelle(1, 0); p.stelle(2, 0);
        p.tab.netze.assign(18, {500, 7});                    // 50 pF = Datenblattlast, Leitung 0,7 ns
        p.tab.netze[10] = {800, 7};                          // B0: 30 pF darueber, 1 Tick je pF
        p.binde(k245, art);
        p.um(2, 1, T0); p.ruhe();
        EXPECT_EQ(p.wechsel(10), T0 + (art == Betriebsart::Lang ? 40 + 30 + 7 : 10));
    }
}

TEST(EmNetzZeit, ZufallReproduzierbarUndInDenGrenzen) {
    const auto zeiten = [](Betriebsart art, uint64_t start, uint64_t neu = 0) {
        Platz p(18);
        p.netz.neu<Treiber245>("U", p.n);
        p.stelle(0, 1); p.stelle(1, 0);
        for (int k = 0; k < 8; ++k) p.stelle(2 + k, 0);
        p.binde(k245, art, start);
        if (neu) p.netz.wuerfle(neu);
        std::vector<uint64_t> d;
        for (int k = 0; k < 8; ++k) p.um(2 + k, 1, T0);
        p.ruhe();
        for (int k = 0; k < 8; ++k) d.push_back(p.wechsel(10 + k) - T0);
        return d;
    };
    const auto a = zeiten(Betriebsart::Zufall, 1);
    EXPECT_EQ(a, zeiten(Betriebsart::Zufall, 1));
    EXPECT_NE(a, zeiten(Betriebsart::Zufall, 2));
    EXPECT_EQ(zeiten(Betriebsart::Zufall, 2), zeiten(Betriebsart::Zufall, 1, 2));
    for (const uint64_t d : a) EXPECT_TRUE(d >= 10 && d <= 40) << d;
    EXPECT_GT(std::set<uint64_t>(a.begin(), a.end()).size(), 2u) << "je Ausgang gewuerfelt";
    const auto e = zeiten(Betriebsart::Ecken, 1);
    EXPECT_EQ(std::set<uint64_t>(e.begin(), e.end()), (std::set<uint64_t>{10, 40}));
}

TEST(EmNetzZeit, FehlerUndUebersprungenePruefungen) {
    Platz p(18);
    p.netz.neu<Register8>("U", p.n, false);
    const auto meldung = [&](Tabelle& t) {
        try {
            p.netz.setzeZeiten(t.fertig(), Betriebsart::Lang);
        } catch (const std::runtime_error& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    p.ruhe();
    Tabelle leer, fremd, ohne, knapp;
    EXPECT_EQ(meldung(leer), "Zeittabelle: kein Bauteiltyp fuer U");
    fremd.teil("U", k574);
    fremd.teil("U999", k574);
    EXPECT_EQ(meldung(fremd), "Zeittabelle: unbekannter Bezeichner U999");
    ohne.teil("U", {{"co", 1, 2}, {"ea", 1, 2}});
    EXPECT_EQ(meldung(ohne), "Zeittabelle: U (U): Wert \"er\" fehlt");
    EXPECT_FALSE(p.netz.mitZeiten());
    knapp.teil("U", {{"co", 1, 2}, {"ea", 1, 2}, {"er", 1, 2}, {"su", 9, 9}});
    EXPECT_EQ(meldung(knapp), "");
    EXPECT_EQ(p.netz.uebersprungen(), (std::vector<std::string>{"U (U): h", "U (U): tw"}));
}

TEST(EmNetzZeit, UeberlappungsDauerUndTreiber) {
    Netzwerk n;
    const int a = n.neuesNetz("BD0");
    const int x = n.neuerTreiber(a, "x"), y = n.neuerTreiber(a, "y");
    Tabelle leer;
    n.setzeZeiten(leer.fertig(), Betriebsart::Lang);
    n.treibeUm(x, Pegel::L, Staerke::Stark, 10);
    n.treibeUm(y, Pegel::H, Staerke::Stark, 100);
    n.treibeUm(x, Pegel::U, Staerke::Keine, 170);
    n.treibeUm(x, Pegel::L, Staerke::Stark, 300);
    n.treibeUm(y, Pegel::U, Staerke::Keine, 320);
    n.treibeUm(y, Pegel::H, Staerke::Stark, 400);            // gleichzeitige Uebergabe zaehlt nicht
    n.treibeUm(x, Pegel::U, Staerke::Keine, 400);
    n.beruhige();
    const auto u = n.ueberlappungen();
    ASSERT_EQ(u.size(), 1u);
    EXPECT_EQ(u[0].netz, "BD0");
    EXPECT_EQ(u[0].dauer, 70u);
    EXPECT_EQ(u[0].zeit, 100u);
    EXPECT_EQ(u[0].anzahl, 2u);
    EXPECT_EQ(u[0].treiber, " x=0 y=1");
    n.treibeUm(x, Pegel::L, Staerke::Stark, 1000);
    n.laufe(1500);                                           // noch laufend
    EXPECT_EQ(n.ueberlappungen()[0].dauer, 500u);
}

}  // namespace
