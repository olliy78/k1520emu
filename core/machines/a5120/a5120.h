/**
 * @file a5120.h
 * @brief Top-level machine integration for the Robotron A5120 configuration.
 *
 * This class wires CPU, bus, cards, and peripherals into one runnable machine
 * instance and provides thread-safe methods used by the C API and Python GUI.
 */

#pragma once
#include "core/machines/machine.h"
#include "core/bus/k1520_bus.h"
#include "core/bus/koppelbus.h"
#include "core/cards/k2526/k2526.h"
#include "core/cards/k3526/k3526.h"
#include "core/cards/k7024/k7024.h"
#include "core/cards/k7023/k7023.h"
#include "core/cards/bws_poppe/bws_poppe.h"
#include "core/cards/k3525/k3525.h"
#include "core/cards/k3521/k3521.h"
#include "core/cards/aup/aup.h"
#include "core/peripherals/k7636/k7636.h"
#include "core/cards/k8025/k8025.h"
#include "core/cards/k5122/k5122.h"
#include "core/cards/k5126/k5126.h"
#include "core/machines/laufwerke.h"
#include "core/cards/em/em.h"
#include "core/peripherals/k7637/k7637.h"
#include "core/peripherals/floppy_drive/disk_format.h"
#include "core/peripherals/floppy_drive/format_catalog.h"
#include <atomic>
#include <mutex>
#include <string>
#include <deque>
#include <array>
#include <vector>
#include <functional>
#include <memory>

class A5120Machine : public K1520Machine {
public:
    /**
     * @brief Laufzeit-Konfiguration der Maschine (per C-API / spaeter GUI / Config-Datei).
     *
     * Default = A5120-Standard-Buerokonfiguration: 4× 5,25"-MFM-Laufwerke (K5601).
     * Wird ueber die C-API (`k1520_create_configured`) oder direkt (Tools) gesetzt.
     */
    struct Config {
        /// DriveProfile-Namen je K5122-Slot (siehe builtinDriveProfile). Default: 4× K5601.
        std::array<std::string, 4> drive_profiles = {"K5601", "K5601", "K5601", "K5601"};

        /// Erweiterungsmodul des A5120.16 (doc/design/17_a5120_16.md).  Vorgabe
        /// `none`: ohne EM ist die Maschine bitgleich der A5120 von vorher.
        enum class Em { none, em064, em256, em1024 /* Neuentwicklung */ };
        Em em = Em::none;
        /// Mapper (Seitenabbildung mit Schutz, Entwurf 52) auf der EM1024; sonst ohne Wirkung.
        bool em_mapper = false;
        /// 4 MB Haupt-RAM auf der EM1024 mit Mapper (EM::Config::ram4m); sonst ohne Wirkung.
        bool em_ram4m = false;
        /// Einschaltzustand des EM zufaellig (EM::Config::einschalt_saat); 0 = festes Muster.
        uint32_t em_zufall = 0;
        /// Takt des U8001 in MHz: 4 = Quarz 16 MHz / 4 der Karte; 8 mit schnellerem Prozessor (mutos8k em1024mmu/doc/takt8.md).
        uint32_t em_mhz = 4;
        /// Leseadresse des Attributspeichers A22 (EM::A22Lesart).  Vorgabe = belegte
        /// Lesart (Scan 9005/2); die Handbuchlesart nur als Gegenprobe (G1-Test).
        EM::A22Lesart em_a22_lesart = EM::A22Lesart::ZyklusAdresse;

        /**
         * @brief Ausfuehrung des Geraets — seit Entwurf 33 (N1) nur noch eine HUELLE.
         *
         * Die Bestueckung entscheiden allein die Einzelfelder @ref ram, @ref bildschirm,
         * @ref tastatur, @ref kassette, @ref laderom und @ref drive_profiles
         * (doc/design/33_a5130_k8924.md §3a).  Das Feld bleibt fuer die bestehende C-ABI
         * (`k1520_create_a5120_ausfuehrung`, `k1520_a5120_ausfuehrung`) und die Tests;
         * @ref fuerAusfuehrung setzt die Einzelfelder einer Ausfuehrung:
         *
         * - `Neu`  — K3526, K7024 24×80, K7637 an der K8025, 4× K5601 (= `Config{}`).
         * - `Alt`  — 4× K3525, K7023.01 16×64 ab FC00H (BAB1), K7636 am U-Bus, 3× K5600.10.
         * - `Kmbg` — wie `Alt`, dazu die K5020 (@ref kassette).
         * - `Acht` — A5120 8″ (K5602): noch nicht umgesetzt, der Konstruktor lehnt ab.
         *
         * Wer das Feld direkt setzt, ohne @ref fuerAusfuehrung, aendert an der Maschine nichts
         * (ausser `Acht` → Ablehnung).
         */
        enum class Ausfuehrung { Neu = 0, Alt = 1, Kmbg = 2, Acht = 3 };
        Ausfuehrung ausfuehrung = Ausfuehrung::Neu;

        /**
         * @brief RAM-Bestueckung (Entwurf 33 §3a).
         *
         * - `K3526`    — eine K3526, 64 KB (Vorgabe, bitgleich zu bisher).
         * - `K3525_1x` — eine K3525 ab 0000H (16 KB, bis 3FFFH).
         * - `K3525_2x` — zwei K3525 ab 0000H/4000H (32 KB, bis 7FFFH).
         * - `K3525_4x` — vier K3525 ab 0000/4000/8000/C000H (64 KB).
         *
         * Ohne Sperre: Software, die mehr Speicher braucht (CP/A will den oberen Bereich),
         * scheitert eben (Regel 4).  Unbelegte Adressen lesen den offenen Bus (FFH).
         */
        /**
         * @brief Floppy-Controller (Entwurf 55 §5.2): `K5122` (Vorgabe), `K5120` (Bauart der
         *        K5122, @ref K5122::Bauart) oder `K5126` (eigene Karte mit U8272 und DMA 8257).
         */
        enum class Afs { K5122 = 0, K5120 = 1, K5126 = 2 };
        Afs afs = Afs::K5122;

        enum class Ram { K3526 = 0, K3525_1x = 1, K3525_2x = 2, K3525_4x = 3 };
        Ram ram = Ram::K3526;

