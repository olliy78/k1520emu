/**
 * @file blatt_raster.cpp
 * @brief Blatt -> Graubild (siehe blatt_raster.h).
 */

#include "core/peripherals/druckwerk/blatt_raster.h"

#include <algorithm>
#include <cmath>

namespace {

struct Blatt {
    const uint8_t* bits;
    size_t stride;
    int breite, hoehe, fw, fh;

    bool p(int x, int y) const
    {
        if (x < 0 || x >= breite || y < 0 || y >= hoehe) return false;
        return (bits[static_cast<size_t>(y) * stride + static_cast<size_t>(x >> 3)] & (0x80u >> (x & 7))) != 0;
    }
    /// Beginnt in (x, y) ein ganzer Stempel?
    bool anschlag(int x, int y) const
    {
        for (int dy = 0; dy < fh; ++dy)
            for (int k = 0; k < fw; ++k)
                if (!p(x + k, y + dy)) return false;
        return true;
    }
    /// Deckt ein Stempel, der links oberhalb beginnt, das Pixel (x, y)?
    bool gedeckt(int x, int y) const
    {
        for (int dy = 0; dy < fh; ++dy)
            for (int k = 0; k < fw; ++k)
                if (anschlag(x - k, y - dy)) return true;
        return false;
    }
};

/// Runder Punkt mit Mitte (cx, cy) und Radius r in Rasterpixeln; Kantenglaettung ueber den Abstand zur Pixelmitte.
void punkt(double cx, double cy, double r, const RasterAusschnitt& a, uint8_t* aus, size_t aus_stride)
{
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - r - 0.5)));
    const int x1 = std::min(a.breite - 1, static_cast<int>(std::ceil(cx + r + 0.5)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - r - 0.5)));
    const int y1 = std::min(a.hoehe - 1, static_cast<int>(std::ceil(cy + r + 0.5)));
    for (int iy = y0; iy <= y1; ++iy) {
        const double dy = iy + 0.5 - cy;
        uint8_t* z = aus + static_cast<size_t>(iy) * aus_stride;
        for (int ix = x0; ix <= x1; ++ix) {
            const double dx = ix + 0.5 - cx;
            const double d = std::sqrt(dx * dx + dy * dy);
            const double c = std::clamp(r - d + 0.5, 0.0, 1.0);
            if (c <= 0.0) continue;
            const uint8_t v = static_cast<uint8_t>(c * 255.0 + 0.5);
            if (v > z[ix]) z[ix] = v;
        }
    }
}

}  // namespace

void deckungZuBits(const uint8_t* deckung, size_t stride, int breite, int hoehe, uint8_t schwelle, uint8_t* bits,
                   size_t bit_stride)
{
    if (!deckung || !bits || breite <= 0 || hoehe <= 0) return;
    for (int y = 0; y < hoehe; ++y) {
        const uint8_t* q = deckung + static_cast<size_t>(y) * stride;
        uint8_t* z = bits + static_cast<size_t>(y) * bit_stride;
        for (size_t i = 0; i < bit_stride; ++i) z[i] = 0;
        for (int x = 0; x < breite; ++x)
            if (q[x] >= schwelle) z[x >> 3] |= static_cast<uint8_t>(0x80u >> (x & 7));
    }
}

uint64_t rastereBlatt(const uint8_t* bits, size_t stride, int breite, int hoehe, int punkt_breite, int punkt_hoehe,
                      const RasterAusschnitt& a, uint8_t* aus, size_t aus_stride)
{
    if (!bits || !aus || breite <= 0 || hoehe <= 0 || a.breite <= 0 || a.hoehe <= 0 || a.sx <= 0 || a.sy <= 0) return 0;
    const Blatt b{bits, stride, breite, hoehe, std::max(1, punkt_breite), std::max(1, punkt_hoehe)};
    const double r = std::max(0.0, a.durchmesser) / 2.0;
    // Nur Zeilen/Spalten, deren Punkte das Raster erreichen koennen (Radius und Stempel als Rand).
    const int ya = std::max(0, static_cast<int>(std::floor(a.oy - (r + 1.0) / a.sy)) - b.fh);
    const int yb = std::min(hoehe, static_cast<int>(std::ceil(a.oy + (a.hoehe + r + 1.0) / a.sy)) + 1);
    const int xa = std::max(0, static_cast<int>(std::floor(a.ox - (r + 1.0) / a.sx)) - b.fw);
    const int xb = std::min(breite, static_cast<int>(std::ceil(a.ox + (a.breite + r + 1.0) / a.sx)) + 1);
    const double mx = b.fw / 2.0, my = b.fh / 2.0;
    uint64_t n = 0;
    for (int y = ya; y < yb; ++y) {
        const uint8_t* zeile = bits + static_cast<size_t>(y) * stride;
        for (int x = xa; x < xb; ++x) {
            if ((x & 7) == 0 && x + 8 <= xb && zeile[x >> 3] == 0) {   // leeres Byte ueberspringen
                x += 7;
                continue;
            }
            if (!b.p(x, y)) continue;
            double cx, cy;
            if (b.anschlag(x, y)) {
                cx = x + mx;
                cy = y + my;
            } else if (!b.gedeckt(x, y)) {
                cx = x + 0.5;
                cy = y + 0.5;
            } else {
                continue;
            }
            punkt((cx - a.ox) * a.sx, (cy - a.oy) * a.sy, r, a, aus, aus_stride);
            ++n;
        }
    }
    return n;
}

