// WD1010 (Entwurf 55a, AP K12): je Kommando und Fehlerfall, nach dem Datenblatt WD1010-05.
#include "core/primitives/wd1010.h"

#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

using k1520::Wd1010;

namespace {

constexpr uint32_t HZ = 2'457'600;
constexpr uint64_t UMLAUF = HZ / 60;   // 3600 U/min

/// Laufwerk im Speicher: Spuren mit 17 Sektoren, Daten je (Zylinder, Kopf, Sektor).
struct Lw : Wd1010::Laufwerk {
    using DatenErg = Wd1010::DatenErgebnis;
    int  zyl = 0, kopf = 0, zylinder = 100;
    bool da = true, wf = false, spur0_defekt = false, schreibfehler_beim_schreiben = false;
    uint64_t seek_nachlauf = 0, seek_ende = 0;
    int  schritte = 0;
    std::map<int, std::vector<Wd1010::IdFeld>> spuren;            // fehlt = formatiert, "leer" = unformatiert
    std::map<uint32_t, std::vector<uint8_t>> daten;
    std::map<uint32_t, DatenErg> fehler;

    static uint32_t key(int z, int k, int s) { return uint32_t(z) << 16 | uint32_t(k) << 8 | uint32_t(s); }
    bool bereit() const override { return da; }
    bool schreibfehler() const override { return wf; }
    bool spur0() const override { return !spur0_defekt && zyl == 0; }
    bool seekFertig(uint64_t t) const override { return t >= seek_ende; }
    void schritt(bool ein, uint64_t t) override {
        zyl += ein ? 1 : -1;
        if (zyl < 0) zyl = 0;
        ++schritte;
        seek_ende = t + seek_nachlauf;
    }
    std::vector<Wd1010::IdFeld> kennfelder() const override {
        const auto it = spuren.find(zyl * 8 + kopf);
        if (it != spuren.end()) return it->second;
        std::vector<Wd1010::IdFeld> v(17);
        for (int i = 0; i < 17; ++i) v[size_t(i)] = {uint16_t(zyl), uint8_t(kopf), uint8_t(i), 1, false};
        return v;
    }
    DatenErg datenLesen(const Wd1010::IdFeld& id, uint8_t* p, int n) override {
        const auto f = fehler.find(key(zyl, kopf, id.sektor));
        if (f != fehler.end()) return f->second;
        auto& d = daten[key(zyl, kopf, id.sektor)];
        d.resize(1024, uint8_t(zyl * 7 + kopf * 3 + id.sektor));
        std::copy(d.begin(), d.begin() + n, p);
        return DatenErg::Ok;
    }
    bool datenSchreiben(const Wd1010::IdFeld& id, const uint8_t* p, int n) override {
        if (schreibfehler_beim_schreiben) return false;
        daten[key(zyl, kopf, id.sektor)].assign(p, p + n);
        return true;
    }
    bool formatieren(const std::vector<Wd1010::IdFeld>& s) override {
        spuren[zyl * 8 + kopf] = s;
        return !schreibfehler_beim_schreiben;
    }
};

struct Wd1010Test : ::testing::Test {
    Lw lw;
    Wd1010 wd;
    uint64_t t = 1000;
    void SetUp() override { wd.setzeLaufwerk(&lw); wd.takt(t); }
    void reg(int r, int v) { wd.schreiben(uint8_t(r), uint8_t(v)); }
    int  lies(int r) { return wd.lesen(uint8_t(r)); }
    void adresse(int zyl, int kopf, int sektor, int sdh_groesse = 0x20) {
        lw.kopf = kopf;                       // externes Latch
        reg(4, zyl & 0xFF); reg(5, zyl >> 8); reg(3, sektor); reg(6, sdh_groesse | kopf);
    }
    void kommando(int c) { reg(7, c); wd.takt(t); }
    void vergeht(uint64_t takte) { t += takte; wd.takt(t); }
    /// Bis BDRQ oder INTRQ, hoechstens @p max Takte; Rueckgabe: vergangene Takte.
    uint64_t warte(uint64_t max = 40 * UMLAUF) {
        const uint64_t a = t;
        while (!wd.bdrq() && !wd.intrq() && t - a < max) vergeht(100);
        return t - a;
    }
    uint64_t warteIntrq(uint64_t max = 40 * UMLAUF) {
        const uint64_t a = t;
        while (!wd.intrq() && t - a < max) vergeht(100);
        return t - a;
    }
    std::vector<uint8_t> holen(int n) {
        std::vector<uint8_t> v;
        for (int i = 0; i < n; ++i) v.push_back(wd.pufferLesen());
        return v;
    }
    void fuellen(int n, int wert) { for (int i = 0; i < n; ++i) wd.pufferSchreiben(uint8_t(wert)); }
};

// ─── Register ───────────────────────────────────────────────────────────────

TEST_F(Wd1010Test, GrundzustandBereitUndPositioniert) {
    EXPECT_EQ(lies(7), Wd1010::ST_RDY | Wd1010::ST_SC);
    EXPECT_EQ(lies(0), 0xFF) << "A2..A0 = 0 ist hochohmig";
    reg(1, 0x20); reg(2, 7); reg(3, 9); reg(4, 0x34); reg(5, 0xFF); reg(6, 0xA5);
    EXPECT_EQ(lies(2), 7);
    EXPECT_EQ(lies(3), 9);
    EXPECT_EQ(lies(4), 0x34);
    EXPECT_EQ(lies(5), 3) << "nur 10 Bit Zylinder";
    EXPECT_EQ(lies(6), 0xA5);
    EXPECT_EQ(lies(1), 0) << "Lesen von Register 1 ist das Fehlerregister, nicht die Vorkompensation";
    EXPECT_EQ(wd.sicht().vorkomp, 0x20);
}

TEST_F(Wd1010Test, UndefiniertesKommandoBrichtAb) {
    kommando(0x55);
    EXPECT_TRUE(wd.intrq());
    EXPECT_EQ(lies(7) & (Wd1010::ST_ERR | Wd1010::ST_CIP | Wd1010::ST_BSY), Wd1010::ST_ERR);
    EXPECT_EQ(lies(1), Wd1010::ER_AC);
    EXPECT_FALSE(wd.intrq()) << "Statuslesen loescht INTRQ";
    kommando(0x10);
    warteIntrq();
    EXPECT_EQ(lies(1), 0) << "neues Kommando loescht die Fehler";
}

TEST_F(Wd1010Test, NichtBereitUndSchreibfehlerBrechenAb) {
    lw.da = false;
    kommando(0x20);
    EXPECT_TRUE(wd.intrq());
    EXPECT_EQ(lies(1), Wd1010::ER_AC);
    EXPECT_EQ(lies(7) & Wd1010::ST_RDY, 0);
    lw.da = true;
    lw.wf = true;
    kommando(0x10);
    EXPECT_EQ(lies(1), Wd1010::ER_AC);
    EXPECT_EQ(lies(7) & Wd1010::ST_WF, Wd1010::ST_WF);
}

TEST_F(Wd1010Test, BereitschaftsVerlustWaehrendDesKommandos) {
    adresse(50, 0, 0);
    kommando(0x7F);
    vergeht(100);
    lw.da = false;
    vergeht(100);
    EXPECT_TRUE(wd.intrq());
    EXPECT_EQ(lies(1), Wd1010::ER_AC);
}

TEST_F(Wd1010Test, WaehrendCipWirdDasKommandoIgnoriertUndJedesRegisterIstDerStatus) {
    adresse(50, 0, 0);
    kommando(0x7F);                       // Seek, langsamste Rate
    EXPECT_NE(lies(2) & Wd1010::ST_CIP, 0);
    reg(2, 3);
    kommando(0x20);
    EXPECT_EQ(wd.sicht().befehl, 0x7F);
    EXPECT_EQ(wd.sicht().anzahl, 0);
    warteIntrq();
    EXPECT_EQ(lw.zyl, 50);
}

TEST_F(Wd1010Test, MasterResetBrichtAbUndLaesstDieRegister) {
    adresse(20, 1, 3);
    kommando(0x20);
    wd.reset();
    EXPECT_EQ(lies(7), Wd1010::ST_RDY | Wd1010::ST_SC);
    EXPECT_EQ(lies(3), 3);
    EXPECT_FALSE(wd.bdrq());
}

// ─── Restore / Seek ─────────────────────────────────────────────────────────

TEST_F(Wd1010Test, RestoreFaehrtAufSpurNull) {
    lw.zyl = 12;
    kommando(0x10);
    warteIntrq();
    EXPECT_EQ(lw.zyl, 0);
    EXPECT_EQ(lw.schritte, 12);
    EXPECT_EQ(wd.sicht().position, 0);
    EXPECT_EQ(lies(7) & Wd1010::ST_ERR, 0);
}

TEST_F(Wd1010Test, RestoreOhneSpurNullMeldetTk000Nach1024Schritten) {
    lw.spur0_defekt = true;
    kommando(0x10);
    warteIntrq();
    EXPECT_EQ(lw.schritte, 1024);
    EXPECT_EQ(lies(1), Wd1010::ER_TK0);
}

TEST_F(Wd1010Test, SeekZaehltSchritteInBeideRichtungenMitDerRate) {
    adresse(10, 0, 0);
    kommando(0x72);                       // Rate 2 = 1,0 ms
    const uint64_t dauer = warteIntrq();
    EXPECT_EQ(lw.zyl, 10);
    EXPECT_GE(dauer, 10 * (HZ / 1000));
    EXPECT_LT(dauer, 11 * (HZ / 1000) + 200);
    adresse(4, 0, 0);
    kommando(0x70);                       // 35 us
    EXPECT_LT(warteIntrq(), HZ / 1000);
    EXPECT_EQ(lw.zyl, 4);
    EXPECT_EQ(wd.sicht().position, 4);
}

TEST_F(Wd1010Test, SeekEndetOhneAufSeekCompleteZuWarten) {
    lw.seek_nachlauf = HZ;                // SC kommt erst nach 1 s
    adresse(2, 0, 0);
    kommando(0x70);
    EXPECT_LT(warteIntrq(), HZ / 100);
    EXPECT_EQ(lies(7) & Wd1010::ST_SC, 0);
}

// ─── Read Sector ────────────────────────────────────────────────────────────

TEST_F(Wd1010Test, LesenEinSektorMitInterruptBeiBdrq) {
    adresse(3, 2, 5);
    kommando(0x20);                       // I = 0
    warte();
    EXPECT_TRUE(wd.bdrq());
    EXPECT_TRUE(wd.intrq()) << "I = 0: INTRQ zusammen mit BDRQ";
    EXPECT_EQ(lw.zyl, 3) << "Implied Seek";
    const int s = lies(7);
    EXPECT_EQ(s & Wd1010::ST_BSY, 0) << "BSY faellt, wenn der Puffer gefuellt ist";
    EXPECT_NE(s & Wd1010::ST_DRQ, 0);
    const auto d = holen(512);
    EXPECT_EQ(d[0], uint8_t(3 * 7 + 2 * 3 + 5));
    EXPECT_FALSE(wd.bdrq());
    EXPECT_FALSE(wd.intrq()) << "kein zweiter Interrupt";
    EXPECT_EQ(lies(7) & (Wd1010::ST_CIP | Wd1010::ST_DRQ), 0);
    EXPECT_EQ(lies(3), 5) << "Einzelsektor: die Sektornummer bleibt";
}

TEST_F(Wd1010Test, LesenMitInterruptAmEnde) {
    adresse(0, 0, 1);
    kommando(0x28);
    warte();
    EXPECT_TRUE(wd.bdrq());
    EXPECT_FALSE(wd.intrq());
    holen(512);
    EXPECT_TRUE(wd.intrq());
}

TEST_F(Wd1010Test, MehrfachLesenZaehltAnzahlUndSektorAuchBeimLetzten) {
    adresse(1, 1, 15);
    reg(2, 2);
    kommando(0x2C);
    warte();
    auto d = holen(512);
    EXPECT_FALSE(wd.intrq());
    EXPECT_NE(lies(7) & Wd1010::ST_BSY, 0);
    warte();
    auto e = holen(512);
    EXPECT_TRUE(wd.intrq());
    EXPECT_EQ(d[0], uint8_t(7 + 3 + 15));
    EXPECT_EQ(e[0], uint8_t(7 + 3 + 16));
    EXPECT_EQ(lies(2), 0);
    EXPECT_EQ(lies(3), 17) << "das BIOS erkennt daran das Spurende";
}

TEST_F(Wd1010Test, SektorgroessenAusDemSdh) {
    for (const auto& [code, bytes] : {std::pair<int, int>{0, 256}, {1, 512}, {2, 1024}, {3, 128}}) {
        std::vector<Wd1010::IdFeld> s = {{0, 0, 0, uint8_t(code), false}};
        lw.spuren[0] = s;
        adresse(0, 0, 0, code << 5);
        kommando(0x20);
        warte();
        holen(bytes - 1);
        EXPECT_TRUE(wd.bdrq()) << bytes;
        holen(1);
        EXPECT_FALSE(wd.bdrq()) << bytes;
    }
}

void idNichtGefunden(Wd1010Test& w, int befehl) {
    w.kommando(befehl);
    w.warte();
    EXPECT_NE(w.lies(7) & Wd1010::ST_ERR, 0);
    if (w.wd.bdrq()) w.holen(512);        // "simulated completion"
    EXPECT_EQ(w.lies(1), Wd1010::ER_ID);
    EXPECT_EQ(w.lies(7) & Wd1010::ST_CIP, 0);
}

TEST_F(Wd1010Test, KennfeldNichtGefunden) {
    adresse(0, 0, 17);                    // Sektor gibt es nicht
    idNichtGefunden(*this, 0x20);
    adresse(0, 0, 0, 0x00);               // falsche Groesse
    idNichtGefunden(*this, 0x20);
    adresse(0, 2, 0);
    lw.kopf = 3;                          // Latch waehlt einen anderen Kopf als SDH
    idNichtGefunden(*this, 0x20);
    lw.spuren[0] = {};                    // unformatiert
    adresse(0, 0, 0);
    idNichtGefunden(*this, 0x20);
}

TEST_F(Wd1010Test, ZeitBisZumFehlerHaengtAmTBit) {
    lw.spuren[0] = {};
    adresse(0, 0, 0);
    kommando(0x21);                       // T = 1: zwei Umlaeufe
    const uint64_t kurz = warte();
    holen(512);
    kommando(0x20);
    const uint64_t lang = warte();
    EXPECT_NEAR(double(kurz), 2.0 * UMLAUF, 200);
    EXPECT_NEAR(double(lang), 10.0 * UMLAUF, 200);
}

TEST_F(Wd1010Test, DatenfehlerBadBlockUndFehlendeMarke) {
    lw.fehler[Lw::key(0, 0, 1)] = Wd1010::DatenErgebnis::CrcFehler;
    lw.fehler[Lw::key(0, 0, 2)] = Wd1010::DatenErgebnis::KeineMarke;
    for (const auto& [sektor, er] : {std::pair<int, int>{1, Wd1010::ER_CRC}, {2, Wd1010::ER_DM}}) {
        adresse(0, 0, sektor);
        kommando(0x2C);
        warte();
        EXPECT_EQ(lies(1), wd.status()) << "waehrend CIP liefert Register 1 den Status";
        holen(512);
        EXPECT_TRUE(wd.intrq());
        EXPECT_EQ(lies(1), er);
        EXPECT_NE(lies(7) & Wd1010::ST_ERR, 0);
    }
    lw.spuren[0] = {{0, 0, 3, 1, true}};
    adresse(0, 0, 3);
    kommando(0x20);
    warte();
    holen(512);
    EXPECT_EQ(lies(1), Wd1010::ER_BB);
}

TEST_F(Wd1010Test, SektorDauertSeineZeit) {
    adresse(0, 0, 8);
    kommando(0x20);
    const uint64_t d = warte();
    // Sektor 8 von 17 beginnt bei 8/17 Umlauf (gemessen ab der Drehlage), Datenfeld 512 Byte bei 5 Mbit/s
    const uint64_t daten = 512ull * 8 * HZ / 5'000'000;
    EXPECT_LE(d, UMLAUF + daten + 200);
    EXPECT_GE(d, daten);
}

// ─── Write Sector ───────────────────────────────────────────────────────────

TEST_F(Wd1010Test, SchreibenVerlangtErstDenPuffer) {
    adresse(5, 1, 4);
    kommando(0x30);
    warte();
    EXPECT_TRUE(wd.bdrq());
    EXPECT_FALSE(wd.intrq());
    EXPECT_EQ(lw.zyl, 5);
    fuellen(511, 0xAB);
    vergeht(20 * UMLAUF);
    EXPECT_TRUE(wd.bdrq()) << "ohne BRDY passiert nichts";
    fuellen(1, 0xAB);
    warteIntrq();
    EXPECT_EQ(lies(7) & (Wd1010::ST_ERR | Wd1010::ST_CIP), 0);
    ASSERT_EQ(lw.daten[Lw::key(5, 1, 4)].size(), 512u);
    EXPECT_EQ(lw.daten[Lw::key(5, 1, 4)][511], 0xAB);
    EXPECT_EQ(lies(3), 4);
}

TEST_F(Wd1010Test, MehrfachSchreibenFordertJeSektorEinenPuffer) {
    adresse(0, 0, 16);
    reg(2, 2);
    lw.spuren[0] = {{0, 0, 16, 1, false}, {0, 0, 17, 1, false}};
    kommando(0x34);
    warte();
    fuellen(512, 1);
    warte();
    EXPECT_TRUE(wd.bdrq());
    EXPECT_FALSE(wd.intrq());
    fuellen(512, 2);
    warteIntrq();
    ASSERT_EQ(lw.daten[Lw::key(0, 0, 17)].size(), 512u);
    EXPECT_EQ(lw.daten[Lw::key(0, 0, 16)][0], 1);
    EXPECT_EQ(lw.daten[Lw::key(0, 0, 17)][0], 2);
    EXPECT_EQ(lies(3), 18);
    EXPECT_EQ(lies(2), 0);
}

TEST_F(Wd1010Test, SchreibfehlerKennfeldBadBlockUndGate) {
    adresse(0, 0, 40);
    kommando(0x30);
    warte();
    fuellen(512, 0);
    warteIntrq();
    EXPECT_EQ(lies(1), Wd1010::ER_ID);
    lw.spuren[0] = {{0, 0, 2, 1, true}};
    adresse(0, 0, 2);
    kommando(0x30);
    warte();
    fuellen(512, 0);
    warteIntrq();
    EXPECT_EQ(lies(1), Wd1010::ER_BB);
    lw.spuren.clear();
    lw.schreibfehler_beim_schreiben = true;
    adresse(0, 0, 2);
    kommando(0x30);
    warte();
    fuellen(512, 0);
    warteIntrq();
    EXPECT_EQ(lies(1), Wd1010::ER_AC);
}

TEST_F(Wd1010Test, BrdyVonAussenBeendetDiePufferphase) {
    adresse(0, 0, 0);
    kommando(0x20);
    warte();
    wd.brdy();                            // Latch der Karte
    EXPECT_FALSE(wd.bdrq());
    EXPECT_EQ(lies(7) & Wd1010::ST_DRQ, 0);
    EXPECT_EQ(wd.pufferLesen(), uint8_t(0)) << "Zaehler steht wieder am Anfang";
}

// ─── Scan ID / Write Format ─────────────────────────────────────────────────

TEST_F(Wd1010Test, ScanIdUebernimmtDasKennfeld) {
    lw.zyl = 9;
    lw.spuren[9 * 8 + 2] = {{9, 2, 11, 2, false}};
    lw.kopf = 2;
    reg(6, 0x88);
    kommando(0x40);
    warteIntrq();
    EXPECT_EQ(lies(3), 11);
    EXPECT_EQ(lies(4), 9);
    EXPECT_EQ(lies(6) & 0x67, (2 << 5) | 2);
    EXPECT_EQ(wd.sicht().position, 9);
    EXPECT_EQ(lies(7) & Wd1010::ST_ERR, 0);
}

TEST_F(Wd1010Test, ScanIdAufLeererSpurUndBadBlock) {
    lw.spuren[0] = {};
    kommando(0x40);
    warteIntrq();
    EXPECT_EQ(lies(1), Wd1010::ER_ID);
    lw.spuren[0] = {{0, 0, 1, 1, true}};
    kommando(0x40);
    warteIntrq();
    EXPECT_EQ(lies(1), Wd1010::ER_BB);
}

TEST_F(Wd1010Test, WriteFormatSchreibtDieFolgeAusDemPuffer) {
    adresse(4, 1, 30);                    // Sektorregister = Gap 3
    reg(2, 3);
    kommando(0x50);
    warte();
    EXPECT_TRUE(wd.bdrq());
    const uint8_t tabelle[] = {0x00, 0, 0x80, 2, 0x00, 1};
    for (uint8_t b : tabelle) wd.pufferSchreiben(b);
    fuellen(512 - 6, 0xFF);
    const uint64_t d = warteIntrq();
    EXPECT_GE(d, UMLAUF) << "eine ganze Umdrehung ab Index";
    const auto& s = lw.spuren[4 * 8 + 1];
    ASSERT_EQ(s.size(), 3u);
    EXPECT_EQ(s[0].sektor, 0); EXPECT_FALSE(s[0].defekt);
    EXPECT_EQ(s[1].sektor, 2); EXPECT_TRUE(s[1].defekt);
    EXPECT_EQ(s[2].sektor, 1);
    EXPECT_EQ(s[0].zylinder, 4);
    EXPECT_EQ(s[0].kopf, 1);
    EXPECT_EQ(s[0].groesse, 1);
    EXPECT_EQ(lies(7) & (Wd1010::ST_ERR | Wd1010::ST_CIP), 0);
}

}  // namespace