        /**
         * @brief Bildschirmkarte (Entwurf 33 §3.3).
         *
         * - `K7024` — K7024 24×80 ab F800H, Wickelbruecke Port 0AH Bit 6 = 0 (BAB2); Vorgabe.
         * - `K7023` — K7023.01 16×64 ab FC00H, Bruecke Bit 6 = 1 (BAB1, `config_bridges` 02H).
         * - `Beide` — K7024 und K7023 stecken zugleich (Entwurf 33 §3.2, N2): Schreiben in
         *   FC00–FFFFH trifft beide Karten, Lesen dort liefert die K7023 (zuletzt registriert),
         *   F800–FBFFH die K7024.  Der Umschalter (@ref bildschirm_schalter,
         *   @ref setBildschirmSchalter) waehlt das angezeigte Bild UND die Bruecke Bit 6.
         * - `DSY5` — Bauart der K7024 (@ref K7024::A5120Config::Bauart): Bit 7 = Zeichen invers;
         *   Bruecke und Zwischenstand wie `K7024`.  Nicht mit dem Umschalter kombinierbar.
         * - `BWS` — Farb-BWS von Heiko Poppe (Entwurf 55 K7, core/cards/bws_poppe): 80x24 oder
         *   64x32 in Farbe, F800H mit /MEMDI, Register F1H/F2H; CP/A `crt=bwshp`.  Bruecke wie
         *   `K7024`; statt der K7024, nicht mit dem Umschalter kombinierbar.
         */
        enum class Bildschirm { K7024 = 0, K7023 = 1, Beide = 2, DSY5 = 3, BWS = 4 };
        Bildschirm bildschirm = Bildschirm::K7024;

        /// JP4 der Farb-BWS: nach /RESET 64x32 statt 80x24 (nur bei `bildschirm == BWS`).
        bool bws_start64 = false;

        /// Anfangsstellung des Umschalters bei `bildschirm == Beide` (`K7024` | `K7023`);
        /// sonst ohne Bedeutung.  Zur Laufzeit: @ref setBildschirmSchalter.
        Bildschirm bildschirm_schalter = Bildschirm::K7024;

        /// Kassettenkarte K5020 fest gesteckt (30H–37H, 2× K5200).  Vorgabe aus; die
        /// nachtraegliche Installation ueber @ref installK5020 bleibt davon unberuehrt.
        bool kassette = false;

        /// Sicherheitsstecker (Sicherheitsstecker) der K7637, AP S3b: 0 = keins (Vorgabe, CP/A/SCPX/UDOS
        /// unveraendert), 1..6 = Bedienerkennung (1 = Chefschalter … 6 = 5. Bedienebene).
        /// `sicherheitsstecker_geraet_passt = false`: Geraetekennung falsch, alle SL bleiben High.
        /// An der K7636 als Annahme [?] mit denselben Codes (kein ROM-Abzug).  Zur Laufzeit: @ref setSicherheitsstecker.
        int  sicherheitsstecker = 0;
        bool sicherheitsstecker_geraet_passt = true;

        /**
         * @brief Gestecktes Lade-ROM der K2526 (doc/a5120_alt/laderom.md, AP A7).
         *
         * Vorgabe `V09_2` (= `zre.rom`, bitgleich zu bisher) in jeder Ausfuehrung — auch
         * CP/A auf dem alten Geraet startet damit (AP A6).  `V06` braucht nur BCU 880 von
         * den Disketten „SYL auf Spur 1“ (liest Zylinder 1); unabhaengig von der Ausfuehrung.
         */
        K2526::Laderom laderom = K2526::Laderom::V09_2;

        /**
         * @brief Tastatur (AP A7, Entwurf 33 §3a).  `Vorgabe` = K7637 an der K8025 (wie
         *        `K7637`); `K7636` haengt am U-Bus der K2526.
         *
         * Frei kombinierbar mit RAM und Bildschirm (Regel 5): die K7637 haengt immer am
         * Kanal A der SIO A32 der K8025, die K7636 immer am U-Bus.  `K7636` mit K3526 + K7024
         * erwartet z. B. BCU 880 V1.2 von den Disketten „SYL auf Spur 1“ (doc/a5120_alt/bcu.md).
         */
        enum class Tastatur { Vorgabe = 0, K7637 = 1, K7636 = 2 };
        Tastatur tastatur = Tastatur::Vorgabe;

        /**
         * @brief Akkugepufferte RAM-Karte K3521.30 (Entwurf 33 N10b, doc/a5130_k8924/aup_analyse.md §2).
         *
         * @ref k3521_basis = Startadresse im 4-KB-Raster (0000H … F000H), -1 = nicht gesteckt
         * (Vorgabe, bitgleich zu bisher).  4 KB, ueberdeckt beim Lesen das RAM darunter (Schreiben
         * trifft beide).  @ref k3521_memdi = /MEMDI-Wahl, @ref k3521_datei = dauerhafte Ablage
         * (Rohdatei, 4096 Byte; leer = nur im Speicher, ueberlebt dann Reset/Netz-Aus, aber nicht
         * das Ende der Maschine).  Details und Annahmen: core/cards/k3521/k3521.h.
         */
        int                k3521_basis = -1;
        K3521::Memdi       k3521_memdi = K3521::Memdi::Bus;
        std::string        k3521_datei;
        /**
         * @brief Weitere K3521-Karten (N10h, bis zu 3 neben der ersten, insgesamt 4).  Die erste
         * Karte bleibt k3521_basis/_datei (rueckwaertskompatibel); /MEMDI-Wahl (k3521_memdi) gilt
         * fuer alle.  Alle Basen muessen 4-KB-ausgerichtet sein und duerfen sich nicht
         * ueberdecken (sonst std::invalid_argument); weitere Karten setzen eine erste voraus.
         */
        struct K3521Weitere { int basis = 0; std::string datei; };
        std::vector<K3521Weitere> k3521_weitere;

        /**
         * @brief AUP 062-8531, Tastaturteil (Entwurf 33 N10c, doc/a5130_k8924/aup_analyse.md §1):
         *        K7633 + Kundentastatur auf E/A 40H-43H, abgefragt (kein Interrupt).  Vorgabe aus
         *        (bitgleich).  Gleichwertig: @ref installAup nach dem Anlegen, vor dem ersten Lauf.
         *        @ref aup_alpha = Annahme [A3] zur Alpha-Umschaltung (core/cards/aup/aup.h).
         */
        bool               aup = false;
        AUP::Alpha         aup_alpha = AUP::Alpha::NachLed;
        /**
         * @brief AUP-Sonderschnittstelle (N10d): CTC B0H-B3H + SIO B4H-B7H, Kanal B nach aussen als
         *        vierte Schnittstelle des SerialHub (hinter DFUE/V.24, DFUE/IFSS, Drucker), Karte in der
         *        Interruptkette hinter der K8025.  Nur mit @ref aup; Vorgabe aus (bitgleich).
         */
        bool               aup_sonder = false;

        /// Vorgabekonfiguration einer Ausfuehrung (Huelle, Entwurf 33 N1): setzt nur die
        /// Einzelfelder.  Laufwerke laut Entwurf 30 §1.
        static Config fuerAusfuehrung(Ausfuehrung a) {
            Config c;
            c.ausfuehrung = a;
            if (a == Ausfuehrung::Alt || a == Ausfuehrung::Kmbg) {
                c.ram        = Ram::K3525_4x;
                c.bildschirm = Bildschirm::K7023;
                c.tastatur   = Tastatur::K7636;
                c.kassette   = (a == Ausfuehrung::Kmbg);
            }
            if (a != Ausfuehrung::Neu)
                c.drive_profiles = {"K5600.10", "K5600.10", "K5600.10", "none"};
            return c;
        }
    };

