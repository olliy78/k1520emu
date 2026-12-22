/**
 * @file kern.h
 * @brief Simulationskern des Netzmodells (doc/design/53_em1024_netzmodell.md §3.3): Netze, Treiber, Bausteine.
 *
 * Pegel L, H oder UNBESTIMMT, Treiberstaerke stark / Pull / keiner.  Ein nicht getriebenes Netz ohne Pull ist
 * unbestimmt; es haelt NICHT den alten Pegel.  Zwei starke Treiber mit L und H sind ein Konflikt (Netz
 * unbestimmt, gemeldet mit Bausteinen und Pins).
 *
 * Ereignisgesteuert: eine Aenderung an einem Netz laesst nur die Bausteine neu rechnen, die es lesen.  Ein
 * Durchlauf ("Delta") wertet alle betroffenen Bausteine gegen denselben Stand aus, ihre Ausgaenge wirken im
 * naechsten (Einheitsverzoegerung).  Ueber @ref Laufzeiten bekommt jeder Ausgang stattdessen eine eigene
 * Zeit (Stufe N6).  Der Kern kennt weder die EM1024 noch einen Bausteintyp.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace emnetz {

enum class Pegel : uint8_t { L = 0, H = 1, U = 2 };
enum class Staerke : uint8_t { Keine = 0, Pull = 1, Stark = 2 };

inline Pegel pegel(bool b) { return b ? Pegel::H : Pegel::L; }
/// NICHT mit unbestimmtem Pegel
inline Pegel nicht(Pegel p) { return p == Pegel::U ? Pegel::U : p == Pegel::L ? Pegel::H : Pegel::L; }
inline char zeichen(Pegel p) { return p == Pegel::L ? '0' : p == Pegel::H ? '1' : 'x'; }

class Netzwerk;

/** Basis aller Bausteine.  Ein Pin ist ein Index in die im Konstruktor uebergebene Netzliste. */
class Baustein {
public:
    Baustein(Netzwerk& netz, std::string name, std::vector<int> netze);
    virtual ~Baustein() = default;
    Baustein(const Baustein&) = delete;
    Baustein& operator=(const Baustein&) = delete;

    /// Eingaenge lesen (mit Flankenerkennung ueber vorher()), Ausgaenge setzen.
    virtual void auswerten() = 0;

    const std::string& name() const { return name_; }
    int anzahlPins() const { return static_cast<int>(netze_.size()); }
    int netzVon(int pin) const { return netze_[static_cast<size_t>(pin)]; }

protected:
    void eingang(int pin);                   ///< Pin wird gelesen: bei Aenderung neu auswerten
    void ausgang(int pin, const std::string& pinname);  ///< Pin kann treiben
    Pegel lies(int pin) const;
    /// Pegel vor den Aenderungen des laufenden Deltas (Daten "vor der Flanke").
    Pegel vorher(int pin) const;
    bool steigend(int pin) const { return vorher(pin) == Pegel::L && lies(pin) == Pegel::H; }
    void setze(int pin, Pegel p);            ///< stark treiben (U = treibt Unbekanntes)
    void loslassen(int pin);                 ///< hochohmig
    void anstossen();                        ///< im naechsten Lauf neu auswerten (Inhalt von aussen geaendert)

    Netzwerk& netz_;

private:
    friend class Netzwerk;
    std::string name_;
    std::vector<int> netze_;
    std::vector<int> treiber_;               ///< je Pin, -1 = kein Treiber
    bool vorgemerkt_ = false;
};

/** Laufzeiten je Ausgang (Stufe N6); ohne gilt ueberall 1. */
class Laufzeiten {
public:
    virtual ~Laufzeiten() = default;
    virtual uint32_t verzoegerung(const Baustein& b, int pin, Pegel neu) = 0;
};

