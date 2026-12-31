#include "core/cards/xt_adapter/xt_adapter.h"

#include <algorithm>
#include <cstdio>

#include "core/logger.h"

namespace k1520 {

namespace {
/// Braucht das Kommando eine Sektoradresse (fuer das AV-Bit der Sense-Antwort)?
bool hatAdresse(uint8_t op) { return (op >= 0x04 && op <= 0x0B) && op != 0x09; }
}

std::string XtAdapter::belegtGrund(const K1520Bus& bus) const {
    for (int p = kBasis; p < kBasis + 4; ++p) {
        if (const BusDevice* d = bus.ioOwner(static_cast<uint8_t>(p))) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
            return buf;
        }
    }
    return {};
}

void XtAdapter::attachToBus(K1520Bus& bus) { bus.registerIO(this, kBasis, 4); }

void XtAdapter::reset() {
    phase_ = Phase::Leerlauf;
    kommando_n_ = 0;
    daten_ = nullptr;
    daten_pos_ = daten_n_ = 0;
    rest_ = 0;
    fehler_ = FC_OK;
    sense_adresse_ = ergebnis_fehler_ = false;
    char_zyl_ = geo_.zylinder;
    char_koepfe_ = geo_.koepfe;
}

void XtAdapter::powerOn() {
    reset();
    puffer_.fill(0);
    zaehler_ = Zaehler();
}

// ------------------------------------------------------------------ Medium

bool XtAdapter::abbildOeffnen(const std::string& pfad, Geometrie g, std::string* fehler) {
    auswerfen();
    if (!platte_.abbildOeffnen(pfad, AtaGeraet::Geometrie(), fehler)) return false;
    if (g.koepfe == 0) g.koepfe = KOEPFE_VORGABE;
    const uint64_t n = platte_.sektorenGesamt();
    const uint64_t je_zyl = uint64_t(g.koepfe) * SEKTOREN;
    if (g.zylinder == 0 && n % je_zyl == 0 && n / je_zyl <= ZYLINDER_MAX)
        g.zylinder = static_cast<uint16_t>(n / je_zyl);
    if (g.koepfe > 16 || g.zylinder == 0 || g.zylinder > ZYLINDER_MAX || g.sektoren() != n) {
        if (fehler) {
            char b[160];
            std::snprintf(b, sizeof b, "Abbild passt nicht zur XT-Platte (%u Koepfe x 17 Sektoren x 512 Byte, "
                          "hoechstens 1024 Zylinder): %llu Sektoren", unsigned(g.koepfe), (unsigned long long)n);
            *fehler = b;
        }
        platte_.auswerfen();
        return false;
    }
    geo_ = g;
    spuren_.assign(size_t(geo_.zylinder) * geo_.koepfe, platte_.leer() ? UNFORMATIERT : FORMATIERT);
    reset();
    return true;
}

bool XtAdapter::abbildAnlegen(const std::string& pfad, Geometrie g, std::string* fehler) {
    if (g.zylinder == 0 || g.zylinder > ZYLINDER_MAX || g.koepfe == 0 || g.koepfe > 16) {
        if (fehler) *fehler = "XT-Platte: ungueltige Geometrie (1..1024 Zylinder, 1..16 Koepfe)";
        return false;
    }
    return AtaGeraet::abbildAnlegen(pfad, g.sektoren(), fehler);
}

void XtAdapter::auswerfen() {
    platte_.auswerfen();
    geo_ = Geometrie();
    spuren_.clear();
    reset();
}

bool XtAdapter::spurFormatiert(uint16_t zyl, uint8_t kopf) const {
    if (zyl >= geo_.zylinder || kopf >= geo_.koepfe) return false;
    return spuren_[size_t(zyl) * geo_.koepfe + kopf] == FORMATIERT;
}

// ------------------------------------------------------------------ Tore

uint8_t XtAdapter::status() const {
    switch (phase_) {
        case Phase::Leerlauf:     return 0;
        case Phase::Kommando:     return ST_BUSY | ST_CD | ST_REQ;
        case Phase::DatenVomGast: return ST_BUSY | ST_REQ;
        case Phase::DatenZumGast: return ST_BUSY | ST_IO | ST_REQ;
        case Phase::Arbeitet:     return ST_BUSY;
        case Phase::Ergebnis:     return ST_BUSY | ST_CD | ST_IO | ST_REQ;
    }
    return 0;
}

uint8_t XtAdapter::ioRead(uint8_t port) {
    switch (port - kBasis) {
        case 0: return datenLesen();
        case 1: {
            const uint8_t s = status();
            if (phase_ == Phase::Arbeitet) phase_ = nach_arbeit_;   // genau einmal gesehen
            return s;
        }
        default: return 0xFF;
    }
}