    /** @brief Construct with the default configuration (4× 5,25"-MFM, K5601). */
    A5120Machine();
    /** @brief Construct and wire a full A5120 machine instance.
     *  @param cfg Laufwerksbestueckung etc. (per C-API/GUI/Config-Datei). */
    explicit A5120Machine(const Config& cfg);
    ~A5120Machine() override = default;

    // Lifecycle
    /** @brief Power-on sequence with bootstrap ROM enabled. */
    void powerOn() override;
    /** @brief Reset sequence with bootstrap ROM re-enabled. */
    void reset() override;
    /** @brief Request emulation stop (breaks out of run() after the current instr). */
    void stop() override { stop_.store(true); }
    /** @brief Clear a pending stop request so the next run() proceeds (debugger resume). */
    void clearStop() { stop_.store(false); }
    /** @brief ZVE1 (main CPU) total executed clock cycles — monotonic timeline for tools. */
    uint64_t cpuCycles() const { return zre_.cpu().cycles; }
    /**
     * @brief Maschinenweite Taktuhr — Takte BEIDER CPUs (und der DMA-Wartetakte).
     *
     * Im Gegensatz zu cpuCycles() (nur ZVE1) kriecht sie nicht, waehrend ZVE2 den Bus
     * haelt und ZVE1 geparkt ist.  Werkzeuge, die "laufe N Takte" anbieten, sollten
     * darauf laufen — sonst wirkt ein ZVE2-lastiger Abschnitt wie ein Haenger.
     */
    uint64_t machineCycles() const { return total_cycles_; }

    // Run up to max_cycles CPU cycles. Returns cycles actually executed.
    /** @brief Execute up to max_cycles CPU cycles and return consumed cycles. */
    int  run(int max_cycles) override;

    // Disk management (thread-safe)
    bool mountDisk(int drive, const std::string& path,
                   const std::string& format_name, bool write_protect) override;

    /**
     * @brief Ein **fertig aufgebautes** Abbild anmelden (physische Diskette).
     *
     * Weg fuer die physische Diskette am Greaseweazle: das Abbild kommt aus
     * @ref DiskImage::openPhysical und haengt an einem @ref TrackSync, der von einem
     * fremden Arbeitsfaden bedient wird.  Alles Weitere — Spurdichte-Anpassung,
     * Hinweise, Lesepfad — ist wie bei jeder anderen Diskette.
     *
     * @see doc/design/14_physische_diskette.md
     */
    bool mountDiskImage(int drive, std::unique_ptr<DiskImage> img, bool write_protect) override;
    /**
     * @brief Legt eine NEUE Diskette an und mountet sie.
     *
     * Zwei Betriebsarten, gesteuert ueber @p format_name:
     *
     * - **LEER → echte Leerdiskette** (der Normalfall).  Das Medium ist *unformatiert*
     *   und hat die Geometrie des **Laufwerks** (K5601 80×2, K5600.10 40×1, …); es kann
     *   anschliessend vom Gastsystem formatiert werden — auch von Fremdsystemen wie UDOS,
     *   die Nutzdaten hinter die Daten-CRC haengen.  Zulaessige Ziele sind `.hfe` und
     *   `.dmk`; ein `.img` kann eine unformatierte Diskette nicht ausdruecken und wird
     *   mit Fehlermeldung abgelehnt.  Ist @p path leer, lebt die Diskette nur im
     *   Speicher, bis sie ueber @ref saveDiskAs gespeichert wird.
     * - **GESETZT → vorformatierte Diskette** nach Katalogformat (echte IDAM/DATA-Felder
     *   mit CRC, Nutzdaten 0xE5).  Dann ist auch `.img` als Ziel zulaessig.
     *
     * Ueberschreibt eine vorhandene Datei.  @see DiskImage::createBlank, DiskImage::create
     */
    bool createDisk(int drive, const std::string& path,
                    const std::string& format_name, bool write_protect) override;

    /**
     * @brief Speichert die gemountete Diskette unter neuem Namen/Format und bindet um.
     *
     * Der Container folgt der Endung (`.img` / `.hfe` / `.dmk`).  Ab diesem Zeitpunkt
     * gehen alle weiteren Schreibzugriffe (verzoegert) in die **neue** Datei.
     *
     * @p format_name wird **nur fuer `.img`** gebraucht — `.hfe`/`.dmk` sind
     * self-describing.  Bei `.img` wird zusaetzlich geprueft, ob sich das Medium
     * ueberhaupt verlustfrei auf Sektor-Nutzdaten abbilden laesst
     * (@ref isDiskRawCompatible) und ob es zum Format passt.
     *
     * @return false mit Grund in @ref lastError().
     */
    bool saveDiskAs(int drive, const std::string& path, const std::string& format_name) override;

    /**
     * @brief Darf die gemountete Diskette als rohes Sektorimage (`.img`) gespeichert werden?
     *
     * false, sobald eine Spur unformatiert ist oder ein Sektor Nutzdaten hinter der
     * Daten-CRC traegt (UDOS-Sektorkontrollblock) — beides ginge in einer `.img`
     * verloren.  Die GUI blendet `.img` dann aus.
     */
    bool isDiskRawCompatible(int drive) const override;

    /// @brief Aktuell gebundene Image-Datei eines Slots ("" = nur im Speicher/leer).
    std::string diskPath(int drive) const override;

    /// @brief Containerformat der gebundenen Datei ("img" | "hfe" | "dmk" | "cqm" | "td0" | "imd"; "" = keine).
    std::string diskContainer(int drive) const override;
    std::string diskContainerInfo(int d, const std::string& k) const override { return lw_.diskContainerInfo(d, k); }

    /**
     * @brief Bedienhinweise zur eingelegten Diskette ("" = sie passt ohne Einschraenkung).
     *
     * Je Einschraenkung eine Zeile, durch `\n` getrennt — „Double Step aktiviert",
     * „Laufwerk liest nur jede zweite Spur", „Nur Seite 0 verwendbar".  Kein Fehler:
     * die Diskette ist gemountet und lesbar, nur eben angepasst (@ref TrackPitch).
     * Die Oberflaeche zeigt die Zeilen im Laufwerkskasten unter dem Dateinamen.
     */
    std::string diskNotice(int drive) const override;

    /// @brief Geometrie der eingelegten Diskette (alles 0, wenn kein Datentraeger).
    DiskGeometry diskGeometry(int drive) const;

    /// @brief Traegt die eingelegte Diskette ueberhaupt Adressmarken? (false = Leerdiskette)
    bool isDiskFormatted(int drive) const;

