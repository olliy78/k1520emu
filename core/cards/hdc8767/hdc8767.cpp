/**
 * @file hdc8767.cpp
 * @brief Festplattencontroller 045-8767 - siehe hdc8767.h
 */
#include "core/cards/hdc8767/hdc8767.h"

#include "core/logger.h"
#include "core/util/gzip_datei.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace k1520 {

namespace {
constexpr uint64_t SEEK_NACHLAUF_US = 3000;   // SEEK COMPLETE nach dem letzten Schrittimpuls
constexpr uint32_t OSZILLATOR_HZ = 5'000'000; // Schreibtakt; CTC K3 sieht ihn durch 4096

Wd1010::Config wdConfig(uint32_t takt_hz) {
    Wd1010::Config c;
    c.takt_hz = takt_hz;
    return c;
}
}  // namespace

Hdc8767::Hdc8767(uint32_t takt_hz) : wd_(wdConfig(takt_hz)), takt_hz_(takt_hz) {
    wd_.setzeLaufwerk(this);
    ctc_.setzeEingangsTakt(3, OSZILLATOR_HZ, uint64_t(4096) * takt_hz);
    // Flyby: die DMA programmiert nur "Speicher lesen" (WR0 = Search); Bit 7 des Latches 72H
    // macht daraus einen Schreibzyklus, die Daten gehen am Bus zwischen Puffer und Speicher.
    dma_.memRead = [this](uint16_t a) -> uint8_t {
        ++zaehler_.dma_bytes;
        if (l72_ & 0x80) {
            const uint8_t d = wd_.pufferLesen();
            if (mem_write_) mem_write_(a, d);
            return d;
        }
        const uint8_t d = mem_read_ ? mem_read_(a) : 0xFF;
        wd_.pufferSchreiben(d);
        return d;
    };
}

// ─── Bus ─────────────────────────────────────────────────────────────────────

std::string Hdc8767::belegtGrund(const K1520Bus& bus) const {
    for (int p = kBasis; p < kBasis + kTore; ++p)
        if (const BusDevice* d = bus.ioOwner(static_cast<uint8_t>(p))) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
            return buf;
        }
    return {};
}

void Hdc8767::attachToBus(K1520Bus& bus) { bus.registerIO(this, kBasis, kTore); }

uint8_t Hdc8767::ioRead(uint8_t port) {
    const int r = port - kBasis;
    uint8_t v = 0xFF;
    switch (r) {
        case 0:  v = wd_.pufferLesen(); break;
        case 3:  v = dma_.ioRead(port); break;
        case 4: case 5: case 6: case 7: v = ctc_.ioRead(static_cast<uint8_t>(r - 4)); break;
        case 9: case 10: case 11: case 12: case 13: case 14: case 15:
                 v = wd_.lesen(static_cast<uint8_t>(r - 8)); break;
        default: break;
    }
    leitungen();
    return v;
}

void Hdc8767::ioWrite(uint8_t port, uint8_t d) {
    const int r = port - kBasis;
    switch (r) {
        case 0:  wd_.pufferSchreiben(d); break;
        case 1:  l71_ = d; break;
        case 2:  latch72Schreiben(d); break;
        case 3:  dma_.ioWrite(port, d); break;
        case 4: case 5: case 6: case 7:
                 ctc_.ioWrite(static_cast<uint8_t>(r - 4), d); int_geaendert_ = true; break;
        case 15:
            ++zaehler_.kommandos;
            LOG_DEBUG("HDC8767", "Kommando %02XH zyl=%u kopf=%d sektor=%u", d, wd_.sicht().zylinder, kopf(),
                      wd_.sicht().sektor);
            wd_.schreiben(7, d);
            wd_.takt(jetzt_);
            break;
        case 9: case 10: case 11: case 12: case 13: case 14:
                 wd_.schreiben(static_cast<uint8_t>(r - 8), d); break;
        default: break;
    }
    leitungen();
}

void Hdc8767::latch72Schreiben(uint8_t v) {
    const bool brdy = (v & 0x20) && !(l72_ & 0x20);
    l72_ = v;
    if (brdy) wd_.brdy();
}

void Hdc8767::leitungen() {
    const bool i = wd_.intrq();
    if (i && !intrq_alt_) {
        if (wd_.status() & Wd1010::ST_ERR) ++zaehler_.fehler;
        ctc_.clkTrg(0, true);
        ctc_.clkTrg(0, false);
        int_geaendert_ = true;
    }
    intrq_alt_ = i;
    dma_.setReady(wd_.bdrq());
}

// ─── Lauf ────────────────────────────────────────────────────────────────────

void Hdc8767::reset() {
    wd_.reset();
    dma_.reset();
    ctc_.reset();
    l71_ = l72_ = 0;
    intrq_alt_ = false;
    int_geaendert_ = true;
}

void Hdc8767::powerOn() {
    reset();
    zaehler_ = Zaehler();
}

bool Hdc8767::takt(int takte, uint64_t jetzt) {
    jetzt_ = jetzt;
    wd_.takt(jetzt);
    leitungen();
    platte_.takt(jetzt);
    const bool c = ctc_.clockTick(takte);
    const bool g = int_geaendert_;
    int_geaendert_ = false;
    return c || g;
}

int Hdc8767::dmaSchritt() {
    const int t = dma_.step();
    leitungen();
    return t ? t : 4;                // Bus gehalten, kein RDY
}

