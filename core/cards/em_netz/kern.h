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
 * naechsten (Einheitsverzoegerung).  Mit setzeZeiten() (Stufe N6) bekommt jede Aenderung eines Ausgangs
 * stattdessen ihre Zeit aus den Wegen des Bausteins: Transportverzoegerung, mehrere Aenderungen je Treiber
 * koennen unterwegs sein.  Der Kern kennt weder die EM1024 noch einen Bausteintyp.
 */
#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "zeit.h"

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

    // ─── Laufzeiten (nur fuer setzeZeiten) ───────────────────────────────────
    virtual std::string pinName(int pin) const { return std::to_string(pin); }
    /// Wege dieses Bausteins anhaengen
    virtual void wege(std::vector<Weg>&) const {}
    /// Takt-, Latch- oder Schreibeingang: eine Spitze davor wirkt
    virtual bool istTaktEingang(int) const { return false; }
    /// Busgruppe statt eines Bauteiltyps ("ata"), sonst nullptr
    virtual const char* busgruppe() const { return nullptr; }
    /// Der Baustein braucht keine Zeiten (Oszillator)
    virtual bool ohneZeiten() const { return false; }

protected:
    /// Grenzwerte der Pruefungen mit grenze() holen und den Zustand der Pruefungen ruecksetzen
    virtual void holeGrenzen() {}
    /// Wert in Ticks; -1 = fehlt, die Pruefung entfaellt (steht dann in Netzwerk::uebersprungen())
    int64_t grenze(const char* name);

    bool zeiten() const;
    uint64_t jetzt() const;
    bool geaendert(int pin) const;           ///< in diesem Delta
    /// Zeit seit der letzten Aenderung (0 = in diesem Delta), sehr gross = nie
    uint64_t alter(int pin) const;
    /// wie alter(), aber eine Aenderung in diesem Delta zaehlt nicht (Daten "vor der Flanke")
    uint64_t alterVorher(int pin) const;
    void melde(int pin, Pruefart art, int64_t soll, uint64_t ist);
    void pruefeSetz(int pin, int64_t su) { if (su >= 0 && alterVorher(pin) < static_cast<uint64_t>(su)) melde(pin, Pruefart::Setz, su, alterVorher(pin)); }
    /// Datenwechsel zu kurz nach der Flanke @p flanke (0 = noch keine)
    void pruefeHalt(int pin, uint64_t flanke, int64_t h, Pruefart art = Pruefart::Halt) {
        if (h >= 0 && flanke && geaendert(pin) && jetzt() - flanke < static_cast<uint64_t>(h)) melde(pin, art, h, jetzt() - flanke);
    }
    /// Gerade beendeter Impuls kuerzer als @p tw; @p nurL nur L-Impulse (/MR, /S, /R)
    void pruefePuls(int pin, int64_t tw, bool nurL = false);
    /// Speist das Netz am Pin einen Takt-, Latch- oder Schreibeingang?
    bool speistTakt(int pin) const;
    /// Moegliche Schaltspitze an einem Ausgang
    void meldeSpitze(int pin);

    void eingang(int pin);                   ///< Pin wird gelesen: bei Aenderung neu auswerten
    void ausgang(int pin, const std::string& pinname);  ///< Pin kann treiben
    Pegel lies(int pin) const;
    /// Pegel vor den Aenderungen des laufenden Deltas (Daten "vor der Flanke").
    Pegel vorher(int pin) const;
    bool steigend(int pin) const { return vorher(pin) == Pegel::L && lies(pin) == Pegel::H; }
    void setze(int pin, Pegel p);            ///< stark treiben (U = treibt Unbekanntes)
    void loslassen(int pin);                 ///< hochohmig
    /// Schwach treiben (Widerstand), mit Zeiten erst @p t Ticks spaeter
    void ziehe(int pin, Pegel p, uint64_t t);
    /// Wie loslassen(), mit Zeiten erst @p t Ticks spaeter (Haltezeit eines Ausgangs, fuer den die Tabelle keinen Wert hat)
    void loslassenNach(int pin, uint64_t t);
    /// Wie setze(), aber mit Zeiten erst unbestimmt ab der kleinsten und @p p ab der groessten Zeit der Wege
    void setzeFenster(int pin, Pegel p);
    void anstossen();                        ///< im naechsten Lauf neu auswerten (Inhalt von aussen geaendert)

    Netzwerk& netz_;