void XtAdapter::ioWrite(uint8_t port, uint8_t d) {
    switch (port - kBasis) {
        case 0: datenSchreiben(d); break;
        case 1: reset(); break;
        case 2:
            if (phase_ == Phase::Leerlauf) {
                phase_ = Phase::Kommando;
                kommando_n_ = 0;
            }
            break;
        default: break;                 // 43H: DMA-/Interruptmaske, weder DMA noch Interrupt gebaut
    }
}

uint8_t XtAdapter::datenLesen() {
    if (phase_ == Phase::DatenZumGast) {
        const uint8_t d = daten_[daten_pos_++];
        if (daten_pos_ >= daten_n_) blockGeliefert();
        return d;
    }
    if (phase_ == Phase::Ergebnis) {
        phase_ = Phase::Leerlauf;
        return static_cast<uint8_t>((ergebnis_fehler_ ? 0x02 : 0) | (laufwerk_ << 5));
    }
    return 0xFF;
}

void XtAdapter::datenSchreiben(uint8_t d) {
    if (phase_ == Phase::Kommando) {
        kommando_[kommando_n_++] = d;
        if (kommando_n_ == 6) ausfuehren();
    } else if (phase_ == Phase::DatenVomGast) {
        daten_[daten_pos_++] = d;
        if (daten_pos_ >= daten_n_) blockEmpfangen();
    } else {
        LOG_DEBUG("XT", "Datenbyte %02X ausserhalb einer Schreibphase verworfen", d);
    }
}

// ------------------------------------------------------------------ Kommandos

void XtAdapter::datenPhase(Phase p, size_t n) {
    phase_ = p;
    daten_pos_ = 0;
    daten_n_ = n;
}

void XtAdapter::beenden(uint8_t code) {
    if (kommando_[0] != 0x03) fehler_ = code;
    ergebnis_fehler_ = code != FC_OK;
    if (code != FC_OK) {
        ++zaehler_.fehler;
        LOG_INFO("XT", "Kommando %02X: Fehler %02X (C=%u H=%u S=%u)", kommando_[0], code, zyl_, kopf_, sektor_);
    }
    daten_ = nullptr;
    phase_ = Phase::Ergebnis;
}

bool XtAdapter::adressePruefen() {
    if (zyl_ >= char_zyl_ || zyl_ >= geo_.zylinder || kopf_ >= char_koepfe_ || kopf_ >= geo_.koepfe ||
        sektor_ >= SEKTOREN) {
        beenden(FC_ADRESSE);
        return false;
    }
    return true;
}

bool XtAdapter::zugriffPruefen() {
    if (!adressePruefen()) return false;
    const uint8_t s = spuren_[size_t(zyl_) * geo_.koepfe + kopf_];
    if (s != FORMATIERT) {
        beenden(s == DEFEKT ? FC_SPUR_DEFEKT : FC_SUCHFEHLER);
        return false;
    }
    return true;
}

void XtAdapter::weiter() {
    if (++sektor_ < SEKTOREN) return;
    sektor_ = 0;
    if (++kopf_ < std::min(char_koepfe_, geo_.koepfe)) return;
    kopf_ = 0;
    ++zyl_;
}

void XtAdapter::formatieren(uint16_t zyl, uint8_t kopf, Spur s) {
    const uint64_t lba = (uint64_t(zyl) * geo_.koepfe + kopf) * SEKTOREN;
    for (uint8_t i = 0; i < SEKTOREN; ++i) platte_.sektorSchreiben(lba + i, puffer_.data());
    spuren_[size_t(zyl) * geo_.koepfe + kopf] = s;
}

void XtAdapter::sektorBereitstellen() {
    if (!zugriffPruefen()) return;
    platte_.sektorLesen((uint64_t(zyl_) * geo_.koepfe + kopf_) * SEKTOREN + sektor_, puffer_.data());
    ++zaehler_.sektoren_gelesen;
    daten_ = puffer_.data();
    datenPhase(Phase::DatenZumGast, SEKTORBYTES);
}

void XtAdapter::blockGeliefert() {
    if (kommando_[0] == 0x08 && --rest_ > 0) {
        weiter();
        sektorBereitstellen();
        return;
    }
    beenden(FC_OK);
}

