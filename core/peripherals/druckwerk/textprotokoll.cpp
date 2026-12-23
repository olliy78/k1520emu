#include "core/peripherals/druckwerk/textprotokoll.h"

#include <algorithm>

void Textprotokoll::einrichten(std::vector<Tabelle> tabellen, std::map<uint16_t, std::string> zeichen)
{
    tabellen_ = std::move(tabellen);
    zeichen_ = std::move(zeichen);
    lo_ = 0xFFFF;
    hi_ = 0;
    for (const auto& t : tabellen_) {
        const uint32_t ende = static_cast<uint32_t>(t.basis) + static_cast<uint32_t>(t.schritt) * t.anzahl;
        lo_ = std::min<uint16_t>(lo_, t.basis);
        hi_ = static_cast<uint16_t>(std::max<uint32_t>(hi_, std::min<uint32_t>(ende, 0xFFFF)));
    }
    leeren();
}

void Textprotokoll::gelesenTabelle(uint16_t a)
{
    for (const auto& t : tabellen_) {
        if (a < t.basis) continue;
        const int rel = a - t.basis;
        const int i = rel / t.schritt, off = rel % t.schritt;
        if (i >= t.anzahl) continue;
        const int code = t.erster + i;
        // neue Zelle: andere Zelle, oder ein Byte dieser Zelle wird zum zweiten Mal gelesen ("LL")
        if (code != zelle_ || gelesen_in_zelle_[static_cast<size_t>(off)]) {
            zelle_ = code;
            gelesen_in_zelle_.assign(t.schritt, false);
            wartend_.push_back(static_cast<uint16_t>(code));
            offen_ = false;   // das naechste Stueck beginnt mit dem naechsten Anschlag
        }
        gelesen_in_zelle_[static_cast<size_t>(off)] = true;
        return;
    }
}

void Textprotokoll::anschlag(int x0, int y0, int x1, int y1, int richtung)
{
    if (!aktiv()) return;
    if (!wartend_.empty()) {
        Stueck s;
        s.x0 = x0; s.y0 = y0; s.x1 = x1; s.y1 = y1;
        s.richtung = richtung < 0 ? -1 : 1;
        s.codes = std::move(wartend_);
        wartend_.clear();
        textSetzen(s);
        stuecke_.push_back(std::move(s));
        offen_ = true;
        return;
    }
    if (!offen_ || stuecke_.empty()) return;   // Anschlaege ohne gelesene Zelle (Grafik, Unterstreichen vor dem ersten Zeichen)
    Stueck& s = stuecke_.back();
    s.x0 = std::min(s.x0, x0); s.y0 = std::min(s.y0, y0);
    s.x1 = std::max(s.x1, x1); s.y1 = std::max(s.y1, y1);
}

void Textprotokoll::leeren()
{
    stuecke_.clear();
    wartend_.clear();
    zelle_ = -1;
    offen_ = false;
}

std::string Textprotokoll::utf8(uint16_t code) const
{
    const auto it = zeichen_.find(code);
    if (it != zeichen_.end()) return it->second;
    if (code >= 0x20 && code < 0x7F) return std::string(1, static_cast<char>(code));
    return "\xEF\xBF\xBD";   // U+FFFD
}

void Textprotokoll::textSetzen(Stueck& s) const
{
    s.text.clear();
    if (s.richtung > 0)
        for (uint16_t c : s.codes) s.text += utf8(c);
    else
        for (auto it = s.codes.rbegin(); it != s.codes.rend(); ++it) s.text += utf8(*it);
}
