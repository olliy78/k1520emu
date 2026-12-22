// em_netz_werkzeug: Netzmodell von der Kommandozeile (Entwurf 53 N2).
//   em_netz_werkzeug nachspiel DATEI   Reizfolge abspielen und vergleichen; Ende 0 = gleich, 1 = Befunde
//   em_netz_werkzeug tempo             Buszyklen je Sekunde messen
#include <cstdio>
#include <cstring>
#include <fstream>

#include "nachspiel.h"

namespace emnetz {
int tempo();   // tempo.cpp
}

int main(int argc, char** argv) {
    if (argc == 3 && !std::strcmp(argv[1], "nachspiel")) {
        std::ifstream f(argv[2]);
        if (!f) {
            std::fprintf(stderr, "%s nicht lesbar\n", argv[2]);
            return 2;
        }
        const emnetz::Nachspiel r = emnetz::nachspielen(f);
        std::fputs(r.bericht().c_str(), stdout);
        return r.gleich() ? 0 : 1;
    }
    if (argc == 2 && !std::strcmp(argv[1], "tempo")) return emnetz::tempo();
    std::fprintf(stderr, "em_netz_werkzeug nachspiel DATEI | tempo\n");
    return 2;
}
