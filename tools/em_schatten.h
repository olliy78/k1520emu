#pragma once
// --em-schatten (boot_trace, k1520dbg): Netzmodell der EM1024/MMU-Platine neben der Karte EM (Entwurf 53 N4, N5: mit GIDE und Uhr).
// Die Karte EM bleibt fuehrend; der Bericht kommt beim Abbau der Maschine auf stderr.
// --em-schatten=bestueckung=em256[,ram=512][,lang,...]: die Platine als EM256 bestueckt (nur mit --em em256);
//   bestueckung=voll4m: mit der 4-MB-RAM-Platine und ihrem GAL MAPCTL (die Software nutzt das unterste Megabyte).
// N6, mit Laufzeiten: --em-schatten=lang|kurz|ecken|zufall[,saat=N][,neu=N][,ab=N][,fenster=W/P][,osz][,gleichlauf=NS][,mhz=4|7|8[,taktfrei]][,mreq=NS]
//   mhz=8 stellt auch JP401 (Takt des U8001); mreq=NS: kleinster Abstand CLK fallend -> /MREQ (ANNAHME 1).
#include <cstdio>
#include <memory>

#include "core/cards/gide/gide.h"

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

/// Vor powerOn() aufrufen.  false mit Meldung, wenn es hier keinen Schattenlauf gibt.  Eine GIDE auf D0H mit Uhr
/// (so sitzt sie auf der Platine) laeuft mit, jede andere bleibt unverglichen.
inline bool haenge(EM* em, Halter& h, k1520::Gide* gide = nullptr, const char* zeit = nullptr) {
#ifdef K1520_EM_NETZ_SCHATTEN
    emnetz::Zeitoption z;
    std::string fehler;
    if (zeit && !emnetz::Zeitoption::lies(zeit, z, fehler)) {
        std::fprintf(stderr, "--em-schatten=: %s\n", fehler.c_str());
        return false;
    }
    if (!em || !emnetz::Schatten::passt(*em, z)) {
        std::fprintf(stderr, z.em256 ? "--em-schatten=bestueckung=em256: braucht --em em256 in der Grundeinstellung (A8H)\n"
                                     : "--em-schatten: braucht --em em256 oder em1024 in der Grundeinstellung (A8H)\n");
        return false;
    }
    h = std::make_unique<emnetz::Schatten>(*em, z);
    if (gide && z.em256) std::fprintf(stderr, "--em-schatten: GIDE nicht verglichen (die Bestueckung em256 hat keine)\n");
    else if (gide) {
        if (gide->config().basis == 0xD0 && gide->config().rtc_vorhanden) gide->setSpiegel(h.get());
        else std::fprintf(stderr, "--em-schatten: GIDE nicht verglichen (auf der Platine: Basis D0H mit Uhr)\n");
    }
    h->beimEnde = [](const emnetz::Befunde& b) { std::fprintf(stderr, "%s", b.bericht().c_str()); };
    return true;
#else
    (void)em; (void)h; (void)gide; (void)zeit;
    std::fprintf(stderr, "--em-schatten: ohne Netzmodell gebaut (K1520_EM_NETZ=OFF)\n");
    return false;
#endif
}

}  // namespace emschatten
