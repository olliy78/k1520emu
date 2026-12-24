#include "adapter.h"

#include "em1024_netz.gen.h"

namespace emnetz {
namespace {
// Stecker nach TGL 37271/01 Tabelle 11, U8001 nach dem Zilog-Handbuch (wie in der Python-Simulation).
const char* const kD[8] = {"C7", "A7", "C6", "A6", "C5", "A5", "C4", "A4"};
const int kAD[16] = {1, 38, 39, 40, 43, 41, 44, 45, 48, 2, 3, 4, 5, 6, 10, 9};
const int kSN[7] = {26, 25, 37, 24, 42, 46, 47};
const int kST[4] = {23, 22, 21, 20};
}  // namespace

void Adapter::netzEin() {
    zeitWeg();                                     // Hochlaufen und Ruhe wie ohne Zeiten
    p_ = std::make_unique<Platine>();
    em1024::baue(*p_, {});
    Platine& p = *p_;
    latch_ = opt_.snLatch;
    if (latch_) baueSnLatch();
    for (int i = 0; i < 8; ++i) s_.d[i] = p.treiber("X1", kD[i]);
    for (int i = 0; i < 16; ++i)
        s_.a[i] = p.treiber("X1", std::string(i % 2 ? "C" : "A") + std::to_string(i < 8 ? 19 - i / 2 : 18 - i / 2));
    s_.wr = p.treiber("X1", "A8"); s_.rd = p.treiber("X1", "C8"); s_.mreq = p.treiber("X1", "A9");
    s_.iorq = p.treiber("X1", "C24"); s_.m1 = p.treiber("X1", "A26"); s_.reset = p.treiber("X1", "A20");
    s_.iei = p.treiber("X1", "C10");
    for (int i = 0; i < 16; ++i) s_.ad[i] = p.treiber("U401", std::to_string(kAD[i]));
    for (int i = 0; i < 7; ++i) {
        const int q = !latch_ ? -1 : i < 4 ? i : i == 6 ? 4 : -1;
        s_.sn[i] = q < 0 ? p.treiber("U401", std::to_string(kSN[i]))
                         : p.netz.neuerTreiber(sn_d_[q], "U401.SN" + std::to_string(i));
    }
    for (int i = 0; i < 4; ++i) s_.st[i] = p.treiber("U401", std::to_string(kST[i]));
    s_.as = p.treiber("U401", "34"); s_.ds = p.treiber("U401", "19"); s_.zmreq = p.treiber("U401", "18");
    s_.rw = p.treiber("U401", "30"); s_.ns = p.treiber("U401", "31"); s_.bw = p.treiber("U401", "32");
    s_.busack = p.treiber("U401", "29"); s_.mo = p.treiber("U401", "17");
    s_.osz = p.treiber("U402", "8");
    for (int i = 0; i < 8; ++i) s_.dnetz[i] = p.netzVon("X1", kD[i]);
    s_.memdinetz = p.netzVon("X1", "C9");
    s_.rdynetz = p.netzVon("X1", "C25");
    s_.waitnetz = p.netzVon("U401", "28");
    for (int i = 0; i < 16; ++i) s_.adnetz[i] = p.netzVon("U401", std::to_string(kAD[i]));
    schwingt_ = false;
    busack_ = false;
    mo_ = true;                                    // µ0 inaktiv
    normal_ = false;
    p.einschalten();
    for (int id : {s_.wr, s_.rd, s_.mreq, s_.iorq, s_.m1, s_.reset}) setze(id, true);
    for (const char* x : {"A21", "A22", "A25"}) setze(p.treiber("X1", x), true);   // TAKT, /IODI, /RFSH
    setze(s_.iei, false);                          // /IEI: PIO freigegeben
    cpuRuhe();
    ruhe();
    if (latch_) {                                  // wie die CPU im Hochlauf: ein /AS-Impuls fuellt den Latch
        setze(s_.as, false); ruhe();
        setze(s_.as, true); ruhe();
    }
    reset();
    takte(1);
    if (opt_.an) {
        zeitAn();
        const bool p = pruefen_;
        pruefungen(false);                         // waehrend /RESET nicht pruefen
        reset();
        nachlauf();
        pruefungen(p);
    }
}

void Adapter::reset() {
    if (z_) {
        const uint64_t t = jetzt() + 100, tc = 4070;
        um(s_.reset, 0, t);
        um(s_.reset, 1, t + 3 * tc);
        um(s_.m1, 0, t + 4 * tc);                  // /M1 allein setzt die PIO zurueck
        um(s_.m1, 1, t + 5 * tc);
        p_->netz.laufe(t + 6 * tc);
        return;
    }
    setze(s_.reset, false); ruhe();
    setze(s_.reset, true); ruhe();
    setze(s_.m1, false); ruhe();                   // /M1 allein setzt die PIO zurueck
    setze(s_.m1, true); ruhe();
}

Wert Adapter::lies(const int* netze, int n) const {
    Wert w;
    for (int i = 0; i < n; ++i) {
        const Pegel x = netze[i] < 0 ? Pegel::U : p_->netz.pegel(netze[i]);
        if (x == Pegel::U) continue;
        w.bekannt |= uint16_t(1u << i);
        if (x == Pegel::H) w.daten |= uint16_t(1u << i);
    }
    return w;
}

Abtastung Adapter::u880(bool ea, bool schreiben, uint16_t adr, uint8_t data) {
    if (z_) {
        Ablauf a = planeU880(jetzt() + 1, ea, schreiben, adr, data);
        fahre({&a});
        return *a.ergebnis;
    }
    for (int i = 0; i < 16; ++i) setze(s_.a[i], adr >> i & 1);
    ruhe();
    if (schreiben) {
        for (int i = 0; i < 8; ++i) setze(s_.d[i], data >> i & 1);
        ruhe();
    }
    const int req = ea ? s_.iorq : s_.mreq, strobe = schreiben ? s_.wr : s_.rd;
    setze(req, false); setze(strobe, false); ruhe();
    Abtastung a;
    a.wert = lies(s_.dnetz, 8);
    a.memdi = pegelVon(s_.memdinetz);
    a.rdy = pegelVon(s_.rdynetz);
    setze(strobe, true); setze(req, true); ruhe();
    if (schreiben) {
        for (int i = 0; i < 8; ++i) frei(s_.d[i]);
        ruhe();
    }
    return a;
}

void Adapter::m1() {
    if (z_) {
        Ablauf a = planeHolen(jetzt() + 1, -1);
        fahre({&a});
        return;
    }
    // Mit /RD: /M1 allein hiesse Ruecksetzen der PIO.  Der Datenbus bleibt frei (Befehlsbyte unbekannt).
    setze(s_.m1, false); ruhe();
    setze(s_.rd, false); ruhe();
    setze(s_.rd, true); ruhe();
    setze(s_.m1, true); ruhe();
}

void Adapter::reti() {
    if (z_) {
        for (const int b : {0xED, 0x4D}) {
            Ablauf a = planeHolen(jetzt() + 1, b);
            fahre({&a});
        }
        return;
    }
    for (const uint8_t b : {0xED, 0x4D}) {
        setze(s_.m1, false); ruhe();
        for (int i = 0; i < 8; ++i) setze(s_.d[i], b >> i & 1);
        setze(s_.rd, false); ruhe();
        setze(s_.rd, true); setze(s_.m1, true); ruhe();
        for (int i = 0; i < 8; ++i) frei(s_.d[i]);
        ruhe();
    }
}

Wert Adapter::quittung() {
    if (z_) {
        Ablauf a = planeQuittung(jetzt() + 1);
        fahre({&a});
        return a.ergebnis->wert;
    }
    setze(s_.m1, false); ruhe();
    setze(s_.iorq, false); ruhe();
    const Wert w = lies(s_.dnetz, 8);
    setze(s_.iorq, true); ruhe();
    setze(s_.m1, true); ruhe();
    return w;
}

void Adapter::iei(bool iei) {
    if (z_ && pegelVon(p_->netzVon("X1", "C10")) == emnetz::pegel(!iei)) return;   // nachlauf() braeche den Anschluss
    setze(s_.iei, !iei);
    ruhe();
}

void Adapter::takte(int n) {
    if (z_) {
        const uint64_t bis = jetzt() + uint64_t(n) * 2500;
        planeOsz(bis);
        p_->netz.laufe(bis);
        return;
    }
    for (int t = 0; t < n; ++t)
        for (int i = 0; i < 4; ++i) {
            setze(s_.osz, true); ruhe();
            setze(s_.osz, false); ruhe();
        }
}

void Adapter::cpuRuhe() {
    setze(s_.busack, !busack_);
    setze(s_.mo, mo_);
    if (busack_) {                                 // der U8001 hat den Bus abgegeben
        for (int id : s_.ad) frei(id);
        for (int id : s_.sn) frei(id);
        for (int id : s_.st) frei(id);
        for (int id : {s_.as, s_.ds, s_.zmreq, s_.rw, s_.ns, s_.bw}) frei(id);
        return;
    }
    for (int id : {s_.as, s_.ds, s_.zmreq, s_.rw}) setze(id, true);
    setze(s_.ns, normal_);
    setze(s_.bw, false);
    for (int id : s_.st) setze(id, false);
    for (int id : s_.sn) setze(id, false);
    for (int id : s_.ad) frei(id);
}

void Adapter::cpuPins(bool mo, bool busack, bool normal) {
    // µ0 am Pin ist aktiv L
    if (!mo == mo_ && busack == busack_ && normal == normal_) return;
    const bool nurNs = !mo == mo_ && busack == busack_;
    mo_ = !mo;
    busack_ = busack;
    normal_ = normal;
    if (z_ && nurNs) {                             // die uebrigen Ausgaenge bleiben, wie sie sind
        if (!busack_) setze(s_.ns, normal_);
        return;
    }
    cpuRuhe();
    ruhe();
}

Abtastung Adapter::z8k(const Z8kBusCycle& c, bool schreiben, uint16_t wert, const Z8kBusCycle* naechster) {
    if (z_) {
        Ablauf a = planeZ8k(jetzt() + 1, c, schreiben, wert, naechster);
        fahre({&a});
        return *a.ergebnis;
    }
    const int status = static_cast<int>(c.st);
    for (int i = 0; i < 4; ++i) setze(s_.st[i], status >> i & 1);
    for (int i = 0; i < 7; ++i) setze(s_.sn[i], c.seg >> i & 1);
    for (int i = 0; i < 16; ++i) setze(s_.ad[i], c.addr >> i & 1);
    normal_ = !c.system;
    setze(s_.rw, !schreiben);
    setze(s_.ns, normal_);
    setze(s_.bw, !c.word);
    setze(s_.ds, true); setze(s_.zmreq, true); setze(s_.as, false); ruhe();
    setze(s_.as, true); ruhe();
    setze(s_.zmreq, !c.isMemory()); ruhe();
    takte(1);
    for (int i = 0; i < 16; ++i) {
        if (schreiben) setze(s_.ad[i], wert >> i & 1);
        else frei(s_.ad[i]);
    }
    ruhe();
    setze(s_.ds, false); ruhe();
    Abtastung a;
    a.wert = lies(s_.adnetz, 16);
    a.wait = pegelVon(s_.waitnetz);
    setze(s_.ds, true); ruhe();
    setze(s_.zmreq, true); ruhe();
    takte(1);
    for (int id : s_.ad) frei(id);
    setze(s_.rw, true);
    ruhe();
    return a;
}

}  // namespace emnetz