class Netzwerk {
public:
    // ─── Aufbau ──────────────────────────────────────────────────────────────
    /// @return Nummer eines neuen Netzes
    int neuesNetz(const std::string& name);
    /// Draht/Bruecke: b wird dasselbe Netz wie a.  Nur VOR dem Anlegen von Bausteinen und Treibern.
    void verbinde(int a, int b);
    int netz(int nummer) const;              ///< Nummer nach den Draehten
    size_t anzahlNetze() const { return netze_.size(); }
    /// Nummer des Netzes mit diesem Namen (vor den Draehten), -1 = unbekannt
    int finde(const std::string& name) const {
        for (size_t i = 0; i < netze_.size(); ++i)
            if (netze_[i].name == name) return static_cast<int>(i);
        return -1;
    }
    const std::string& netzName(int n) const { return netze_[static_cast<size_t>(netz(n))].name; }
    void setzePull(int netz, Pegel p);

    template <class T, class... Args>
    T& neu(Args&&... args) {
        auto p = std::make_unique<T>(*this, std::forward<Args>(args)...);
        T& r = *p;
        bausteine_.push_back(std::move(p));
        vormerken(r);
        return r;
    }

    /// Treiber eines Netzes (Baustein-Pin oder Anschluss von aussen), anfangs hochohmig.
    int neuerTreiber(int netz, const std::string& bezeichnung, Baustein* b = nullptr, int pin = -1);

    // ─── Betrieb ─────────────────────────────────────────────────────────────
    void treibe(int treiber, Pegel p, Staerke s = Staerke::Stark);
    void loslassen(int treiber) { treibe(treiber, Pegel::U, Staerke::Keine); }

    /// Rechnet bis Ruhe herrscht.  false = schwingt (mehr als @p grenze Deltas), siehe schwingtBei().
    bool beruhige(unsigned grenze = 10000);
    const std::string& schwingtBei() const { return schwingt_; }

    Pegel pegel(int n) const { return netze_[static_cast<size_t>(netz(n))].wert; }
    Pegel vorher(int n) const {
        const Netz& x = netze_[static_cast<size_t>(netz(n))];
        return x.stempel == delta_ ? x.alt : x.wert;
    }
    uint64_t zeit() const { return zeit_; }
    uint64_t deltas() const { return delta_; }          ///< Zahl aller gerechneten Deltas
    uint64_t auswertungen() const { return auswertungen_; }

    void setzeLaufzeiten(Laufzeiten* l) { laufzeiten_ = l; }

    // ─── Befunde ─────────────────────────────────────────────────────────────
    int anzahlKonflikte() const { return konflikte_; }
    /// "NETZ: U101.14=0 U102.3=1" je Netz mit Konflikt
    std::vector<std::string> konflikte() const;
    /// Treiber eines Netzes als Text (fuer Meldungen)
    std::string treiberText(int netz) const;

private:
    struct Netz {
        std::string name;
        Pegel wert = Pegel::U, alt = Pegel::U;
        uint64_t stempel = 0;
        uint16_t stark[3] = {0, 0, 0};        ///< Anzahl starker Treiber je Pegel
        uint16_t pull[3] = {0, 0, 0};
        std::vector<Baustein*> leser;
        std::vector<int> treiber;
        bool geaendert = false;
    };
    struct Treiber {
        int netz;
        std::string name;
        Baustein* baustein;
        int pin;
        Pegel wert = Pegel::U, soll = Pegel::U;
        Staerke staerke = Staerke::Keine, sollStaerke = Staerke::Keine;
        uint64_t faellig = 0;                 ///< 0 = nichts unterwegs
    };
    friend class Baustein;

    void vormerken(Baustein& b) {
        if (!b.vorgemerkt_) { b.vorgemerkt_ = true; offen_.push_back(&b); }
    }
    void zaehle(Netz& n, Pegel p, Staerke s, int d);
    static Pegel aufloesen(const Netz& n);

    std::vector<Netz> netze_;
    std::vector<int> ersatz_;                 ///< Draehte: Nummer -> vertretendes Netz
    std::vector<Treiber> treiber_;
    std::vector<std::unique_ptr<Baustein>> bausteine_;
    std::vector<Baustein*> offen_, arbeit_;
    std::vector<int> naechste_, jetzt_;       ///< faellige Treiber im naechsten Delta
    std::multimap<uint64_t, int> spaeter_;    ///< nur mit Laufzeiten
    std::vector<int> betroffen_;
    Laufzeiten* laufzeiten_ = nullptr;
    uint64_t zeit_ = 1, delta_ = 1, auswertungen_ = 0;
    int konflikte_ = 0;
    std::string schwingt_;
};

}  // namespace emnetz