    /**
     * @brief Name des Katalogformats, das auf der eingelegten Diskette ERKANNT wurde.
     *
     * Dieselbe Geometrie-Erkennung, die auch das k1520DiskTool benutzt
     * (@ref GeometryProbe, doc/design/13_k1520disktool.md §12.1): jede Spur wird
     * vermessen und der gemessene Spurbereichsplan gegen den Katalog gehalten.
     *
     * Drei Faelle liefern **leer** — fuer die Anzeige heisst das „unbekannt":
     *  - kein Datentraeger im Laufwerk oder keine formatierte Spur;
     *  - kein Katalogformat passt (die Diskette ist deshalb trotzdem benutzbar —
     *    der K5122 liest formatagnostisch);
     *  - zwei Formate passen **gleich gut**.  Dann ist der Name geraten, und ein
     *    geratenes Format als `.img` zu exportieren verloere Daten.
     *
     * Bei einem rohen Sektorimage (`.img`) wird nicht gemessen, sondern das beim
     * Einlegen ERKLAERTE Format zurueckgegeben: ein `.img` traegt keine Adressmarken,
     * seine Geometrie ist Vereinbarung, nicht Befund.
     *
     * @warning Misst ueber das ganze Medium.  Bei einer Diskette, die ihre Spuren
     *          erst bei Bedarf nachlaedt (physisches Laufwerk am Greaseweazle) und
     *          noch nicht vollstaendig gelesen ist, kommt deshalb **leer** zurueck —
     *          eine Messung zoege dort die ganze Scheibe ein (0,5–0,8 s je Spur).
     */
    std::string detectedFormatName(int drive) const override;

    /// @brief Ausstehende Aenderungen aller Laufwerke sofort in die Dateien schreiben.
    bool flushDisks() override;

    /**
     * @brief Name des laufwerkstyp-spezifischen Standardformats fuer einen Slot.
     *
     * Das Format, das @ref createDisk bei leerem @p format_name waehlt (K5601→cpa800,
     * K5600.10→200K, …).  Leerer String, wenn der Slot unbestueckt ist.
     */
    std::string defaultFormatName(int drive) const override;

    /**
     * @brief Formatnamen, die geometrisch auf das Laufwerk dieses Slots passen.
     *
     * Ein eingebautes Format passt, wenn seine Spurzahl ≤ profile.num_cyls und seine
     * Kopfzahl ≤ profile.num_heads ist (das Aufzeichnungsverfahren leitet createDisk
     * aus dem Laufwerk ab).  Das Standardformat des Slots steht an erster Stelle.
     * Leere Liste bei unbestuecktem Slot.  Fuer die GUI-Formatauswahl.
     */
    std::vector<std::string> compatibleFormats(int drive) const override;

    /** @brief Klartextbeschreibung eines Katalogformats (leer, wenn unbekannt). */
    std::string formatDescription(const std::string& format_name) const override;

    /** @brief Geladener Formatkatalog (Diagnose: Quelldateien, uebersprungene Formate). */
    const FormatCatalog& formatCatalog() const override { return lw_.formatCatalog(); }

    bool unmountDisk(int drive) override;
    bool isDiskActive(int drive) const override;
    bool isDiskWriteProtected(int drive) const override;
    /** @brief Return drive activity LED state (select OR motor) for GUI display. */
    bool isDiskLedOn(int drive) const override;
    /** @brief Return the drive's spindle-motor state (/LCK from the 8212, port 0x18). */
    bool isMotorOn(int drive) const override;
    /** @brief Return whether the read/write head is loaded (/HL, ctrl port A bit6). */
    bool isHeadLoaded() const override;
    void setDiskWriteProtect(int drive, bool wp) override;

    // Keyboard (enqueued thread-safely, consumed in run())
    void keyPress(uint32_t qt_keycode, bool shift, bool ctrl) override;
    void keyRelease(uint32_t qt_keycode) override;
    /// Sicherheitsstecker der K7637 stecken/ziehen (0 = keins, 1..6); thread-sicher (wirkt am Anfang
    /// des naechsten run()).  false, wenn die Maschine keine K7637 hat (K7636) oder @p kennung
    /// ausserhalb 0..6 liegt.
    bool setSicherheitsstecker(int kennung, bool geraet_passt = true);
    int  sicherheitsstecker() const { return bedien_stand_.load(std::memory_order_relaxed) & 0xFF; }
    bool sicherheitssteckerGeraetPasst() const { return (bedien_stand_.load(std::memory_order_relaxed) & 0x100) == 0; }
    void setKeyRepeatRealtime(bool an) override {
        kbd_.setRepeatRealtime(an);
        if (k7636_) k7636_->setRepeatRealtime(an);
    }

    /**
     * @brief Zustand der Tastaturanzeigen (K7637-Doku §2.1/§2.2.3).
     *
     * Bit 0…4 = Funktionsanzeigen G00…G04, Bit 5 = Fehleranzeige G53 (blinkt,
     * solange gesetzt), Bit 7 = akustisches Signal laeuft.  Die Betriebsanzeige
     * E54 haengt an der Spannung und die LOCK-Anzeige C99 am Feststeller der
     * Tastatur selbst — beide kommen hier nicht vor.
     */
    uint8_t keyboardLeds() const override;

