/**
 * @file machine.h
 * @brief Maschinenneutrale Schnittstelle, ueber die die C-ABI eine Maschine bedient.
 *
 * Der Kern kennt mehr als eine K1520-Maschine (A5120, K8915 — `K1520MachineType`
 * in `core/api/k1520_api.h`).  `k1520_api.cpp` spricht ausschliesslich ueber diese
 * Klasse; welche Maschine hinter dem Handle steht, entscheidet allein
 * `k1520_create*`.  Enthalten ist **genau** das, was die C-ABI braucht — nicht
 * mehr.  Was einer Maschine eigen ist (beim A5120 die ZVE2, der DMA-Beobachter,
 * der gehaltene Bus, Savestates), bleibt in der konkreten Klasse und wird von
 * Werkzeugen (`k1520dbg`, `boot_trace`) direkt ueber sie benutzt.
 *
 * @see doc/design/16_k8915.md §7.1
 */

#pragma once
#include "core/bus/k1520_bus.h"
#include "core/cards/gide/gide.h"
#include "core/cards/hdc8767/hdc8767.h"
#include "core/cards/xt_adapter/xt_adapter.h"
#include "core/cards/gun_usb/gun_usb.h"
#include "core/cards/gun_net/gun_net.h"
#include "core/cards/k5020/k5020.h"
#include "core/cards/k6022/k6022.h"
#include "core/cards/raf/raf.h"
#include "core/cards/ramfloppy/ramfloppy.h"
#include "core/cards/sound_k1520/sound_k1520.h"
#include "core/audio/ausgabe.h"
#include "core/peripherals/floppy_drive/disk_image.h"
#include "core/peripherals/floppy_drive/format_catalog.h"
#include "core/serial/hub.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace k1520::klingel_detail {
/**
 * @brief Steckt eine SOUND-Karte, schreibt sie durch diesen Mischer: ein angestossener Klingelton wird auf die
 *        naechsten Abtastwerte der Karte addiert (zwei Schreiber in derselben Strecke ergaeben sonst Salat).  Beide
 *        laufen im Emulationsfaden, keine Sperre noetig.
 */
class Mischer final : public k1520::audio::TonSenke {
public:
    k1520::audio::TonSenke* ziel = nullptr;
    void anstossen(const std::vector<float>* ton) { ton_ = ton; pos_ = 0; }
    void schreibe(const float* lr, std::size_t frames) override {
        if (!ziel) return;
        if (!ton_ || pos_ >= ton_->size()) { ziel->schreibe(lr, frames); return; }
        puffer_.assign(lr, lr + 2 * frames);
        for (std::size_t i = 0; i < puffer_.size() && pos_ < ton_->size(); ++i) puffer_[i] += (*ton_)[pos_++];
        ziel->schreibe(puffer_.data(), frames);
    }
private:
    const std::vector<float>* ton_ = nullptr;
    std::size_t pos_ = 0;
    std::vector<float> puffer_;
};
}  // namespace k1520::klingel_detail

class K1520Machine {
public:
    virtual ~K1520Machine() = default;

    // ─── Lebenslauf ────────────────────────────────────────────────────────────
    virtual void powerOn() = 0;
    virtual void reset() = 0;
    /** @brief Bis zu @p max_cycles Takte ausfuehren; liefert die verbrauchten Takte. */
    virtual int  run(int max_cycles) = 0;
    /** @brief Anhalten anfordern (wirkt nach dem laufenden Befehl, fadensicher). */
    virtual void stop() = 0;
    /**
     * @brief NMI-Taster: eine /NMI-Flanke an die CPU (fadensicher, zugestellt am
     *        Anfang des naechsten run()).  Vorgabe: keine Wirkung — der A5120 hat
     *        keinen NMI-Taster (die K2526 kennt /NMI nur aus der Q240-Schutzlogik).
     *        K8915: ROM 0066H = Lampen aus + Selbsttest von vorn; unter SCPX liegt
     *        dort RAM — Verhalten wie am Geraet, nicht abgefangen (§3.6, §6.12).
     */
    virtual void nmi() {}

    // ─── Bild ──────────────────────────────────────────────────────────────────
    virtual const uint8_t* framebuffer() const = 0;
    virtual int  fbWidth()  const = 0;
    virtual int  fbHeight() const = 0;
    virtual bool fbDirty()  const = 0;
    /// Farbbild: der Framebuffer traegt Farbindizes.  Rueckgabe = Zahl der Farben (0 = einfarbig,
    /// Vorgabe); bei @p cap >= Zahl werden sie als 0x00RRGGBB nach @p rgb geschrieben.
    virtual int fbPalette(uint32_t* /*rgb*/, int /*cap*/) const { return 0; }
    virtual void fbClearDirty() = 0;
    virtual void setConsoleMode(bool on) = 0;
    virtual bool consolePoll(int& x, int& y, char& ch) = 0;
    /**
     * @brief Ein Byte des Textbildspeichers (80 × 24, zeilenweise) direkt von der
     *        Bildschirmkarte — NICHT ueber die CPU-Sicht (`memReadDebug`), die beim
     *        K8915 je nach A8H den Bildspeicher ueberdeckt (§8a AP-E4b).
     * @return Rohbyte samt Bit 7 (Attribut/Cursor); 0 ausserhalb des Bildes.
     */
    virtual uint8_t screenChar(int col, int row) const = 0;

    // ─── Tastatur (fadensicher eingereiht, verbraucht in run()) ───────────────
    virtual void keyPress(uint32_t qt_keycode, bool shift, bool ctrl) = 0;
    virtual void keyRelease(uint32_t qt_keycode) = 0;
    /**
     * @brief Tastenwiederholung in Echtzeit statt in Maschinentakten zaehlen.
     *
     * Fuer die Oberflaeche: dort ist der Rechnertakt einstellbar, die Tastatur hat
     * aber ihren eigenen Quarz.  Vorgabe aus (Tests/Werkzeuge bleiben
     * wiederholbar).  Fadensicher.  @see core/peripherals/tasten_uhr.h
     */
    virtual void setKeyRepeatRealtime(bool an) = 0;
    /** @brief Anzeigen der Tastatur; Bitbelegung je Tastaturmodell (0 = keine). */
    virtual uint8_t keyboardLeds() const { return 0; }

    // ─── Anzeigen ausserhalb des Bildes (AP-E4b; Vorgabe = keine, A5120) ───────
    /** @brief Maschinentyp als Wert von `K1520MachineType` (0 = A5120). */
    virtual int machineType() const { return 0; }
    /** @brief Rohbyte des Anzeigefelds (K8915: Latch 61H, aktiv low); 0 = keins. */
    virtual uint8_t panelLamps() const { return 0; }
    /** @brief Fortlaufender Zaehler der Summertoene (die Oberflaeche bildet die Differenz). */
    virtual uint32_t bellCount() const { return 0; }

