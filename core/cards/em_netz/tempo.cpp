/**
 * @file tempo.cpp
 * @brief em_netz_werkzeug tempo: Buszyklen des U880 und des U8001 je Sekunde im Netzmodell (Entwurf 53 N2).
 *
 * Die Zyklen laufen ueber die Stecker- und CPU-Pins wie in der Python-Platinensimulation (mutos8k); nach jeder
 * Flanke wird eingeschwungen.  Ein U8001-Speicherzyklus hat drei CPU-Takte, ein CPU-Takt vier Takte des
 * Oszillators.  Gelesene Werte werden geprueft, damit nicht die Zeit fuer Unsinn gemessen wird.
 */
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "em1024_netz.gen.h"

namespace emnetz {
namespace {

struct Stecker {
    Platine p;
    int d[8], a[16], wr, rd, mreq, iorq, m1, reset, ad[16], sn[7], st[4], as, ds, zmreq, rw, ns, bw, busack, mo, osz;

    int pin(const char* ref, const std::string& nr) { return p.treiber(ref, nr); }
    void t(int id, int w) { if (id >= 0) p.netz.treibe(id, emnetz::pegel(w != 0)); }  // -1: Pin offen
    void loslassen(int id) { if (id >= 0) p.netz.loslassen(id); }
    void ruhe() { p.netz.beruhige(); }

    Stecker() {
        em1024::baue(p, {});
        static const char* const D[8] = {"C7", "A7", "C6", "A6", "C5", "A5", "C4", "A4"};
        for (int i = 0; i < 8; ++i) d[i] = pin("X1", D[i]);
        for (int i = 0; i < 16; ++i)
            a[i] = pin("X1", std::string(i % 2 ? "C" : "A") + std::to_string(i < 8 ? 19 - i / 2 : 18 - i / 2));
        wr = pin("X1", "A8"); rd = pin("X1", "C8"); mreq = pin("X1", "A9"); iorq = pin("X1", "C24");
        m1 = pin("X1", "A26"); reset = pin("X1", "A20");
        static const int AD[16] = {1, 38, 39, 40, 43, 41, 44, 45, 48, 2, 3, 4, 5, 6, 10, 9};
        static const int SN[7] = {26, 25, 37, 24, 42, 46, 47};
        static const int ST[4] = {23, 22, 21, 20};
        for (int i = 0; i < 16; ++i) ad[i] = pin("U401", std::to_string(AD[i]));
        for (int i = 0; i < 7; ++i) sn[i] = pin("U401", std::to_string(SN[i]));
        for (int i = 0; i < 4; ++i) st[i] = pin("U401", std::to_string(ST[i]));
        as = pin("U401", "34"); ds = pin("U401", "19"); zmreq = pin("U401", "18"); rw = pin("U401", "30");
        ns = pin("U401", "31"); bw = pin("U401", "32"); busack = pin("U401", "29"); mo = pin("U401", "17");
        osz = pin("U402", "8");
        p.einschalten();
        for (int id : {wr, rd, mreq, iorq, m1, reset}) t(id, 1);
        for (const char* x : {"A21", "A22", "A25"}) t(pin("X1", x), 1);       // TAKT, /IODI, /RFSH
        t(pin("X1", "C10"), 0);                                               // IEI
        ruhe();
        t(reset, 0); ruhe(); t(reset, 1); ruhe();
        t(m1, 0); ruhe(); t(m1, 1); ruhe();                                   // /M1 allein: PIO zuruecksetzen
        for (const auto& [tor, w] : {std::pair{0xA9, 0xFF}, {0xAB, 0xCF}, {0xAB, 0x80}, {0xAA, 0xCF}, {0xAA, 0xFF}})
            u880(iorq, tor, w);
        takt();
    }

    /// Ein Zyklus des U880; data < 0 = lesen.  @return gelesenes Byte, -1 = unbestimmt
    int u880(int req, int adr, int data) {
        for (int i = 0; i < 16; ++i) t(a[i], adr >> i & 1);
        ruhe();
        if (data >= 0)
            for (int i = 0; i < 8; ++i) t(d[i], data >> i & 1);
        ruhe();
        const int strobe = data >= 0 ? wr : rd;
        t(req, 0); t(strobe, 0); ruhe();
        static const char* const D[8] = {"C7", "A7", "C6", "A6", "C5", "A5", "C4", "A4"};
        int w = 0;
        if (data < 0) {
            for (int i = 0; i < 8; ++i) {
                const Pegel x = p.netz.pegel(dnetz[i] >= 0 ? dnetz[i] : (dnetz[i] = p.netzVon("X1", D[i])));
                if (x == Pegel::U) { w = -1; break; }
                w |= (x == Pegel::H) << i;
            }
        }
        t(strobe, 1); t(req, 1); ruhe();
        if (data >= 0) {
            for (int i = 0; i < 8; ++i) loslassen(d[i]);
            ruhe();
        }
        return w;
    }

    void takt() {
        for (int i = 0; i < 4; ++i) {
            t(osz, 1); ruhe();
            t(osz, 0); ruhe();
        }
    }

