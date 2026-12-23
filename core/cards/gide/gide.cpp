#include "core/cards/gide/gide.h"

#include <cstdio>
#include <stdexcept>

namespace k1520 {

using Reg = AtaGeraet::Reg;

Gide::Gide() : Gide(Config()) {}

Gide::Gide(const Config& cfg) : cfg_(cfg) {
    if (cfg_.basis & 0x0F) throw std::invalid_argument("GIDE: Basis muss ein Vielfaches von 10h sein");
}

std::string Gide::belegtGrund(const K1520Bus& bus) const {
    for (unsigned i = 0; i < ANZAHL_TORE; ++i) {
        const uint8_t p = uint8_t(cfg_.basis + 4 + i);
        if (const BusDevice* d = bus.ioOwner(p)) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
            return buf;
        }
    }
    return "";
}

void Gide::attachToBus(K1520Bus& bus) {
    bus_ = &bus;
    bus.registerIO(this, uint8_t(cfg_.basis + 4), ANZAHL_TORE);
}

void Gide::takt(uint64_t maschinentakte) {
    platte_.takt(maschinentakte);
    if (!rtc_) return;
    if (!rtc_takt_init_ || maschinentakte < rtc_takt_) {   // erster Aufruf bzw. Maschinenzeit zurueckgesetzt: neu aufsetzen
        rtc_takt_ = maschinentakte;
        rtc_takt_init_ = true;
        return;
    }
    uint64_t d = maschinentakte - rtc_takt_;
    rtc_takt_ = maschinentakte;
    while (d) {
        const int n = int(d > 0x40000000u ? 0x40000000u : d);
        rtc_->takte(n);
        d -= uint64_t(n);
    }
}

void Gide::rtcAnlegen(const RtcConfig& rc) {
    P8000RtcConfig c;
    c.typ = P8000RtcTyp::Rtc72421;
    c.jahresversatz = rc.jahresversatz;
    c.utc = rc.utc;
    c.zustand = rc.zustand;
    c.zeitquelle = rc.zeitquelle;
    c.takt_hz = rc.takt_hz;
    c.kopf = RTC_KOPF;
    c.schreiben_unter_hold = true;   // Rehs RTCset stellt nur unter HOLD (nie STOP)
    c.wochentag_zaehler = true;      // WDAY.COM (Poppe) stellt Register C; 0 = Montag
    rtc_ = std::make_unique<P8000Rtc72421>(c);
    rtc_takt_init_ = false;
    P8000Rtc72421* r = rtc_.get();
    rtcLese = [r](uint8_t reg) { return r->registerLesen(reg); };
    rtcSchreibe = [r](uint8_t reg, uint8_t d) { r->registerSchreiben(reg, d); };
}

void Gide::reset() {
    lh_ = false;
    merker_ = 0;
    platte_.reset();
}

uint16_t Gide::platteLesen(Reg r, bool cs1) {
    const uint16_t w = platte_.lese(r, cs1);
    zugriff_ = {GideZugriff::Art::Lesen, cs1, uint8_t(r), w};
    return w;
}

void Gide::platteSchreiben(Reg r, uint16_t w, bool cs1) {
    zugriff_ = {GideZugriff::Art::Schreiben, cs1, uint8_t(r), w};
    platte_.schreibe(r, w, cs1);
}

uint8_t Gide::ioRead(uint8_t port) {
    zugriff_ = {};
    const uint8_t v = torLesen(port);
    if (spiegel_) spiegel_->gide(adresse(port), false, v, zugriff_, lh_);
    return v;
}

void Gide::ioWrite(uint8_t port, uint8_t d) {
    zugriff_ = {};
    torSchreiben(port, d);
    if (spiegel_) spiegel_->gide(adresse(port), true, d, zugriff_, lh_);
}

uint8_t Gide::torLesen(uint8_t port) {
    const unsigned off = uint8_t(port - cfg_.basis);
    if (off < 4 || off > 0x0F) return 0xFF;
    switch (off) {
        case 4: return 0xFF;
        case 5:
            if (cfg_.rtc_vorhanden && rtcLese)
                return rtcLese(uint8_t(bus_ ? (bus_->ioAddress() >> 8) & 0x0F : 0));
            return 0xFF;
        case 6: return uint8_t(platteLesen(Reg::AltStatusDeviceControl, true));
        case 7: return uint8_t(platteLesen(Reg::DriveAddress, true));
        case 8: {
            ++zaehler_.daten_lesen;
            uint8_t r;
            if (!lh_) {
                const uint16_t w = platteLesen(Reg::Data, false);
                merker_ = uint8_t(w >> 8);
                r = uint8_t(w);
            } else {
                r = merker_;
            }
            lh_ = !lh_;           // Takt am Zugriffsende
            return r;
        }
        default: {
            ++zaehler_.taskfile;
            const uint8_t r = uint8_t(platteLesen(Reg(off - 8), false));
            lh_ = false;
            return r;
        }
    }
}

void Gide::torSchreiben(uint8_t port, uint8_t d) {
    const unsigned off = uint8_t(port - cfg_.basis);
    if (off < 4 || off > 0x0F) return;
    switch (off) {
        case 4: return;
        case 5:
            if (cfg_.rtc_vorhanden && rtcSchreibe)
                rtcSchreibe(uint8_t(bus_ ? (bus_->ioAddress() >> 8) & 0x0F : 0), d);
            return;
        case 6: platteSchreiben(Reg::AltStatusDeviceControl, d, true); return;
        case 7: zugriff_ = {GideZugriff::Art::Schreiben, true, 7, d}; return;   // Drive Address ist nur lesbar; den Strobe gibt es
        case 8:
            ++zaehler_.daten_schreiben;
            if (!lh_) {
                merker_ = d;
            } else {
                platteSchreiben(Reg::Data, uint16_t(merker_ | (uint16_t(d) << 8)), false);
            }
            lh_ = !lh_;
            return;
        default:
            ++zaehler_.taskfile;
            if (off == 0x0F) { letzter_befehl_ = d; ++zaehler_.befehle; }
            platteSchreiben(Reg(off - 8), d, false);
            lh_ = false;
            return;
    }
}

}  // namespace k1520