    /**
     * @brief Klingel im Kern (Anwenderentscheid 2026-12-21: ohne QtMultimedia, leise): nach jeder run()-Scheibe gerufen
     *        (k1520_run).  Waechst @ref bellCount, schreibt die Maschine EINEN kurzen Piezo-Ton (2 kHz, 120 ms, Spitze 25 %)
     *        in ihre Tonstrecke, sobald jemand zuhoert (audioStart, Echtzeit, nicht stumm, oder WAV-Mitschrift).  Mit
     *        SOUND-Karte wird der Ton deren Abtastwerten beigemischt (klingel_detail::Mischer), sonst direkt geschrieben.
     *        Mehrere Toene innerhalb von 120 ms Maschinenzeit verschmelzen zu einem.
     */
    void klingelNachRun(int takte);

    // ─── Disketten ─────────────────────────────────────────────────────────────
    virtual bool mountDisk(int drive, const std::string& path,
                           const std::string& format_name, bool write_protect) = 0;
    virtual bool mountDiskImage(int drive, std::unique_ptr<DiskImage> img,
                                bool write_protect) = 0;
    virtual bool createDisk(int drive, const std::string& path,
                            const std::string& format_name, bool write_protect) = 0;
    virtual bool saveDiskAs(int drive, const std::string& path,
                            const std::string& format_name) = 0;
    virtual bool unmountDisk(int drive) = 0;
    virtual bool flushDisks() = 0;

    virtual bool isDiskRawCompatible(int drive) const = 0;
    virtual std::string diskPath(int drive) const = 0;
    virtual std::string diskContainer(int drive) const = 0;
    virtual std::string diskNotice(int drive) const = 0;
    /// Metadaten des Container (.cqm: description|label|comment|interleave|skew|cylinders|crc; .td0: version|timestamp|comment|rate|tracks|sectors|warnings; .imd: ohne rate).
    virtual std::string diskContainerInfo(int, const std::string&) const { return ""; }
    virtual std::string detectedFormatName(int drive) const = 0;
    virtual std::string defaultFormatName(int drive) const = 0;
    virtual std::vector<std::string> compatibleFormats(int drive) const = 0;
    virtual std::string formatDescription(const std::string& format_name) const = 0;
    virtual const FormatCatalog& formatCatalog() const = 0;

    virtual bool isDiskActive(int drive) const = 0;
    virtual bool isDiskWriteProtected(int drive) const = 0;
    virtual bool isDiskLedOn(int drive) const = 0;
    virtual bool isMotorOn(int drive) const = 0;
    virtual bool isHeadLoaded() const = 0;
    virtual void setDiskWriteProtect(int drive, bool wp) = 0;

    // ─── Serielle Schnittstellen nach aussen (Entwurf 19 §8, AP-S5) ────────────
    /**
     * @brief Der `SerialHub` der Maschine (einer je Maschine): Einstellen, Starten,
     *        Status der einstellbaren Schnittstellen.  Index i = Reihenfolge der
     *        Anmeldung = Reihenfolge von `serielleAnschluesse()` = Index der C-ABI.
     *        nullptr = Maschine ohne Schnittstellen.
     */
    virtual k1520::serial::SerialHub* serialHub() { return nullptr; }
    /// Die einstellbaren Schnittstellen (Anschluesse der Karten), in Hub-Reihenfolge.
    virtual std::vector<k1520::serial::SerialAnschluss*> serielleAnschluesse() { return {}; }
    /// Fest verdrahtete, NICHT einstellbare Schnittstellen (Tastatur) als Anzeigename,
    /// z. B. "Tastatur K7637 (X4)" — Quelle fuer `k1520_serial_fixed_name` (Leitsatz 7/8).
    virtual std::vector<std::string> festeSchnittstellen() const { return {}; }

    // ─── Alter Unterbau: DFUE und Drucker als Rueckruf/Einspeisen ───────────────
    // Bleibt fuer Tests und `k1520_serial_set_rx_cb`/`k1520_serial_send` (Entwurf 19 §8).
    // `set…Callback`: Byte, das der Gast SENDET (in seiner Zeichenzeit, ueber den
    // Wandler getaktet); `…Send`: Byte, das von AUSSEN im Empfaenger ankommt.  Belegt
    // ein Transport oder der Rx/Tx-Loop die Schnittstelle, gehen beide ins Leere.
    // A5120: DFUE = DFÜ/V.24 (K8025 A33-A), Drucker = K8025 A32-B.
    // K8915: DFUE = DFÜ/IFSS2 (SIO2-A), Drucker = Drucker/IFSS1 (SIO1-B).
    using SerialCb = std::function<void(uint8_t)>;
    virtual void setDFUECallback(SerialCb cb) = 0;
    virtual void dfueSend(uint8_t byte) = 0;
    virtual void setPrinterCallback(SerialCb) {}
    virtual void printerSend(uint8_t) {}

    // ─── Diagnose ──────────────────────────────────────────────────────────────
    virtual uint8_t memReadDebug(uint16_t addr) = 0;
    virtual void    memWriteDebug(uint16_t addr, uint8_t data) = 0;
    virtual uint8_t ioReadDebug(uint8_t port) = 0;
    virtual std::string lastError() const = 0;

    /**
     * @brief Hat die Maschine einen K1520-Bus fuer Zusatzkarten (RAF, K6022)?  Vorgabe ja;
     *        der P8000 hat keinen (Dekoder nur 00H–3FH, Entwurf 25 §10.1) und liefert false —
     *        dann scheitern @ref installRaf / @ref installK6022 mit Grund.
     */
    virtual bool zusatzkartenSteckbar() const { return true; }