    /// Ausfuehrung, mit der die Maschine gebaut wurde (Config::ausfuehrung; nur Huelle).
    Config::Ausfuehrung ausfuehrung() const { return ausf_; }
    /// RAM-Bestueckung, mit der die Maschine gebaut wurde (Config::ram).
    Config::Ram ram() const { return ram_; }
    /// Bildschirmkarte(n), mit der die Maschine gebaut wurde (Config::bildschirm).
    Config::Bildschirm bildschirm() const { return bildschirm_; }
    /**
     * @brief Umschalter K7024/K7023 (nur bei `Config::bildschirm == Beide`, Entwurf 33 §3.3).
     *
     * Wirkt sofort auf das angezeigte Bild (@ref framebuffer, @ref fbWidth/@ref fbHeight,
     * @ref screenChar) und auf die Wickelbruecke Port 0AH Bit 6 (K7023 → 1 = BAB1, K7024 → 0
     * = BAB2), die die K2526 bei jedem `IN 0AH` neu liest; CP/A wertet sie nur beim Kaltstart
     * aus.  Der Bildspeicher bleibt unberuehrt.  Darf aus einem anderen Faden als dem
     * Rechenfaden gerufen werden (atomar, keine Sperre); Bild-Abfragen, die Zeiger UND Groesse
     * brauchen, muessen sich trotzdem gegen einen Wechsel dazwischen schuetzen (Kernsperre).
     * @throws std::logic_error ohne `Beide`; std::invalid_argument bei @p s == `Beide`.
     */
    void setBildschirmSchalter(Config::Bildschirm s);
    /// Stellung des Umschalters (`K7024` | `K7023`); ohne `Beide` die gesteckte Karte.
    Config::Bildschirm bildschirmSchalter() const;
    /// Zeigt die Maschine das Bild der K7023 (64×16)?  Sonst das der K7024 (80×24).
    bool zeigtK7023() const {
        return bildschirm_ == Config::Bildschirm::K7023 ||
               (bildschirm_ == Config::Bildschirm::Beide &&
                schalter_.load(std::memory_order_relaxed) == kSchalterK7023);
    }
    /// Gestecktes Lade-ROM (Config::laderom).
    K2526::Laderom laderom() const { return zre_.laderom(); }
    /// Floppy-Controller (Config::afs).
    Config::Afs afs() const {
        if (k5126_) return Config::Afs::K5126;
        return afs_.bauart() == K5122::Bauart::K5120 ? Config::Afs::K5120 : Config::Afs::K5122;
    }
    /// Floppy-Controller K5126 (nur mit Config::afs = K5126, sonst nullptr).
    k1520::K5126*       k5126()       { return k5126_.get(); }
    const k1520::K5126* k5126() const { return k5126_.get(); }
    /// Bildschirmkarte K7023.01 / Tastatur K7636 / RAM-Karte K3525 Nr. @p i — nur, wenn
    /// die Option sie steckt (sonst nullptr).
    /// Die K7024 (Objekt besteht immer; am Bus nur mit `K7024` oder `Beide`).
    const K7024& k7024() const { return screen_; }
    K7023*       k7023()       { return k7023_.get(); }
    const K7023* k7023() const { return k7023_.get(); }
    K7636*       k7636()       { return k7636_.get(); }
    const K7636* k7636() const { return k7636_.get(); }
    K3525*       k3525(int i)  { return (i >= 0 && i < 4) ? k3525_[i].get() : nullptr; }
    /// Akkugepufferte RAM-Karte K3521.30 (nur mit Config::k3521_basis >= 0, sonst nullptr).
    K3521*       k3521()       { return k3521_.empty() ? nullptr : k3521_[0].get(); }
    const K3521* k3521() const { return k3521_.empty() ? nullptr : k3521_[0].get(); }
    /// Anzahl gesteckter K3521-Karten (0..4) und Karte @p n (nullptr ausserhalb), N10h.
    int          k3521Anzahl() const { return static_cast<int>(k3521_.size()); }
    K3521*       k3521(int n)       { return (n >= 0 && n < k3521Anzahl()) ? k3521_[n].get() : nullptr; }
    const K3521* k3521(int n) const { return (n >= 0 && n < k3521Anzahl()) ? k3521_[n].get() : nullptr; }
    /**
     * @brief AUP 062-8531 (Tastaturteil) auf 40H-43H stecken — nach dem Anlegen, VOR dem ersten
     *        run()/reset() (wie installK5020).  false + @ref aupFehler bei doppeltem Stecken,
     *        belegtem Tor oder nach dem ersten Lauf.  @p sonder steckt zusaetzlich die
     *        Sonderschnittstelle (CTC/SIO B0H-B7H, Kette hinter der K8025, vierter serieller Anschluss).
     */
    bool installAup(AUP::Alpha alpha = AUP::Alpha::NachLed, bool sonder = false);
    AUP*       aup()       { return aup_.get(); }
    /// Klingel = Hupe der AUP/K7633 (k1520_aup_hupe); ohne AUP keine.
    uint32_t bellCount() const override { return aup_ ? aup_->hupe() : 0; }
    const AUP* aup() const { return aup_.get(); }
    const std::string& aupFehler() const { return aup_fehler_; }

    // Framebuffer
    // Das Bild kommt von der angezeigten Karte (@ref zeigtK7023): K7023 512×256 (64×16
    // Zeichen), K7024 640×288.  Bei `Beide` wechselt die Groesse mit dem Umschalter.
    const uint8_t* framebuffer() const override;
    // Die Farb-BWS liefert Farbindizes (@ref fbPalette), 640x240 bzw. 384x256.
    int  fbWidth()  const override { return bws_ ? bws_->fbWidth()  : zeigtK7023() ? K7023::kFbW : 640; }
    int  fbHeight() const override { return bws_ ? bws_->fbHeight() : zeigtK7023() ? K7023::kFbH : 288; }
    int  fbPalette(uint32_t* rgb, int cap) const override;
    bool fbDirty()  const override {
        if (bws_) return bws_->fbDirty();
        return bild_gewechselt_.load(std::memory_order_relaxed) ||
               (zeigtK7023() ? k7023_->fbDirty() : screen_.fbDirty());
    }
    void fbClearDirty() override {
        bild_gewechselt_.store(false, std::memory_order_relaxed);
        if (bws_) bws_->fbClearDirty();
        else if (zeigtK7023()) k7023_->fbClearDirty(); else screen_.fbClearDirty();
    }

    // Console (CLI) mode — nur die K7024 kennt ihn; an der K7023 ohne Wirkung.
    void setConsoleMode(bool on) override {
        if (bildschirm_ != Config::Bildschirm::K7023) screen_.setConsoleMode(on);
    }
    bool consolePoll(int& x, int& y, char& ch) override;
    /// Bildspeicher der angezeigten Karte direkt (Bereichspruefung in der C-ABI/Karte).
    uint8_t screenChar(int col, int row) const override {
        if (bws_) return bws_->zeichen(col, row);   // Zeichen-RAM, auch bei eingeblendetem Farb-RAM
        return zeigtK7023() ? k7023_->vramRead(col, row) : screen_.vramRead(col, row);
    }

    // ─── Serielle Schnittstellen (Entwurf 19 §3.1, AP-S5) ─────────────────────
    // Hub-Reihenfolge: 0 DFÜ/V.24 (X6), 1 DFÜ/IFSS (X5), 2 Drucker (X3); fest:
    // Tastatur K7637 (X4).
    k1520::serial::SerialHub* serialHub() override { return &hub_; }
    std::vector<k1520::serial::SerialAnschluss*> serielleAnschluesse() override;
    std::vector<std::string> festeSchnittstellen() const override {
        return {K8025::TASTATUR_NAME};
    }

    // Alter Unterbau (K1520Machine): DFUE = DFÜ/V.24, Drucker = A32-B.
    using SerialCb = std::function<void(uint8_t)>;
    void setDFUECallback(SerialCb cb) override;
    void setPrinterCallback(SerialCb cb) override;
    void dfueSend(uint8_t byte) override;
    void printerSend(uint8_t byte) override;

