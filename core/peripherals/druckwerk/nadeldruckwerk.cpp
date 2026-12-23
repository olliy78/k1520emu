/**
 * @file nadeldruckwerk.cpp
 * @brief Nadeldruckwerk — Zusammenspiel von Wagen, Papier, Kopf und Blatt.
 * @see nadeldruckwerk.h
 */

#include "core/peripherals/druckwerk/nadeldruckwerk.h"

#include <algorithm>
#include <iterator>
#include <utility>

Nadeldruckwerk::Nadeldruckwerk(const NadeldruckParameter& p, std::unique_ptr<Wagen> wagen,
                               const Papierweg::Parameter& papier)
    : p_(p), wagen_(std::move(wagen)), kopf_(p)
{
    // Bahnenzahl auf 1 oder 2 begrenzen (der Zugriff maskiert mit bahnen()-1)
    p_.bahnen = p_.bahnen >= 2 ? 2 : 1;
    for (int i = 0; i < p_.bahnen; ++i) {
        papier_.emplace_back(papier);
        blatt_.push_back(std::make_unique<Blattmodell>(p_.blatt_breite * p_.x_je_takt));
    }
}

void Nadeldruckwerk::netzEin(int wagen_pos)
{
    wagen_->netzEin(wagen_pos);
    for (auto& pw : papier_) pw.netzEin();
    for (auto& b : blatt_) b->leeren();
    text_.leeren();   // gehoert zum Blatt
    kopf_.zaehlerLoeschen();
    for (int i = 0; i < bahnen(); ++i) blattStrecken(i);
}

void Nadeldruckwerk::halt()
{
    wagen_->halt();
    for (auto& pw : papier_) pw.halt();
}

void Nadeldruckwerk::blattStrecken(int bahn)
{
    // das Blatt reicht bis unter die unterste Nadel der aktuellen Papierlage
    blatt_[bahn]->streckeBis(papierY(bahn) + p_.nadel1_y + Nadelkopf::NADELN * p_.nadel_teilung_y);
}

bool Nadeldruckwerk::takt(int ticks)
{
    bool d = wagen_->takt(ticks);
    for (int i = 0; i < bahnen(); ++i) {
        const int lage = papier_[i].lage();
        d |= papier_[i].takt(ticks);
        if (papier_[i].lage() != lage) blattStrecken(i);
    }
    return d;
}

int Nadeldruckwerk::feuere(uint16_t muster, bool kopf_anliegend)
{
    const int x = wagen_->positionPixel(p_.x_je_takt), y = papierY(0), r = wagen_->richtung();
    const int n = kopf_.feuerePixel(muster, x, y, r, kopf_anliegend, *blatt_[0]);
    if (n > 0 && text_.aktiv()) {
        // Rechteck der ganzen Nadelreihe an dieser Stelle (wie in Nadelkopf::feuerePixel gelandet)
        const int x0 = x + (r < 0 ? p_.versatz_rueck : p_.versatz_vor) - p_.punkt_breite / 2;
        const int dx = *std::max_element(std::begin(p_.nadel_x), std::end(p_.nadel_x));
        const int y0 = y + p_.nadel1_y;
        text_.anschlag(x0, y0, x0 + dx + p_.punkt_breite, y0 + Nadelkopf::NADELN * p_.nadel_teilung_y, r);
    }
    return n;
}

void Nadeldruckwerk::blattLeeren()
{
    for (auto& b : blatt_) b->leeren();
    for (int i = 0; i < bahnen(); ++i) blattStrecken(i);
    text_.leeren();
}
