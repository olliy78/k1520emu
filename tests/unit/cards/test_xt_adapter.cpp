/**
 * @file test_xt_adapter.cpp
 * @brief XT-Festplattenadapter (Entwurf 55 K9): Phasenautomat, jedes Kommando, Mehrsektor ueber
 *        Kopf-/Zylindergrenze, Fehler und Sense, unformatiert, Schreibschutz, Reset, Abbild.
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "core/cards/xt_adapter/xt_adapter.h"
#include "core/util/gzip_datei.h"
#include "tests/support/temp_path.h"

using k1520::XtAdapter;
using Phase = XtAdapter::Phase;

namespace {

constexpr uint16_t kZyl = 5;
constexpr uint8_t  kKoepfe = 4;

struct Datei {
    std::string pfad;
    explicit Datei(const std::string& name) : pfad(k1520test::tempPath(name)) { weg(); }
    ~Datei() { weg(); }
    void weg() { std::filesystem::remove(pfad); std::filesystem::remove(pfad + ".lock"); }
};

struct Karte {
    Datei d;
    XtAdapter x;
    explicit Karte(const std::string& name = "k1520_xt.img") : d(name) {
        std::string f;
        EXPECT_TRUE(XtAdapter::abbildAnlegen(d.pfad, {kZyl, kKoepfe}, &f)) << f;
        EXPECT_TRUE(x.abbildOeffnen(d.pfad, &f)) << f;
    }
    uint8_t stat() { return x.ioRead(0x41); }
    uint8_t lies() { return x.ioRead(0x40); }
    void schreib(uint8_t v) { x.ioWrite(0x40, v); }
    void waehle() { x.ioWrite(0x42, 0x55); }

    /// Auswahl + 6 Kommandobytes.
    void kommando(uint8_t op, uint16_t zyl = 0, uint8_t kopf = 0, uint8_t sektor = 0, uint8_t n = 0,
                  uint8_t ctl = 0x05, uint8_t lw = 0) {
        ASSERT_EQ(stat(), 0x00) << "nicht im Leerlauf vor " << int(op);
        waehle();
        const uint8_t k[6] = {op, uint8_t((lw << 5) | kopf), uint8_t(((zyl >> 2) & 0xC0) | sektor),
                              uint8_t(zyl), n, ctl};
        for (uint8_t b : k) { ASSERT_EQ(stat(), 0x0D); schreib(b); }
    }
    /// Ergebnisbyte lesen; Bit 1 = Fehler.
    uint8_t ergebnis() {
        for (int i = 0; i < 4 && stat() != 0x0F; ++i) {}
        EXPECT_EQ(stat(), 0x0F);
        return lies();
    }
    uint8_t befehl(uint8_t op, uint16_t zyl = 0, uint8_t kopf = 0, uint8_t sektor = 0, uint8_t n = 0,
                   uint8_t lw = 0) {
        kommando(op, zyl, kopf, sektor, n, 0x05, lw);
        return ergebnis();
    }
    /// Kommando 03: 4 Byte Sense + Ergebnis.
    std::vector<uint8_t> sense() {
        kommando(0x03);
        std::vector<uint8_t> s;
        for (int i = 0; i < 4; ++i) { EXPECT_EQ(stat(), 0x0B); s.push_back(lies()); }
        EXPECT_EQ(ergebnis(), 0);
        return s;
    }
    void puffer(uint8_t wert) {
        kommando(0x0F);
        for (int i = 0; i < 512; ++i) { ASSERT_EQ(stat(), 0x09); schreib(wert); }
        ASSERT_EQ(ergebnis(), 0);
    }
    void formatiere(uint8_t fuell = 0xE5) {
        puffer(fuell);
        ASSERT_EQ(befehl(0x04, 0, 0, 0, 3), 0);
    }
    /// Schreiben wie bioshd.mac: je Sektor REQ, C/D 0, 512 Byte ohne Abfrage, dann 3AH == 08H.
    uint8_t schreibe(uint16_t zyl, uint8_t kopf, uint8_t sektor, const std::vector<uint8_t>& daten) {
        kommando(0x0A, zyl, kopf, sektor, uint8_t(daten.size() / 512));
        for (size_t s = 0; s < daten.size() / 512; ++s) {
            if (stat() & 0x04) return ergebnis();            // Statusphase (Fehler)
            for (int i = 0; i < 512; ++i) schreib(daten[s * 512 + i]);
            EXPECT_EQ(stat() & 0x3A, 0x08) << "Sektor " << s << " nicht abgenommen";
        }
        return ergebnis();
    }
    /// Lesen wie bioshd.mac.
    uint8_t lese(uint16_t zyl, uint8_t kopf, uint8_t sektor, unsigned anzahl, std::vector<uint8_t>& daten) {
        daten.clear();
        kommando(0x08, zyl, kopf, sektor, uint8_t(anzahl));
        for (unsigned s = 0; s < anzahl; ++s) {
            if (stat() & 0x04) return ergebnis();
            for (int i = 0; i < 512; ++i) daten.push_back(lies());
            EXPECT_EQ(stat() & 0x3A, 0x0A) << "Sektor " << s << " nicht geliefert";
        }
        return ergebnis();
    }
};

std::vector<uint8_t> muster(unsigned sektoren, uint8_t saat = 1) {
    std::vector<uint8_t> v(sektoren * 512);
    for (size_t i = 0; i < v.size(); ++i) v[i] = uint8_t(i * 7 + (i >> 9) * 31 + saat);
    return v;
}

}  // namespace

TEST(XtAdapter, PhasenFolgeUndStatusbits) {
    Karte k;
    EXPECT_EQ(k.stat(), 0x00);
    k.schreib(0x00);                        // ohne Auswahl: verworfen
    EXPECT_EQ(k.x.phase(), Phase::Leerlauf);
    k.waehle();
    EXPECT_EQ(k.stat(), 0x0D);              // BUSY, C/D, REQ; I/O = 0
    for (int i = 0; i < 6; ++i) k.schreib(0);
    EXPECT_EQ(k.stat(), 0x0F);              // Ergebnis
    k.waehle();                             // Auswahl waehrend eines Kommandos: ohne Wirkung
    EXPECT_EQ(k.stat(), 0x0F);
    EXPECT_EQ(k.lies(), 0x00);
    EXPECT_EQ(k.stat(), 0x00);
    EXPECT_EQ(k.x.ioRead(0x42), 0xFF);
    EXPECT_EQ(k.x.ioRead(0x43), 0xFF);
    k.x.ioWrite(0x43, 0x03);                // DMA-/Interruptmaske: angenommen, DRQ/IRQ bleiben 0
    EXPECT_EQ(k.stat(), 0x00);
}

TEST(XtAdapter, DebugStatusSchaltetNichtFort) {
    Karte k;
    k.formatiere();
    k.kommando(0x0A, 0, 0, 0, 1);
    for (int i = 0; i < 512; ++i) k.schreib(1);
    EXPECT_EQ(k.x.status(), 0x08);
    EXPECT_EQ(k.x.status(), 0x08);
    EXPECT_EQ(k.stat(), 0x08);              // genau einmal sichtbar
    EXPECT_EQ(k.stat(), 0x0F);
}

TEST(XtAdapter, UnformatiertMeldetFehlerBisFormatiert) {
    Karte k;
    EXPECT_FALSE(k.x.spurFormatiert(0, 0));
    EXPECT_EQ(k.befehl(0x00), 0);           // bereit ist die Platte trotzdem
    std::vector<uint8_t> d;
    EXPECT_EQ(k.lese(0, 0, 0, 1, d), 0x02);
    EXPECT_TRUE(d.empty());
    std::vector<uint8_t> s = k.sense();
    EXPECT_EQ(s[0], 0x80 | XtAdapter::FC_SUCHFEHLER);
    EXPECT_EQ(k.schreibe(0, 0, 0, muster(1)), 0x02);
    EXPECT_EQ(k.befehl(0x05, 0, 0, 0, 1), 0x02);
    k.formatiere();
    EXPECT_TRUE(k.x.spurFormatiert(4, 3));
    EXPECT_EQ(k.lese(0, 0, 0, 1, d), 0);
    ASSERT_EQ(d.size(), 512u);
    EXPECT_EQ(d[0], 0xE5);
    EXPECT_EQ(d[511], 0xE5);
    EXPECT_EQ(k.befehl(0x05, 0, 0, 0, 0), 0);      // 256 Sektoren
}

TEST(XtAdapter, FormatAbSpurUndEinzelspur) {
    Karte k;
    k.puffer(0xE5);
    ASSERT_EQ(k.befehl(0x04, 3, 2, 0, 3), 0);
    EXPECT_FALSE(k.x.spurFormatiert(0, 0));
    EXPECT_FALSE(k.x.spurFormatiert(3, 1));
    EXPECT_TRUE(k.x.spurFormatiert(3, 2));
    EXPECT_TRUE(k.x.spurFormatiert(4, 3));
    std::vector<uint8_t> s = k.sense();
    EXPECT_EQ(s[3], kZyl) << "Sense nach Format: eine Spur hinter der letzten";
    ASSERT_EQ(k.befehl(0x06, 1, 1, 0, 1), 0);
    EXPECT_TRUE(k.x.spurFormatiert(1, 1));
    EXPECT_FALSE(k.x.spurFormatiert(1, 2));
    ASSERT_EQ(k.befehl(0x07, 1, 1, 0, 1), 0);      // schlechte Spur
    std::vector<uint8_t> d;
    EXPECT_EQ(k.lese(1, 1, 0, 1, d), 0x02);
    EXPECT_EQ(k.sense()[0] & 0x3F, XtAdapter::FC_SPUR_DEFEKT);
    EXPECT_EQ(k.befehl(0x04, 0, 0, 0, 17), 0x02);  // Interleave ausserhalb
    EXPECT_EQ(k.sense()[0] & 0x3F, XtAdapter::FC_KOMMANDO);
}

TEST(XtAdapter, MehrsektorUeberKopfUndZylinder) {
    Karte k;
    k.formatiere();
    const std::vector<uint8_t> w = muster(20);
    ASSERT_EQ(k.schreibe(1, 3, 10, w), 0);        // 7 Sektoren in (1,3), 13 ab (2,0)
    std::vector<uint8_t> r;
    ASSERT_EQ(k.lese(1, 3, 10, 20, r), 0);
    EXPECT_TRUE(r == w);
    ASSERT_EQ(k.lese(2, 0, 0, 1, r), 0);
    EXPECT_TRUE(std::equal(r.begin(), r.end(), w.begin() + 7 * 512)) << "Zylinderwechsel falsch";
    ASSERT_EQ(k.lese(1, 3, 16, 1, r), 0);
    EXPECT_TRUE(std::equal(r.begin(), r.end(), w.begin() + 6 * 512));
    // Lage im Rohabbild: (Zylinder*Koepfe + Kopf)*17 + Sektor.
    ASSERT_TRUE(k.x.flush());
    std::vector<uint8_t> img;
    ASSERT_TRUE(k1520::gzip::laden(k.d.pfad, img));
    ASSERT_EQ(img.size(), size_t(kZyl) * kKoepfe * 17 * 512);
    EXPECT_TRUE(std::equal(w.begin(), w.end(), img.begin() + ((1 * 4 + 3) * 17 + 10) * 512));
}

TEST(XtAdapter, SektorzaehlerHinterDemLetztenSektor) {
    Karte k;
    k.formatiere();
    std::vector<uint8_t> r;
    EXPECT_EQ(k.lese(kZyl - 1, kKoepfe - 1, 16, 2, r), 0x02);
    EXPECT_EQ(r.size(), 512u) << "der erste Sektor kommt noch";
    std::vector<uint8_t> s = k.sense();
    EXPECT_EQ(s[0], 0x80 | XtAdapter::FC_ADRESSE);
    EXPECT_EQ(s[1], 0);                          // Kopf 0
    EXPECT_EQ(s[3], kZyl);                       // Zylinder dahinter
    EXPECT_EQ(k.schreibe(kZyl - 1, kKoepfe - 1, 16, muster(2)), 0x02);
    EXPECT_EQ(k.sense()[0] & 0x3F, XtAdapter::FC_ADRESSE);
}

TEST(XtAdapter, FalscheAdressenUndKommandos) {
    Karte k;
    k.formatiere();
    for (auto& a : std::vector<std::vector<int>>{{kZyl, 0, 0}, {0, kKoepfe, 0}, {0, 0, 17}}) {
        std::vector<uint8_t> r;
        EXPECT_EQ(k.lese(a[0], a[1], a[2], 1, r), 0x02) << a[0] << "/" << a[1] << "/" << a[2];
        EXPECT_EQ(k.sense()[0] & 0x3F, XtAdapter::FC_ADRESSE);
    }
    EXPECT_EQ(k.befehl(0x0B, 2), 0);
    EXPECT_EQ(k.befehl(0x0B, 300), 0x02);        // Zylinder jenseits (Bits 8/9 im Sektorbyte)
    EXPECT_EQ(k.befehl(0x01), 0);
    for (uint8_t op : {0x02, 0x09, 0x10, 0xE0, 0xE4, 0xFF}) {
        EXPECT_EQ(k.befehl(op), 0x02) << int(op);
        EXPECT_EQ(k.sense()[0], XtAdapter::FC_KOMMANDO) << int(op);
    }
    // Sense bleibt bis zum naechsten Kommando, das nicht 03 ist.
    k.befehl(0xFF);
    EXPECT_EQ(k.sense()[0], XtAdapter::FC_KOMMANDO);
    EXPECT_EQ(k.sense()[0], XtAdapter::FC_KOMMANDO);
    EXPECT_EQ(k.befehl(0x00), 0);
    EXPECT_EQ(k.sense()[0], 0);
}

TEST(XtAdapter, LaufwerksdatenBegrenzenKoepfeUndZylinder) {
    Karte k;
    k.formatiere();
    k.kommando(0x0C);
    const uint8_t dc[8] = {0, 3, 2, 1, 0xC2, 1, 0xC2, 11};   // 3 Zylinder, 2 Koepfe
    for (uint8_t b : dc) { ASSERT_EQ(k.stat(), 0x09); k.schreib(b); }
    ASSERT_EQ(k.ergebnis(), 0);
    const std::vector<uint8_t> w = muster(2);
    ASSERT_EQ(k.schreibe(0, 1, 16, w), 0);       // laeuft bei 2 Koepfen auf (1,0,0)
    std::vector<uint8_t> r;
    ASSERT_EQ(k.lese(1, 0, 0, 1, r), 0);
    EXPECT_TRUE(std::equal(r.begin(), r.end(), w.begin() + 512));
    EXPECT_EQ(k.lese(0, 2, 0, 1, r), 0x02);
    EXPECT_EQ(k.lese(3, 0, 0, 1, r), 0x02);
    k.x.ioWrite(0x41, 0);                        // Reset: wieder die Geometrie der Platte
    EXPECT_EQ(k.lese(3, 3, 0, 1, r), 0);
}

TEST(XtAdapter, SektorpufferLesenUndEccLaenge) {
    Karte k;
    k.puffer(0x42);
    k.kommando(0x0E);
    for (int i = 0; i < 512; ++i) { ASSERT_EQ(k.stat(), 0x0B); ASSERT_EQ(k.lies(), 0x42); }
    EXPECT_EQ(k.ergebnis(), 0);
    k.kommando(0x0D);
    EXPECT_EQ(k.lies(), 0x00);
    EXPECT_EQ(k.ergebnis(), 0);
}

TEST(XtAdapter, OhnePlatteUndZweitesLaufwerk) {
    XtAdapter x;
    x.ioWrite(0x42, 0);
    for (uint8_t b : {0, 0, 0, 0, 0, 0}) x.ioWrite(0x40, b);
    EXPECT_EQ(x.ioRead(0x40), 0x02);
    EXPECT_EQ(x.fehlercode(), XtAdapter::FC_NICHT_BEREIT);
    Karte k;
    EXPECT_EQ(k.befehl(0x00, 0, 0, 0, 0, 1), 0x22);   // Laufwerk 1: nicht da, Nummer im Ergebnisbyte
    EXPECT_EQ(k.sense()[0] & 0x3F, XtAdapter::FC_NICHT_BEREIT);
}

TEST(XtAdapter, Schreibschutz) {
    Karte k;
    k.formatiere();
    k.x.setSchreibschutz(true);
    EXPECT_EQ(k.schreibe(0, 0, 0, muster(1)), 0x02);
    EXPECT_EQ(k.sense()[0] & 0x3F, XtAdapter::FC_SCHREIBFEHLER);
    EXPECT_EQ(k.befehl(0x04, 0, 0, 0, 3), 0x02);
    std::vector<uint8_t> r;
    ASSERT_EQ(k.lese(0, 0, 0, 1, r), 0);
    EXPECT_EQ(r[0], 0xE5) << "trotz Schreibschutz veraendert";
}

TEST(XtAdapter, ResetMittenImTransfer) {
    Karte k;
    k.formatiere();
    k.kommando(0x0A, 0, 0, 0, 3);
    for (int i = 0; i < 512; ++i) k.schreib(0x11);   // Sektor 0 vollstaendig
    k.stat();
    for (int i = 0; i < 100; ++i) k.schreib(0x22);   // Sektor 1 halb
    k.x.ioWrite(0x41, 0);
    EXPECT_EQ(k.stat(), 0x00);
    std::vector<uint8_t> r;
    ASSERT_EQ(k.lese(0, 0, 0, 2, r), 0);
    EXPECT_EQ(r[0], 0x11);
    EXPECT_EQ(r[512], 0xE5) << "halber Sektor darf nicht geschrieben sein";
}

TEST(XtAdapterAbbild, GepacktGesperrtUndWiederoeffnen) {
    Datei d("k1520_xt_gz.img.gz");
    std::string f;
    ASSERT_TRUE(XtAdapter::abbildAnlegen(d.pfad, {kZyl, kKoepfe}, &f)) << f;
    EXPECT_FALSE(XtAdapter::abbildAnlegen(d.pfad, {kZyl, kKoepfe}, &f)) << "nie ueberschreiben";
    const std::vector<uint8_t> w = muster(3, 9);
    {
        XtAdapter x;
        ASSERT_TRUE(x.abbildOeffnen(d.pfad, &f)) << f;
        EXPECT_EQ(x.geometrie().zylinder, kZyl);
        EXPECT_FALSE(x.spurFormatiert(0, 0));
        XtAdapter zweite;
        EXPECT_FALSE(zweite.abbildOeffnen(d.pfad, &f));
        EXPECT_NE(f.find("gesperrt"), std::string::npos) << f;
        for (uint8_t b : {0x0F, 0, 0, 0, 0, 0}) { if (x.status() == 0) x.ioWrite(0x42, 0); x.ioWrite(0x40, b); }
        for (int i = 0; i < 512; ++i) x.ioWrite(0x40, 0xE5);
        x.ioRead(0x41); x.ioRead(0x40);
        x.ioWrite(0x42, 0);
        for (uint8_t b : {0x04, 0, 0, 0, 3, 0}) x.ioWrite(0x40, b);
        x.ioRead(0x40);
        x.ioWrite(0x42, 0);
        for (uint8_t b : {0x0A, 1, 2, 3, 3, 0}) x.ioWrite(0x40, b);
        for (size_t s = 0; s < 3; ++s) {
            for (int i = 0; i < 512; ++i) x.ioWrite(0x40, w[s * 512 + i]);
            x.ioRead(0x41);
        }
        EXPECT_EQ(x.ioRead(0x40), 0x00);
    }                                               // Destruktor schreibt zurueck und gibt die Sperre frei
    EXPECT_FALSE(std::filesystem::exists(d.pfad + ".lock"));
    EXPECT_EQ(k1520::gzip::artVon(d.pfad), k1520::gzip::Art::Gzip);
    std::vector<uint8_t> img;
    ASSERT_TRUE(k1520::gzip::laden(d.pfad, img));
    EXPECT_TRUE(std::equal(w.begin(), w.end(), img.begin() + ((3 * 4 + 1) * 17 + 2) * 512));
    XtAdapter x;
    ASSERT_TRUE(x.abbildOeffnen(d.pfad, &f)) << f;
    EXPECT_TRUE(x.spurFormatiert(0, 0)) << "beschriebenes Abbild gilt als formatiert";
}

TEST(XtAdapterAbbild, VerzoegertZurueckgeschrieben) {
    Karte k;
    k.formatiere();
    k.x.flush();
    ASSERT_EQ(k.schreibe(0, 0, 0, muster(1, 3)), 0);
    std::vector<uint8_t> img;
    ASSERT_TRUE(k1520::gzip::laden(k.d.pfad, img));
    EXPECT_EQ(img[0], 0xE5) << "noch nicht in der Datei";
    k.x.takt(10'000'000);
    k.x.flush();                                   // wartet auf den Schreibfaden
    ASSERT_TRUE(k1520::gzip::laden(k.d.pfad, img));
    EXPECT_EQ(img[0], muster(1, 3)[0]);
}

TEST(XtAdapterAbbild, GeometrieMussPassen) {
    Datei d("k1520_xt_geo.img");
    std::string f;
    ASSERT_TRUE(XtAdapter::abbildAnlegen(d.pfad, {6, 2}, &f)) << f;
    XtAdapter x;
    EXPECT_TRUE(x.abbildOeffnen(d.pfad, {0, 2}, &f)) << f;
    EXPECT_EQ(x.geometrie().zylinder, 6);
    EXPECT_TRUE(x.abbildOeffnen(d.pfad, &f)) << f;       // 4 Koepfe: 3 Zylinder
    EXPECT_EQ(x.geometrie().zylinder, 3);
    EXPECT_FALSE(x.abbildOeffnen(d.pfad, {5, 4}, &f));
    EXPECT_FALSE(x.mediumVorhanden());
    EXPECT_FALSE(XtAdapter::abbildAnlegen(d.pfad + "x", {2000, 4}, &f));
    Datei e("k1520_xt_krumm.img");
    ASSERT_TRUE(k1520::AtaGeraet::abbildAnlegen(e.pfad, 100, &f));
    EXPECT_FALSE(x.abbildOeffnen(e.pfad, &f));
    EXPECT_NE(f.find("passt nicht"), std::string::npos) << f;
    EXPECT_FALSE(std::filesystem::exists(e.pfad + ".lock"));
}
