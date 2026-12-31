/**
 * @file wd1010.cpp
 * @brief WD1010-05 - siehe wd1010.h
 */
#include "core/primitives/wd1010.h"

#include <algorithm>

namespace k1520 {

Wd1010::Wd1010() : Wd1010(Config()) {}
Wd1010::Wd1010(const Config& cfg) : cfg_(cfg) {}

// ─── Register ────────────────────────────────────────────────────────────────

uint8_t Wd1010::status() const {
    uint8_t s = 0;
    if (busy_) s |= ST_BSY;
    if (lw_ && lw_->bereit()) s |= ST_RDY;
    if (lw_ && lw_->schreibfehler()) s |= ST_WF;
    if (lw_ && lw_->bereit() && lw_->seekFertig(jetzt_)) s |= ST_SC;
    if (bdrq_) s |= ST_DRQ;
    if (cip_) s |= ST_CIP;
    if (errbit_) s |= ST_ERR;
    return s;
}

uint8_t Wd1010::lesen(uint8_t reg) {
    reg &= 7;
    if (reg == 0) return 0xFF;
    if (reg == 7) {
        intrq_ = false;
        return status();
    }
    if (cip_) return status();           // Datenblatt: waehrend CIP liefert jedes Register den Status
    switch (reg) {
        case 1: return fehler_;
        case 2: return anzahl_;
        case 3: return sektor_;
        case 4: return static_cast<uint8_t>(zyl_);
        case 5: return static_cast<uint8_t>(zyl_ >> 8);
        default: return sdh_;
    }
}

void Wd1010::schreiben(uint8_t reg, uint8_t v) {
    reg &= 7;
    if (reg == 7) { befehl(v); return; }
    if (busy_) return;
    switch (reg) {
        case 1: vorkomp_ = v; break;
        case 2: anzahl_ = v; break;
        case 3: sektor_ = v; break;
        case 4: zyl_ = static_cast<uint16_t>((zyl_ & 0x0300) | v); break;
        case 5: zyl_ = static_cast<uint16_t>((zyl_ & 0x00FF) | ((v & 0x03) << 8)); break;
        case 6: sdh_ = v; break;
        default: break;
    }
}

Wd1010::Sicht Wd1010::sicht() const {
    return {fehler_, vorkomp_, anzahl_, sektor_, sdh_, status(), befehl_, zyl_, pos_, zaehler_, bdrq_, intrq_};
}

void Wd1010::reset() {
    phase_ = Phase::Leerlauf;
    busy_ = cip_ = errbit_ = intrq_ = bdrq_ = false;
    fehler_ = 0;
    zaehler_ = 0;
    rate_ = 0;
}

// ─── Kommandos ───────────────────────────────────────────────────────────────

uint64_t Wd1010::schrittDauer() const {
    // 0 = 35 us, sonst R * 0,5 ms (5-MHz-Schreibtakt)
    const uint64_t us = rate_ == 0 ? 35u : rate_ * 500u;
    return std::max<uint64_t>(1, us * cfg_.takt_hz / 1'000'000u);
}

void Wd1010::befehl(uint8_t cmd) {
    if (cip_) return;                    // waehrend CIP ignoriert
    intrq_ = false;
    errbit_ = false;
    fehler_ = 0;
    bdrq_ = false;
    befehl_ = cmd;
    busy_ = cip_ = true;

    const uint8_t gruppe = cmd & 0xF0;
    const bool bekannt = gruppe == 0x10 || gruppe == 0x70 || (cmd & 0xF2) == 0x20 || (cmd & 0xFA) == 0x30 ||
                         (cmd & 0xFE) == 0x40 || cmd == 0x50;
    if (!bekannt || !lw_ || !lw_->bereit() || lw_->schreibfehler()) {
        abbrechen(ER_AC);
        return;
    }
    if (gruppe == 0x10) {                // Restore
        rate_ = cmd & 0x0F;
        einwaerts_ = false;
        schritte_ = 0;
        phase_ = Phase::Schritte;
        bis_ = jetzt_;
        return;
    }
    if (gruppe == 0x40) {                // Scan ID (kein Implied Seek)
        suchen();
        return;
    }
    if (gruppe == 0x70) rate_ = cmd & 0x0F;
    if (zyl_ != pos_) {
        einwaerts_ = zyl_ > pos_;
        schritte_ = einwaerts_ ? zyl_ - pos_ : pos_ - zyl_;
        phase_ = Phase::Schritte;
        bis_ = jetzt_;
        return;
    }
    schritte_ = 0;
    if (gruppe == 0x70) { beenden(); return; }
    nachSeek();
}

void Wd1010::schrittImpuls() {
    const bool restore = (befehl_ & 0xF0) == 0x10;
    if (restore) {
        if (lw_->spur0()) { pos_ = 0; zyl_ = 0; beenden(); return; }
        if (schritte_ >= 1024) { abbrechen(ER_TK0); return; }
        lw_->schritt(false, jetzt_);
        ++schritte_;
        bis_ = jetzt_ + schrittDauer();
        return;
    }
    if (schritte_ > 0) {
        lw_->schritt(einwaerts_, jetzt_);
        --schritte_;
        bis_ = jetzt_ + schrittDauer();
        return;
    }
    schrittFertig();
}

void Wd1010::schrittFertig() {
    pos_ = zyl_;
    if ((befehl_ & 0xF0) == 0x70) { beenden(); return; }   // Seek wartet nicht auf SEEK COMPLETE
    phase_ = Phase::SeekWarten;
}

void Wd1010::nachSeek() {
    if (istSchreiben()) pufferAnfordern(Phase::PufferSchreiben, sektorBytes((sdh_ >> 5) & 3));
    else if (istFormat()) pufferAnfordern(Phase::PufferSchreiben, cfg_.puffergroesse);
    else suchen();
}

void Wd1010::pufferAnfordern(Phase p, int grenze) {
    phase_ = p;
    zaehler_ = 0;
    grenze_ = std::min(grenze, PUFFER_MAX);
    bdrq_ = true;
}

void Wd1010::suchen() {
    phase_ = Phase::IdSuche;
    busy_ = true;
    id_da_ = false;
    const std::vector<IdFeld> spur = lw_->kennfelder();
    const uint64_t u = umlauf();
    const size_t n = spur.size();
    const bool scan = (befehl_ & 0xF0) == 0x40;
    uint64_t beste = 0;
    for (size_t i = 0; i < n; ++i) {
        const IdFeld& id = spur[i];
        if (!scan && (id.zylinder != zyl_ || id.kopf != (sdh_ & 7) || id.sektor != sektor_ ||
                      id.groesse != ((sdh_ >> 5) & 3)))
            continue;
        const uint64_t start = u * i / n;
        uint64_t t = jetzt_ - jetzt_ % u + start;
        if (t < jetzt_) t += u;
        if (!id_da_ || t < beste) { beste = t; ziel_ = id; id_da_ = true; }
    }
    if (!id_da_) {
        bis_ = jetzt_ + u * ((befehl_ & 0x01) ? 2 : 10);
        return;
    }
    bis_ = beste + (scan ? 0 : dauer(sektorBytes(ziel_.groesse) + ((sdh_ & 0x80) ? 7 : 0)));
}

void Wd1010::gefunden() {
    if ((befehl_ & 0xF0) == 0x40) {      // Scan ID
        if (!id_da_) { abbrechen(ER_ID); return; }
        sdh_ = static_cast<uint8_t>((sdh_ & 0x98) | (ziel_.groesse << 5) | (ziel_.kopf & 7));
        zyl_ = pos_ = ziel_.zylinder;
        sektor_ = ziel_.sektor;
        if (ziel_.defekt) { fehler_ |= ER_BB; errbit_ = true; }
        beenden();
        return;
    }
    const int n = sektorBytes((sdh_ >> 5) & 3);
    if (istLesen()) {
        uint8_t f = 0;
        if (!id_da_) f = ER_ID;
        else if (ziel_.defekt) f = ER_BB;
        else {
            const DatenErgebnis e = lw_->datenLesen(ziel_, puffer_, n);
            if (e == DatenErgebnis::CrcFehler) f = ER_CRC;
            else if (e == DatenErgebnis::KeineMarke) f = ER_DM;
        }
        if (f) { fehler_ |= f; errbit_ = true; }
        else if (mehrfach()) { --anzahl_; ++sektor_; }
        // Auch im Fehlerfall ein Puffer ("simulated completion"): derselbe Programmablauf.
        busy_ = false;
        pufferAnfordern(Phase::PufferLesen, n);
        if (!intAmEnde()) intrq_ = true;
        return;
    }
    // Schreiben
    if (!id_da_) { abbrechen(ER_ID); return; }
    if (ziel_.defekt) { abbrechen(ER_BB); return; }
    if (!lw_->datenSchreiben(ziel_, puffer_, n)) { abbrechen(ER_AC); return; }
    if (mehrfach()) {
        ++sektor_;
        --anzahl_;
        if (anzahl_ != 0) { pufferAnfordern(Phase::PufferSchreiben, n); return; }
    }
    beenden();
}

void Wd1010::pufferBereit() {
    bdrq_ = false;
    if (phase_ == Phase::PufferLesen) {
        if (mehrfach() && anzahl_ != 0 && !errbit_) { suchen(); return; }
        phase_ = Phase::Leerlauf;
        cip_ = busy_ = false;
        if (intAmEnde()) intrq_ = true;
        return;
    }
    if (phase_ == Phase::PufferSchreiben) {
        busy_ = true;
        if (istFormat()) {
            phase_ = Phase::IndexWarten;
            bis_ = jetzt_ - jetzt_ % umlauf() + umlauf();
            return;
        }
        suchen();
    }
}

void Wd1010::formatSchreiben() {
    std::vector<IdFeld> spur;
    const int n = anzahl_ == 0 ? 256 : anzahl_;
    for (int i = 0; i < n && 2 * i + 1 < cfg_.puffergroesse; ++i) {
        IdFeld id;
        id.zylinder = zyl_;
        id.kopf = sdh_ & 7;
        id.groesse = (sdh_ >> 5) & 3;
        id.defekt = (puffer_[2 * i] & 0x80) != 0;
        id.sektor = puffer_[2 * i + 1];
        spur.push_back(id);
    }
    if (!lw_->formatieren(spur)) { abbrechen(ER_AC); return; }
    beenden();
}

void Wd1010::beenden() {
    phase_ = Phase::Leerlauf;
    busy_ = cip_ = false;
    bdrq_ = false;
    intrq_ = true;
}

void Wd1010::abbrechen(uint8_t fehlerbit) {
    fehler_ |= fehlerbit;
    errbit_ = true;
    beenden();
}

// ─── Puffer ──────────────────────────────────────────────────────────────────

uint8_t Wd1010::pufferLesen() {
    const uint8_t v = puffer_[zaehler_ % PUFFER_MAX];
    ++zaehler_;
    if (bdrq_ && zaehler_ >= grenze_) pufferBereit();
    return v;
}

void Wd1010::pufferSchreiben(uint8_t v) {
    puffer_[zaehler_ % PUFFER_MAX] = v;
    ++zaehler_;
    if (bdrq_ && zaehler_ >= grenze_) pufferBereit();
}

void Wd1010::brdy() {
    if (!bdrq_) return;
    zaehler_ = 0;                        // Zaehler am Ende uebergelaufen: beginnt wieder vorn
    pufferBereit();
}

// ─── Zeit ────────────────────────────────────────────────────────────────────

void Wd1010::takt(uint64_t t) {
    if (t < jetzt_) return;
    while (cip_) {
        const bool warten = phase_ == Phase::Schritte || phase_ == Phase::IdSuche ||
                            phase_ == Phase::IndexWarten || phase_ == Phase::Formatieren;
        if (lw_ && (!lw_->bereit() || lw_->schreibfehler())) { jetzt_ = t; abbrechen(ER_AC); break; }
        if (phase_ == Phase::SeekWarten) {
            if (!lw_->seekFertig(t)) break;
            jetzt_ = std::max(jetzt_, t);
            nachSeek();
            continue;
        }
        if (!warten || bis_ > t) break;
        jetzt_ = std::max(jetzt_, bis_);
        switch (phase_) {
            case Phase::Schritte:    schrittImpuls(); break;
            case Phase::IdSuche:     gefunden(); break;
            case Phase::IndexWarten: phase_ = Phase::Formatieren; bis_ = jetzt_ + umlauf(); break;
            case Phase::Formatieren: formatSchreiben(); break;
            default: break;
        }
    }
    jetzt_ = t;
}

}  // namespace k1520