// ─── Laufwerk ────────────────────────────────────────────────────────────────

void Hdc8767::schritt(bool einwaerts, uint64_t t) {
    if (einwaerts) { if (kamm_ + 1 < zylinder_) ++kamm_; }
    else if (kamm_ > 0) --kamm_;
    seek_ende_ = t + SEEK_NACHLAUF_US * takt_hz_ / 1'000'000u;
}

std::vector<Wd1010::IdFeld> Hdc8767::kennfelder() const {
    const int k = kopf();
    if (k >= KOEPFE || kamm_ >= zylinder_) return {};
    const auto it = spuren_.find(int(kamm_) * KOEPFE + k);
    if (it != spuren_.end()) return it->second;
    if (leer_) return {};
    std::vector<Wd1010::IdFeld> v(SEKTOREN);
    for (int i = 0; i < SEKTOREN; ++i) {
        v[size_t(i)].zylinder = kamm_;
        v[size_t(i)].kopf = static_cast<uint8_t>(k);
        v[size_t(i)].sektor = static_cast<uint8_t>(i);
    }
    return v;
}

bool Hdc8767::spurFormatiert(uint16_t zyl, uint8_t k) const {
    if (zyl >= zylinder_ || k >= KOEPFE) return false;
    const auto it = spuren_.find(int(zyl) * KOEPFE + k);
    return it != spuren_.end() ? !it->second.empty() : !leer_;
}

Wd1010::DatenErgebnis Hdc8767::datenLesen(const Wd1010::IdFeld& id, uint8_t* daten, int n) {
    if (n != int(SEKTORBYTES) || id.sektor >= SEKTOREN ||
        !platte_.sektorLesen(lba(kamm_, static_cast<uint8_t>(kopf()), id.sektor), daten))
        return Wd1010::DatenErgebnis::KeineMarke;
    ++zaehler_.sektoren_gelesen;
    return Wd1010::DatenErgebnis::Ok;
}

bool Hdc8767::datenSchreiben(const Wd1010::IdFeld& id, const uint8_t* daten, int n) {
    if (schreibschutz_ || n != int(SEKTORBYTES) || id.sektor >= SEKTOREN) return false;
    if (!platte_.sektorSchreiben(lba(kamm_, static_cast<uint8_t>(kopf()), id.sektor), daten)) return false;
    ++zaehler_.sektoren_geschrieben;
    return true;
}

bool Hdc8767::formatieren(const std::vector<Wd1010::IdFeld>& spur) {
    const int k = kopf();
    if (schreibschutz_ || k >= KOEPFE || kamm_ >= zylinder_) return false;
    uint8_t ff[SEKTORBYTES];
    std::memset(ff, 0xFF, sizeof ff);
    for (const auto& id : spur)
        if (id.sektor < SEKTOREN && Wd1010::sektorBytes(id.groesse) == int(SEKTORBYTES))
            platte_.sektorSchreiben(lba(kamm_, static_cast<uint8_t>(k), id.sektor), ff);
    spuren_[int(kamm_) * KOEPFE + k] = spur;
    ++zaehler_.spuren_formatiert;
    return true;
}

// ─── Medium ──────────────────────────────────────────────────────────────────

bool Hdc8767::abbildOeffnen(const std::string& pfad, std::string* fehler) {
    auswerfen();
    if (!platte_.abbildOeffnen(pfad, AtaGeraet::Geometrie(), fehler)) return false;
    const uint64_t je_zyl = uint64_t(KOEPFE) * SEKTOREN;
    const uint64_t n = platte_.sektorenGesamt();
    if (n == 0 || n % je_zyl != 0 || n / je_zyl > ZYLINDER_MAX) {
        if (fehler) {
            char b[160];
            std::snprintf(b, sizeof b, "Abbild passt nicht zur Platte des HDC 045-8767 (5 Koepfe x 17 Sektoren x "
                          "512 Byte, hoechstens 1024 Zylinder): %llu Sektoren", (unsigned long long)n);
            *fehler = b;
        }
        platte_.auswerfen();
        return false;
    }
    zylinder_ = static_cast<uint16_t>(n / je_zyl);
    leer_ = platte_.leer();
    spuren_.clear();
    kamm_ = 0;
    return true;
}

bool Hdc8767::abbildAnlegen(const std::string& pfad, uint16_t zylinder, bool formatiert, std::string* fehler) {
    if (zylinder == 0 || zylinder > ZYLINDER_MAX) {
        if (fehler) *fehler = "Festplatte: ungueltige Zylinderzahl (1..1024)";
        return false;
    }
    const uint64_t sektoren = uint64_t(zylinder) * KOEPFE * SEKTOREN;
    if (!formatiert) return AtaGeraet::abbildAnlegen(pfad, sektoren, fehler);
    std::error_code ec;
    if (std::filesystem::exists(pfad, ec)) {
        if (fehler) *fehler = "Datei existiert schon: " + pfad;
        return false;
    }
    const std::vector<uint8_t> d(sektoren * SEKTORBYTES, 0xE5);
    return gzip::speichern(pfad, d.data(), d.size(), gzip::artNachEndung(pfad), gzip::STUFE_VORGABE, fehler);
}

void Hdc8767::auswerfen() {
    platte_.auswerfen();
    zylinder_ = 0;
    kamm_ = 0;
    leer_ = false;
    spuren_.clear();
}

}  // namespace k1520
