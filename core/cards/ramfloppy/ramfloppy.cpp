#include "core/cards/ramfloppy/ramfloppy.h"
#include "core/cards/mkd256/mkd256.h"
#include "core/cards/nanos_raf/nanos_raf.h"
#include "core/cards/oss/oss.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace {
constexpr uint8_t kStateVersion = 1;

/// Block: Version, Namenslaenge, Name, Latchlaenge, Latches, Inhaltslaenge (u32), Inhalt.
struct Block {
    std::string    typ;
    const uint8_t* latches = nullptr;
    size_t         latch_n = 0;
    const uint8_t* inhalt = nullptr;
    uint32_t       inhalt_n = 0;
};

bool zerlege(const std::vector<uint8_t>& d, Block& b) {
    size_t i = 0;
    const size_t n = d.size();
    if (n < 2 || d[0] != kStateVersion) return false;
    const size_t name_n = d[1];
    i = 2;
    if (n < i + name_n + 1) return false;
    b.typ.assign(d.begin() + i, d.begin() + i + name_n);
    i += name_n;
    b.latch_n = d[i++];
    if (n < i + b.latch_n + 4) return false;
    b.latches = d.data() + i;
    i += b.latch_n;
    std::memcpy(&b.inhalt_n, d.data() + i, 4);
    i += 4;
    if (n - i != b.inhalt_n) return false;
    b.inhalt = d.data() + i;
    return true;
}
}  // namespace

bool RamFloppyKarte::attachToBus(K1520Bus& bus, std::string& fehler) {
    for (const auto& [ab, anzahl] : tore()) {                 // erst pruefen, dann anmelden
        for (int p = ab; p < ab + anzahl; ++p) {
            if (const BusDevice* d = bus.ioOwner(static_cast<uint8_t>(p))) {
                char buf[128];
                std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
                fehler = buf;
                return false;
            }
        }
    }
    for (const auto& [ab, anzahl] : tore()) bus.registerIO(this, ab, anzahl);
    bus.addMemdiDriver(this);
    return true;
}

void RamFloppyKarte::powerOn() {
    std::fill(mem_.begin(), mem_.end(), uint8_t(0x00));
    latchesAus();
}

bool RamFloppyKarte::ladeInhalt(const std::string& pfad) {
    if (!standbyFaehig()) return false;
    std::ifstream f(pfad, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() != mem_.size()) return false;                // Groesse muss exakt passen
    mem_ = std::move(d);
    return true;
}

bool RamFloppyKarte::speichereInhalt(const std::string& pfad) const {
    if (!standbyFaehig()) return false;
    std::ofstream f(pfad, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(mem_.data()), std::streamsize(mem_.size()));
    return bool(f);
}

void RamFloppyKarte::saveState(std::vector<uint8_t>& o, bool mit_inhalt) const {
    o.push_back(kStateVersion);
    o.push_back(uint8_t(typ_.size()));
    o.insert(o.end(), typ_.begin(), typ_.end());
    o.push_back(uint8_t(latchLaenge()));
    latchesSichern(o);
    const uint32_t n = mit_inhalt ? uint32_t(mem_.size()) : 0;
    const auto* b = reinterpret_cast<const uint8_t*>(&n);
    o.insert(o.end(), b, b + sizeof n);
    if (mit_inhalt) o.insert(o.end(), mem_.begin(), mem_.end());
}

std::string RamFloppyKarte::blockTyp(const std::vector<uint8_t>& block) {
    Block b;
    return zerlege(block, b) ? b.typ : std::string();
}

bool RamFloppyKarte::pruefeState(const std::vector<uint8_t>& block, std::string& fehler) const {
    Block b;
    if (!zerlege(block, b)) { fehler = "Zustand: RAM-Floppy-Block beschaedigt"; return false; }
    if (b.typ != typ_) {
        fehler = "Zustand enthaelt eine RAM-Floppy " + b.typ + ", gesteckt ist " + typ_;
        return false;
    }
    if (b.latch_n != latchLaenge() || (b.inhalt_n != 0 && b.inhalt_n != mem_.size())) {
        fehler = "Zustand: RAM-Floppy-Block beschaedigt";
        return false;
    }
    return true;
}

bool RamFloppyKarte::loadState(const std::vector<uint8_t>& block, std::string& fehler) {
    if (!pruefeState(block, fehler)) return false;
    Block b;
    zerlege(block, b);
    if (b.inhalt_n) std::memcpy(mem_.data(), b.inhalt, b.inhalt_n);   // 0 = nur Latches
    latchesLaden(b.latches);
    return true;
}

const std::vector<std::string>& ramFloppyTypen() {
    static const std::vector<std::string> t = {"nanos1", "nanos2", "nanos3", "nanos4", "oss", "mkd256", "mkd512"};
    return t;
}

std::unique_ptr<RamFloppyKarte> ramFloppyErzeugen(const std::string& typ, int basis, std::string& fehler) {
    if (typ.size() == 6 && typ.compare(0, 5, "nanos") == 0 && typ[5] >= '1' && typ[5] <= '4') {
        const int karten = typ[5] - '0';
        const int b = basis < 0 ? NanosRaf::kBasis : basis;
        if (b % 8 != 0 || b + 8 * karten > 256) {
            fehler = "NANOS-RAF: Basis muss ein Vielfaches von 8 sein und alle Karten muessen bis FFH passen";
            return nullptr;
        }
        return std::make_unique<NanosRaf>(karten, static_cast<uint8_t>(b));
    }
    if (typ == "oss") {
        if (basis >= 0 && basis != OssKarte::kBasis) {
            fehler = "OSS: die Tore EEH/EFH sind fest";
            return nullptr;
        }
        return std::make_unique<OssKarte>();
    }
    if (typ == "mkd256" || typ == "mkd512") {
        if (basis >= 0 && basis != Mkd256::kTor) {
            fehler = "MKD256: das Tor 88H ist fest";
            return nullptr;
        }
        return std::make_unique<Mkd256>(typ == "mkd512" ? 2 : 1);
    }
    std::string liste;
    for (const auto& t : ramFloppyTypen()) liste += (liste.empty() ? "" : "|") + t;
    fehler = "Unbekannte RAM-Floppy '" + typ + "' (none|" + liste + ")";
    return nullptr;
}