    // Debug bus passthrough helpers.
    /** @brief Read memory through the machine bus for diagnostics.
     *  Sicht wie beim Befehlsholen: eine MKD256 mit eingeschaltetem Lesen verdeckt den
     *  Hauptspeicher nur fuer Datenzyklen, der Disassembler zeigte sonst die Karte
     *  (Karteninhalt: `ramfloppy_peek`).  Fuer alle anderen Vorrangspeicher gleich. */
    uint8_t memReadDebug(uint16_t addr) override { return bus_.memRead(addr, true); }
    /** @brief Write memory through the machine bus for diagnostics. */
    void memWriteDebug(uint16_t addr, uint8_t data) override { bus_.memWrite(addr, data); }
    /** @brief Read I/O port through the machine bus for diagnostics. */
    uint8_t ioReadDebug(uint8_t port) override { return bus_.ioRead(port); }
    /** @brief Systembus (Tests: E/A mit vollem A0–A15, z. B. fuer die RAF). */
    K1520Bus& bus() { return bus_; }
    /** @brief Install a bus trace callback (io, is_read, addr, data). */
    void setBusTrace(K1520Bus::BusTrace cb) { bus_.setTraceCallback(std::move(cb)); }
    /** @brief Current PC of the ZVE1 (main Z80). */
    uint16_t cpuPC() const { return zre_.cpuPC(); }
    uint16_t cpuSP() const { return zre_.cpu().SP; }
    uint16_t cpuAF() const { return zre_.cpu().AF; }
    uint16_t cpuBC() const { return zre_.cpu().BC; }
    uint16_t cpuDE() const { return zre_.cpu().DE; }
    uint16_t cpuHL() const { return zre_.cpu().HL; }
    bool     isRomEnabled() const { return zre_.isRomEnabled(); }

    /** @brief Install a per-instruction trace callback on ZVE1. */
    void setCpuTraceCallback(std::function<void(const Z80&)> cb) {
        zre_.cpu().traceCallback = std::move(cb);
    }
    /** @brief Mutable ZVE1 core for debuggers (register edit, flag inspection). */
    Z80& cpuDebug() { return zre_.cpu(); }
    /** @brief Mutable ZVE2 core for debuggers (register edit, flag inspection). */
    Z80& zve2Debug() { return zre_.zve2(); }

    /** @brief Erweiterungsmodul (nullptr ohne EM, Config::em == none). */
    EM*       em()       { return em_.get(); }
    const EM* em() const { return em_.get(); }

    // ─── ZVE2 (DMA-CPU) diagnostics ──────────────────────────────────────────
    /** @brief Current PC of the ZVE2 (DMA Z80). */
    uint16_t zve2PC() const { return zre_.zve2PC(); }
    uint16_t zve2SP() const { return zre_.zve2().SP; }
    uint16_t zve2AF() const { return zre_.zve2().AF; }
    uint16_t zve2BC() const { return zre_.zve2().BC; }
    uint16_t zve2DE() const { return zre_.zve2().DE; }
    uint16_t zve2HL() const { return zre_.zve2().HL; }
    /** @brief True while ZVE2 is held in reset (port 04H bit0=0). */
    bool     isZVE2InReset() const { return zre_.isZVE2InReset(); }
    /** @brief True while ZVE2 is stalled by /WAIT-ZVE2 (BS-PIO B3=0). */
    bool     isZVE2Waiting() const { return zre_.isZVE2Waiting(); }
    /** @brief True while /BUSRQ is asserted (ZVE2/DMA owns the bus). */
    bool     isBUSRQ() const { return bus_.isBUSRQ(); }
    /** @brief K5122 floppy-controller state snapshot (debugger `dev` command). */
    K5122::DebugState k5122State() const { return afs_.debugState(); }
    /** @brief K2526 system-CTC state snapshot (debugger `dev ctc`). */
    Z80CTC::DebugState ctcState()   { return zre_.ctc().debugState(); }
    /** @brief K2526 BS-PIO state snapshot (debugger `dev pio`). */
    Z80PIO::DebugState bsPioState() { return zre_.bsPio().debugState(); }
    /** @brief K5122 Steuer-PIO (Ports 0x10–0x13) snapshot (debugger `dev pio k5122ctrl`). */
    Z80PIO::DebugState k5122CtrlPioState() const { return afs_.ctrlPio().debugState(); }
    /** @brief K5122 Daten-PIO (Ports 0x14–0x17) snapshot (debugger `dev pio k5122data`). */
    Z80PIO::DebugState k5122DataPioState() const { return afs_.dataPio().debugState(); }
    /** @brief K8025 keyboard/printer SIO (A32) state snapshot (debugger `dev sio`). */
    Z80SIO::DebugState kbdSioState()  { return ass_.sioA32().debugState(); }
    /** @brief K8025 DFUE SIO (A33) state snapshot (debugger `dev sio2`). */
    Z80SIO::DebugState dfueSioState() { return ass_.sioA33().debugState(); }
    /** @brief Which CPU is the current bus master — true=ZVE2, false=ZVE1. Valid inside a
     *  bus-trace callback to attribute a memory/IO access to the CPU that issued it. */
    bool     busMasterIsZVE2() const { return bus_master_zve2_; }
    /** @brief PC of the current bus-master CPU (ZVE2's PC during a ZVE2 step, else ZVE1's). */
    uint16_t busMasterPC() const { return bus_master_zve2_ ? zre_.zve2PC() : zre_.cpuPC(); }
    /** @brief Install a per-instruction trace callback on ZVE2. */
    void setZVE2TraceCallback(std::function<void(const Z80&)> cb) {
        zre_.setZVE2TraceCallback(std::move(cb));
    }

    // ─── Interrupt-Diagnose (Debugger `ivt`, `bint`, `itrace`) ────────────────
    /**
     * @brief Eine einzelne Interruptquelle der Daisy-Chain (PIO-Port, CTC-Kanal, SIO-Kanal).
     *
     * Zusammen ergeben sie die Vektor-Landkarte, die ein Fremd-OS mit eigener
     * IM-2-Tabelle beim Hochlauf programmiert: Wer darf einen Interrupt ausloesen,
     * mit welchem Vektor — und zeigt der zugehoerige Tabelleneintrag ins Leere?
     */
    struct IntSource {
        std::string device;          ///< z.B. "K5122 ctrl-PIO A"
        uint8_t     vector  = 0xFF;  ///< programmierter Vektor (Basis bei SIO)
        bool        exact   = true;  ///< false: SIO — Subtyp-Bits variieren je Anlass
        bool        ie      = false; ///< Interrupterzeugung freigegeben
        bool        pending = false; ///< Anforderung steht an
        bool        ius     = false; ///< in Bedienung (IUS)
        bool        iei     = false; ///< von der Chain freigegeben
        int         chain   = 0;     ///< Position in der Daisy-Chain (0 = hoechste Prioritaet)
    };
    /** @brief Alle Interruptquellen der Daisy-Chain in Prioritaetsreihenfolge. */
    std::vector<IntSource> interruptSources() const;

