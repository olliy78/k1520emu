#pragma once
// --em-schatten (boot_trace, k1520dbg): Netzmodell der EM1024/MMU-Platine neben der Karte EM (Entwurf 53 N4).
// Die Karte EM bleibt fuehrend; der Bericht kommt beim Abbau der Maschine auf stderr.
#include <cstdio>
#include <memory>

#ifdef K1520_EM_NETZ_SCHATTEN
#include "core/cards/em_netz/schatten.h"
#endif

namespace emschatten {

/// Halter VOR der Maschine anlegen (er muss sie ueberleben).
#ifdef K1520_EM_NETZ_SCHATTEN
using Halter = std::unique_ptr<emnetz::Schatten>;
#else
using Halter = std::unique_ptr<int>;
#endif

/// Vor powerOn() aufrufen.  false mit Meldung, wenn es hier keinen Schattenlauf gibt.
inline bool haenge(EM* em, Halter& h) {
#ifdef K1520_EM_NETZ_SCHATTEN
    if (!em || !emnetz::Schatten::passt(*em)) {
        std::fprintf(stderr, "--em-schatten: braucht --em em256 oder em1024 in der Grundeinstellung (A8H)\n");
        return false;
    }
    h = std::make_unique<emnetz::Schatten>(*em);
    h->beimEnde = [](const emnetz::Befunde& b) { std::fprintf(stderr, "%s", b.bericht().c_str()); };
    return true;
#else
    (void)em; (void)h;
    std::fprintf(stderr, "--em-schatten: ohne Netzmodell gebaut (K1520_EM_NETZ=OFF)\n");
    return false;
#endif
}

}  // namespace emschatten