    /// Ein Zyklus des U8001 im Systembetrieb; data < 0 = lesen
    void z(int status, int seg, int adr, int data) {
        for (int i = 0; i < 4; ++i) t(st[i], status >> i & 1);
        for (int i = 0; i < 7; ++i) t(sn[i], seg >> i & 1);
        for (int i = 0; i < 16; ++i) t(ad[i], adr >> i & 1);
        t(rw, data < 0); t(ns, 0); t(bw, 0); t(ds, 1); t(zmreq, 1); t(as, 0); ruhe();
        t(as, 1); ruhe();
        t(zmreq, status < 8); ruhe();
        takt();
        for (int i = 0; i < 16; ++i) {
            if (data < 0) loslassen(ad[i]);
            else t(ad[i], data >> i & 1);
        }
        ruhe();
        takt();
        t(ds, 0); ruhe();
        gelesen = 0;
        if (data < 0 && status >= 8) {
            static const int AD[16] = {1, 38, 39, 40, 43, 41, 44, 45, 48, 2, 3, 4, 5, 6, 10, 9};
            for (int i = 0; i < 16; ++i) {
                if (adnetz[i] < 0) adnetz[i] = p.netzVon("U401", std::to_string(AD[i]));
                const Pegel x = p.netz.pegel(adnetz[i]);
                if (x == Pegel::U) { gelesen = -1; break; }
                gelesen |= (x == Pegel::H) << i;
            }
        }
        takt();
        t(ds, 1); ruhe();
        t(zmreq, 1); ruhe();
    }

    void start16() {
        for (int id : {busack, mo, ds, as, zmreq, rw}) t(id, 1);
        t(ns, 0); t(bw, 0);
        for (int id : st) t(id, 0);
        for (int id : sn) t(id, 0);
        for (int id : ad) t(id, 0);
        u880(iorq, 0xA9, 0xEB);
        for (int i = 0; i < 3; ++i) takt();
    }

    int gelesen = 0;
    int dnetz[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
    int adnetz[16] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
};

/// Zyklen je Sekunde; @p zyklus liefert false bei einem falschen Wert
template <class F>
bool miss(const char* name, Netzwerk& netz, F zyklus) {
    using Uhr = std::chrono::steady_clock;
    const auto anfang = Uhr::now();
    const uint64_t deltas = netz.deltas(), ausw = netz.auswertungen();
    uint64_t n = 0;
    double s = 0;
    do {
        for (int i = 0; i < 1000; ++i, ++n)
            if (!zyklus(static_cast<int>(n))) {
                std::printf("%s: falscher Wert in Zyklus %llu\n", name, static_cast<unsigned long long>(n));
                return false;
            }
        s = std::chrono::duration<double>(Uhr::now() - anfang).count();
    } while (s < 3.0);
    std::printf("%-22s %9.0f Zyklen/s  (%.0f Deltas, %.0f Bausteinauswertungen je Zyklus; %llu Zyklen)\n", name,
                static_cast<double>(n) / s, static_cast<double>(netz.deltas() - deltas) / static_cast<double>(n),
                static_cast<double>(netz.auswertungen() - ausw) / static_cast<double>(n), static_cast<unsigned long long>(n));
    return true;
}

}  // namespace

int tempo() {
    auto s = std::make_unique<Stecker>();
    // U880: Seite 4 auf Segment 0 oeffnen (Latch B0H, Attribut invertiert, PIO B)
    s->u880(s->iorq, 0xB0, 0);
    s->u880(s->iorq, 0x40AF, 0x0C);
    s->u880(s->iorq, 0xA9, 0xF8);
    bool gut = miss("U880 Speicher", s->p.netz, [&](int n) {
        const int adr = 0x4000 + (n / 2 & 0xFFF), w = (n / 2 * 7) & 0xFF;
        if (n % 2 == 0) { s->u880(s->mreq, adr, w); return true; }
        return s->u880(s->mreq, adr, -1) == w;
    });
    gut = miss("U880 E/A", s->p.netz, [&](int n) { return s->u880(s->iorq, n % 2 ? 0xAE : 0xAC, -1) >= -1; }) && gut;
    s->start16();
    s->z(2, 0, 0x80, 0x00E0);                              // A33: Segmentmodus 2
    gut = miss("U8001 Speicher", s->p.netz, [&](int n) {
        const int adr = (n / 2 * 2) & 0x7FFE, w = (n / 2 * 31) & 0xFFFF;
        s->z(8, 1, adr, n % 2 == 0 ? w : -1);
        return n % 2 == 0 || s->gelesen == w;
    }) && gut;
    gut = miss("U8001 Refresh", s->p.netz, [&](int n) { s->z(1, 0, n & 0x1FF, -1); return true; }) && gut;
    gut = miss("nur ein CPU-Takt", s->p.netz, [&](int) { s->takt(); return true; }) && gut;
    std::printf("Konflikte am Ende: %d\n", s->p.netz.anzahlKonflikte());
    return gut && !s->p.netz.anzahlKonflikte() ? 0 : 1;
}

}  // namespace emnetz