    /** @brief Letzte Interrupt-Quittung des Busses (Vektor + Quellgeraet, `SPURIOUS`-Fall). */
    const K1520Bus::IntAck& lastIntAck() const { return bus_.lastIntAck(); }

    // Debug
    std::string lastError() const override { return lw_.lastError(); }

    // ─── Snapshot / reverse-debugging support ──────────────────────────────────
    /**
     * @brief Reproducible machine snapshot for the debugger (snap/restore, reverse-step).
     *
     * Contains the full 64 KB main RAM, both Z80 register files (registers only —
     * the access callbacks are *not* part of the snapshot), the run-loop coordination
     * flags, the boot-ROM mapping, the keyboard subsystem (CTC/BS-PIO/baud-CTC/SIO/
     * K7637) and the floppy controller (K5122 PIOs + per-drive head position). So a
     * restore resumes with a working keyboard AND disk access (head on the right
     * track), and the K7024 screen VRAM (so `screen`/framebuffer are correct after
     * a restore). NOT captured: the mounted disk images themselves (mounted
     * separately). Restoring in the middle of an active DMA / timer
     * phase may still drift once execution resumes.
     */
    struct MachineSnapshot {
        struct Z80Regs {
            uint16_t AF=0,BC=0,DE=0,HL=0,IX=0,IY=0,PC=0,SP=0;
            uint16_t AF_=0,BC_=0,DE_=0,HL_=0;
            uint8_t  I=0,R=0,IM=0;
            bool     IFF1=false,IFF2=false,halted=false;
            uint64_t cycles=0;
        };
        std::array<uint8_t,65536> ram{};
        Z80Regs  zve1, zve2;
        bool     rom_enabled    = false;
        bool     busrq_active   = false;
        bool     dma_progress   = false;
        bool     bus_master_zve2= false;
        uint64_t total_cycles   = 0;
        // Serialised device-internal state (keyboard SIO + K7637 + K5122 floppy +
        // K7024 VRAM). Empty when a legacy (v1) snapshot without device state is
        // restored. Captured so a loadstate resumes with a working keyboard, disk
        // access and a correct screen. See captureState().
        std::vector<uint8_t> device_state;
        // v8: RAM-Floppy RAF (doc/design/22_raf512.md §5.2).  Leer = Stand aelter als v8
        // (die RAF behaelt ihren Zustand); sonst Kennbyte 0 = keine RAF gesteckt,
        // 1 = RAF::saveState-Block folgt (Typ, Latch, Inhalt — bzw. Inhaltslaenge 0,
        // wenn ohne Inhalt erfasst).  Eigenes Feld statt Teil von device_state: es
        // wird VOR allem anderen geprueft, ein unpassender Stand aendert nichts.
        std::vector<uint8_t> raf_state;
        /// RAM-Floppy mit Fenster (Entwurf 55): leer = keine gesteckt / Stand ohne Angabe.
        std::vector<uint8_t> ramfloppy_state;
        /// Farb-BWS (Entwurf 55 K7): leer = Maschine ohne; muss zur Bestueckung passen.
        std::vector<uint8_t> bws_state;
    };
    /**
     * @brief Capture the current machine state into @p s.
     * @param raf_inhalt false = von der RAF nur Typ + Latch, nicht der Inhalt (bis 2 MB).
     *        Fuer die Rueckwaerts-Historie des Debuggers, die vor JEDEM Vorwaertsbefehl einen
     *        Stand zieht (`rs`, 200 Stueck); benannte Snapshots und Savestates nehmen ihn mit.
     */
    void captureState(MachineSnapshot& s, bool raf_inhalt = true) const;
    /**
     * @brief Restore a previously captured snapshot (RAM + both CPUs + ROM mapping).
     *
     * Also reproduces the boot-ROM mapping, so a state saved post-ROM resumes
     * correctly even into a freshly powered machine. The keyboard subsystem
     * (system CTC + BS-PIO + baud CTC + keyboard SIO + K7637) and the floppy
     * controller (K5122 PIOs + per-drive head position) plus the K7024 screen VRAM
     * ARE captured/restored, so keyboard input, disk access AND the screen work
     * after a loadstate. Not captured: the mounted disk images (mounted separately).
     * @return false (Grund in @ref stateError), wenn der Stand eine RAF traegt, die
     *         Maschine aber keine oder eine andere — dann ist NICHTS veraendert.
     *         Sonst true (the snapshot is fully applied).
     */
    bool restoreState(const MachineSnapshot& s);

    /**
     * @brief Save the current machine state to a file (captureState + binary serialise).
     *
     * Lets a host tool boot once, run to a point of interest and persist that state,
     * then resume cheaply later via loadState() — instead of re-booting each time.
     * Format: 8-byte magic+version, then RAM + both register files + flags. Same
     * RAM+CPU scope (and ROM-mapping caveat) as captureState/restoreState.
     * @return false if the file cannot be written.
     */
    bool saveState(const std::string& path) const;
    /**
     * @brief Load a machine state previously written by saveState().
     * @return true if applied; false if the file is missing or not a valid state file,
     *         or its RAF does not match the machine (then the machine is unchanged;
     *         Grund in @ref stateError).
     */
    bool loadState(const std::string& path);
    /** @brief Grund des letzten gescheiterten loadState()/restoreState() ("" = keiner). */
    const std::string& stateError() const { return state_error_; }

protected:
    K1520Bus& systemBus() override { return bus_; }
    bool unterstuetztRamFloppy() const override { return true; }   // Entwurf 55
    bool unterstuetztXtAdapter() const override { return true; }   // Entwurf 55 K9

private:
    void wireBackplane();
    /// RAF-Teil eines Stands pruefen und uebernehmen (false + state_error_ bei Unpassendem).
    bool rafZustandLaden(const std::vector<uint8_t>& raf_state);
    /// RAM-Floppy-Teil eines Stands pruefen, ohne etwas zu aendern.
    bool ramFloppyZustandPruefen(const std::vector<uint8_t>& block);

    /** @brief Systemweiter /RESET (ZVE1 + alle peripheren Bausteine); s. .cpp. */
    void resetHardware();
    /// Wandler takten (nur, wenn einer faellig ist) — ausserhalb der heissen Schleife.
#if defined(_MSC_VER)
    __declspec(noinline) void serielleSchnittstellen();
#else
    __attribute__((noinline)) void serielleSchnittstellen();
#endif

    struct KeyEvent { uint32_t keycode; bool shift, ctrl, is_press; };

    K1520Bus      bus_;
    Koppelbus     koppel_;

    K2526         zre_;       // slot 4: CPU card (enthaelt ZVE1)
    K3526         ops_;       // slot 1: RAM
    K7024         screen_;    // slot 5: video
    K8025         ass_;       // slot 3: serial
    K5122         afs_;       // slot 2: floppy (formatagnostischer Streaming-Controller)
    /// K5126 statt der K5122 am Bus; die Laufwerke sind weiter die der (dann ungesteckten) K5122.
    std::unique_ptr<k1520::K5126> k5126_;
    std::unique_ptr<EM> em_;  // A5120.16: Erweiterungsmodul (nur mit Config::em)