private:
    friend class Netzwerk;
    std::string name_;
    std::vector<int> netze_;
    std::vector<int> treiber_;               ///< je Pin, -1 = kein Treiber
    bool vorgemerkt_ = false;

    /// Gebundener Weg
    struct Bogen {
        int netz, wennNetz;                  ///< Netz des Eingangs; Bedingung oder -1
        Pegel nichtBei;
        bool abschalten;
        const char* name;
        uint32_t min, max;                   ///< max mit Lastzuschlag
        uint32_t d[2];                       ///< gewaehlt fuer Uebergang nach L / nach H (Abschalten: d[0])
    };
    std::vector<Bogen> boegen_;              ///< nach Ausgang geordnet
    std::vector<uint32_t> ab_;               ///< Ausgang p: boegen_[ab_[p] .. ab_[p+1]); leer ohne Zeiten
    const Zeitgruppe* gruppe_ = nullptr;

public:
    /// Wert der gebundenen Zeitgruppe (groesste Zeit), 0 ohne Zeiten
    uint32_t grenzwert(const char* name) const;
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
        for (size_t i = 0; i < namen_.size(); ++i)
            if (namen_[i] == name) return static_cast<int>(i);
        return -1;
    }
    const std::string& netzName(int n) const { return namen_[static_cast<size_t>(netz(n))]; }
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
    /// Aenderung zum Zeitpunkt @p um (fruehestens zeit()+1); verdraengt nur ausstehende ab diesem Zeitpunkt
    void treibeUm(int treiber, Pegel p, Staerke s, uint64_t um);

    /// Rechnet bis Ruhe herrscht.  false = schwingt (mehr als @p grenze Deltas), siehe schwingtBei().
    bool beruhige(unsigned grenze = 10000) { return rechne(NIE, grenze); }
    /// Rechnet alles bis einschliesslich @p bis; danach ist zeit() == bis (nie rueckwaerts)
    void laufe(uint64_t bis) { rechne(bis, ~0u); }
    /// Zeitpunkt der letzten Aenderung eines Netzes, 0 = noch nie (seit setzeZeiten)
    uint64_t wechselZeit(int n) const { return netze_[static_cast<size_t>(netz(n))].wechsel; }
    const std::string& schwingtBei() const { return schwingt_; }
    /**
     * Unbestimmtes Netz (nur mit Zeiten): bis wann kommt noch ein bestimmter Wert an?  Gesucht wird an den
     * Treibern und rueckwaerts durch die treibenden Bausteine (SRAM in der Zugriffszeit hinter einem 245).
     * 0 = da kommt nichts, der Wert bleibt offen.
     */
    uint64_t kommtNoch(int n) const;
    Pegel pegel(int n) const { return netze_[static_cast<size_t>(netz(n))].wert; }
    Pegel vorher(int n) const {
        const Netz& x = netze_[static_cast<size_t>(netz(n))];
        return x.stempel == delta_ ? x.alt : x.wert;
    }
    uint64_t zeit() const { return zeit_; }
    uint64_t deltas() const { return delta_; }          ///< Zahl aller gerechneten Deltas
    uint64_t auswertungen() const { return auswertungen_; }

    // ─── Laufzeiten (Stufe N6) ───────────────────────────────────────────────
    /**
     * Ab jetzt mit Zeiten rechnen.  Nur in Ruhe und nach dem Anlegen aller Bausteine; @p t muss so lange
     * leben wie das Netzwerk.  Wirft std::runtime_error bei unbekanntem Bezeichner, Baustein ohne Gruppe oder
     * fehlendem Wert eines Wegs.
     */
    void setzeZeiten(const Zeittabelle& t, Betriebsart art, uint64_t startzahl = 0);
    /// Laufzeiten neu waehlen (Ecken, Zufall), nur in Ruhe
    void wuerfle(uint64_t startzahl);
    bool mitZeiten() const { return mitZeiten_; }
    /// Zurueck zur Einheitsverzoegerung: erst alles Ausstehende ausrechnen.  Die Befunde bleiben; setzeZeiten() kann folgen.
    void verlasseZeiten();
    /// Zeitpruefungen und Befundlisten an/aus (Einschaltphase); vorhandene Befunde bleiben
    void setzePruefungen(bool an) { pruefen_ = an; }
    /// Annahme "Gleichlauf im Chip": Ticks Streuung zwischen den Ausgaengen eines Bausteins, < 0 = aus.
    /// Wirkt ab dem naechsten setzeZeiten()/wuerfle().
    void setzeGleichlauf(int64_t ticks) { gleichlauf_ = ticks; }
    /// Erwartete Verletzungen: sagt @p f ja, wird nur unter erwartet() gezaehlt ("Teil Pin Art")
    void setzeAusnahme(std::function<bool(const std::string& teil, const std::string& pin, Pruefart)> f) { ausnahme_ = std::move(f); }
    const std::map<std::string, uint64_t>& erwartet() const { return erwartet_; }
    void loescheBefunde();

    uint64_t anzahlVerstoesse() const { return verstoesseZahl_; }
    std::vector<Verstossort> verstoesse() const;
    std::vector<Ueberlappung> ueberlappungen() const;   ///< laufende zaehlen bis jetzt
    std::vector<Spitze> spitzen() const;
    /// "U207 (74ACT74): tw" je Pruefung, fuer die der Wert fehlt
    const std::vector<std::string>& uebersprungen() const { return uebersprungen_; }

    // ─── Befunde ─────────────────────────────────────────────────────────────
    int anzahlKonflikte() const { return konflikte_; }
    /// "NETZ: U101.14=0 U102.3=1" je Netz mit Konflikt
    std::vector<std::string> konflikte() const;
    /// Treiber eines Netzes als Text (fuer Meldungen)
    std::string treiberText(int netz) const;