    // ─── RAM-Floppy RAF 128/512/2M (doc/design/22_raf512.md §5.2, AP-R2) ──────
    // In allen drei Maschinen dieselbe Karte auf 88H/89H.  Gesteckt wird NACH dem
    // Anlegen und VOR dem ersten run()/reset() — so braucht die C-ABI keine weitere
    // `k1520_create_*`-Variante je Kombination (EM × RAF × PRG-Variante, §6).  Ein
    // powerOn() davor ist erlaubt: die frische Karte ist im Netz-Ein-Zustand.
    /**
     * @brief Steckt eine RAF der Bauart @p typ auf 88H/89H.
     * @return false (Grund in @ref rafFehler) nach dem ersten run()/reset(), wenn
     *         schon eine RAF steckt oder 88H/89H belegt ist.
     */
    bool installRaf(RAF::Typ typ) {
        raf_fehler_.clear();
        if (!zusatzkartenSteckbar()) {
            raf_fehler_ = "Diese Maschine hat keinen K1520-Steckplatz fuer eine RAF";
            return false;
        }
        if (!bestueckbar_) {
            raf_fehler_ = "RAF nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (raf_) {
            raf_fehler_ = "Es steckt bereits eine RAF";
            return false;
        }
        RAF::Config c;
        c.typ = typ;
        auto karte = std::make_unique<RAF>(c);
        try {
            karte->attachToBus(systemBus());   // wirft bei belegtem Port
        } catch (const std::exception& e) {
            raf_fehler_ = e.what();
            return false;
        }
        karte->powerOn();
        raf_ = std::move(karte);
        return true;
    }
    /** @brief Die gesteckte RAF (nullptr = keine). */
    RAF*       raf()       { return raf_.get(); }
    const RAF* raf() const { return raf_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installRaf ("" = keiner). */
    const std::string& rafFehler() const { return raf_fehler_; }

    // ─── Lochstreifen: ADA K6022 / SIF1000 (doc/design/23_lochstreifen.md §3, AP-L1) ──
    // In allen drei Maschinen dieselbe Karte, fest auf E0H–E7H (Stanzer E0H–E3H, Leser
    // E4H–E7H).  Gesteckt wird wie die RAF NACH dem Anlegen und VOR dem ersten
    // run()/reset().  Die Maschine haengt beide PIOs in ihre Interruptkette
    // (@ref k6022Einketten), taktet die Karte im Laufweg (@ref k6022Takt) und setzt sie
    // beim systemweiten /RESET zurueck (@ref k6022Reset).  Kein Teil des Save-State (§2).
    /**
     * @brief Steckt die K6022 auf E0H–E7H.
     * @return false (Grund in @ref k6022Fehler) nach dem ersten run()/reset(), wenn
     *         schon eine K6022 steckt oder eines der Tore E0H–E7H belegt ist.
     */
    bool installK6022() {
        k6022_fehler_.clear();
        if (!zusatzkartenSteckbar()) {
            k6022_fehler_ = "Diese Maschine hat keinen K1520-Steckplatz fuer eine K6022";
            return false;
        }
        if (!bestueckbar_) {
            k6022_fehler_ = "K6022 nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (k6022_) {
            k6022_fehler_ = "Es steckt bereits eine K6022";
            return false;
        }
        // Erst pruefen, dann anmelden: registerIO wirft erst am belegten Tor und liesse
        // die davor angemeldeten auf eine Karte zeigen, die es gleich nicht mehr gibt.
        K1520Bus& bus = systemBus();
        for (int p = K6022_BASIS; p < K6022_BASIS + 8; ++p) {
            if (const BusDevice* d = bus.ioOwner(static_cast<uint8_t>(p))) {
                char buf[96];
                std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
                k6022_fehler_ = buf;
                return false;
            }
        }
        auto karte = std::make_unique<K6022>(k6022TaktHz());
        karte->attachToBus(bus);
        k6022_ = std::move(karte);
        k6022Einketten(*k6022_);
        bus.markIntDirty();
        return true;
    }
    /** @brief Die gesteckte K6022 (nullptr = keine). */
    K6022*       k6022()       { return k6022_.get(); }
    const K6022* k6022() const { return k6022_.get(); }
    // ─── RAM-Floppys mit Speicherfenster (Entwurf 55 §5.2: NANOS-RAF, OSS, MKD256) ──
    // Wie die RAF: nach dem Anlegen, VOR dem ersten run()/reset().  Nur A5120/A5130/K8924
    // (@ref unterstuetztRamFloppy).  Eine Maschine haelt EINE solche Bestueckung.
    virtual bool unterstuetztRamFloppy() const { return false; }
    /**
     * @brief Steckt die Bestueckung @p typ (@ref ramFloppyTypen).
     * @param basis erstes E/A-Tor, -1 = Vorgabe der Karte.
     * @return false (Grund in @ref ramFloppyFehler), nichts veraendert.
     */
    bool installRamFloppy(const std::string& typ, int basis = -1) {
        ram_floppy_fehler_.clear();
        if (!unterstuetztRamFloppy()) {
            ram_floppy_fehler_ = "Diese Maschine nimmt keine RAM-Floppy '" + typ + "' auf (nur A5120/A5130/K8924)";
            return false;
        }
        if (!bestueckbar_) {
            ram_floppy_fehler_ = "RAM-Floppy nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (ram_floppy_) {
            ram_floppy_fehler_ = "Es steckt bereits eine RAM-Floppy (" + ram_floppy_->typ() + ")";
            return false;
        }
        auto karte = ramFloppyErzeugen(typ, basis, ram_floppy_fehler_);
        if (!karte || !karte->attachToBus(systemBus(), ram_floppy_fehler_)) return false;
        ram_floppy_ = std::move(karte);
        return true;
    }
    /** @brief Die gesteckte RAM-Floppy (nullptr = keine). */
    RamFloppyKarte*       ramFloppy()       { return ram_floppy_.get(); }
    const RamFloppyKarte* ramFloppy() const { return ram_floppy_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installRamFloppy ("" = keiner). */
    const std::string& ramFloppyFehler() const { return ram_floppy_fehler_; }

    /** @brief Grund des letzten gescheiterten @ref installK6022 ("" = keiner). */
    const std::string& k6022Fehler() const { return k6022_fehler_; }
    /// Feste Basis der K6022 in allen Maschinen (Entwurf 23 §2).
    static constexpr uint8_t K6022_BASIS = 0xE0;

    // ─── Kassette: AKB K5020 + zwei K5200 (doc/design/29_kassette.md §2, AP K5) ──────
    // Wie die K6022: nach dem Anlegen, VOR dem ersten run()/reset() gesteckt; die Maschine
    // haengt beide PIOs (Daten vor Steuer) hinten an die Interruptkette, taktet die Karte im
    // Laufweg (@ref k5020Takt, Instruktionstakte), schreibt gebundene Baender je run()-Scheibe
    // zurueck (@ref k5020AutoFlush) und setzt sie beim /RESET zurueck (Baender bleiben liegen).
    // Basis je Maschine (@ref k5020Basis): A5120 30H, K8915 D0H, PRG 710 30H.  Kein Save-State.
    /**
     * @brief Steckt die K5020 auf @ref k5020Basis … +7.
     * @return false (Grund in @ref k5020Fehler) nach dem ersten run()/reset(), bei doppeltem
     *         Stecken oder belegtem Tor.
     */
    bool installK5020() {
        k5020_fehler_.clear();
        if (!zusatzkartenSteckbar()) {
            k5020_fehler_ = "Diese Maschine hat keinen K1520-Steckplatz fuer eine K5020";
            return false;
        }
        if (!bestueckbar_) {
            k5020_fehler_ = "K5020 nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (k5020_) {
            k5020_fehler_ = "Es steckt bereits eine K5020";
            return false;
        }
        K1520Bus& bus = systemBus();
        const int basis = k5020Basis();
        for (int p = basis; p < basis + 8; ++p) {   // erst pruefen, dann anmelden (wie K6022)
            if (const BusDevice* d = bus.ioOwner(static_cast<uint8_t>(p))) {
                char buf[96];
                std::snprintf(buf, sizeof buf, "E/A-Tor %02XH belegt (%s)", p, d->deviceName());
                k5020_fehler_ = buf;
                return false;
            }
        }
        K5020::Config cfg;
        cfg.basis = static_cast<uint8_t>(basis);
        cfg.takt_hz = k6022TaktHz();
        k5020Konfigurieren(cfg);
        auto karte = std::make_unique<K5020>(cfg);
        karte->attachToBus(bus);
        k5020_ = std::move(karte);
        k5020Einketten(*k5020_);
        bus.markIntDirty();
        return true;
    }
    /** @brief Die gesteckte K5020 (nullptr = keine). */
    K5020*       k5020()       { return k5020_.get(); }
    const K5020* k5020() const { return k5020_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installK5020 ("" = keiner). */
    const std::string& k5020Fehler() const { return k5020_fehler_; }
    /**
     * @brief Kassettenlaufwerk @p drive der Maschine (C-ABI `k1520_tape_*`), nullptr = keins.
     *        Vorgabe: die beiden Laufwerke einer gesteckten K5020 (0/1).  Der MC80.2x liefert
     *        das fest eingebaute SK 1200 seiner MBI als Laufwerk 0 (AP M11).
     */
    virtual kassette::KassettenLaufwerk* kassettenLaufwerk(int drive) {
        if (!k5020_ || drive < 0 || drive > 1) return nullptr;
        return &k5020_->laufwerk(drive);
    }

    // ─── XT-Festplattenadapter WD1002/OMTI auf 40H-43H (Entwurf 55 K9) ─────────────
    // Wie die GIDE: nach dem Anlegen, VOR dem ersten run()/reset().  Nur A5120/A5130/K8924
    // (@ref unterstuetztXtAdapter; CP/A `hdsk=1`, Laufwerk H:).  Kein Interrupt, kein Save-State.
    virtual bool unterstuetztXtAdapter() const { return false; }
    /**
     * @brief Steckt den Adapter.
     * @param abbild Plattenabbild ("" = ohne Platte); @param g Geometrie (Zylinder 0 = aus der Groesse)
     * @return false (Grund in @ref xtFehler), nichts veraendert.
     */
    bool installXtAdapter(const std::string& abbild = "",
                          k1520::XtAdapter::Geometrie g = k1520::XtAdapter::Geometrie()) {
        xt_fehler_.clear();
        if (!unterstuetztXtAdapter()) {
            xt_fehler_ = "Diese Maschine nimmt keinen XT-Festplattenadapter auf (nur A5120/A5130/K8924)";
            return false;
        }
        if (!bestueckbar_) { xt_fehler_ = "XT-Festplattenadapter nur vor dem ersten Lauf/Reset steckbar"; return false; }
        if (xt_)           { xt_fehler_ = "Es steckt bereits ein XT-Festplattenadapter"; return false; }
        auto karte = std::make_unique<k1520::XtAdapter>();
        const std::string grund = karte->belegtGrund(systemBus());   // erst pruefen, dann anmelden
        if (!grund.empty()) { xt_fehler_ = grund; return false; }
        if (!abbild.empty() && !karte->abbildOeffnen(abbild, g, &xt_fehler_)) return false;
        karte->attachToBus(systemBus());
        xt_ = std::move(karte);
        return true;
    }
    /** @brief Der gesteckte Adapter (nullptr = keiner). */
    k1520::XtAdapter*       xtAdapter()       { return xt_.get(); }
    const k1520::XtAdapter* xtAdapter() const { return xt_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installXtAdapter ("" = keiner). */
    const std::string& xtFehler() const { return xt_fehler_; }

    // ─── Festplattencontroller HDC 045-8767 auf 70H-7FH (Entwurf 55a, AP K12) ───────
    // Wie der XT-Adapter: nach dem Anlegen, VOR dem ersten run()/reset().  Nur K8915 V3
    // (@ref unterstuetztHdc).  WD1010 + Z80-DMA + Z80-CTC; CTC und DMA haengen hinten in der
    // Interruptkette.  Kein Save-State (die Maschine hat keinen).
    virtual bool unterstuetztHdc() const { return false; }
    /**
     * @brief Steckt den HDC 045-8767; @p abbild (leer = ohne Medium) ist eine vorhandene
     *        `.img`/`.img.gz` mit Zylinder x 5 x 17 x 512 Byte.
     * @return false (Grund in @ref hdcFehler), nichts veraendert.
     */
    bool installHdc(const std::string& abbild = "") {
        hdc_fehler_.clear();
        if (!unterstuetztHdc()) {
            hdc_fehler_ = "Diese Maschine nimmt keinen Festplattencontroller 045-8767 auf (nur K8915 V3)";
            return false;
        }
        if (!bestueckbar_) { hdc_fehler_ = "Festplattencontroller nur vor dem ersten Lauf/Reset steckbar"; return false; }
        if (hdc_)          { hdc_fehler_ = "Es steckt bereits ein Festplattencontroller"; return false; }
        auto karte = std::make_unique<k1520::Hdc8767>(nenntaktHz());
        const std::string grund = karte->belegtGrund(systemBus());   // erst pruefen, dann anmelden
        if (!grund.empty()) { hdc_fehler_ = grund; return false; }
        if (!abbild.empty() && !karte->abbildOeffnen(abbild, &hdc_fehler_)) return false;
        karte->attachToBus(systemBus());
        hdc_ = std::move(karte);
        hdcAnschliessen(*hdc_);
        return true;
    }
    k1520::Hdc8767*       hdc()       { return hdc_.get(); }
    const k1520::Hdc8767* hdc() const { return hdc_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installHdc ("" = keiner). */
    const std::string& hdcFehler() const { return hdc_fehler_; }

    // ─── GIDE: IDE-Karte mit ATA-Platte und RTC 72421 (doc/design/50_gun_gide.md, AP G4) ──────
    // Wie K5020/K6022: nach dem Anlegen, VOR dem ersten run()/reset() gesteckt.  Die Basis (Jumper
    // ja4..ja7) und das Vorhandensein der RTC stellt der Aufrufer ein (@p cfg); die Karte belegt
    // basis+4 .. basis+F.  Kein Interrupt, kein /WAIT, kein Save-State.  Die Maschine meldet ihr in
    // der Laufschleife die absolute Taktzahl (@ref gideTakt), setzt sie beim /RESET zurueck
    // (@ref gideReset; das Plattenabbild und die RTC bleiben) und beim Netz-Ein (@ref gidePowerOn).
    /**
     * @brief Steckt eine GIDE.
     * @param cfg    Bestueckung/Jumper (Basis, RTC bestueckt)
     * @param rtc    Zeitpolitik der RTC (nur mit cfg.rtc_vorhanden); nullptr = Vorgaben.  Der Takt
     *               (`takt_hz`) wird IMMER auf den Maschinentakt gesetzt — den kennt nur die Maschine.
     * @param abbild Plattenabbild ("" = ohne Medium); Fehler beim Oeffnen = false, Karte bleibt ungesteckt
     * @return false (Grund in @ref gideFehler) nach dem ersten run()/reset(), bei doppeltem Stecken,
     *         ungueltiger Basis, belegtem Tor oder nicht oeffenbarem Abbild.
     */
    bool installGide(const k1520::Gide::Config& cfg, const k1520::Gide::RtcConfig* rtc = nullptr,
                     const std::string& abbild = "") {
        gide_fehler_.clear();
        if (!zusatzkartenSteckbar()) {
            gide_fehler_ = "Diese Maschine hat keinen K1520-Steckplatz fuer eine GIDE";
            return false;
        }
        if (!bestueckbar_) {
            gide_fehler_ = "GIDE nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (gide_) {
            gide_fehler_ = "Es steckt bereits eine GIDE";
            return false;
        }
        std::unique_ptr<k1520::Gide> karte;
        try {
            karte = std::make_unique<k1520::Gide>(cfg);   // wirft bei Basis mit gesetztem Tiefnibble
        } catch (const std::exception& e) {
            gide_fehler_ = e.what();
            return false;
        }
        K1520Bus& bus = systemBus();
        if (const std::string g = karte->belegtGrund(bus); !g.empty()) {   // erst pruefen, dann anmelden
            gide_fehler_ = g;
            return false;
        }
        if (!abbild.empty()) {
            std::string f;
            if (!karte->platte().abbildOeffnen(abbild, k1520::AtaGeraet::Geometrie(), &f)) {
                gide_fehler_ = f.empty() ? "Abbild nicht oeffenbar: " + abbild : f;
                return false;
            }
        }
        if (cfg.rtc_vorhanden) {
            k1520::Gide::RtcConfig rc = rtc ? *rtc : k1520::Gide::RtcConfig();
            rc.takt_hz = k6022TaktHz();   // Maschinentakt (Name historisch: die virtuelle Funktion gilt je Maschine)
            karte->rtcAnlegen(rc);
        }
        karte->attachToBus(bus);
        karte->powerOn();
        gide_ = std::move(karte);
        return true;
    }
    /** @brief Die gesteckte GIDE (nullptr = keine). */
    k1520::Gide*       gide()       { return gide_.get(); }
    const k1520::Gide* gide() const { return gide_.get(); }

    /// Name des Geraets, das den E/A-Port @p port belegt ("" = frei).  Die Wahrheit des Busses --
    /// die Oberflaeche fragt damit, ob eine gewuenschte Kartenbasis frei ist (AP G6).
    std::string ioBesitzer(uint8_t port) {
        const BusDevice* d = systemBus().ioOwner(port);
        return d ? std::string(d->deviceName()) : std::string();
    }
    /** @brief Grund des letzten gescheiterten @ref installGide ("" = keiner). */
    const std::string& gideFehler() const { return gide_fehler_; }

    // ─── GUN-USB: Z80-PIO + VDIP1 mit Wirtsverzeichnis als Stick (doc/design/50_gun_gide.md, AP U2) ──────
    // Wie GIDE/K5020: nach dem Anlegen, VOR dem ersten run()/reset() gesteckt.  Vier Tore ab cfg.basis
    // (GUN fest 84H; frei einstellbar in 4er-Schritten).  Die PIO haengt hinten in der Interruptkette
    // (@ref gunUsbEinketten).  Zeitlos (kein Takt), nicht im Save-State; /RESET setzt PIO und VDIP1 zurueck,
    // der Stick bleibt gesteckt.
    /**
     * @brief Steckt die GUN-USB.
     * @return false (Grund in @ref gunUsbFehler) nach dem ersten run()/reset(), bei doppeltem Stecken,
     *         ungueltiger Basis, belegtem Tor (K8915/PRG 710: 84H..87H gehoeren der ZRE) oder nicht
     *         oeffenbarem Stickordner.
     */
    bool installGunUsb(const k1520::GunUsb::Config& cfg) {
        gun_usb_fehler_.clear();
        if (!zusatzkartenSteckbar()) {
            gun_usb_fehler_ = "Diese Maschine hat keinen K1520-Steckplatz fuer eine GUN-USB";
            return false;
        }
        if (!bestueckbar_) {
            gun_usb_fehler_ = "GUN-USB nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (gun_usb_) {
            gun_usb_fehler_ = "Es steckt bereits eine GUN-USB";
            return false;
        }
        std::unique_ptr<k1520::GunUsb> karte;
        try {
            karte = std::make_unique<k1520::GunUsb>(cfg);   // wirft bei ungueltiger Basis / nicht oeffenbarem Ordner
        } catch (const std::exception& e) {
            gun_usb_fehler_ = e.what();
            return false;
        }
        K1520Bus& bus = systemBus();
        if (const std::string g = karte->belegtGrund(bus); !g.empty()) {   // erst pruefen, dann anmelden
            gun_usb_fehler_ = g;
            return false;
        }
        karte->attachToBus(bus);
        karte->powerOn();
        gun_usb_ = std::move(karte);
        gunUsbEinketten(*gun_usb_);
        return true;
    }
    /** @brief Die gesteckte GUN-USB (nullptr = keine). */
    k1520::GunUsb*       gunUsb()       { return gun_usb_.get(); }
    const k1520::GunUsb* gunUsb() const { return gun_usb_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installGunUsb ("" = keiner). */
    const std::string& gunUsbFehler() const { return gun_usb_fehler_; }

    // ─── KCNet (GUN-Netz): Z80-PIO + ATmega-Modell + W5100 (doc/design/50_gun_gide.md AP N2, Protokoll 50a) ─────
    // Wie GunUsb: nach dem Anlegen, VOR dem ersten run()/reset(); vier Tore ab cfg.basis (GUN 88H, Netzkarte C0H/28H;
    // frei in 4er-Schritten).  Kommando 03 zaehlt in Maschinenzeit (@ref gunNetTakt).  Nicht im Save-State.
    /**
     * @brief Steckt die KCNet-Karte.  cfg.takt_hz == 0: der Takt der Maschine (@ref k6022TaktHz).
     * @return false (Grund in @ref gunNetFehler) nach dem ersten run()/reset(), bei doppeltem Stecken,
     *         ungueltiger Basis oder belegtem Tor (RAF 88H/89H, ZRE-Tore usw.).
     */
    bool installGunNet(const k1520::GunNet::Config& cfg) {
        gun_net_fehler_.clear();
        if (!zusatzkartenSteckbar()) {
            gun_net_fehler_ = "Diese Maschine hat keinen K1520-Steckplatz fuer eine KCNet-Karte";
            return false;
        }
        if (!bestueckbar_) {
            gun_net_fehler_ = "KCNet nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (gun_net_) {
            gun_net_fehler_ = "Es steckt bereits eine KCNet-Karte";
            return false;
        }
        std::unique_ptr<k1520::GunNet> karte;
        try {
            karte = std::make_unique<k1520::GunNet>(cfg);   // wirft bei ungueltiger Basis
        } catch (const std::exception& e) {
            gun_net_fehler_ = e.what();
            return false;
        }
        K1520Bus& bus = systemBus();
        if (const std::string g = karte->belegtGrund(bus); !g.empty()) {   // erst pruefen, dann anmelden
            gun_net_fehler_ = g;
            return false;
        }
        karte->setzeTaktHz(cfg.takt_hz ? cfg.takt_hz : k6022TaktHz());
        karte->attachToBus(bus);
        karte->powerOn();
        gun_net_ = std::move(karte);
        gunNetEinketten(*gun_net_);
        return true;
    }
    /** @brief Die gesteckte KCNet-Karte (nullptr = keine). */
    k1520::GunNet*       gunNet()       { return gun_net_.get(); }
    const k1520::GunNet* gunNet() const { return gun_net_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installGunNet ("" = keiner). */
    const std::string& gunNetFehler() const { return gun_net_fehler_; }

    // ─── SOUND-Karte K1520: AY-3-8910/8912 + eigene CTC (doc/design/51_soundkarte_k1520.md, AP S4) ──────
    // Wie GIDE/K5020: nach dem Anlegen, VOR dem ersten run()/reset() gesteckt.  Acht Tore im 8er-Raster ab cfg.basis
    // (Vorauswahl 38H, PC 1715/1715W E0H).  Die CTC haengt hinten in der Interruptkette (@ref soundEinketten).
    // Die Tonausgabe (Ringpuffer, Ausgabefaden, WAV) gehoert der MASCHINE, nicht der Karte (@ref audioStart).
    /**
     * @brief Steckt die SOUND-Karte.  cfg.systemtakt_hz wird IMMER aus dem Maschinentakt gesetzt.
     * @return false (Grund in @ref soundFehler) nach dem ersten run()/reset(), bei doppeltem Stecken,
     *         ungueltiger Basis (kein Vielfaches von 8) oder belegtem Tor.
     */
    bool installSound(const k1520::SoundK1520::Config& cfg) {
        sound_fehler_.clear();
        if (!zusatzkartenSteckbar()) {
            sound_fehler_ = "Diese Maschine hat keinen K1520-Steckplatz fuer eine SOUND-Karte";
            return false;
        }
        if (!bestueckbar_) {
            sound_fehler_ = "SOUND-Karte nur vor dem ersten Lauf/Reset steckbar";
            return false;
        }
        if (sound_) {
            sound_fehler_ = "Es steckt bereits eine SOUND-Karte";
            return false;
        }
        k1520::SoundK1520::Config c = cfg;
        c.systemtakt_hz = nenntaktHz();
        std::unique_ptr<k1520::SoundK1520> karte;
        try {
            karte = std::make_unique<k1520::SoundK1520>(c);   // wirft bei Basis kein Vielfaches von 8
        } catch (const std::exception& e) {
            sound_fehler_ = e.what();
            return false;
        }
        K1520Bus& bus = systemBus();
        if (const std::string g = karte->belegtGrund(bus); !g.empty()) {   // erst pruefen, dann anmelden
            sound_fehler_ = g;
            return false;
        }
        karte->attachToBus(bus);
        karte->powerOn();
        if (!ton_) ton_ = std::make_unique<k1520::audio::TonAusgabe>();
        sound_ = std::move(karte);
        soundEinketten(*sound_);
        soundSenkeNachfuehren();
        return true;
    }
    /**
     * @brief Stellt die gesteckte SOUND-Karte im Lauf um (Takt, Quarz, Chip, Kanaele, Tiefpass, Kaskade; Basis bleibt).
     *        cfg.systemtakt_hz wird wie bei installSound aus dem Maschinentakt gesetzt.
     * @return false mit Grund in @ref soundFehler: keine Karte, Basis abweichend, Quarz 0.
     */
    bool soundUmstellen(const k1520::SoundK1520::Config& cfg) {
        sound_fehler_.clear();
        if (!sound_) { sound_fehler_ = "Keine SOUND-Karte gesteckt"; return false; }
        k1520::SoundK1520::Config c = cfg;
        c.systemtakt_hz = nenntaktHz();
        return sound_->umstellen(c, &sound_fehler_);
    }
    /** @brief Die gesteckte SOUND-Karte (nullptr = keine). */
    k1520::SoundK1520*       soundK1520()       { return sound_.get(); }
    const k1520::SoundK1520* soundK1520() const { return sound_.get(); }
    /** @brief Grund des letzten gescheiterten @ref installSound ("" = keiner). */
    const std::string& soundFehler() const { return sound_fehler_; }

    /** @brief Nenntakt der Maschine in Hz (CTC-/Tonzeit); oeffentlicher Zugang zu @ref k6022TaktHz. */
    uint32_t nenntaktHz() const { return k6022TaktHz(); }

    // Tonausgabe der Maschine.  Ohne Karte: false bzw. Status Aus und ein Fehlertext, nie ein Absturz.
    // Die Karte erzeugt nur dann Abtastwerte, wenn jemand sie braucht (Wirtsausgabe hoerbar oder WAV laeuft).
    /** @brief Wirtsausgabe starten (Geraet oeffnen, Ausgabefaden).  false + @ref audioFehler bei Misserfolg. */
    bool audioStart() {
        if (!ton_) ton_ = std::make_unique<k1520::audio::TonAusgabe>();   // auch ohne Karte: Klingel/Summer (Entwurf 49 §17)
        const bool ok = ton_->start();
        audio_an_ = ok;
        soundSenkeNachfuehren();
        return ok;
    }
    void audioStop() {
        if (!ton_) return;
        ton_->stop();
        audio_an_ = false;
        soundSenkeNachfuehren();
    }
    void audioLautstaerke(float v) { if (ton_) ton_->lautstaerke(v); }
    void audioStumm(bool s) { if (ton_) { ton_->stumm(s); soundSenkeNachfuehren(); } }
    /**
     * @brief Tempo-Faktor der Maschine (Oberflaeche, bei jedem Tempowechsel).  f > 0: Ausgabe hoerbar, der AY laeuft in
     *        echter Zeit (SoundK1520::setzeTempo; die WAV-Mitschrift folgt derselben Umrechnung); f == 0 (unbegrenzt):
     *        Wirtsausgabe stumm und der Puffer verwirft, der AY rechnet in Maschinenzeit (wie Faktor 1).
     */
    void audioTempo(double f) {
        ton_tempo_ = f > 0.0 ? f : 1.0;
        if (sound_) sound_->setzeTempo(f > 0.0 ? f : 1.0);
        if (ton_) { ton_->echtzeit(f > 0.0); soundSenkeNachfuehren(); }
    }
    void audioEchtzeit(bool e) { audioTempo(e ? 1.0 : 0.0); }
    k1520::audio::TonAusgabe::Status audioStatus() const {
        return ton_ ? ton_->status() : k1520::audio::TonAusgabe::Status::Aus;
    }
    std::string audioFehler() const { return ton_ ? ton_->fehler() : audio_fehler_; }
    /** @brief WAV-Mitschrift (48 kHz Stereo, Maschinenzeit, jedes Tempo).  false + @ref audioFehler bei Misserfolg. */
    bool audioWavStart(const std::string& pfad) {
        if (!ton_) ton_ = std::make_unique<k1520::audio::TonAusgabe>();
        std::string f;
        const bool ok = ton_->wavStart(pfad, &f);
        if (!ok) audio_fehler_ = f;
        soundSenkeNachfuehren();
        return ok;
    }
    /** @brief Frames der laufenden/letzten WAV-Mitschrift (0 ohne Karte). */
    uint64_t audioWavFrames() const { return ton_ ? ton_->wavFrames() : 0; }
    void audioWavStop() {
        if (!ton_) return;
        ton_->wavStop();
        soundSenkeNachfuehren();
    }

protected:
    /** @brief Maschinen mit EIGENEM Tongeber (Drucker-Summer, Entwurf 49 §17): Tonstrecke ohne SOUND-Karte anlegen; danach
     *         wirken die audio*-Aufrufe wie mit Karte. */
    void tonAusgabeAnlegen() {
        if (!ton_) ton_ = std::make_unique<k1520::audio::TonAusgabe>();
        soundSenkeNachfuehren();
    }
    /** @brief Wohin der eigene Tongeber schreibt; nullptr = niemand hoert zu (dann keine Abtastwerte rechnen). */
    k1520::audio::TonSenke* tonSenke() const { return ton_senke_; }
    /** @brief Tempo-Faktor der Oberflaeche (1.0 = Echtzeit; "unbegrenzt" zaehlt als 1.0 - dann ist ohnehin nichts hoerbar). */
    double tonTempo() const { return ton_tempo_; }

    /** @brief Der Systembus, auf dem Zusatzkarten (RAF) ihre E/A-Tore anmelden. */
    virtual K1520Bus& systemBus() = 0;
    /** @brief Aus run() und reset(): ab hier ist die Bestueckung fest. */
    void bestueckungAbschliessen() { bestueckbar_ = false; }
    /** @brief Noch vor dem ersten run()/reset() (Zusatzkarten einer einzelnen Maschine, AUP). */
    bool bestueckbar() const { return bestueckbar_; }
    /** @brief Netz-Ein der RAF: Inhalt verworfen (ohne Stand-by-Pufferung, §3.4). */
    void rafPowerOn() { if (raf_) raf_->powerOn(); }
    /** @brief Systemweiter /RESET: nur das Latch sperrt, der Inhalt bleibt (§3.4). */
    void rafReset() { if (raf_) raf_->reset(); }

    /** @brief Netz-Ein der RAM-Floppy: Inhalt verworfen. */
    void ramFloppyPowerOn() { if (ram_floppy_) ram_floppy_->powerOn(); }
    /** @brief Systemweiter /RESET: Latches aus, der Inhalt bleibt. */
    void ramFloppyReset() { if (ram_floppy_) ram_floppy_->reset(); }

    /** @brief CPU-Takt fuer die Zeichenzeiten der K6022 (alle drei Maschinen: 2,4576 MHz). */
    virtual uint32_t k6022TaktHz() const { return 2'457'600; }
    /**
     * @brief Die PIOs der frisch gesteckten K6022 in die Interruptkette aufnehmen.
     *        Vorgabe: HINTEN anhaengen, Stanzer vor Leser (Entwurf 23 §2).  Eine Maschine
     *        mit eigener Stellung (PRG 710: vor dem Fernschreiber) setzt ihre Kette neu.
     */
    virtual void k6022Einketten(K6022& k) {
        systemBus().appendInterruptChain(&k.pioStanzer());
        systemBus().appendInterruptChain(&k.pioLeser());
    }
    /** @brief Laufweg: Karte fortschreiben; true = Interruptzustand evtl. geaendert. */
    bool k6022Takt(int takte) { return k6022_ && k6022_->clockTick(takte); }
    /** @brief Systemweiter /RESET: PIOs zurueck; Band und Stanzband bleiben. */
    void k6022Reset() { if (k6022_) k6022_->reset(); }
    /** @brief Ende jeder run()-Scheibe: gebundene Stanzdatei nach der Stanzpause
     *         zurueckschreiben (Entwurf 23 §5, wie `Laufwerke::autoFlush`). */
    void k6022AutoFlush() { if (k6022_) k6022_->autoFlush(); }

    /** @brief E/A-Basis der K5020 (A5120/PRG 710: 30H; K8915 ueberschreibt mit D0H). */
    virtual int k5020Basis() const { return 0x30; }
    /** @brief Taktquelle/Laufwerksprofile der Karte festlegen (Vorgabe: Bustakt, zwei K5200
     *         mit 38 cm/s; MC80.30: Takt aus der ASP + LW 1200, AP M7). */
    virtual void k5020Konfigurieren(K5020::Config&) const {}
    /** @brief PIOs der frisch gesteckten K5020 hinten an die Kette (Daten vor Steuer). */
    virtual void k5020Einketten(K5020& k) {
        systemBus().appendInterruptChain(&k.pioDaten());
        systemBus().appendInterruptChain(&k.pioSteuer());
    }
    /** @brief Laufweg: Karte fortschreiben; true = Interruptzustand evtl. geaendert. */
    bool k5020Takt(int takte) { return k5020_ && k5020_->clockTick(takte); }
    /** @brief Systemweiter /RESET: PIOs zurueck; Baender bleiben. */
    void k5020Reset() { if (k5020_) k5020_->reset(); }
    /** @brief Ende jeder run()-Scheibe: gebundene Baender nach der Schreibpause zurueckschreiben. */
    void k5020AutoFlush() { if (k5020_) k5020_->autoFlush(); }

    /** @brief Laufweg, je Befehl: absolute Maschinentakte an die XT-Platte (verzoegertes Zurueckschreiben). */
    void xtTakt(uint64_t takte) { if (xt_) xt_->takt(takte); }
    /** @brief Systemweiter /RESET: Controller in den Leerlauf; die Platte bleibt. */
    void xtReset() { if (xt_) xt_->reset(); }
    /** @brief Netz-Ein. */
    void xtPowerOn() { if (xt_) xt_->powerOn(); }

    /** @brief Speicherweg und Interruptkette des frisch gesteckten HDC (nur K8915 V3). */
    virtual void hdcAnschliessen(k1520::Hdc8767&) {}
    /** @brief Systemweiter /RESET: WD1010, DMA, CTC zurueck; die Platte bleibt. */
    void hdcReset() { if (hdc_) hdc_->reset(); }
    /** @brief Netz-Ein. */
    void hdcPowerOn() { if (hdc_) hdc_->powerOn(); }

    /** @brief Laufweg, je Befehl: absolute Maschinentakte an die GIDE (Platte, RTC). */
    void gideTakt(uint64_t takte) { if (gide_) gide_->takt(takte); }
    /** @brief Systemweiter /RESET: LH und Platte zurueck; Medium und RTC bleiben. */
    void gideReset() { if (gide_) gide_->reset(); }
    /** @brief Netz-Ein: Zaehler leer (die RTC hat Batterie, das Medium bleibt). */
    void gidePowerOn() { if (gide_) gide_->powerOn(); }

    /** @brief Die PIO der frisch gesteckten GUN-USB hinten an die Interruptkette (PRG 710 baut neu). */
    virtual void gunUsbEinketten(k1520::GunUsb& k) { systemBus().appendInterruptChain(&k.pio()); }
    /** @brief Systemweiter /RESET: PIO und VDIP1 zurueck; der Stick bleibt. */
    void gunUsbReset() { if (gun_usb_) gun_usb_->reset(); }
    /** @brief Netz-Ein: Zaehler leer. */
    void gunUsbPowerOn() { if (gun_usb_) gun_usb_->powerOn(); }

    /** @brief Die PIO der frisch gesteckten KCNet-Karte hinten an die Interruptkette (PRG 710 baut neu). */
    virtual void gunNetEinketten(k1520::GunNet& k) { systemBus().appendInterruptChain(&k.pio()); }
    /** @brief Systemweiter /RESET: PIO und Automat zurueck, W5100 zurueckgesetzt. */
    void gunNetReset() { if (gun_net_) gun_net_->reset(); }
    /** @brief Netz-Ein: Zaehler leer. */
    void gunNetPowerOn() { if (gun_net_) gun_net_->powerOn(); }
    /** @brief Laufweg, je Befehl: absolute Maschinentakte (Kommando 03 in Maschinenzeit). */
    void gunNetTakt(uint64_t takte) { if (gun_net_) gun_net_->takt(takte); }

    /** @brief Die CTC der frisch gesteckten SOUND-Karte hinten an die Interruptkette (PRG 710 baut neu). */
    virtual void soundEinketten(k1520::SoundK1520& k) { systemBus().appendInterruptChain(&k.ctc()); }
    /** @brief Laufweg, je Befehl: verbrauchte Takte + absolute Maschinentakte; true = Interruptzustand evtl. geaendert. */
    bool soundTakt(int used, uint64_t total) { return sound_ && sound_->takt(used, total); }
    /** @brief Systemweiter /RESET: AY und CTC zurueck. */
    void soundReset() { if (sound_) sound_->reset(); }
    /** @brief Netz-Ein. */
    void soundPowerOn() { if (sound_) sound_->powerOn(); }
    /** @brief Senke der Karte nur setzen, solange Abtastwerte gebraucht werden (spart die Mischerrechnung). */
    void soundSenkeNachfuehren() {
        if (!ton_) { ton_senke_ = nullptr; return; }
        using S = k1520::audio::TonAusgabe::Status;
        const bool hoerbar = audio_an_ && ton_->echtzeit() && !ton_->stumm() && ton_->status() == S::Hoerbar;
        ton_senke_ = (hoerbar || ton_->wavLaeuft()) ? static_cast<k1520::audio::TonSenke*>(ton_.get()) : nullptr;
        klingel_mischer_.ziel = ton_senke_;
        if (sound_) sound_->setzeSenke(ton_senke_ ? &klingel_mischer_ : nullptr);   // Klingel wird beigemischt
    }

    /// Erst NACH Bus und Karten der abgeleiteten Klasse zerstoert — unschaedlich, die
    /// RAF fasst den Bus in ihrem Destruktor nicht an.
    std::unique_ptr<RAF> raf_;
    /// Wie raf_ (die Karte fasst den Bus im Destruktor nicht an).
    std::unique_ptr<RamFloppyKarte> ram_floppy_;
    /// Wie raf_: nach Bus und Karten der abgeleiteten Klasse zerstoert; die K6022 fasst
    /// den Bus im Destruktor nicht an (Bus samt Kette sind dann schon fort).
    std::unique_ptr<K6022> k6022_;
    /// Wie k6022_ (K5020 fasst den Bus im Destruktor nicht an).
    std::unique_ptr<K5020> k5020_;
    /// Wie k5020_ (die GIDE fasst den Bus im Destruktor nicht an; der Destruktor der Platte schreibt zurueck).
    std::unique_ptr<k1520::Gide> gide_;
    /// Wie gide_ (der XT-Adapter fasst den Bus im Destruktor nicht an; die Platte schreibt dort zurueck).
    std::unique_ptr<k1520::XtAdapter> xt_;
    /// Wie xt_ (der HDC fasst den Bus im Destruktor nicht an; die Platte schreibt dort zurueck).
    std::unique_ptr<k1520::Hdc8767> hdc_;
    /// Wie gide_ (die GUN-USB fasst den Bus im Destruktor nicht an).
    std::unique_ptr<k1520::GunUsb> gun_usb_;
    /// Wie gun_usb_ (zuletzt zerstoert: der Destruktor stoppt den Arbeitsfaden des W5100).
    std::unique_ptr<k1520::GunNet> gun_net_;
    /// Die SOUND-Karte haelt nur einen ZEIGER auf die Ausgabe (@ref ton_) und fasst Bus und Ausgabe im Destruktor nicht an.
    std::unique_ptr<k1520::SoundK1520> sound_;
    /// Tonausgabe mit eigenem Ausgabefaden: ZULETZT deklariert, damit sie als ERSTES zerstoert wird (Destruktor
    /// beendet den Faden synchron, bevor Karte/Bus fort sind; wie beim W5100-Faden von gun_net_).
    std::unique_ptr<k1520::audio::TonAusgabe> ton_;
    k1520::audio::TonSenke* ton_senke_ = nullptr;   ///< soundSenkeNachfuehren: ton_ oder nullptr
    double ton_tempo_ = 1.0;
    uint32_t klingel_stand_ = 0;      ///< bellCount beim letzten Blick
    bool     klingel_gesehen_ = false;
    int64_t  klingel_sperre_ = 0;     ///< Maschinentakte, bis ein neuer Ton beginnen darf
    k1520::klingel_detail::Mischer klingel_mischer_;   ///< nur mit SOUND-Karte (soundSenkeNachfuehren)

private:
    bool        bestueckbar_ = true;
    std::string raf_fehler_;
    std::string ram_floppy_fehler_;
    std::string k6022_fehler_;
    std::string k5020_fehler_;
    std::string xt_fehler_;
    std::string hdc_fehler_;
    std::string gide_fehler_;
    std::string gun_usb_fehler_;
    std::string gun_net_fehler_;
    std::string sound_fehler_;
    std::string audio_fehler_;
    bool        audio_an_ = false;   ///< audioStart() gelang und kein audioStop() seither
};

// ─── Klingel im Kern (siehe K1520Machine::klingelNachRun) ─────────────────────────────────────────────────────────

namespace k1520::klingel_detail {
/// Ein Piezo-Ton, einmal berechnet: 2-kHz-Rechteck durch Hochpass ~1 kHz und Bandpass 3 kHz (Q 4) - dieselbe Klangformung
/// wie der Drucker-Summer -, auf 25 % Spitze normiert (Anwenderwahl nach Hoerprobe 2026-12-21), 5 ms Ein-/Ausblenden.
/// Stereo L,R.  48 kHz Wirtszeit (die Tonstrecke spielt in Echtzeit ab).
inline const std::vector<float>& ton()
{
    static const std::vector<float> t = [] {
        constexpr int R = 48000, N = R * 120 / 1000, NACH = 200;
        constexpr double PI = 3.14159265358979323846;
        const double w = 2 * PI * 3000 / R, al = std::sin(w) / 8, a0 = 1 + al;
        const double b0 = al / a0, a1 = -2 * std::cos(w) / a0, a2 = (1 - al) / a0;
        std::vector<double> m;
        double xv = 0, yv = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (int i = 0; i < N + NACH; ++i) {
            const double x = i < N ? (((i * 2000 * 2) / R) % 2 ? 1.0 : -1.0) : xv;
            const double hp = x - xv + 0.88 * yv;
            xv = x; yv = hp;
            const double bp = b0 * (hp - x2) - a1 * y1 - a2 * y2;
            x2 = x1; x1 = hp; y2 = y1; y1 = bp;
            m.push_back(0.35 * hp + 1.6 * bp);
        }
        double spitze = 1e-9;
        for (double v : m) spitze = std::max(spitze, std::abs(v));
        const int rampe = R * 5 / 1000, n = static_cast<int>(m.size());
        std::vector<float> lr;
        for (int i = 0; i < n; ++i) {
            const double h = std::min({1.0, double(i) / rampe, double(n - 1 - i) / rampe});
            const float v = static_cast<float>(0.25 * m[i] / spitze * h);
            lr.push_back(v); lr.push_back(v);
        }
        return lr;
    }();
    return t;
}
}  // namespace k1520::klingel_detail

inline void K1520Machine::klingelNachRun(int takte)
{
    const uint32_t z = bellCount();
    const bool neu = klingel_gesehen_ && z > klingel_stand_;
    klingel_stand_ = z;
    klingel_gesehen_ = true;
    if (klingel_sperre_ > 0) klingel_sperre_ -= takte;
    if (!neu || klingel_sperre_ > 0 || !ton_senke_) return;
    const auto& t = k1520::klingel_detail::ton();
    if (sound_) klingel_mischer_.anstossen(&t);
    else        ton_senke_->schreibe(t.data(), t.size() / 2);
    klingel_sperre_ = static_cast<int64_t>(nenntaktHz() * 0.12);
}
