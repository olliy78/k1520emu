/**
 * @file em_netz_schattenlauf.cpp
 * @brief Schattenlauf (Entwurf 53 N3): haengt an JEDE Karte EM eines Testprogramms das Netzmodell.
 *
 * Wird zu test_em*.cpp dazugelinkt; die Tests selbst bleiben unveraendert.  Eine Abweichung laesst den Fall
 * rot werden.  EM_NETZ_BERICHT=1 gibt je Karte den Bericht aus (auch die unbestimmten Bits).
 */
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include "core/cards/em_netz/schatten.h"

namespace {

std::vector<std::unique_ptr<emnetz::Schatten>> g_schatten;
int g_karten = 0;

/// Ein Lauf ohne jeden Schatten waere leer gruen (ist beim ersten Versuch passiert).
struct Wache : ::testing::Environment {
    void TearDown() override {
        if (::testing::UnitTest::GetInstance()->test_to_run_count() > 5) EXPECT_GT(g_karten, 0);
    }
};
const auto* const g_wache = ::testing::AddGlobalTestEnvironment(new Wache);

struct Anhaengen {
    Anhaengen() {
        EM::setNeuHaken([](EM& em) {
            const emnetz::Zeitoption zeit = emnetz::Zeitoption::ausUmgebung();   // EM_NETZ_ZEIT wie --em-schatten=
            if (!emnetz::Schatten::passt(em, zeit)) return;
            ++g_karten;
            auto s = std::make_unique<emnetz::Schatten>(em, zeit);
            s->beimEnde = [](const emnetz::Befunde& b) {
                if (std::getenv("EM_NETZ_BERICHT")) std::printf("%s", b.bericht().c_str());
                if (!b.gut()) ADD_FAILURE() << b.bericht();
            };
            g_schatten.push_back(std::move(s));
        });
    }
} g_anhaengen;

}  // namespace