private:
    struct Netz {
        Pegel wert = Pegel::U, alt = Pegel::U;
        uint64_t stempel = 0;
        uint16_t stark[3] = {0, 0, 0};        ///< Anzahl starker Treiber je Pegel
        uint16_t pull[3] = {0, 0, 0};
        std::vector<Baustein*> leser;
        std::vector<int> treiber;
        bool geaendert = false;
        uint64_t wechsel = 0, wechselVor = 0;   ///< letzte und vorletzte Aenderung, 0 = nie
        uint64_t konfliktSeit = 0;              ///< nur mit Zeiten, 0 = kein Konflikt
    };
    struct Treiber {
        int netz;
        std::string name;
        Baustein* baustein;
        int pin;
        Pegel wert = Pegel::U, soll = Pegel::U;
        Staerke staerke = Staerke::Keine, sollStaerke = Staerke::Keine;
        uint64_t faellig = 0;                 ///< 0 = nichts unterwegs (Einheitsverzoegerung)
    };
    /// Ausstehende Aenderung mit Zeitpunkt
    struct Aenderung {
        uint64_t zeit;
        Pegel wert;
        Staerke staerke;
    };
    friend class Baustein;
    static constexpr uint64_t NIE = ~uint64_t{0};
    static constexpr unsigned ID_BITS = 20;   ///< Schlange: Zeit << ID_BITS | Treiber

    bool rechne(uint64_t bis, unsigned grenze);
    void plane(int treiber, Pegel p, Staerke s, uint64_t um);
    void uebernimm(int treiber, Pegel p, Staerke s);
    uint64_t faelligkeit(const Treiber& t, Pegel p, Staerke s) const;
    void ueberlappung(int netz, bool beginn);
    void melde(const Baustein& b, int pin, Pruefart art, uint32_t soll, uint32_t ist);
    void meldeSpitze(const Baustein& b, int pin);
    bool speistTakt(int netz) const;
    void waehle();
    void vormerken(Baustein& b) {
        if (!b.vorgemerkt_) { b.vorgemerkt_ = true; offen_.push_back(&b); }
    }
    void zaehle(Netz& n, Pegel p, Staerke s, int d);
    static Pegel aufloesen(const Netz& n);

    std::vector<Netz> netze_;
    std::vector<std::string> namen_;          ///< je Netz; getrennt, damit Netz klein bleibt
    std::vector<int> ersatz_;                 ///< Draehte: Nummer -> vertretendes Netz
    std::vector<Treiber> treiber_;
    std::vector<std::unique_ptr<Baustein>> bausteine_;
    std::vector<Baustein*> offen_, arbeit_;
    std::vector<int> naechste_, jetzt_;       ///< faellige Treiber im naechsten Delta
    std::vector<std::vector<Aenderung>> warte_;   ///< je Treiber, aufsteigend; leer bis zur ersten Zeitangabe
    std::vector<uint64_t> schlange_;          ///< Min-Heap; verdraengte Eintraege bleiben liegen
    std::vector<int> betroffen_;
    bool mitZeiten_ = false, pruefen_ = true;
    Betriebsart art_ = Betriebsart::Lang;
    uint64_t startzahl_ = 0;
    int64_t gleichlauf_ = -1;
    std::map<std::tuple<const Baustein*, int, Pruefart>, Verstossort> verstoesse_;
    uint64_t verstoesseZahl_ = 0;
    std::function<bool(const std::string&, const std::string&, Pruefart)> ausnahme_;
    std::map<std::string, uint64_t> erwartet_;
    struct Konfliktnetz {
        Ueberlappung laengste;
        std::string treiber;                  ///< Treiber der laufenden Ueberlappung
    };
    std::map<int, Konfliktnetz> ueberlappt_;
    std::map<std::pair<const Baustein*, int>, Spitze> spitzen_;
    std::vector<std::string> uebersprungen_;
    uint64_t zeit_ = 1, delta_ = 1, auswertungen_ = 0;
    int konflikte_ = 0;
    std::string schwingt_;
};

inline bool Baustein::zeiten() const { return netz_.mitZeiten_; }

}  // namespace emnetz
