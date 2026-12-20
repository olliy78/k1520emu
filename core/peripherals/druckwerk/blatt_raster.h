/**
 * @file blatt_raster.h
 * @brief Blatt -> Graubild: je Nadelanschlag ein runder, geglaetteter Punkt (Entwurf 49 §15, Merkposten drucker.md Nr. 49).
 *
 * Arbeitet auf einer **Kopie** der Blattbits (Format wie `Blattmodell::lies`: Bit 7 = linkester Punkt), nicht auf dem
 * Blattmodell selbst: der Aufrufer (Oberflaeche, PDF, Druck) haelt dafuer weder die Kernsperre noch - ueber ctypes - den GIL,
 * und die Emulation rechnet waehrenddessen weiter.
 *
 * Anschlaege werden wie in `app/printertool/ausgabe.anschlaege` erkannt: ein Anschlag setzt ein Rechteck von
 * `punkt_breite` x `punkt_hoehe` Pixeln (links oben = Anschlag); Erosion mit diesem Stempel liefert die Anschlaege, gesetzte
 * Pixel, die kein ganzer Stempel deckt, kommen als eigener Punkt (Mitte des Pixels) heraus.
 */

#pragma once
#include <cstddef>
#include <cstdint>

/// Lage des Rasters auf dem Blatt.
struct RasterAusschnitt {
    double ox = 0.0, oy = 0.0;   ///< Blattkoordinate (Pixel, Zeilen) der linken oberen Rasterecke
    double sx = 1.0, sy = 1.0;   ///< Rasterpixel je Blattpixel (waagerecht) bzw. je Blattzeile (senkrecht)
    double durchmesser = 1.0;    ///< Punktdurchmesser in Rasterpixeln (rund im Raster)
    int    breite = 0, hoehe = 0;  ///< Rastergroesse in Pixeln
};

/**
 * Malt die Anschlaege, deren Punkt das Raster beruehrt, als Deckung 0..255 (255 = schwarz) in @p aus; vorhandene Werte
 * bleiben, wo sie dunkler sind (der Aufrufer fuellt vorher, ueblicherweise mit 0).
 * @param bits  @p hoehe Zeilen zu @p stride Bytes, Bit 7 = Pixel 0.
 * @return Zahl der gemalten Punkte.
 */
/**
 * Deckung -> 1 Bit je Pixel (Bit 7 = linkes Pixel, 1 = Punkt, wo Deckung >= @p schwelle), @p bit_stride Bytes je Zeile.
 * Fuer PDF-Bildmasken (Merkposten drucker.md Nr. 49).
 */
void deckungZuBits(const uint8_t* deckung, size_t stride, int breite, int hoehe, uint8_t schwelle, uint8_t* bits,
                   size_t bit_stride);

uint64_t rastereBlatt(const uint8_t* bits, size_t stride, int breite, int hoehe, int punkt_breite, int punkt_hoehe,
                      const RasterAusschnitt& a, uint8_t* aus, size_t aus_stride);