void XtAdapter::blockEmpfangen() {
    switch (kommando_[0]) {
        case 0x0C: {
            const uint16_t z = static_cast<uint16_t>((kurz_[0] << 8) | kurz_[1]);
            const uint8_t k = kurz_[2];
            if (z == 0 || z > ZYLINDER_MAX || k == 0 || k > 16) { beenden(FC_KOMMANDO); return; }
            char_zyl_ = z;
            char_koepfe_ = k;
            beenden(FC_OK);
            return;
        }
        case 0x0A: {
            platte_.sektorSchreiben((uint64_t(zyl_) * geo_.koepfe + kopf_) * SEKTOREN + sektor_, puffer_.data());
            ++zaehler_.sektoren_geschrieben;
            if (--rest_ > 0) {
                weiter();
                if (!zugriffPruefen()) { nach_arbeit_ = Phase::Ergebnis; phase_ = Phase::Arbeitet; return; }
                datenPhase(Phase::DatenVomGast, SEKTORBYTES);
                nach_arbeit_ = Phase::DatenVomGast;
            } else {
                beenden(FC_OK);
                nach_arbeit_ = Phase::Ergebnis;
            }
            phase_ = Phase::Arbeitet;
            return;
        }
        default:                                   // 0FH: Sektorpuffer geladen
            beenden(FC_OK);
            nach_arbeit_ = Phase::Ergebnis;
            phase_ = Phase::Arbeitet;
            return;
    }
}

void XtAdapter::ausfuehren() {
    ++zaehler_.kommandos;
    const uint8_t op = kommando_[0];
    laufwerk_ = (kommando_[1] >> 5) & 1;
    if (op == 0x03) {                              // Sense des VORIGEN Kommandos
        kurz_[0] = static_cast<uint8_t>((sense_adresse_ ? 0x80 : 0) | fehler_);
        kurz_[1] = static_cast<uint8_t>((laufwerk_ << 5) | kopf_);
        kurz_[2] = static_cast<uint8_t>(((zyl_ >> 2) & 0xC0) | sektor_);
        kurz_[3] = static_cast<uint8_t>(zyl_ & 0xFF);
        daten_ = kurz_.data();
        datenPhase(Phase::DatenZumGast, 4);
        return;
    }
    fehler_ = FC_OK;
    sense_adresse_ = hatAdresse(op);
    kopf_ = kommando_[1] & 0x1F;
    sektor_ = kommando_[2] & 0x3F;
    zyl_ = static_cast<uint16_t>(((kommando_[2] & 0xC0) << 2) | kommando_[3]);
    const unsigned anzahl = kommando_[4] ? kommando_[4] : 256;
    const bool bereit = platte_.mediumVorhanden() && laufwerk_ == 0;

    switch (op) {
        case 0x0C: daten_ = kurz_.data(); datenPhase(Phase::DatenVomGast, 8); return;
        case 0x0D: kurz_[0] = 0; daten_ = kurz_.data(); datenPhase(Phase::DatenZumGast, 1); return;
        case 0x0E: daten_ = puffer_.data(); datenPhase(Phase::DatenZumGast, SEKTORBYTES); return;
        case 0x0F: daten_ = puffer_.data(); datenPhase(Phase::DatenVomGast, SEKTORBYTES); return;
        case 0x00: case 0x01: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x0A: case 0x0B:
            break;
        default: beenden(FC_KOMMANDO); return;
    }
    if (!bereit) { beenden(FC_NICHT_BEREIT); return; }
    switch (op) {
        case 0x00: beenden(FC_OK); return;
        case 0x01: zyl_ = 0; beenden(FC_OK); return;
        case 0x0B:
            if (zyl_ >= char_zyl_ || zyl_ >= geo_.zylinder) beenden(FC_ADRESSE);
            else beenden(FC_OK);
            return;
        case 0x08: rest_ = anzahl; sektorBereitstellen(); return;
        case 0x05:
            for (unsigned i = 0; i < anzahl; ++i) {
                if (i) weiter();
                if (!zugriffPruefen()) return;
            }
            beenden(FC_OK);
            return;
        case 0x0A:
            rest_ = anzahl;
            if (schreibschutz_) { beenden(FC_SCHREIBFEHLER); return; }
            if (!zugriffPruefen()) return;
            daten_ = puffer_.data();
            datenPhase(Phase::DatenVomGast, SEKTORBYTES);
            return;
        default: {                                 // 04/06/07: formatieren
            sektor_ = kommando_[2] & 0x3F;
            if (!adressePruefen()) return;
            if (kommando_[4] >= SEKTOREN) { beenden(FC_KOMMANDO); return; }   // Interleave; 0 = 1
            if (schreibschutz_) { beenden(FC_SCHREIBFEHLER); return; }
            sektor_ = 0;
            const uint8_t koepfe = std::min(char_koepfe_, geo_.koepfe);
            const uint16_t zylinder = std::min(char_zyl_, geo_.zylinder);
            if (op == 0x04) {                      // ab der genannten Spur bis zum Ende
                while (zyl_ < zylinder) {
                    formatieren(zyl_, kopf_, FORMATIERT);
                    if (++kopf_ >= koepfe) { kopf_ = 0; ++zyl_; }
                }
            } else {
                formatieren(zyl_, kopf_, op == 0x07 ? DEFEKT : FORMATIERT);
                if (++kopf_ >= koepfe) { kopf_ = 0; ++zyl_; }
            }
            beenden(FC_OK);
            return;
        }
    }
}

}  // namespace k1520