    K7637         kbd_;

    // Einzeloptionen (Entwurf 33 N1): K3525 statt K3526 (Config::ram), K7023 statt K7024
    // (Config::bildschirm), K7636 statt K7637 (Config::tastatur).  Die K2526 haelt nur einen
    // Zeiger auf die K7636 (U-Bus-Geraet).  ausf_ ist nur noch die Huelle fuer die C-ABI-Abfrage.
    Config::Ausfuehrung ausf_ = Config::Ausfuehrung::Neu;
    Config::Ram         ram_ = Config::Ram::K3526;
    Config::Bildschirm  bildschirm_ = Config::Bildschirm::K7024;
    std::array<std::unique_ptr<K3525>, 4> k3525_;
    std::unique_ptr<AUP>   aup_;     // Option (Entwurf 33 N10c); liest total_cycles_ als Uhr
    std::string            aup_fehler_;
    bool                   aup_sonder_ = false;   // Sonderschnittstelle gesteckt: Takt im Laufweg (N10d)
    std::vector<std::unique_ptr<K3521>> k3521_;   // Option (Entwurf 33 N10b); nach dem Bus angemeldet, ueber Reset/Netz-Aus erhalten
    std::unique_ptr<K7023> k7023_;
    std::unique_ptr<K7636> k7636_;

    // Umschalter bei Bildschirm::Beide (Entwurf 33 N2): aus dem GUI-Faden gesetzt, im
    // Rechenfaden gelesen (Bruecken-Quelle der K2526, Bild-Abfragen) — atomar, kein Mutex.
    static constexpr uint8_t kSchalterK7024 = 0, kSchalterK7023 = 1;
    std::unique_ptr<BwsPoppe> bws_;   ///< Farb-BWS (Config::Bildschirm::BWS), sonst leer
    std::atomic<uint8_t> schalter_{kSchalterK7024};
    std::atomic<bool> bild_gewechselt_{false};   ///< erzwingt ein fbDirty nach dem Umschalten

    Laufwerke     lw_;        // Laufwerksverwaltung (gemeinsamer Baustein, laufwerke.h)

    /// Schnittstellen nach aussen — nach den Karten deklariert, also zuerst zerstoert
    /// (haelt Verweise auf die Anschluesse der K8025).
    k1520::serial::SerialHub hub_{k1520::serial::PHI_NENN};
    uint64_t serial_naechst_ = 0;   ///< naechster Blick der Wandler (Taktzahl)

    std::atomic<bool>  stop_{false};

    mutable std::mutex key_mutex_;
    // Sicherheitsstecker: bedien_stand_ = Kennung | 0x100 (Geraet passt NICHT); bedien_neu_ = -1 oder
    // ein noch nicht an die K7637 uebergebener Stand (run() uebernimmt ihn).
    std::atomic<int> bedien_stand_{0};
    std::atomic<int> bedien_neu_{-1};
    std::deque<KeyEvent> key_queue_;

    int boot_trace_count_ = 0;

    // ZVE2 DMA completion tracking (see run()): a chained bootloader re-runs the
    // DMA, and the boot ROM's [0x03F8] done-flag still holds 3 from the previous
    // round when the next starts. We therefore detect the 0→3 transition per
    // round, not the level.
    bool busrq_active_     = false;   // /BUSRQ was asserted last iteration
    bool dma_saw_progress_ = false;   // [0x03F8] observed != 3 since this round began
    bool prev_floppy_int_  = false;   // letzter K5122-Interruptzustand (zeitgetriebene
                                      // Index-IRQ) → Flankenerkennung markiert Chain dirty
    bool bus_master_zve2_  = false;   // which CPU is currently stepping (for bus-trace
                                      // attribution): true while ZVE2 steps, false for ZVE1

    // ── Os-gated „gehaltener Bus" fuer den SCPX-Laufzeit-Read (doc/analyse_scpx_com_load.md §9.4b) ──
    // Der Boot nutzt die Per-Byte-/BUSRQ-Drossel (getunt, s. project_per_byte_busrq_model);
    // die Laufzeit-.COM-Reads scheitern aber daran, weil ZVE1 in den Byte-Luecken mitlaeuft und
    // (1) den Kopf mit-steppt, (2) den Matcher-Mini-Stack per INT korrumpiert, (3) den
    // Warmstart-Vektor [0x0000] verfrueht restauriert.  Sobald der interaktive Prompt (ZVE1 @E079)
    // das erste Mal erreicht ist (os_running_), wird der Laufzeit-Read wie echte HW gefahren:
    // /BUSRQ ueber den GANZEN Transfer halten (nur ZVE2 liest), ausgeloest am read-eindeutigen
    // Poll-Wait (ZVE1 @E8B5 mit [EC0B]==E8B5 und aktivem Lese-Transfer), beendet, sobald ZVE2
    // das Ergebnis ueber [EC0B] signalisiert.  Waehrend des Boots (os_running_==false) inaktiv →
    // keine Boot-Regression.
    bool os_running_       = false;   // ZVE1 hat den interaktiven Prompt (E079) erreicht
    bool held_read_active_ = false;   // gehaltener Laufzeit-Read laeuft (ZVE1 eingefroren)
    // No-Progress-Watchdog fuer den gehaltenen Read: findet ZVE2 sein Sektor-IDAM nicht
    // (z. B. FM-Probe 0x87 auf einer MFM-Spur → Matcher E9C8 re-armt endlos), signalisiert es
    // NIE [EC0B]≠E8B5 → ZVE1 bliebe ewig @E8B5 eingefroren.  Auf echter HW terminiert hier der
    // Index-Interrupt (Record-not-found → [EC0B]=E998, FM/MFM-Retry).  Der wird beim gehaltenen
    // Read aber nie zugestellt (ZVE1 eingefroren, INT-Zustellung uebersprungen).  Nach ~2 Umdrehungen
    // ohne Fortschritt geben wir daher den Bus frei (und sperren die Wieder-Engage bis [EC0B]
    // wechselt), sodass ZVE1 laeuft, seinen Index-ISR nimmt und der Timeout/Retry greift — wie beim
    // Boot.  Verhindert das Einfrieren bei der FM/MFM-Erkennung einer nicht passenden Diskette.
    long long held_read_cycles_   = 0;      // Takte seit Engage des gehaltenen Reads
    bool      held_read_watchdog_ = false;  // Watchdog ausgeloest → Bus frei, kein Re-Engage bis Fortschritt

    // Monotonic cycle counter across all run() calls, fed to the Logger's gate
    // evaluation (cycle windows) once per instruction.
    uint64_t total_cycles_ = 0;

    std::string state_error_;   ///< s. stateError()

};
