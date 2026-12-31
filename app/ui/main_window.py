"""
K1520 Emulator — Hauptfenster (A5120 Emulator und K8915 Emulator)
================================================================

Bildschirm, Tastatur, Laufwerke und Einstellungen als Kästen um die Bildröhre,
darüber Menü und einrichtbare Symbolleiste, darunter die Statuszeile.

Vier Dinge, die man beim Ändern wissen muss:

* **Ein Fenster, zwei Programme.**  Was A5120 und K8915 unterscheidet, steht im
  Programmprofil (`app/profil.py`, ``self.profil``) — Maschine, Titel,
  Konfigurationsdatei, Tastatur, Lampen, eigene Aktionen.  Hier wird nur das
  Profil gefragt, nicht die Maschine verglichen.

* **Jede Bedienung ist eine ``QAction``** und steht in `app/ui/actions.py` —
  Menü und Symbolleiste zeigen dieselbe.  Neue Bedienwege kommen dort hinzu,
  nicht hier.
* **Die Symbolleiste wird aus einer Liste von Aktionsnamen gebaut**
  (:meth:`MainWindow._leiste_fuellen`).  Diese Liste steht in der Konfiguration
  (``window.toolbar``), der Anwender stellt sie über *Ansicht ▸ Symbolleiste
  einrichten* zusammen.
* **Die Statuszeile zeigt Zustand, keine Zähler** (`app/ui/status_bar.py`):
  gemessenes Tempo, eingelegte Abbilder, Schreibschutz.
"""

import os
import sys
import time

from PySide6.QtWidgets import (
    QMainWindow, QWidget, QMessageBox, QDockWidget, QMenu, QFileDialog,
    QScrollArea, QToolBar, QToolButton, QVBoxLayout, QStackedWidget, QLabel,
    QDialog, QDialogButtonBox, QSlider
)
from PySide6.QtCore import Qt, QTimer, QSize, QByteArray, QEvent
from PySide6.QtGui import QAction, QActionGroup, QGuiApplication, QIcon

from app.ui.screen_widget import ScreenWidget
from app.ui.settings_widget import SettingsWidget
from app.ui.drive_widget import DriveWidget
from app import instanz
from app.ui import k7673_layout
from app.ui.platten_widget import PlattenGruppe
from app.ui.serial_widget import SerialWidget
from app.ui.eprom_widget import EpromWidget
from app.ui.keyboard import KeyboardWidget
from app.ui.focus import release_focus, ScreenFocusGuard
from app.ui.help_window import HelpWindow
from app.ui.gide_platte_widget import GidePlatteWidget
from app.ui.xt_platte_widget import XtPlatteWidget
from app.ui.hdc_gruppe import HdcPlatteWidget
from app.ui.kassette_widget import KassetteWidget
from app.ui.pcmc_widget import PcmcWidget
from app.ui.keyboard_k7633 import AupWidget
from app.ui.lochstreifen_widget import LochstreifenWidget
from app.ui import status_bar
from app.ui.status_bar import MachineStatus
from app.ui.toolbar_config import ToolbarDialog
from app.ui import actions as aktionen
from app.ui_icons import icon
from app.core_binding.k1520 import K1520Emulator, kern_sperre
from app.core_binding import k1520 as K
from app import config_io
from app import drive_types as dt
from app import paths
from app import programme
from app import profil as profile
from app import takt
from app.emulationstakt import Emulationstakt
from app import raf
from app import gide
from app import hdc
from app import xt
from app import kartenwahl
from app import netz
from app import sound
from app import usb
from app import rtc
from app import k3521


def ladeadresse_aus_namen(pfad: str) -> str:
    """Ladeadresse, wie sie im Namen eines Speicherabzugs steht (``tetris_4000_4fff.bin``,
    ``pharao_6400-94e0.bin`` → ``"4000"``/``"6400"``); sonst ``"4000"`` (RAM-Segment der SPE 2)."""
    import re
    m = re.search(r"_([0-9A-Fa-f]{4})[-_][0-9A-Fa-f]{4}", os.path.basename(pfad))
    return m.group(1).upper() if m else "4000"


class MainWindow(QMainWindow):
    """Main emulator window."""
    
    def __init__(self, disks=None, profil=None):
        """Initialize main window.

        :param disks: Diskettenabbilder von der Kommandozeile, in Laufwerks-
            reihenfolge (A:, B:, C:, D:).  Sie werden NACH der gespeicherten
            Konfiguration eingelegt und überschreiben deren Belegung nur für die
            angegebenen Laufwerke — was der Anwender beim Aufruf nennt, gewinnt.
        :param profil: Programmprofil (`app/profil.py`) — A5120 Emulator (Vorgabe)
            oder K8915 Emulator.
        """
        super().__init__()
        self.profil = profil or profile.VORGABE
        # Bauart (P8000 | P8000 Compact; Voreinstellung, Ticket #15) und Zahl der Winchester.
        self._bauart = self.profil.standard_bauart()
        self._winchester = 1
        self.setWindowTitle(self._fenstertitel(self.profil.standard_modell()))
        self.setWindowIcon(QIcon.fromTheme("computer"))
        
        # Current drive-bay configuration (one core DriveProfile name per K5122
        # slot).  Starts from the machine's standard (A5120: 3× K5601, 4th slot
        # empty; K8915: 2× K5601) and is overridden by the restored config / the
        # Einstellungen → Laufwerke tab.
        self._drive_types = self._standard_laufwerke()
        # Modell (A5120 / A5120.16, app/modell.py) — bestimmt den core-Parameter
        # ``em=``.  Vorgabe A5120 ohne Erweiterung, ueberschrieben von der
        # restaurierten Konfiguration / der Einstellungen → Allgemein-Auswahl.
        # Nur im Profil mit Modellwahl (A5120); der K8915 bleibt immer ohne EM.
        self._model = self.profil.standard_modell()
        #: ``(Schnittstellenname, Einstellung)`` der Leitung VOR ``--connect``: die Angabe gilt nur fuer
        #: diesen Start und wird nicht in die Konfiguration zurueckgeschrieben.
        self._verbinden_vorher = None
        #: Leitungsindex -> Zeitpunkt, zu dem die Aktion „Terminal“ sie vergeben hat.
        self._terminal_vergeben = {}
        self._rechner_war_da = True
        # Hardwarevarianten des Programms (PC 1715: Zeichensatz, Tastatur-ROM; AP-6) —
        # Konstruktorparameter des Kerns wie das Modell, ein Wechsel ist ein Kaltstart.
        self._hardware = self.profil.hardware_standard(self._model, self._bauart)
        # Stellung des Bildschirm-Schiebeschalters (Entwurf 33 §3.3, N6): nur mit
        # ``bildschirm == "beide"`` wirksam, sonst bloss gemerkt.
        self._schalter = "k7024"
        # Bauart der Bildschirmtastatur (haengt am Modell: PRG 710 K7609, 710-1 K7672;
        # PC 1715 mit QWERTZ-ROM eigene Beschriftung).
        self._tastatur_art = self.profil.tastatur_bauart(self._model, self._hardware)
        # RAM-Floppy RAF (doc/design/22_raf512.md §7, `app/raf.py`) — wie das Modell
        # ein Konstruktorparameter des Kerns; Vorgabe keine, kein Stand-by.
        self._raf = raf.KEINE
        self._raf_standby = False
        # Lochstreifen K6022 (doc/design/23_lochstreifen.md §7) — ebenfalls ein
        # Konstruktorparameter; Vorgabe aus.  ``_ptape_zustand`` = zuletzt bekannte
        # Leser-/Stanzer-Dateien, auch solange die Karte nicht steckt.
        self._ptape = False
        self._ptape_zustand = {}
        # Kassette K5020 (doc/design/29_kassette.md): dasselbe Muster.
        self._tape = False
        self._tape_zustand = {}
        # IDE-Karte GIDE (`app/gide.py`, doc/design/50_gun_gide.md G6): ebenfalls ein
        # Konstruktorparameter, Vorgabe aus.  ``_gide_fehler`` = Grund, warum der Kern die Karte
        # (oder das Abbild) nicht angenommen hat -- steht unter der Gruppe, kein Meldungsfenster.
        self._gide = gide.vorgabe(self.profil.gide_basis_vorgabe)
        self._gide_fehler = ""
        # XT-Festplattenadapter (`app/xt.py`, Entwurf 55 K9): wie die GIDE ein Konstruktorparameter.
        # Am K8915 dieselben Attribute und Wege fuer den Controller 045-8767 (`app/hdc.py`): nur das
        # Modul und der Praefix der Kernmethoden unterscheiden sich (`_platte_art`).
        self._platte_art = "xt" if self.profil.xt_wahl else "hdc" if self.profil.hdc_wahl else ""
        self._pm = hdc if self._platte_art == "hdc" else xt
        self._xt = self._pm.vorgabe()
        self._xt_fehler = ""
        self._xt_zaehler = None
        self._gide_zaehler = None       # Summe der Zugriffszaehler beim letzten Abtasten (Leuchte)
        # USB-Karte der GUN und Netzkarte KCNet (`app/usb.py`, `app/netz.py`, AP U3/N3): dasselbe Muster,
        # jede mit eigenem Fehlertext (jede Karte faellt fuer sich zurueck, `_karten_bauen`).
        self._usb = usb.vorgabe(self.profil.karten_vorauswahl("usb", self._model))
        self._usb_fehler = ""
        self._usb_zaehler = None
        self._net = netz.vorgabe(self.profil.karten_vorauswahl("net", self._model))
        self._net_fehler = ""
        self._net_zaehler = None
        # SOUND-Karte K1520 (`app/sound.py`, Entwurf 51 AP S8): dasselbe Muster; Lautstaerke/Stumm gelten
        # fuer die Wirtsausgabe und werden auch ohne Karte gemerkt.  ``_wav_aktiv`` = Mitschnitt laeuft.
        self._sound = sound.vorgabe(self.profil.karten_vorauswahl("sound", self._model))
        self._sound_fehler = ""
        self._lautstaerke = sound.LAUTSTAERKE_VORGABE
        self._ton_stumm = False
        self._wav_aktiv = False
        # AUP 062-8531 (Entwurf 33 N10e): Option, Vorgabe aus; Sonderschnittstelle und die
        # Annahme zur Alpha-Tabelle (led|ohne|mit) gehoeren dazu.
        self._aup = False
        self._aup_sonder = False
        self._aup_alpha = "led"
        # K3521.30 (Entwurf 33 N10h): (Anzahl 0..4, Startadresse); Vorgabe keine Karte.
        self._k3521 = (0, k3521.START_VORGABE)

        # Create emulator (powered on only AFTER the config restored the disks,
        # so a cold start boots from the last-mounted images).
        try:
            self.emulator = self._maschine_erzeugen(self._drive_types)
        except Exception as e:
            QMessageBox.critical(self, "Initialization Error", str(e))
            raise

        # Emulator loop parameters.
        # The A5120 U880 runs at 2.4576 MHz (the core nenntaktHz()).
        # To emulate at real time we must execute cpu_hz * frame_interval cycles per
        # frame — with a 20 ms tick that is 49000 cycles, NOT the old 10000 (which ran
        # the machine at only 0.2x speed, so a boot that takes ~13.8M cycles dragged on
        # for ~28 s instead of ~5.6 s, and the CP/A clock ran 5x too slow).
        self.CPU_HZ = self.profil.modell_nenntakt(self._model)[0]
        self.frame_interval_ms = 20  # 50 Hz
        # speed_factor > 1.0 fast-forwards (e.g. to shorten the boot); 1.0 = real time;
        # 0.0 = unlimited (run_timer interval 0 → as fast as the host allows).
        self.speed_factor = 1.0
        self._emu_started = False       # gate: don't run the loop before power-on
        self._loading_config = False    # gate: suppress autosave while applying config

        # Default window size on a fresh start (no size stored in the config yet,
        # or the stored size no longer fits on the current screen).
        self.DEFAULT_WIDTH = 1024
        self.DEFAULT_HEIGHT = 680
        # True once a saved dock layout was restored: the auto-shrink layout
        # (see _shrink_keyboard) then steps aside so the user's stored widget
        # sizes are honoured instead of being forced back to minimum.
        self._has_saved_layout = False
        # True, sobald der Anwender selbst eine Trennlinie gezogen hat: die
        # Startaufteilung (:meth:`_shrink_keyboard`) haelt sich dann heraus.
        self._nutzer_layout = False
        # True, solange WIR die Kaesten umbauen — dann ist eine Groessenaenderung
        # eines Kastens nicht der Zug des Anwenders.
        self._layout_laeuft = False
        # Last "normal" (non-fullscreen/-maximized) window size, persisted so the
        # size is restored on the next start.
        self._normal_size = QSize(self.DEFAULT_WIDTH, self.DEFAULT_HEIGHT)
        # „maximiert" aus der Konfiguration, nachzuholen beim ersten Anzeigen
        # (`showEvent`) — vorher verfaellt es (siehe `_maximiert_herstellen`).
        self._maximiert_nachholen = None

        # Die Maschine rechnet in einem EIGENEN Faden (app/emulationstakt.py), nicht
        # im GUI-Faden — sonst friert die Oberflaeche ein, sobald der Wirt den
        # eingestellten Takt nicht schafft.  Der Name `run_timer` bleibt (start/stop/
        # isActive wie beim frueheren QTimer).
        self.run_timer = Emulationstakt(lambda: self.emulator, self.CPU_HZ,
                                        self.frame_interval_ms, self)
        self.run_timer.bild.connect(self._bild_nach_lauf)
        self.run_timer.fehler.connect(lambda t: self._on_error(f"Emulator error: {t}"))

        # Alle Bedienwege einmal anlegen (Menue und Leiste zeigen dieselben).
        aktionen.erzeuge_aktionen(self, self.profil.maschine, self.profil.programm)
        if self.profil.maschine != "a5120":
            self.act_ueber.setText(f"Ü&ber {self.profil.programm}…")
        # Inhalt und Stil der Symbolleiste — aus der Konfiguration ueberschrieben.
        self._leisten_inhalt = aktionen.standard(self.profil.maschine)
        self._hilfe = None

        # Setup UI
        self.setup_ui()
        self.setup_menus()
        # Erst jetzt: die Leiste kann Kastenschalter zeigen, und die gibt es
        # erst, seit die Kaesten stehen.
        self._leiste_fuellen(self._leisten_inhalt)
        if not self.profil.laufwerke:
            # MC80: kein Diskettenlaufwerk — Kasten, Menues und Statusfelder gar nicht erst zeigen.
            self._rechner_anzeigen()

        # Status updates
        self.cycles = 0
        self.frame_count = 0
        # Bezugspunkt der Tempomessung: Zykluszahl und Uhrzeit des letzten Blicks.
        self._tempo_zeit = time.monotonic()
        self._tempo_cycles = 0
        self.status_timer = QTimer()
        self.status_timer.timeout.connect(self._update_status)
        self.status_timer.start(1000)  # Update every second

        # Die Laufwerksleuchten brauchen einen VIEL schnelleren Takt: ein
        # Sektorzugriff dauert wenige Zehntelsekunden, im Sekundentakt abgetastet
        # blitzt die Leuchte praktisch nie auf.  Derselbe Takt wie die Leuchten
        # im Laufwerkskasten (DriveWidget._led_timer), und genauso billig —
        # je Laufwerk eine Abfrage, neu gezeichnet wird nur bei echter Aenderung.
        self._lamp_timer = QTimer(self)
        self._lamp_timer.timeout.connect(self._update_drive_lamps)
        self._lamp_timer.start(120)

        # Auto-save: coalesce rapid changes (slider drags, mounts) into one write.
        self._autosave_timer = QTimer(self)
        self._autosave_timer.setSingleShot(True)
        self._autosave_timer.setInterval(400)
        self._autosave_timer.timeout.connect(self._autosave_now)

        # Persist on any settings/disk change.
        self.settings_widget.crtChanged.connect(self._schedule_autosave)
        self.settings_widget.speedChanged.connect(self._on_speed_selected)
        self.settings_widget.driveTypesChanged.connect(self._on_drive_types_selected)
        self.settings_widget.bauartChanged.connect(self._on_bauart_selected)
        self.settings_widget.winchesterChanged.connect(self._on_winchester_selected)
        # Serielle Schnittstellen: jede Aenderung des Anwenders gehoert in die
        # Konfiguration; die Statuszeile bekommt ihre Felder fertig aus dem Reiter.
        self.serial_widget.changed.connect(self._schedule_autosave)
        self.serial_widget.statuszeile.connect(self.status_widget.set_seriell)
        self.settings_widget.modelChanged.connect(self._on_model_selected)
        self.settings_widget.hardwareChanged.connect(self._on_hardware_selected)
        self.settings_widget.bildschirmSchalterChanged.connect(self._on_bildschirm_schalter)
        self.settings_widget.gideChanged.connect(self._on_gide_changed)
        self.settings_widget.gideRtcChanged.connect(self._on_gide_changed)
        self.settings_widget.gideRtcStellenGewuenscht.connect(self._on_gide_rtc_stellen)
        self.settings_widget.xtChanged.connect(self._on_xt_changed)
        self.settings_widget.usbChanged.connect(self._on_usb_changed)
        self.settings_widget.usbStickGewuenscht.connect(self._on_usb_stick)
        self.settings_widget.netChanged.connect(self._on_net_changed)
        self.settings_widget.soundChanged.connect(self._on_sound_changed)
        self.settings_widget.rafChanged.connect(self._on_raf_selected)
        self.settings_widget.rtcStellenGewuenscht.connect(self._on_rtc_stellen)
        self.settings_widget.rafStandbyChanged.connect(self._on_raf_standby_changed)
        self.settings_widget.ptapeChanged.connect(self._on_ptape_selected)
        self.settings_widget.mitschriftChanged.connect(self._on_mitschrift_selected)
        if hasattr(self.screen_widget, "mitschriftFehler"):
            self.screen_widget.mitschriftFehler.connect(self._mitschrift_fehler)
        self.settings_widget.tapeChanged.connect(self._on_tape_selected)
        self.settings_widget.aupChanged.connect(self._on_aup_selected)
        self.settings_widget.k3521Changed.connect(self._on_k3521_selected)
        self.kassette_widget.geaendert.connect(self._schedule_autosave)
        self.kassette_widget.meldung.connect(
            lambda text: self.statusBar().showMessage(text, 5000))
        self.lochstreifen_widget.geaendert.connect(self._schedule_autosave)
        self.lochstreifen_widget.meldung.connect(
            lambda text: self.statusBar().showMessage(text, 5000))
        self.drives_widget.disk_mounted.connect(lambda *_: self._schedule_autosave())
        self.drives_widget.disk_unmounted.connect(lambda *_: self._schedule_autosave())
        # Die Statuszeile nennt die eingelegten Abbilder — sie darf nicht bis zum
        # naechsten Sekundentakt hinterherhinken.
        self.drives_widget.disk_mounted.connect(lambda *_: self._update_drive_status())
        self.drives_widget.disk_unmounted.connect(lambda *_: self._update_drive_status())

        # Persist which panels are active (dock shown/hidden) whenever that changes.
        #
        # Und ihre GROESSE: ein Zug an der Trennlinie zwischen zwei Kaesten aendert
        # nur die Kaesten, nicht das Fenster — es gab also weder ein
        # `resizeEvent` des Fensters noch ein Signal, und die neue Aufteilung
        # wurde nie gespeichert (sie ueberlebte nur, wenn zufaellig etwas anderes
        # ein Speichern ausloeste).  Ein Ereignisfilter faengt das ab; das
        # Sammeln im Autosave-Timer sorgt dafuer, dass ein Ziehen EINE Schreibung
        # ergibt und nicht fuenfzig.
        for dock in (self.screen_dock, self.keyboard_dock,
                     self.drives_dock, self.settings_dock, self.eprom_dock,
                     self.lochstreifen_dock, self.kassette_dock, self.pcmc_dock, self.aup_dock):
            if dock is None:
                continue
            dock.visibilityChanged.connect(lambda *_: self._kasten_sichtbarkeit())
            dock.dockLocationChanged.connect(lambda *_: self._schedule_autosave())
            dock.installEventFilter(self)
        # Beim Umdocken der Tastatur aendert sich ihre Breite — und mit ihr die
        # Hoehe, die sie braucht (siehe :meth:`_tastatur_einpassen`).
        self.keyboard_dock.dockLocationChanged.connect(
            lambda *_: QTimer.singleShot(0, self._tastatur_einpassen))

        # Fall back to the default size before applying the config, so the window
        # has a defined size even if the config stores no window section.
        self.resize(self.DEFAULT_WIDTH, self.DEFAULT_HEIGHT)

        # Restore the last configuration (or create the default on first run) —
        # this applies CRT/speed, mounts the stored disks and restores the
        # window size + dock layout.
        self._load_or_create_default_config()
        self._betriebsart_vorwahl()
        self._verbinden_vorwahl()

        # Disketten von der Kommandozeile — NACH der Konfiguration, damit sie
        # deren Belegung schlagen, und VOR power_on(), damit der Kaltstart schon
        # von der genannten Diskette bootet (genau dafuer gibt man sie an).
        # Nicht gespeichert: ein `a5120emu fremde.hfe` soll die gemerkte
        # Belegung des Anwenders nicht dauerhaft ersetzen.
        self._mount_cli_disks(disks)

        # Die Statuszeile einmal von Hand nachziehen: das Wiederherstellen legt
        # die Disketten bewusst OHNE `disk_mounted` ein (es ist keine
        # Nutzeraktion), sonst stuende dort bis zum ersten Sekundentakt „leer".
        self._update_drive_status()
        self._sound_anzeigen()

        # Cold start with the restored disks present, then begin running.
        self._einschalten()
        self._emu_started = True
        self.run_timer.start()
        self.screen_widget.start_display()
        # Der Takt steht sofort in der Zeile — nicht erst, wenn der Sekundentakt
        # das erste Mal schlaegt.
        self.status_widget.set_takt(self.speed_factor)
    
    def setup_ui(self):
        """Setup main UI layout.

        Anordnung: **linke Spalte** = Bildschirm oben, Tastatur darunter (ein
        vertikaler Split innerhalb desselben Dock-Bereichs — dessen Trennlinie
        ist im Gegensatz zu einer Bottom-Area-Grenze frei verschiebbar);
        **rechte Spalte** = Laufwerke/Einstellungen über die volle Höhe, schmal.
        Power/Reset liegen in einer Toolbar, die Statuszeile in der
        QMainWindow-Statusleiste.  Die Tastatur wird beim Start und nach jedem
        Fenster-Resize auf ihre Minimalhöhe gebracht, damit der Bildschirm
        maximal groß ist (siehe :meth:`_shrink_keyboard`).
        """
        # Linke bzw. rechte Spalte ueber die volle Hoehe spannen (keine
        # Bottom-Area — die Tastatur sitzt als Split in der linken Spalte).
        self.setCorner(Qt.TopLeftCorner, Qt.LeftDockWidgetArea)
        self.setCorner(Qt.BottomLeftCorner, Qt.LeftDockWidgetArea)
        self.setCorner(Qt.TopRightCorner, Qt.RightDockWidgetArea)
        self.setCorner(Qt.BottomRightCorner, Qt.RightDockWidgetArea)

        # ── Kein zentrales Widget: die Docks fuellen das ganze Fenster ────────
        # Wichtig: das zentrale Widget wird *versteckt*, NICHT auf 0×0 geklemmt.
        # Ein harter 0×0-Maximumsatz nimmt der Dock-Anordnung ihre elastische
        # Mitte → die Trennlinien lassen sich dann nicht mehr verschieben.  Ein
        # verstecktes zentrales Widget belegt keinen Platz, die Docks fuellen das
        # Fenster und die Separatoren bleiben ziehbar.
        central = QWidget(self)
        self.setCentralWidget(central)
        central.hide()

        # ── Symbolleiste ─────────────────────────────────────────────────────
        # Beweglich, ausblendbar (Ansicht ▸ Symbolleiste) und einrichtbar
        # (Ansicht ▸ Symbolleiste einrichten…).  Der Name bleibt
        # "controls_toolbar", damit ein schon gespeichertes Fensterlayout sie
        # weiterhin wiederfindet.
        self.controls_bar = QToolBar("Symbolleiste", self)
        self.controls_bar.setObjectName("controls_toolbar")
        self.controls_bar.setToolButtonStyle(Qt.ToolButtonTextUnderIcon)
        self.controls_bar.setMovable(True)
        self.addToolBar(Qt.TopToolBarArea, self.controls_bar)

        # Der Netzschalter steht beim Start auf EIN (power_on() folgt unten) —
        # ohne Signal, sonst liefe der Kaltstart, bevor es Laufwerke gibt.
        self.act_power.blockSignals(True)
        self.act_power.setChecked(True)
        self.act_power.blockSignals(False)
        self.act_power.setText(aktionen.POWER_TEXT[True])

        # ── Statusleiste ─────────────────────────────────────────────────────
        # Rechts der Zustand (Tempo, Laufwerke), links bleibt Platz fuer die
        # fluechtigen Meldungen des Fensters.
        self.status_widget = MachineStatus(profil=self.profil)
        self.statusBar().addPermanentWidget(self.status_widget)
        self.statusBar().showMessage("Bereit")

        # ── Bildschirm-Dock (links) ──────────────────────────────────────────
        if self.profil.terminal:
            # P8000: das Originalterminal — dasselbe CRT-Widget, gespeist aus dem Terminalbild.
            from app.ui.p8000_original import OriginalTerminalWidget
            self.screen_widget = OriginalTerminalWidget()
        else:
            self.screen_widget = ScreenWidget()
        self.screen_widget.set_emulator(self.emulator)
        # Fullscreen is owned by the window (see enter/exit_fullscreen); the
        # screen only requests it via signals.  Dock-/Undock-Reparenting des
        # QOpenGLWidget ueberlebt der Kontext dank aboutToBeDestroyed-Cleanup.
        self.screen_widget.toggleFullscreenRequested.connect(self.toggle_fullscreen)
        self.screen_widget.exitFullscreenRequested.connect(self.exit_fullscreen)
        self.screen_widget.einfuegenFertig.connect(self._einfuegen_fertig)

        self.screen_dock = QDockWidget("Bildschirm", self)
        self.screen_dock.setObjectName("screen_dock")
        # Bildschirm oder (Betriebsart „nur Computer“, Ticket #26) ein Hinweis: ohne Originalterminal
        # gibt es kein Bild; die Konsole tty1 laeuft ueber die Schnittstellen nach aussen.
        self.screen_stapel = QStackedWidget()
        self.screen_stapel.addWidget(self.screen_widget)
        self.konsole_extern_hinweis = QLabel(
            "Betriebsart „nur Computer“: dieser Rechner hat kein Originalterminal.\n\n"
            "Die Konsole (tty1) wird über die Schnittstelle tty1 bedient: Einstellungen ▸ "
            "Schnittstellen ▸ tty1, Betriebsart Telnet/RFC 2217 (Server) oder Datei, "
            "dann „Starten“ und z. B. mit PuTTY oder Tera Term verbinden.")
        self.konsole_extern_hinweis.setWordWrap(True)
        self.konsole_extern_hinweis.setAlignment(Qt.AlignCenter)
        self.konsole_extern_hinweis.setMargin(24)
        self.screen_stapel.addWidget(self.konsole_extern_hinweis)
        self.screen_dock.setWidget(self.screen_stapel)
        self.addDockWidget(Qt.LeftDockWidgetArea, self.screen_dock)

        # ── Tastatur-Dock (in der linken Spalte UNTER den Bildschirm) ────────
        self.keyboard_widget = self._tastatur_bauen()
        self.keyboard_widget.keyPressed.connect(self._on_kbd_press)
        self.keyboard_widget.keyReleased.connect(self._on_kbd_release)
        # Die echte Tastatur geht durch die Nachbildung: sie zeigt mit, welche
        # Taste angesprochen wird, und bringt ihren Feststeller zur Geltung.
        self.screen_widget.key_sink = self.keyboard_widget
        if self.profil.terminal:
            # Rasttasten der Funktionstastenleiste folgen dem Zustand des Terminals.
            self.screen_widget.flagsChanged.connect(self.keyboard_widget.zeige_flags)
        self._host_matrix_verbinden()

        self.keyboard_dock = QDockWidget("Tastatur", self)
        self.keyboard_dock.setObjectName("keyboard_dock")
        self.keyboard_dock.setWidget(self.keyboard_widget)
        # Split UNTER den Bildschirm (gleicher Dock-Bereich) → verschiebbare
        # Trennlinie zwischen Bildschirm und Tastatur.
        self.addDockWidget(Qt.LeftDockWidgetArea, self.keyboard_dock)
        self.splitDockWidget(self.screen_dock, self.keyboard_dock, Qt.Vertical)

        # ── Laufwerke-Dock (rechts, scrollbar) ───────────────────────────────
        self.drives_dock = QDockWidget("Laufwerke", self)
        self.drives_dock.setObjectName("drives_dock")
        self.drives_widget = DriveWidget(self.emulator, self._drive_types)
        self.drives_widget.cqm_hinweise = self.profil.cqm_hinweise
        self.drives_widget.td0_hinweise = self.profil.td0_hinweise
        self.drives_widget.imd_hinweise = self.profil.imd_hinweise
        self.drives_widget.namens_hinweise = self.profil.namens_hinweise
        drives_scroll = QScrollArea()
        drives_scroll.setWidgetResizable(True)
        self.platten_widget = None
        self.platten_gruppe = None
        # IDE-Platte der GIDE (a5120/k8915/prg710/pc1715): wie die Winchesterplatte des P8000 unter den
        # Disketten, sichtbar nur bei gesteckter Karte (:meth:`_gide_zeigen`).
        self.gide_platte = None
        if self.profil.erweiterungskarten:
            self.gide_platte = GidePlatteWidget()
            self.gide_platte.setVisible(False)
            self.gide_platte.abbildGewaehlt.connect(self._on_gide_abbild_gewaehlt)
            self.gide_platte.neuePlatteGewuenscht.connect(self._on_gide_platte_neu)
            self.gide_platte.meldung.connect(lambda text: self.statusBar().showMessage(text, 8000))
        self.xt_platte = None
        if self._platte_art:
            self.xt_platte = HdcPlatteWidget() if self._platte_art == "hdc" else XtPlatteWidget()
            self.xt_platte.setVisible(False)
            self.xt_platte.abbildGewaehlt.connect(self._on_xt_abbild_gewaehlt)
            self.xt_platte.neuePlatteGewuenscht.connect(self._on_xt_platte_neu)
            self.xt_platte.schreibschutzGeaendert.connect(self._on_xt_schreibschutz)
        if self.profil.platte or self.gide_platte is not None:
            # P8000: unter den Disketten der Kasten fuer die Winchesterplatte.
            kasten = QWidget()
            kl = QVBoxLayout(kasten)
            kl.setContentsMargins(0, 0, 0, 0)
            kl.addWidget(self.drives_widget)
            if self.gide_platte is not None:
                kl.addWidget(self.gide_platte)
                if self.xt_platte is not None:
                    kl.addWidget(self.xt_platte)
                kl.addStretch(1)
        if self.profil.platte:
            self.platten_gruppe = PlattenGruppe(self.emulator)
            self.platten_gruppe.set_firmware(self._hardware.get("wdc", "4.2"))
            self.platten_gruppe.set_verfuegbar(self.profil.modell_hat_wdc(self._model))
            self.platten_gruppe.set_anzahl(self._winchester)
            self.platten_gruppe.meldung.connect(
                lambda text: self.statusBar().showMessage(text, 8000))
            kl.addWidget(self.platten_gruppe)
            self.platten_widget = self.platten_gruppe.kaesten[0]      # Laufwerk 0
            drives_scroll.setWidget(kasten)
        elif self.gide_platte is not None:
            drives_scroll.setWidget(kasten)
        else:
            drives_scroll.setWidget(self.drives_widget)
        self.drives_dock.setWidget(drives_scroll)
        self.addDockWidget(Qt.RightDockWidgetArea, self.drives_dock)

        # Reiter gestapelter Kaesten (Laufwerke/Einstellungen/EPROMmer/Lochstreifen)
        # OBEN am Kasten statt Qts Vorgabe unten (Wunsch des Anwenders 2026-10-11).
        # Gilt fuer jede Andockflaeche; der dock_state merkt die Lage nicht, sie
        # kommt immer von hier.
        from PySide6.QtWidgets import QTabWidget
        self.setTabPosition(Qt.AllDockWidgetAreas, QTabWidget.TabPosition.North)

        # ── Einstellungen-Dock (rechts, getabbt; anfangs versteckt) ──────────
        self.settings_dock = QDockWidget("Einstellungen", self)
        self.settings_dock.setObjectName("settings_dock")
        # Serielle Schnittstellen nach aussen (doc/design/19 §9, AP-S10): ein Reiter
        # IM Einstellungen-Kasten, kein eigener Kasten.  Namen und Faehigkeiten der
        # Bloecke kommen aus dem Kern.  Das Widget (und mit ihm sein 4-Hz-Takt fuer
        # die Statuszeile) lebt auch, solange der Reiter nicht obenauf liegt.
        self.serial_widget = SerialWidget(
            self.emulator, ports=self.profil.schnittstellen_ports,
            hinweis=self.profil.schnittstellen_hinweis(self._model))
        self.settings_widget = SettingsWidget(self.screen_widget, profil=self.profil,
                                              schnittstellen=self.serial_widget)
        self.settings_dock.setWidget(self.settings_widget)
        self._farbbild_melden()
        self.addDockWidget(Qt.RightDockWidgetArea, self.settings_dock)
        self.tabifyDockWidget(self.drives_dock, self.settings_dock)

        # ── EPROMmer-Dock (nur PRG 710, AP-P7c; rechts, getabbt) ─────────────
        # Der virtuelle Sockel der ATP 590068.  Die Knoepfe im Kasten sind die
        # Aktionen aus `app/ui/actions.py` (EPROM), dieselben wie im Menue.
        self.eprom_dock = None
        self.eprom_widget = None
        if self.profil.eprommer:
            leer = QMenu(self)
            for typ, text in ((1, "U555 (&1 KB)"), (2, "U2716 (&2 KB)")):
                a = leer.addAction(text)
                a.setStatusTip(f"Ein gelöschtes {text.replace('&', '')} in den Sockel stecken")
                a.triggered.connect(lambda *_, ty=typ: self._eprom_leer(ty))
            self.act_eprom_leer.setMenu(leer)
            self.eprom_widget = EpromWidget(
                self.emulator, [getattr(self, f"act_{n}") for n in aktionen.EPROM])
            self.eprom_dock = QDockWidget("EPROMmer", self)
            self.eprom_dock.setObjectName("eprom_dock")
            self.eprom_dock.setWidget(self.eprom_widget)
            self.addDockWidget(Qt.RightDockWidgetArea, self.eprom_dock)
            self.tabifyDockWidget(self.drives_dock, self.eprom_dock)

        # ── Lochstreifen-Dock (K6022, doc/design/23_lochstreifen.md §7) ───────
        # In jedem Programm angelegt, aber nur bei gesteckter Karte sichtbar und
        # im Menue (:meth:`_lochstreifen_kasten`) — die Karte ist eine Option.
        self.lochstreifen_widget = LochstreifenWidget(self.emulator)
        self.lochstreifen_dock = QDockWidget("Lochstreifen", self)
        self.lochstreifen_dock.setObjectName("lochstreifen_dock")
        self.lochstreifen_dock.setWidget(self.lochstreifen_widget)
        self.addDockWidget(Qt.RightDockWidgetArea, self.lochstreifen_dock)
        self.tabifyDockWidget(self.drives_dock, self.lochstreifen_dock)
        # Obenauf gelegt → sofort den Stand zeigen, nicht erst beim naechsten Sekundentakt.
        self.lochstreifen_dock.visibilityChanged.connect(
            lambda sichtbar: sichtbar and self.lochstreifen_widget.aktualisieren())

        # ── Kassette-Dock (K5020, doc/design/29_kassette.md) ──────────────────
        # Wie der Lochstreifen: immer angelegt, sichtbar nur bei gesteckter Karte.
        self.kassette_widget = KassetteWidget(self.emulator)
        self.kassette_dock = QDockWidget("Kassette", self)
        self.kassette_dock.setObjectName("kassette_dock")
        self.kassette_dock.setWidget(self.kassette_widget)
        self.addDockWidget(Qt.RightDockWidgetArea, self.kassette_dock)
        self.tabifyDockWidget(self.drives_dock, self.kassette_dock)
        self.kassette_dock.visibilityChanged.connect(
            lambda sichtbar: sichtbar and self.kassette_widget.aktualisieren())

        # ── PCMC-Dock (Issue #24): die PC-Gegenstelle des MC80, sichtbar nur, solange sie an ist ──
        self.pcmc_widget = PcmcWidget(self.emulator)
        self.pcmc_widget.block_lesen = lambda: self.serial_widget.zustand_lesen().get("IFSS")
        self.pcmc_dock = QDockWidget("PCMC", self)
        self.pcmc_dock.setObjectName("pcmc_dock")
        self.pcmc_dock.setWidget(self.pcmc_widget)
        self.addDockWidget(Qt.RightDockWidgetArea, self.pcmc_dock)
        self.tabifyDockWidget(self.kassette_dock, self.pcmc_dock)
        self.pcmc_dock.hide()
        self.pcmc_widget.meldung.connect(
            lambda t: self.statusBar().showMessage(t, 8000))
        self.pcmc_widget.umgeschaltet.connect(self._pcmc_angezeigt)

        # ── AUP-Dock (Entwurf 33 N10e): wie die Kassette nur bei gesteckter Karte ──
        self.aup_widget = AupWidget(self.emulator)
        self.aup_dock = QDockWidget("AUP", self)
        self.aup_dock.setObjectName("aup_dock")
        self.aup_dock.setWidget(self.aup_widget)
        self.aup_widget.schluesselGedreht.connect(self._schluessel_angezeigt)
        self.addDockWidget(Qt.RightDockWidgetArea, self.aup_dock)
        self.tabifyDockWidget(self.drives_dock, self.aup_dock)
        self.aup_dock.visibilityChanged.connect(
            lambda sichtbar: sichtbar and self.aup_widget.aktualisieren())

        # ── Kastenschalter ───────────────────────────────────────────────────
        # Sie kommen von Qt (``toggleViewAction``) und sind damit immer richtig
        # herum angehakt.  Beschriftung, Symbol und Kurzwort bekommen sie hier —
        # so lassen sie sich wie jede andere Aktion in die Leiste stellen.
        for name, dock, text, bild, kurz in (
                ("screen", self.screen_dock, "&Bildschirm", "screen", "Bildschirm"),
                ("keyboard", self.keyboard_dock, "&Tastatur", "keyboard", "Tastatur"),
                ("drives", self.drives_dock, "&Laufwerke", "drives", "Laufwerke"),
                ("settings", self.settings_dock, "&Einstellungen", "settings",
                 "Einstellungen"),
                ("eprom", self.eprom_dock, "E&PROMmer", "eprom", "EPROMmer"),
                ("lochstreifen", self.lochstreifen_dock, "L&ochstreifen", "lochstreifen",
                 "Lochstreifen"),
                ("kassette", self.kassette_dock, "&Kassette", "kassette", "Kassette"),
                ("aup", self.aup_dock, "&AUP", "keyboard", "AUP")):
            if dock is None:
                continue
            a = dock.toggleViewAction()
            a.setText(text)
            a.setIcon(icon(bild))
            a.setIconText(kurz)
            a.setStatusTip(f'Den Kasten „{kurz}“ ein- oder ausblenden')
            a.setToolTip(a.statusTip())
            setattr(self, f"act_dock_{name}", a)

        # Default panel state on a fresh start: keyboard OFF, settings panel ON
        # (raised to the front of the tab group).  A saved config overrides this
        # via the restored dock state.
        self.keyboard_dock.hide()
        self.settings_dock.show()
        self.settings_dock.raise_()
        self._lochstreifen_kasten()
        self._kassette_kasten()
        self._aup_kasten()
        self._pcmc_kasten()
        self._sicherheitsstecker_pflegen()

        # Startaufteilung: rechte Spalte (Laufwerke) so schmal wie moeglich, ohne
        # horizontales Scrollen; Bildschirm breit.  Tastatur auf Minimalhoehe.
        self._drives_width = self.drives_widget.sizeHint().width() + 28  # + Scrollbar
        self.resizeDocks([self.screen_dock, self.drives_dock],
                         [900, self._drives_width], Qt.Horizontal)
        self._shrink_keyboard()

        # ── Tastaturfokus gehoert dem emulierten Rechner ──────────────────────
        # Alle Bedienelemente auf NoFocus (ein Klick auf Power/Mount/… bedient
        # sie, nimmt dem Bildschirm aber nicht die Tastatur weg) und ein
        # Waechter, der den Fokus nach Klicks/Fensterwechsel zurueckholt — sonst
        # muesste man vor jeder Eingabe erst wieder in die Roehre klicken.
        release_focus(self)
        self._focus_guard = ScreenFocusGuard(self, self.screen_widget)

        # The screen must hold focus to receive F11 / Esc and host keystrokes.
        self.screen_widget.setFocus()

    def _fenstertitel(self, modell) -> str:
        """Titel je Modell (P8000: „P8000 Terminal“ für die Terminaleinheit); eine benannte
        Instanz (``--instance``) trägt ihren Namen mit, damit man die Fenster unterscheidet."""
        titel = self.profil.modell_titel(modell, getattr(self, "_bauart", None))
        n = instanz.name()
        return f"{titel} [{n}]" if n else titel

    def _rechner_anzeigen(self):
        """Laufwerke, Platte und Frontplatte nur, wenn das Modell einen Rechner hat.

        Die eigenständige Terminaleinheit (P8000 Terminal) hat weder K5122 noch WDC noch
        Frontplatte; der Kasten „Laufwerke“ und die Lampen verschwinden, statt tot dazustehen.
        """
        hat = self.profil.modell_hat_rechner(self._model)
        # Ein Rechner ohne Diskettenlaufwerke (MC80): Kasten und Diskettenmenues fallen weg.
        lw = hat and self.profil.laufwerke
        self.drives_dock.toggleViewAction().setEnabled(lw)
        self.drives_dock.toggleViewAction().setVisible(lw)
        # Alles, was nur mit einem Rechner Sinn hat (Diskette, Platte, Zwischenstand, NMI), samt
        # den Lampen der Statuszeile; die Verbindung zum Rechner dagegen nur OHNE (Terminalbetrieb).
        for n in ("nmi", "einlegen", "auswerfen", "stand_speichern", "stand_laden", "terminal"):
            a = getattr(self, f"act_{n}", None)
            if a is not None:
                sichtbar = lw if n in ("einlegen", "auswerfen") else hat
                a.setVisible(sichtbar)
                a.setEnabled(sichtbar)
        a = getattr(self, "act_verbindung", None)
        if a is not None:
            a.setVisible(not hat)
        self.status_widget.set_rechner_sichtbar(hat)
        self._update_rtc()
        if not lw:
            self.drives_dock.hide()
        elif not self._rechner_war_da:
            self.drives_dock.show()
        self._rechner_war_da = lw
        self.setWindowTitle(self._fenstertitel(self._model))
        if hasattr(self, "act_verbindung"):
            self.act_verbindung.setEnabled(self.profil.modell_art(self._model) == "einheit")
        self._terminal_bedienung_anzeigen()

    def _terminal_bedienung_anzeigen(self):
        """Betriebsart „nur Computer“ (Modellart ``keins``): alles, was am Terminalbild und an der
        Terminaltastatur haengt, steht AUSGEGRAUT (mit Grund im Tooltip) statt weg; im Hauptbereich
        steht der Hinweis auf die Schnittstelle tty1 statt eines leeren Bildes."""
        ohne = self.profil.modell_ohne_terminal(self._model)
        grund = ("Nicht verfügbar in der Betriebsart „nur Computer“: es gibt kein Terminal; die "
                 "Konsole tty1 läuft über Einstellungen ▸ Schnittstellen nach außen")
        self.screen_stapel.setCurrentWidget(
            self.konsole_extern_hinweis if ohne else self.screen_widget)
        self.keyboard_widget.setEnabled(not ohne)
        for n in ("text_kopieren", "vollbild", "dock_keyboard"):
            a = getattr(self, f"act_{n}", None)
            if a is None:
                continue
            a.setEnabled(not ohne)
            if ohne:
                if not hasattr(a, "_tipp_vor_ohne"):
                    a._tipp_vor_ohne = a.toolTip()
                a.setToolTip(grund)
            elif hasattr(a, "_tipp_vor_ohne"):
                a.setToolTip(a._tipp_vor_ohne)
                del a._tipp_vor_ohne
        if ohne:
            self.keyboard_widget.setToolTip(grund)
            self.keyboard_dock.hide()
            self.screen_widget.setToolTip(grund)
        else:
            self.keyboard_widget.setToolTip("")
            self.screen_widget.setToolTip("")

    def _text_kopieren(self):
        """Menü *Maschine ▸ Bildschirminhalt als Text kopieren* (wie im Kontextmenü des Bildes)."""
        self.screen_widget.text_kopieren()
        self.statusBar().showMessage("Bildschirminhalt als Text kopiert", 3000)

    def _einfuegen_fertig(self, eingegeben: int, uebersprungen: int):
        """Rückmeldung nach *Zwischenablage über Tastatur einfügen* (Rechtsklick auf das Bild)."""
        text = f"{eingegeben} Zeichen eingegeben"
        if uebersprungen:
            text += f", {uebersprungen} ohne Taste übersprungen"
        self.statusBar().showMessage(text, 5000)

    def _verbindung_dialog(self):
        """Menü *Maschine ▸ Verbindung zum Rechner…* (nur die Terminaleinheit hat die Leitung XB5)."""
        if self.profil.modell_art(self._model) != "einheit":
            QMessageBox.information(
                self, "Verbindung zum Rechner",
                "Dieses Modell hat einen eigenen Rechner.  Die Leitungen für Arbeitsplatz-Terminals "
                "stehen unter Einstellungen ▸ Schnittstellen (tty0, tty2–tty7).")
            return
        from app.ui.verbindung_dialog import VerbindungDialog
        dlg = VerbindungDialog(self.emulator, 0, self)
        dlg.exec()
        self._verbinden_vorher = None        # der Anwender hat die Leitung selbst eingestellt
        self._schedule_autosave()
        self._update_verbindung()

    def _schnittstellen_fuer_konfig(self) -> dict:
        """Der Abschnitt ``schnittstellen`` fuer die Konfiguration; die Leitung, die ``--connect`` fuer
        diesen Start umgebogen hat, steht mit ihrer alten Einstellung darin."""
        z = self.serial_widget.zustand_lesen()
        if self._verbinden_vorher is not None:
            name, alt = self._verbinden_vorher
            if name in z:
                z[name] = alt
        return z

    def _verbinden_vorwahl(self):
        """``--connect HOST:PORT`` (Umgebung ``K1520_VERBINDEN``): die Leitung des Terminals wird fuer
        diesen Start Telnet-Client auf diesem Ziel.  Der Client versucht es selbst weiter (Dauerversuch
        alle 1 s), bis der Rechner antwortet.  Nur in der Betriebsart „nur Terminal“."""
        ziel = instanz.verbinden()
        if ziel is None or self.profil.modell_art(self._model) != "einheit":
            return
        info = self.emulator.serial_info(0)
        if info is None:
            return
        self._verbinden_vorher = (info.name, self.serial_widget.zustand_lesen().get(info.name, {}))
        self.emulator.serial_stop(0)
        self.emulator.serial_configure(0, betriebsart=K.SER_TELNET, rolle=K.SER_CLIENT,
                                       host=ziel[0], port=int(ziel[1]))
        self.emulator.serial_start(0)
        # Terminals aus --connect laufen immer im Normaltakt (die Vorgabedatei des Rechners hat 5x).
        self.settings_widget.set_speed_value(1.0)
        self._apply_speed(1.0)
        blk = self.serial_widget.block(info.name)
        if blk is not None:
            blk.laden()
        self.serial_widget.aktualisieren()
        self._update_verbindung()

    #: Wie lange eine fuer ein startendes Terminal vergebene Leitung als belegt gilt, auch wenn noch
    #: kein Peer dranhaengt (zwei schnelle Klicks duerfen nicht dieselbe Leitung vergeben).
    TERMINAL_VORMERKUNG_S = 10.0

    def _erste_freie_schnittstelle(self):
        """``(Index, Port)`` der ersten Anwenderschnittstelle in Hub-Reihenfolge, an die ein neues Terminal
        kann; ``None`` wenn keine da ist.  *Port* ist der Port eines schon lauschenden Telnet-Servers
        (dann kein neuer Start), sonst ``0`` (die Leitung muss erst als Server gestartet werden).

        Uebersprungen werden: ``Programmprofil.terminal_ueberspringen`` (Drucker), Loop, jede Leitung mit
        einem Peer (verbunden/verbindend, auch eine offene Datei), ein Server in anderer Art als Telnet
        und Leitungen, die gerade fuer ein startendes Terminal vergeben wurden.
        """
        jetzt = time.monotonic()
        # Reihenfolge: die Konsole (tty1, gibt es nur ohne Originalterminal) zuerst, dann der Hub.
        reihenfolge = list(range(self.emulator.serial_count()))
        for i in list(reihenfolge):
            info = self.emulator.serial_info(i)
            if info is not None and info.name.startswith("tty1 "):
                reihenfolge.remove(i)
                reihenfolge.insert(0, i)
        for i in reihenfolge:
            info = self.emulator.serial_info(i)
            if info is None or info.name in self.profil.terminal_ueberspringen:
                continue
            st = self.emulator.serial_status(i)
            k = self.emulator.serial_config(i)
            if st is None or k is None or k.loop:
                continue
            if st.zustand in (K.SER_VERBUNDEN, K.SER_VERBINDET):
                self._terminal_vergeben.pop(i, None)       # Peer dran: die Vormerkung hat ihren Zweck erfuellt
                continue
            if jetzt - self._terminal_vergeben.get(i, -1e9) < self.TERMINAL_VORMERKUNG_S:
                continue
            if st.zustand == K.SER_LAUSCHT:
                if k.betriebsart == K.SER_TELNET and k.rolle == K.SER_SERVER and st.port_aktiv:
                    return i, int(st.port_aktiv)
                continue
            if st.zustand in (K.SER_AUS, K.SER_FEHLER):
                return i, 0
        return None

    def _terminal_starten(self):
        """Aktion *Maschine ▸ Terminal*: die erste Leitung ohne Peer wird (falls noch kein Telnet-Server
        lauscht) Telnet-Server, und ein neues ``p8000emu`` (Betriebsart nur Terminal) verbindet sich mit
        ihrem Port.  Die Leitung bleibt danach im Server-Betrieb und wird wie jede Handeinstellung in die
        Konfiguration gesichert."""
        wahl = self._erste_freie_schnittstelle()
        if wahl is None:
            self.statusBar().showMessage("Terminal: keine freie Schnittstelle mehr", 5000)
            return
        i, port = wahl
        info = self.emulator.serial_info(i)
        if not port:
            vorschlag = self.serial_widget.ports.get(info.name)
            felder = dict(betriebsart=K.SER_TELNET, rolle=K.SER_SERVER)
            if vorschlag:
                felder["port"] = int(vorschlag)
            # Start von Hand sucht ab dem eingestellten Port aufwaerts; gebunden wird der Port im Status.
            if not (self.emulator.serial_configure(i, **felder) and self.emulator.serial_start(i)):
                self.statusBar().showMessage(f"Terminal: {info.name} liess sich nicht starten", 5000)
                return
            st = self.emulator.serial_status(i)
            port = int(st.port_aktiv) if st is not None and st.port_aktiv else 0
            blk = self.serial_widget.block(info.name)
            if blk is not None:
                blk.laden()
            self.serial_widget.aktualisieren()
            self._schedule_autosave()
            if not port:
                self.statusBar().showMessage(f"Terminal: {info.name} hat keinen Port bekommen", 5000)
                return
        self._terminal_vergeben[i] = time.monotonic()
        try:
            programme.programm_starten(programme.P8000EMU, [
                "--mode", "terminal", "--connect", f"127.0.0.1:{port}",
                "--instance", f"terminal-{port}"])
        except RuntimeError as e:
            self._terminal_vergeben.pop(i, None)
            self.statusBar().showMessage(f"Terminal: {e}", 8000)
            return
        self.statusBar().showMessage(f"Terminal gestartet: {info.name} auf Port {port}", 5000)

    def _update_verbindung(self):
        """Statuszeile: Zustand der Leitung zum Rechner (nur Terminaleinheit)."""
        feld = self.status_widget.verbindung
        if self.profil.modell_art(self._model) != "einheit":
            feld.zeige("")
            return
        from app.ui.verbindung_dialog import zustand_text
        st = self.emulator.serial_status(0)
        feld.zeige(f"Rechner: {zustand_text(st)}",
                   "Leitung des Terminals zum Rechner (Maschine ▸ Verbindung zum Rechner…)")

    # ── On-screen keyboard → emulator ────────────────────────────────────────

    def _tastatur_bauen(self):
        """Die Bildschirmtastatur des Modells: K7637 (A5120), K7672 (K8915, PRG 710-1),
        K7609 (PRG 710) oder die 1715-Tastatur (PC 1715)."""
        if self._tastatur_art == "k7673":
            from app.ui.keyboard_k7673 import KeyboardK7673Widget
            return KeyboardK7673Widget()
        if self._tastatur_art == "k7672":
            from app.ui.keyboard_k7672 import KeyboardK7672Widget
            return KeyboardK7672Widget()
        if self._tastatur_art in ("pc1715", "pc1715-tast618"):
            from app.ui.keyboard_pc1715 import KeyboardPc1715Widget
            return KeyboardPc1715Widget(qwertz=self._tastatur_art == "pc1715-tast618")
        if self._tastatur_art == "mc80-2x":
            # MC80.21/.22: Matrixtastatur an der DPL, logische Anordnung (AP M12).
            from app.ui.keyboard_mc80_2x import KeyboardMc80_2xWidget
            return KeyboardMc80_2xWidget()
        if self._tastatur_art == "mc80":
            # MC80.3x: abgesetzte Tastatur auf Zeichenebene (Entwurf 31, AP M6).
            from app.ui.keyboard_mc80 import KeyboardMc80Widget
            return KeyboardMc80Widget()
        if self._tastatur_art == "k7609":
            from app.ui.keyboard_k7609 import KeyboardK7609Widget
            return KeyboardK7609Widget()
        if self._tastatur_art == "k7636":
            # Fruehe A5120 (Entwurf 30, AP A5): parallele K7636 am U-Bus der K2526.
            from app.ui.keyboard_k7636 import KeyboardK7636Widget
            return KeyboardK7636Widget()
        return KeyboardWidget()

    def _host_matrix_verbinden(self):
        """K7673: die Matrixtasten der Wirtstastatur auf der Bildschirmtastatur mitzeigen."""
        if hasattr(self.screen_widget, "matrixGeaendert") and hasattr(self.keyboard_widget, "host_matrix"):
            self.screen_widget.matrixGeaendert.connect(self.keyboard_widget.host_matrix)

    def _tastatur_tauschen(self):
        """Nach einem Modellwechsel die Bildschirmtastatur des neuen Modells einsetzen
        (PRG 710 ⇄ 710-1) — dasselbe Dock, dieselben Verbindungen."""
        art = self.profil.tastatur_bauart(self._model, self._hardware)
        if art == self._tastatur_art:
            return
        self._tastatur_art = art
        alt = self.keyboard_widget
        self.keyboard_widget = self._tastatur_bauen()
        self.keyboard_widget.keyPressed.connect(self._on_kbd_press)
        self.keyboard_widget.keyReleased.connect(self._on_kbd_release)
        self.screen_widget.key_sink = self.keyboard_widget
        if self.profil.terminal:
            self.screen_widget.flagsChanged.connect(self.keyboard_widget.zeige_flags)
        self._host_matrix_verbinden()
        self.keyboard_dock.setWidget(self.keyboard_widget)
        alt.deleteLater()
        self.keyboard_widget.set_powered(bool(self.act_power.isChecked()))
        QTimer.singleShot(0, self._shrink_keyboard)

    def _on_kbd_press(self, keycode: int, shift: bool, ctrl: bool):
        matrix = k7673_layout.kode_matrix(keycode)
        if matrix is not None:
            # Flachtastatur K7673: Matrixtaste des Originalterminals (Reiter 0).
            self.emulator.term_matrix_key(0, matrix[0], matrix[1], True)
            return
        self.emulator.key_press(keycode, shift, ctrl)

    def _on_kbd_release(self, keycode: int):
        matrix = k7673_layout.kode_matrix(keycode)
        if matrix is not None:
            self.emulator.term_matrix_key(0, matrix[0], matrix[1], False)
            return
        self.emulator.key_release(keycode)

    # ── Seiten-Docks minimal halten (Bildschirm bekommt den Rest) ────────────

    def _kasten_sichtbarkeit(self):
        """Ein Kasten wurde ein- oder ausgeblendet.

        Das ordnet die Nachbarn um, ist aber kein Zug an einer Trennlinie —
        deshalb die Marke, die :meth:`eventFilter` davon abhält, es als
        Anordnung des Anwenders zu werten.  Und wenn die Startaufteilung noch
        gilt (kein gespeichertes Layout, nichts von Hand gezogen), bekommt die
        frisch eingeblendete Tastatur gleich ihre Inhaltshöhe.
        """
        self._layout_laeuft = True
        QTimer.singleShot(0, self._shrink_keyboard)
        QTimer.singleShot(0, lambda: setattr(self, "_layout_laeuft", False))
        self._schedule_autosave()

    def _tastatur_einpassen(self):
        """Die Tastatur auf die Höhe bringen, die ihre jetzige Breite verlangt.

        Die Nachbildung hält ihr Seitenverhältnis: ist ihr Kasten höher als
        nötig, bleiben oben und unten schwarze Balken stehen, ist er niedriger,
        wird das Tastenfeld kleiner gezeichnet, als der Platz hergäbe.  Beim
        **Umdocken** ändert sich die Breite sprunghaft (linke Spalte ↔ schmale
        rechte Spalte), die alte Höhe passt dann nicht mehr — deshalb hier neu
        eingepasst, auch wenn der Anwender die Aufteilung sonst schon selbst in
        der Hand hat (:attr:`_nutzer_layout`).  Wer es anders will, zieht die
        Trennlinie; das geht jetzt wieder.
        """
        dock = getattr(self, "keyboard_dock", None)
        if dock is None or not dock.isVisible() or dock.isFloating():
            return
        kw = self.keyboard_widget
        if kw.width() <= 0:
            return
        hoehe = kw.heightForWidth(kw.width()) + (dock.height() - kw.height())
        self._layout_laeuft = True
        self.resizeDocks([dock], [max(1, hoehe)], Qt.Vertical)
        QTimer.singleShot(0, lambda: setattr(self, "_layout_laeuft", False))

    def _shrink_keyboard(self):
        """Tastatur auf Minimalhöhe, Laufwerke/Einstellungen auf Minimalbreite —
        der Bildschirm füllt den ganzen Rest.

        Das ist die **Startaufteilung** für den Fall, dass es noch keine
        gespeicherte gibt.  Sie tritt in zwei Fällen zurück:

        * ein gespeichertes Layout wurde wiederhergestellt
          (:attr:`_has_saved_layout`) — dann gelten die Größen aus der
          Konfiguration;
        * **der Anwender hat selbst eine Trennlinie gezogen**
          (:attr:`_nutzer_layout`, gesetzt in :meth:`eventFilter`).  Ohne das
          holte der nächste Fenster-Resize die Tastatur wieder auf ihre
          Minimalhöhe zurück — die waagerechte Trennlinie liess sich dann
          scheinbar gar nicht verschieben.  Der Zug wird jetzt ohnehin
          gespeichert, es gibt also nichts mehr zurechtzurücken.
        """
        if self._has_saved_layout or self._nutzer_layout:
            return
        # Waehrend dieser Umbau laeuft, sind die Groessenaenderungen der Kaesten von
        # UNS — sie duerfen nicht als Zug des Anwenders gelten.  Zurueckgesetzt
        # wird die Marke erst eine Runde der Ereignisschleife spaeter: Qt stellt
        # das Layout verzoegert zu, die Groessenaenderungen kaemen sonst erst nach
        # dem Zuruecksetzen an und gaelten als Zug des Anwenders.
        self._layout_laeuft = True
        self._startaufteilung()
        QTimer.singleShot(0, lambda: setattr(self, "_layout_laeuft", False))

    def _startaufteilung(self):
        """Der eigentliche Umbau (siehe :meth:`_shrink_keyboard`).

        Gesetzt wird jeweils nur die Größe des SEITENKASTENS; den Rest verteilt
        Qt auf seine Nachbarn.  Früher stand hier das Paar (Bildschirm, Kasten) —
        das setzt voraus, dass beide nebeneinander liegen, und ging schief,
        sobald der Anwender die Tastatur woanders andockte (etwa unter die
        Laufwerke): dann wurde der Bildschirm gestreckt und der wirkliche
        Nachbar zusammengedrückt.
        """
        # Tastatur auf Inhaltshoehe: sie ist eine massstaebliche Nachbildung, die
        # noetige Hoehe haengt an der Breite, die ihr Kasten ihr laesst.
        if (getattr(self, "keyboard_dock", None) is not None
                and self.keyboard_dock.isVisible()
                and not self.keyboard_dock.isFloating()):
            kw = self.keyboard_widget
            h = (kw.heightForWidth(kw.width()) if kw.width() > 0
                 else kw.minimumSizeHint().height())
            self.resizeDocks([self.keyboard_dock], [h], Qt.Vertical)

        # Laufwerke/Einstellungen auf schmalste Breite ohne horizontales Rollen.
        w = getattr(self, "_drives_width", 0)
        if w:
            schmal = [d for d in (self.drives_dock, self.settings_dock)
                      if d is not None and d.isVisible() and not d.isFloating()]
            if schmal:
                self.resizeDocks(schmal, [w] * len(schmal), Qt.Horizontal)

    def changeEvent(self, event):
        """Den Wechsel maximiert ⇄ normal mitschreiben.

        Der Zustandswechsel kommt NACH dem `resizeEvent` — beim Maximieren hätte
        dieses die „normale" Größe sonst mit der maximierten überschrieben.  Hier
        liegt die alte Größe noch vor, also wird sie beim Übergang ins
        Maximierte aus ``oldState`` heraus festgehalten.
        """
        if event.type() == QEvent.WindowStateChange:
            vorher = event.oldState()
            jetzt = self.windowState()
            wurde_gross = (jetzt & (Qt.WindowMaximized | Qt.WindowFullScreen)
                           and not vorher & (Qt.WindowMaximized | Qt.WindowFullScreen))
            if wurde_gross:
                # `normalGeometry()` ist genau die Groesse vor dem Maximieren.
                normal = self.normalGeometry().size()
                if normal.isValid() and not normal.isEmpty():
                    self._normal_size = normal
            self._schedule_autosave()
        super().changeEvent(event)

    def eventFilter(self, obj, event):
        """Grössenänderungen der Kästen mitschreiben.

        Das Ziehen einer Trennlinie erzeugt kein Fenster-`resizeEvent` und kein
        Signal — ohne diesen Filter wäre die Aufteilung beim nächsten Start
        wieder die alte.
        """
        if (event.type() == QEvent.Resize
                and obj in (getattr(self, "screen_dock", None),
                            getattr(self, "keyboard_dock", None),
                            getattr(self, "drives_dock", None),
                            getattr(self, "settings_dock", None))):
            if not self._layout_laeuft:
                # Nicht von uns, also vom Anwender: ab jetzt rueckt die
                # Startaufteilung nichts mehr zurecht.
                self._nutzer_layout = True
            self._schedule_autosave()
        return super().eventFilter(obj, event)

    def resizeEvent(self, event):
        # Die Marke VOR dem Layout-Durchlauf: die Kaesten wachsen mit dem Fenster,
        # und das ist keine Anordnung des Anwenders (siehe :meth:`eventFilter`).
        self._layout_laeuft = True
        super().resizeEvent(event)
        # Nach dem Layout-Durchlauf ausfuehren, sonst ueberschreibt QMainWindow es.
        QTimer.singleShot(0, self._shrink_keyboard)
        QTimer.singleShot(0, lambda: setattr(self, "_layout_laeuft", False))
        # Merke die "normale" Fenstergroesse (kein Vollbild/Maximiert) und persistiere
        # sie, damit sie beim naechsten Start wiederhergestellt wird.
        if (not getattr(self, "_fullscreen", False)
                and not self.isMaximized() and not self.isMinimized()):
            self._normal_size = self.size()
        self._schedule_autosave()
    
    def setup_menus(self):
        """Menüleiste — sie zeigt dieselben Aktionen wie die Symbolleiste.

        **Im Menü steht alles.** Die Leiste ist die Abkürzung für die häufigen
        Wege und darf deshalb ausgeblendet oder leergeräumt werden, ohne dass
        etwas unerreichbar wird.
        """
        menu_bar = self.menuBar()

        # ── Datei ────────────────────────────────────────────────────────────
        file_menu = menu_bar.addMenu("&Datei")
        # Einlegen und Auswerfen tragen je ein Untermenue mit den bestueckten
        # Laufwerken; gefuellt wird es beim Aufklappen (_disk_menue_fuellen),
        # denn welche Laufwerke es gibt, aendert sich mit der Bestueckung.
        for aktion in (self.act_einlegen, self.act_auswerfen):
            menue = QMenu(self)
            aktion.setMenu(menue)
            file_menu.addAction(aktion)
        self.act_einlegen.menu().aboutToShow.connect(
            lambda: self._disk_menue_fuellen(self.act_einlegen.menu(), einlegen=True))
        self.act_auswerfen.menu().aboutToShow.connect(
            lambda: self._disk_menue_fuellen(self.act_auswerfen.menu(), einlegen=False))

        file_menu.addSeparator()
        file_menu.addAction(self.act_konfig_laden)
        file_menu.addAction(self.act_konfig_speichern)
        file_menu.addAction(self.act_standard)      # auch unter Ansicht
        file_menu.addSeparator()
        file_menu.addAction(self.act_beenden)

        # ── Maschine ─────────────────────────────────────────────────────────
        emu_menu = menu_bar.addMenu("&Maschine")
        emu_menu.addAction(self.act_power)
        emu_menu.addAction(self.act_reset)
        if hasattr(self, "act_nmi"):            # nur im Profil mit Frontplatte
            emu_menu.addAction(self.act_nmi)
        if hasattr(self, "act_sicherheitsstecker"):      # nur A5120-Profil (AP S3b)
            emu_menu.addAction(self.act_sicherheitsstecker)
        for _n in ("schluessel_anwender", "schluessel_admin"):    # AUP/K7633, nur bei gesteckter AUP
            if hasattr(self, "act_" + _n):
                emu_menu.addAction(getattr(self, "act_" + _n))
        if hasattr(self, "act_stand_speichern"):    # nur P8000 (P8KS)
            emu_menu.addSeparator()
            emu_menu.addAction(self.act_stand_speichern)
            emu_menu.addAction(self.act_stand_laden)
            emu_menu.addAction(self.act_verbindung)
            emu_menu.addAction(self.act_terminal)
            emu_menu.addAction(self.act_text_kopieren)
        if hasattr(self, "act_speicherabzug_laden"):   # nur MC80 (AP M6)
            emu_menu.addSeparator()
            emu_menu.addAction(self.act_speicherabzug_laden)
            emu_menu.addAction(self.act_pcmc)
            emu_menu.addAction(self.act_text_kopieren)
        if hasattr(self, "act_ton_stumm"):       # Tonausgabe der SOUND-Karte (alle ausser P8000)
            emu_menu.addSeparator()
            emu_menu.addAction(self.act_ton_stumm)
            emu_menu.addAction(self.act_ton_lautstaerke)
            emu_menu.addAction(self.act_ton_mitschnitt)
        if self.eprom_dock is not None:          # nur im Profil mit EPROMmer
            emu_menu.addSeparator()
            eprom_menu = emu_menu.addMenu("E&PROMmer")
            for name in aktionen.EPROM:
                eprom_menu.addAction(getattr(self, f"act_{name}"))

        # (Die Geschwindigkeit wird im Einstellungen-Kasten, Reiter „Allgemein",
        #  ueber ein Dropdown eingestellt; gemessen steht sie in der Statuszeile.)

        # ── Ansicht ──────────────────────────────────────────────────────────
        view_menu = menu_bar.addMenu("&Ansicht")
        view_menu.addAction(self.act_vollbild)
        view_menu.addSeparator()
        for name in ("screen", "keyboard", "drives", "settings", "eprom", "lochstreifen",
                     "kassette", "aup"):
            if hasattr(self, f"act_dock_{name}"):
                view_menu.addAction(getattr(self, f"act_dock_{name}"))
        view_menu.addSeparator()

        # Die Symbolleiste ein- und ausblenden — der Schalter kommt von ihr selbst.
        self.act_leiste_zeigen = self.controls_bar.toggleViewAction()
        self.act_leiste_zeigen.setText("&Symbolleiste")
        self.act_leiste_zeigen.setStatusTip(
            "Die Symbolleiste ein- oder ausblenden; im Menü bleibt alles erreichbar")
        view_menu.addAction(self.act_leiste_zeigen)
        self.act_leiste_zeigen.toggled.connect(lambda *_: self._schedule_autosave())

        stil_menue = view_menu.addMenu("Symbolleisten&stil")
        self.gruppe_stil = QActionGroup(self)
        self.gruppe_stil.setExclusive(True)
        for text, stil in (("Nur Symbole", Qt.ToolButtonIconOnly),
                           ("Symbole und Text", Qt.ToolButtonTextUnderIcon),
                           ("Text neben dem Symbol", Qt.ToolButtonTextBesideIcon),
                           ("Nur Text", Qt.ToolButtonTextOnly)):
            a = QAction(text, self)
            a.setCheckable(True)
            a.setData(int(stil.value))
            a.triggered.connect(lambda *_, st=stil: self._leistenstil(st))
            self.gruppe_stil.addAction(a)
            stil_menue.addAction(a)
            if stil == self.controls_bar.toolButtonStyle():
                a.setChecked(True)
        view_menu.addAction(self.act_leiste_einrichten)
        view_menu.addSeparator()
        view_menu.addAction(self.act_standard)

        # ── Werkzeuge ────────────────────────────────────────────────────────
        # Die Nachbarprogramme derselben Installation.  Eigenes Menue, weil es
        # weder Dateien noch die Maschine betrifft: hier wird ein ZWEITES
        # Programm gestartet, das neben diesem weiterlaeuft.
        tools_menu = menu_bar.addMenu("&Werkzeuge")
        tools_menu.addAction(self.act_disktool)
        tools_menu.addAction(self.act_kermit)
        tools_menu.addAction(self.act_printer)
        tools_menu.addAction(self.act_diskkatalog)
        if hasattr(self, "act_terminal"):       # nur P8000: dieselbe Aktion wie im Menue Maschine
            tools_menu.addAction(self.act_terminal)
        # Der jeweils andere Emulator (dasselbe Programm, anderes Profil).
        for maschine in (self.profil.andere,) + tuple(self.profil.weitere):
            tools_menu.addAction(getattr(self, f"act_{maschine}emu"))
        tools_menu.addAction(self.act_konsole)

        # ── Hilfe ────────────────────────────────────────────────────────────
        help_menu = menu_bar.addMenu("&Hilfe")
        help_menu.addAction(self.act_hilfe)
        help_menu.addAction(self.act_ueber)

    # ── Diskettenmenues (je bestuecktem Laufwerk ein Eintrag) ──────────────────

    def _disk_menue_fuellen(self, menue, einlegen: bool):
        """„Diskette einlegen/auswerfen" mit den vorhandenen Laufwerken füllen.

        Beim Aufklappen, nicht beim Bauen: die Bestückung ändert sich über
        *Einstellungen ▸ Laufwerke*, und ein Menü, das ein abgemeldetes Laufwerk
        anbietet, führt in eine Fehlermeldung statt in eine Diskette.

        Gesperrt ist, was nicht geht: einlegen bei belegtem Laufwerk (erst
        auswerfen) und auswerfen bei leerem.
        """
        menue.clear()
        for drive in self.drives_widget.present_drives():
            belegt = self.drives_widget.is_mounted(drive)
            name = os.path.basename(self.drives_widget.mounted_path(drive))
            if einlegen:
                text = f"Laufwerk &{chr(ord('A') + drive)}:"
                tipp = (f"{name} liegt schon darin — erst auswerfen" if belegt
                        else "Ein Abbild (.hfe, .dmk, .img, .cqm, .td0, .imd) in dieses Laufwerk legen")
            else:
                text = (f"Laufwerk &{chr(ord('A') + drive)}:  ({name})" if name
                        else f"Laufwerk &{chr(ord('A') + drive)}:")
                tipp = ("Die Diskette aus diesem Laufwerk nehmen" if belegt
                        else "Das Laufwerk ist leer")
            a = menue.addAction(text)
            a.setStatusTip(tipp)
            a.setToolTip(tipp)
            a.setEnabled(belegt != einlegen)
            a.triggered.connect(lambda *_, d=drive: self.drives_widget.toggle_mount(d))
        if menue.isEmpty():
            leer = menue.addAction("kein Laufwerk bestückt")
            leer.setEnabled(False)

    # ── Symbolleiste ─────────────────────────────────────────────────────────

    def _aktion(self, name: str):
        """Die Aktion zu einem Namen aus `app/ui/actions.py` (oder ``None``).

        Die Kastenschalter werden dabei **frisch beim Kasten geholt**, nicht aus
        einem gemerkten Verweis: PySide gibt die Hülle eines
        ``toggleViewAction()`` beim Leeren der Symbolleiste frei (das C++-Objekt
        selbst überlebt).  Ein gemerkter Verweis wäre danach tot, und das
        Neuaufbauen der Leiste scheiterte mit „Internal C++ object already
        deleted" — beim zweiten Aufbau, also erst beim Anwenden einer
        gespeicherten Konfiguration.
        """
        if name.startswith("dock_"):
            dock = getattr(self, f"{name[5:]}_dock", None)
            return dock.toggleViewAction() if dock is not None else None
        return getattr(self, f"act_{name}", None)

    def _leiste_fuellen(self, namen):
        """Die Symbolleiste aus einer Liste von Aktionsnamen neu aufbauen.

        ``None`` ist ein Trennstrich.  Eine Aktion mit Untermenü (Einlegen,
        Auswerfen) bekommt einen Knopf, der es sofort aufklappt — ein Klick, der
        nichts täte, wäre die schlechtere Antwort auf „welches Laufwerk?".
        """
        # `clear()` gaebe die Huellen der Kastenschalter frei (s. :meth:`_aktion`);
        # einzeln entfernen laesst sie am Leben.
        for vorhanden in list(self.controls_bar.actions()):
            self.controls_bar.removeAction(vorhanden)
        for name in namen:
            if name is None:
                self.controls_bar.addSeparator()
                continue
            a = self._aktion(name)
            if a is None:
                continue          # Name aus einer aelteren Konfiguration
            self.controls_bar.addAction(a)
            if a.menu() is not None:
                knopf = self.controls_bar.widgetForAction(a)
                if isinstance(knopf, QToolButton):
                    knopf.setPopupMode(QToolButton.InstantPopup)
        self._leisten_inhalt = list(namen)
        # Die Knoepfe duerfen den Tastaturfokus nicht an sich ziehen — der gehoert
        # der emulierten Maschine (app/ui/focus.py).
        release_focus(self.controls_bar)

    def _leistenstil(self, stil):
        self.controls_bar.setToolButtonStyle(stil)
        self._schedule_autosave()

    def _leiste_einrichten(self):
        """Dialog: welche Schaltflächen die Leiste zeigt und in welcher Folge."""
        namen = {}
        reihenfolge = aktionen.reihenfolge(self.profil.maschine, self.profil.programm)
        for name in reihenfolge:
            a = name and self._aktion(name)
            if a is not None:
                namen[name] = aktionen.DIALOG_NAME.get(
                    name, a.text().replace("&", "").rstrip("…"))
        dlg = ToolbarDialog(reihenfolge, self._leisten_inhalt, namen,
                            aktionen.standard(self.profil.maschine), self)
        if dlg.exec():
            self._leiste_fuellen(dlg.auswahl())
            self._schedule_autosave()

    # ── Handbuch ─────────────────────────────────────────────────────────────

    def open_help(self):
        """Das Handbuch öffnen (nicht modal — man liest nach und arbeitet weiter).

        Es gibt genau eins je Fenster; ein zweites F1 holt das vorhandene nach vorn.
        """
        vorhanden = getattr(self, "_hilfe", None)
        if vorhanden is not None and vorhanden.isVisible():
            vorhanden.raise_()
            vorhanden.activateWindow()
            return vorhanden
        self._hilfe = HelpWindow(self, titel=f"{self.profil.programm} — Handbuch")
        self._hilfe.show()
        return self._hilfe

    # ── Fullscreen (window-level, keeps the GL context intact) ───────────────

    def toggle_fullscreen(self, *args):
        if getattr(self, "_fullscreen", False):
            self.exit_fullscreen()
        else:
            self.enter_fullscreen()

    def _vollbild_haken(self, an: bool):
        """Den Haken an „Vollbild" nachziehen, ohne ihn erneut auszulösen.

        Die Aktion ist rastend und ruft beim Umschalten :meth:`toggle_fullscreen`;
        würde sie hier ungebremst gesetzt, schaltete sie sofort wieder zurück.
        """
        self.act_vollbild.blockSignals(True)
        self.act_vollbild.setChecked(an)
        self.act_vollbild.blockSignals(False)

    def enter_fullscreen(self):
        if getattr(self, "_fullscreen", False):
            return
        self._fullscreen = True
        # Hide all chrome and let the CRT fill the screen (the central area is
        # already 0-sized, so the visible screen dock fills the window).
        self._chrome_hidden = []
        for w in (self.menuBar(), self.controls_bar, self.statusBar(),
                  self.keyboard_dock, self.drives_dock, self.settings_dock):
            if w is not None and w.isVisible():
                self._chrome_hidden.append(w)
                w.hide()
        # Falls das Bildschirm-Dock ausgeblendet war, fuer Vollbild einblenden.
        self._screen_was_hidden = not self.screen_dock.isVisible()
        self.screen_dock.show()
        self.screen_dock.setFloating(False)
        self.showFullScreen()
        self._vollbild_haken(True)
        self.screen_widget.setFocus()

    def exit_fullscreen(self):
        if not getattr(self, "_fullscreen", False):
            return
        self._fullscreen = False
        self.showNormal()
        for w in getattr(self, "_chrome_hidden", []):
            w.show()
        self._chrome_hidden = []
        if getattr(self, "_screen_was_hidden", False):
            self.screen_dock.hide()
        self._vollbild_haken(False)
        self.screen_widget.setFocus()

    # ── Configuration (YAML) ─────────────────────────────────────────────────

    def _gather_config(self) -> dict:
        """Build the full configuration dict from the live application state."""
        general = {"speed": float(self.speed_factor)}
        if self.profil.modellwahl:              # alle Profile mit Modellwahl
            general["model"] = self._model
            if self.profil.betriebsart_wahl:
                # Die Rechnerausstattung bleibt auch im Betrieb „nur Terminal“ gemerkt.
                general["ausstattung"] = self.settings_widget.ausstattung_value()
        if self.profil.bauarten:
            general["bauart"] = self._bauart
        if self.platten_gruppe is not None:
            general["winchester"] = int(self._winchester)
        general.update(self._hardware)          # PC 1715: zeichensatz, tastatur
        if "bildschirm" in self._hardware:
            self._schalter_nachlesen()
            general["bildschirm_schalter"] = self._schalter
        general["ptape"] = bool(self._ptape)
        general["tape"] = bool(self._tape)
        if self._platte_art:
            general[self._pm.SCHLUESSEL] = self._pm.fuer_konfig(self._xt)
        if self.profil.erweiterungskarten:
            general[gide.SCHLUESSEL] = gide.fuer_konfig(self._gide)
            general[usb.SCHLUESSEL] = usb.fuer_konfig(self._usb)
            general[netz.SCHLUESSEL] = netz.fuer_konfig(self._net)
        if self.profil.sound_wahl:
            general[sound.SCHLUESSEL] = sound.fuer_konfig(self._sound)
            general[sound.SCHLUESSEL_LAUTSTAERKE] = int(self._lautstaerke)
            general[sound.SCHLUESSEL_STUMM] = bool(self._ton_stumm)
        if self.profil.aup_wahl:
            general["aup"] = bool(self._aup)
            general["aup_sonder"] = bool(self._aup and self._aup_sonder)
            general["aup_alpha"] = self._aup_alpha
        if self.profil.k3521_wahl:
            general["k3521_anzahl"] = int(self._k3521[0])
            general["k3521_start"] = f"{self._k3521[1]:04X}"
        if self.profil.terminal:
            general["mitschrift"] = self.settings_widget.mitschrift_value()
        data = config_io.build_config(
            self.screen_widget.params, general, self.drives_widget.get_mounts(),
            self._gather_window_state(), drive_types=self._drive_types,
            schnittstellen=self.pcmc_widget.fuer_konfig(self._schnittstellen_fuer_konfig()),
            machine=(raf.fuer_konfig(self._raf, self._raf_standby)
                     if self.profil.raf_wahl else None))
        if self.eprom_widget is not None:
            data["eprom"] = self._eprom_zustand()
        if self.platten_gruppe is not None:
            data.update(self.platten_gruppe.zustand_lesen())      # platte, platte1, platte2
        data["lochstreifen"] = self._ptape_zustand_lesen()
        data["kassette"] = self._tape_zustand_lesen()
        return data

    def _gather_window_state(self) -> dict:
        """Fenstergeometrie + Kastenaufteilung (Sichtbarkeit, Lage, Größen).

        Getragen wird die Geometrie von **Qt selbst** (``geometry`` =
        base64-kodiertes :meth:`QWidget.saveGeometry`): darin stecken Größe,
        Bildschirmposition, der Zustand *maximiert* und — wichtig — die Größe des
        ZURÜCKGESETZTEN Fensters, getrennt von der maximierten.  Genau daran
        scheiterte der Versuch, das von Hand zu führen: beim Maximieren trifft
        das ``resizeEvent`` mit der neuen Größe ein, BEVOR ``isMaximized()``
        wahr wird (der Fensterverwalter meldet den Zustand erst danach), sodass
        die „normale" Größe die maximierte wurde — und die fiel beim nächsten
        Start durch die Bildschirmprüfung auf die Vorgabegröße zurück.

        ``width``/``height``/``maximized`` bleiben daneben stehen: lesbar in der
        YAML-Datei und Rückfall für eine Geometrie, die sich nicht anwenden
        lässt (anderer Bildschirm, andere Qt-Fassung).  ``dock_state`` ist
        :meth:`QMainWindow.saveState` — welche Kästen sichtbar sind, wo sie
        liegen und wie breit sie sind.
        """
        size = self._normal_size
        return {
            "geometry": bytes(self.saveGeometry().toBase64()).decode("ascii"),
            "width": int(size.width()),
            "height": int(size.height()),
            "maximized": bool(self.isMaximized()),
            "dock_state": bytes(self.saveState().toBase64()).decode("ascii"),
            # Der Inhalt der Symbolleiste steht NICHT im dock_state — Qt merkt
            # sich dort nur, wo sie liegt und ob sie sichtbar ist.  Welche
            # Schaltflaechen darin stehen, ist unsere Sache.
            "toolbar": ["" if n is None else str(n) for n in self._leisten_inhalt],
            "toolbar_style": int(self.controls_bar.toolButtonStyle().value),
        }

    def _apply_window_state(self, win: dict):
        """Fenstergeometrie, Symbolleiste und Kastenaufteilung wiederherstellen.

        Reihenfolge: erst die Geometrie (:meth:`_geometrie_herstellen`), dann der
        Inhalt der Symbolleiste, zuletzt ``restoreState()`` — dieses stellt die
        Sichtbarkeit der Leiste wieder her und soll sich auf die Leiste beziehen,
        die der Anwender zusammengestellt hat.
        """
        if not isinstance(win, dict):
            return

        self._geometrie_herstellen(win)

        # Erst der Leisteninhalt, dann das Layout: `restoreState()` stellt die
        # Sichtbarkeit der Leiste wieder her, und die soll sich auf die Leiste
        # beziehen, die der Anwender zusammengestellt hat.
        leiste = win.get("toolbar")
        if isinstance(leiste, list):
            self._leiste_fuellen([n if n else None for n in leiste])
        stil = win.get("toolbar_style")
        if stil is not None:
            try:
                self.controls_bar.setToolButtonStyle(Qt.ToolButtonStyle(int(stil)))
                for a in self.gruppe_stil.actions():
                    a.setChecked(a.data() == int(stil))
            except (TypeError, ValueError):
                pass

        state = win.get("dock_state")
        if state:
            try:
                if self.restoreState(QByteArray.fromBase64(state.encode("ascii"))):
                    self._has_saved_layout = True
            except Exception:
                pass
        if not self.profil.laufwerke:
            self.drives_dock.hide()        # ein gespeichertes Layout bringt ihn nicht zurueck

    def _geometrie_herstellen(self, win: dict):
        """Größe, Lage und „maximiert" aus dem ``window``-Abschnitt herstellen.

        **Erste Wahl ist Qts eigene Geometrie** (``geometry`` =
        :meth:`QWidget.saveGeometry`): darin stecken Größe, Bildschirmposition,
        der Zustand *maximiert* und die Größe des zurückgesetzten Fensters — und
        sie wirkt auf dem noch unsichtbaren Fenster, sodass es gleich richtig
        aufgeht.  Qt prüft dabei selbst, ob die Lage auf einen heute vorhandenen
        Bildschirm fällt.

        Der Rückfall (ältere Konfiguration, oder die Geometrie ließ sich nicht
        anwenden) setzt die Größe von Hand und maximiert über den
        **Fensterzustand** — nicht über ``showMaximized()``, das ein noch
        unsichtbares Fenster anzeigen würde.
        """
        geo = win.get("geometry")
        if geo:
            try:
                if self.restoreGeometry(QByteArray.fromBase64(geo.encode("ascii"))):
                    normal = self.normalGeometry().size()
                    self._normal_size = (normal if normal.isValid()
                                         and not normal.isEmpty() else self.size())
                    self._maximiert_herstellen(win)
                    return
            except Exception:
                pass

        w = int(win.get("width", self.DEFAULT_WIDTH))
        h = int(win.get("height", self.DEFAULT_HEIGHT))

        screen = self.screen() or QGuiApplication.primaryScreen()
        if screen is not None:
            avail = screen.availableGeometry()
            if w > avail.width() or h > avail.height():
                w, h = self.DEFAULT_WIDTH, self.DEFAULT_HEIGHT
        self.resize(w, h)
        self._normal_size = QSize(w, h)
        self._maximiert_herstellen(win)

    def _maximiert_herstellen(self, win: dict):
        """„Maximiert" wiederherstellen — aus UNSEREM Feld und NACH dem Anzeigen.

        Zwei Dinge stehen dem im Weg, und beide zusammen liessen ein maximiert
        beendetes Fenster im Fenstermodus wieder aufgehen:

        1. **Qts Geometrieblock trägt den Zustand nicht zurück.**
           ``saveGeometry`` schreibt ihn zwar mit, ``restoreGeometry`` meldet
           Erfolg und stellt die Größe her — ``isMaximized()`` bleibt danach
           trotzdem falsch (nachgemessen mit Qt 6.11 unter X11).  Also
           entscheidet hier **immer** unser eigenes ``maximized``-Feld, und der
           Block liefert nur noch Größe und Lage.
        2. **Vor dem Anzeigen verfällt der Zustand.**  Ein
           ``setWindowState(WindowMaximized)`` auf dem noch unsichtbaren Fenster
           — und ebenso eines aus ``showEvent`` heraus — wird vom
           Fensterverwalter verworfen (GNOME Shell/X11: das Fenster geht in
           seiner normalen Größe auf, und der Zustand fällt binnen 200 ms auf
           „normal" zurück).  Erst ein Zug **nach** dem Anzeigen, aus der
           Ereignisschleife heraus, hält.  Der Wunsch wird deshalb gemerkt und
           von :meth:`showEvent` nachgeholt.

        Dass es lange unbemerkt blieb, liegt an der Prüfung: unter
        ``QT_QPA_PLATFORM=offscreen`` scheitert ``restoreGeometry`` (der
        gespeicherte Bildschirm passt nicht), und der Rückfall setzte den
        Zustand von Hand auf einem Fenster, das der Test schon angezeigt hatte —
        der Wächter lief also durch beide Zweige NICHT, die der Anwender geht.
        """
        maximiert = bool(win.get("maximized", False))
        if not self.isVisible():
            # Den Zustand am unsichtbaren Fenster AUSDRUECKLICH loeschen und den
            # Wunsch merken.  Ohne das Loeschen bliebe die Marke stehen, die
            # ``restoreGeometry`` hinterlaesst — und die ist eine Luege: das
            # Fenster geht trotzdem normal auf, aber der nachgeholte Zug hielte
            # sie fuer schon erfuellt und taete nichts.  Erst ein WECHSEL am
            # sichtbaren Fenster erreicht den Fensterverwalter.
            self.setWindowState(self.windowState() & ~Qt.WindowMaximized)
            self._maximiert_nachholen = maximiert
            return
        self._maximiert_setzen(maximiert)

    def _maximiert_setzen(self, an: bool):
        """Den Fensterzustand *maximiert* setzen oder lösen (ohne Umweg über show)."""
        if an == self.isMaximized():
            return
        if an:
            self.setWindowState(self.windowState() | Qt.WindowMaximized)
        else:
            self.setWindowState(self.windowState() & ~Qt.WindowMaximized)

    def showEvent(self, event):
        """Beim ERSTEN Anzeigen das gemerkte „maximiert" nachholen.

        Nicht hier direkt, sondern eine Runde der Ereignisschleife später: zum
        Zeitpunkt des ``showEvent`` ist das Fenster noch nicht auf dem Schirm,
        und ein Zustandswechsel geht dann verloren (siehe
        :meth:`_maximiert_herstellen`).
        """
        super().showEvent(event)
        wunsch = getattr(self, "_maximiert_nachholen", None)
        if wunsch is not None:
            self._maximiert_nachholen = None
            QTimer.singleShot(0, lambda: self._maximiert_setzen(wunsch))

    def _mount_cli_disks(self, disks):
        """Diskettenargumente der Kommandozeile einlegen (A:, B:, C:, D:)."""
        if not disks:
            return
        for drive, path in enumerate(disks[:4]):
            if not path:
                continue
            if not self.drives_widget.mount_path(drive, str(path)):
                # Kein Abbruch: die Oberflaeche laeuft, das Laufwerk bleibt leer.
                print(f"{self.profil.programm}: '{path}' konnte nicht in Laufwerk "
                      f"{chr(ord('A') + drive)}: eingelegt werden", file=sys.stderr)

    def _apply_config(self, data: dict):
        """Apply a loaded configuration to the running application.

        Applies the CRT look and speed, and (re)mounts the stored disks.  Guards
        against triggering an autosave loop while values are being restored.

        **Ein FEHLENDER Abschnitt heisst „nicht anfassen", ein leerer „leeren".**
        Das betrifft die Disketten: ``disks: []`` wirft alles aus, ein gar nicht
        vorhandenes ``disks`` lässt die Laufwerke, wie sie sind.  Genau davon
        lebt die Auslieferungskonfiguration (`app/config_io.py`), die keine
        Diskettenpfade trägt — *Ansicht ▸ Standard zurücksetzen* stellt damit
        die Ansicht her, ohne die Maschine leerzuräumen.
        """
        self._loading_config = True
        try:
            self.screen_widget.params.update_from_dict(data.get("crt", {}))
            self.settings_widget.refresh_all()
            self.screen_widget.parameter_geaendert()

            general = data.get("general") or {}
            # „unbegrenzt" gibt es in der Oberflaeche nicht mehr — takt.stufe.
            speed = takt.stufe(general.get("speed", 1.0))
            self.settings_widget.set_speed_value(speed)
            self._apply_speed(speed)

            # Modell (A5120/A5120.16) — VOR der Laufwerksbestueckung setzen, denn
            # der einzige tatsaechliche Neubau der Maschine passiert unten in
            # _apply_drive_types (der auch das Modell an den core-Konstruktor
            # gibt).  Ein fehlender Eintrag ist die Vorgabe A5120 (ohne EM) —
            # aeltere Konfigurationen laufen damit unveraendert.
            # Alte Modellschluessel des P8000 (p8000/-16/-8 mit Kern-Terminal) bildet
            # `modell_normalisieren` auf die Ausstattung mit Originalterminal ab.
            self._model = (self.profil.modell_normalisieren(general.get("model"))
                           if self.profil.modellwahl else self.profil.standard_modell())
            if self.profil.betriebsart_wahl:
                self.settings_widget.set_ausstattung_value(
                    general.get("ausstattung") or self._model)
            self.settings_widget.set_model_value(self._model)
            # Hardwarevarianten: fehlender Schluessel = Vorgabe (aeltere Konfigurationen).
            if self.profil.bauarten:
                roh = general.get("bauart")
                if roh is None and str(general.get("model", "")).strip().lower() == "p8000-c-ot":
                    roh = "compact"             # Stand vom 2026-10-23: die Bauart war ein Modell
                self._bauart = self.profil.bauart_normalisieren(roh)
                self.settings_widget.set_bauart_value(self._bauart)
            if self.platten_gruppe is not None:
                n = general.get("winchester")
                if isinstance(n, bool) or not isinstance(n, int):
                    n = PlattenGruppe.anzahl_aus_konfig(data)     # aelterer Stand: nur `platte:`
                self._winchester = max(1, min(3, n))
                self.platten_gruppe.set_anzahl(self._winchester)
                self.settings_widget.set_winchester_value(self._winchester)
            self._hardware = self.profil.hardware_normalisieren(general, self._model, self._bauart)
            self.settings_widget.set_hardware_value(self._hardware)
            # Schiebeschalter: fehlend oder unbekannt = K7024.  Die Maschine bekommt die Stellung
            # beim Erzeugen (``konfig["schalter"]``), das Feld zeigt sie hier.
            self._schalter = ("k7023" if str(general.get("bildschirm_schalter", "")).strip().lower()
                              == "k7023" else "k7024")
            self.settings_widget.set_bildschirm_schalter_value(self._schalter)
            if self.platten_gruppe is not None:
                self.platten_gruppe.set_firmware(self._hardware.get("wdc", "4.2"))

            # RAM-Disk (doc/design/22_raf512.md §7.2): fehlender Abschnitt/Schluessel
            # oder unbekannter Wert = keine RAF bzw. kein Stand-by — anders als bei
            # den Disketten heisst „fehlt" hier „aus" (aeltere Konfigurationen
            # kannten keine RAF).  Die Ablage der LAUFENDEN Maschine wird noch mit
            # der alten Einstellung geschrieben, bevor die neue gilt.
            self._raf_sichern()
            machine = data.get("machine") or {}
            if not isinstance(machine, dict):
                machine = {}
            if self.profil.raf_wahl:
                self._raf = raf.aus_konfig(machine, self.profil.ramfloppy_typen)
                self._raf_standby = raf.standby_normalize(machine.get("raf_standby"))
            else:
                self._raf, self._raf_standby = raf.KEINE, False
            self.settings_widget.set_raf_value(self._raf)
            self.settings_widget.set_raf_standby_value(self._raf_standby)

            # Lochstreifen K6022 (doc/design/23_lochstreifen.md §7): wie die RAF heisst
            # „fehlt" hier „aus" — der Neuaufbau unten in _apply_drive_types steckt sie.
            self._ptape = general.get("ptape") is True
            self.settings_widget.set_ptape_value(self._ptape)
            # Kassette K5020: dasselbe (fehlend = aus).
            self._tape = general.get("tape") is True and self.profil.tape_wahl
            self.settings_widget.set_tape_value(self._tape)
            # GIDE: ein FEHLENDER Abschnitt laesst alles, wie es ist (aeltere Dateien); ein vorhandener
            # gilt ganz, unbekannte Einzelwerte fallen auf die Vorgabe.  Gesteckt wird im Neuaufbau unten.
            if self.profil.erweiterungskarten and gide.SCHLUESSEL in general:
                self._gide = gide.normalize(general.get(gide.SCHLUESSEL),
                                            self.profil.gide_basis_vorgabe)
                self._gide_fehler = ""
            self._gide_zeigen(self._gide)
            # XT-Adapter: dasselbe (fehlender Abschnitt = nicht anfassen).
            if self._platte_art and self._pm.SCHLUESSEL in general:
                self._xt = self._pm.normalize(general.get(self._pm.SCHLUESSEL))
                self._xt_fehler = ""
            self._xt_zeigen()
            # USB und Netz: dasselbe (fehlender Abschnitt = nicht anfassen).
            if self.profil.erweiterungskarten and usb.SCHLUESSEL in general:
                self._usb = usb.normalize(general.get(usb.SCHLUESSEL),
                                          self.profil.karten_vorauswahl("usb", self._model))
                self._usb_fehler = ""
            if self.profil.erweiterungskarten and netz.SCHLUESSEL in general:
                self._net = netz.normalize(general.get(netz.SCHLUESSEL),
                                           self.profil.karten_vorauswahl("net", self._model))
                self._net_fehler = ""
            self.settings_widget.set_usb_value(self._usb)
            self.settings_widget.set_net_value(self._net)
            # SOUND-Karte: fehlender Abschnitt = nicht anfassen; Lautstaerke/Stumm wirken sofort.
            if self.profil.sound_wahl:
                if sound.SCHLUESSEL in general:
                    try:
                        nenn = int(self.emulator.nenntakt_hz())      # fuer ein altes ``takt: system``
                    except Exception:  # noqa: BLE001 - Ersatzmaschinen der Tests
                        nenn = sound.NENNTAKT_VORGABE
                    self._sound = sound.normalize(general.get(sound.SCHLUESSEL),
                                                  self.profil.karten_vorauswahl("sound", self._model),
                                                  nenntakt_hz=nenn)
                    self._sound_fehler = ""
                if sound.SCHLUESSEL_LAUTSTAERKE in general:
                    self._lautstaerke = sound.lautstaerke_lesen(general.get(sound.SCHLUESSEL_LAUTSTAERKE))
                if sound.SCHLUESSEL_STUMM in general:
                    self._ton_stumm = general.get(sound.SCHLUESSEL_STUMM) is True
                self.settings_widget.set_sound_value(self._sound)
                self._ton_aktionen_setzen()
            # AUP: dasselbe (fehlend = aus; Sonderschnittstelle/Alpha nur mit gesteckter AUP).
            self._aup = general.get("aup") is True and self.profil.aup_wahl
            self._aup_sonder = self._aup and general.get("aup_sonder") is True
            self._aup_alpha = (general.get("aup_alpha")
                               if self._aup and general.get("aup_alpha") in ("led", "ohne", "mit")
                               else "led")
            self.settings_widget.set_aup_value(self._aup, self._aup_sonder, self._aup_alpha)
            # K3521: fehlend/ungueltig = keine Karte, Startadresse 8000 (Pruefung wie im Feld).
            anzahl = general.get("k3521_anzahl")
            anzahl = anzahl if isinstance(anzahl, int) and not isinstance(anzahl, bool) and 0 <= anzahl <= k3521.MAX_KARTEN else 0
            start, _grund = k3521.pruefe(anzahl, general.get("k3521_start", f"{k3521.START_VORGABE:04X}"))
            if start is None or not self.profil.k3521_wahl:
                anzahl, start = 0, k3521.START_VORGABE
            self._k3521 = (anzahl, start)
            self.settings_widget.set_k3521_value(*self._k3521)

            # Mitschrift des Terminals: ein FEHLENDER Schluessel heisst „nicht anfassen“ (die
            # Ansichts-Vorgabe traegt keinen Dateinamen), ein leerer „aus“.
            if self.profil.terminal and "mitschrift" in general:
                pfad = str(general.get("mitschrift") or "")
                self.settings_widget.set_mitschrift_value(pfad)
                self.screen_widget.set_mitschrift(pfad)

            # Drive-bay configuration must be applied BEFORE the disks, so the
            # panels for the present slots exist and the machine matches.  During
            # a config restore we never cold-restart here (power-on happens later).
            self._apply_drive_types(
                data.get("drive_types") or self._standard_laufwerke(),
                cold_restart=False, sichern=False)

            if "disks" in data:
                self.drives_widget.load_mounts(data.get("disks") or [])

            # Winchesterplatte (P8000): fehlender Abschnitt = noch nicht entschieden
            # (das Programm legt KEINE Platte von selbst an — nur ueber den Plattenkasten),
            # vorhandener Abschnitt mit leerem Pfad = ausdruecklich keine Platte.
            if self.platten_gruppe is not None:
                self.platten_gruppe.zustand_anwenden(data)

            # (Ein alter Abschnitt ``terminal`` mit der Skalierung des frueheren Terminalwidgets
            # wird uebergangen; das Bild fuellt das Fenster wie bei den anderen Maschinen.)

            # Serielle Schnittstellen: Einstellung uebernehmen und aktive wieder
            # aufnehmen (doc/design/19 §7.4a).  Fehlt der Abschnitt, bleibt alles,
            # wie es ist — die Auslieferungsvorgabe traegt keinen.
            if "schnittstellen" in data:
                self.serial_widget.zustand_anwenden(
                    self.profil.schnittstellen_umbenennen(data.get("schnittstellen") or {}))

            # EPROM-Sockel (AP-P9): Datei + Typ; fehlt der Abschnitt, bleibt der
            # Sockel, wie er ist (Auslieferungsvorgabe und aeltere Dateien).
            if "eprom" in data and self.eprom_widget is not None:
                self._eprom_zustand_anwenden(data.get("eprom"))

            # Leser-/Stanzer-Dateien (wie ``disks``): fehlt der Abschnitt, bleibt
            # alles, wie es ist.  Eine fehlende Datei → Statuszeile, kein Fenster.
            if "lochstreifen" in data:
                self._ptape_zustand_anwenden(data.get("lochstreifen") or {})
            if "kassette" in data:
                self._tape_zustand_anwenden(data.get("kassette") or {})

            if "window" in data:
                self._apply_window_state(data.get("window") or {})
            # Ein gespeichertes Kastenlayout kann den Lochstreifen-Kasten zeigen,
            # obwohl die Karte nicht (mehr) steckt.
            self._lochstreifen_kasten()
            self._kassette_kasten()
            self._aup_kasten()
            self._pcmc_kasten()
            self._sicherheitsstecker_pflegen()
        finally:
            self._loading_config = False

    def _load_or_create_default_config(self):
        """Die Konfiguration des Anwenders laden — oder die Auslieferung nehmen.

        Beim ersten Start (nach der Erstinstallation) gibt es noch keine
        Konfiguration des Anwenders (``a5120emu.yaml`` bzw. ``k8915emu.yaml``).
        Dann kommt die **mitgelieferte** Auslieferungskonfiguration zum Zug
        (``data/default_config_<maschine>.yaml``, siehe
        :func:`app.config_io.standard_konfiguration`) und wird gleich als die
        neue Konfiguration des Anwenders geschrieben — von da an gehört sie
        ihm und wird fortgeschrieben.

        Davor der **einmalige Umzug** der Altdatei ``config.yaml`` (nur A5120,
        :func:`app.config_io.konfig_umziehen`) — sonst stünde der Anwender nach
        dem Update mit dem Auslieferungszustand da.

        Findet sich auch die nicht (unvollständige Installation), bleibt es bei
        den im Programm eingebauten Vorgaben; geschrieben wird die Datei
        trotzdem, damit es ab jetzt eine gibt.
        """
        config_io.konfig_umziehen(self.profil)
        path = self._konfig_pfad()
        if os.path.exists(path):
            try:
                daten = config_io.load_config(path)
                self._apply_config(daten)
                if config_io.ist_neuer_als_dieses_programm(daten):
                    # Die Datei bleibt unangetastet (config_io.save_config);
                    # der Anwender soll wissen, warum Aenderungen nicht bleiben.
                    meldung = (f"{os.path.basename(path)} stammt von einem neueren "
                               "Programm — Einstellungen werden nicht gespeichert.")
                    print(f"[config] {meldung}")
                    self.statusBar().showMessage(meldung, 15000)
                return
            except Exception as e:
                QMessageBox.warning(
                    self, "Konfiguration",
                    f"Konnte {path} nicht laden:\n{e}\n\nStandardwerte werden verwendet.")
        self._apply_config(config_io.standard_konfiguration(self.profil))
        try:
            config_io.save_config(path, self._gather_config())
        except Exception as e:
            QMessageBox.warning(self, "Konfiguration",
                                f"Konnte Standard-Konfiguration nicht anlegen:\n{e}")

    def _konfig_pfad(self) -> str:
        """Die Konfiguration des Anwenders für DIESES Programm (Profil)."""
        return config_io.default_config_path(self.profil)

    def _standard_zuruecksetzen(self):
        """*Ansicht ▸ Standard zurücksetzen* — zurück zur Auslieferung.

        Stellt Bildröhre, Tempo, Laufwerksbestückung, Fenstergröße,
        Kastenaufteilung und Symbolleiste so her, wie der Emulator nach der
        Erstinstallation aussieht, und **überschreibt damit die gespeicherte
        Konfiguration** — deshalb die Rückfrage.

        Die eingelegten Disketten bleiben liegen: die Auslieferungskonfiguration
        trägt keinen ``disks``-Abschnitt (siehe :meth:`_apply_config`), und ein
        Zurücksetzen der Ansicht soll die Maschine nicht leerräumen.
        """
        vorgabe = config_io.standard_konfiguration(self.profil)
        if not vorgabe:
            QMessageBox.warning(
                self, "Standard zurücksetzen",
                "Die mitgelieferte Standard-Konfiguration wurde nicht gefunden.\n\n"
                "Gesucht wurde:\n" + "\n".join(
                    str(p) for p in paths.default_config_candidates(
                        self.profil.vorgabe_datei)))
            return
        if QMessageBox.question(
                self, "Standard zurücksetzen",
                "Bildröhre, Tempo, Laufwerksbestückung, Fenstergröße, Kästen und "
                "Symbolleiste auf die Auslieferung zurücksetzen?\n\n"
                "Die gespeicherte Konfiguration wird dabei überschrieben; die "
                "eingelegten Disketten bleiben liegen.  Ändert sich dabei die "
                "Laufwerksbestückung oder das Modell, startet die Maschine kalt.",
                QMessageBox.Yes | QMessageBox.No,
                QMessageBox.No) != QMessageBox.Yes:
            return
        vorher = list(self._drive_types)
        modell_vorher = self._model
        hardware_vorher = dict(self._hardware)
        raf_vorher = self._raf
        ptape_vorher = self._ptape
        tape_vorher = self._tape
        gide_vorher = self._karten_kern_zustand()
        xt_vorher = self._xt["enabled"]
        aup_vorher = (self._aup, self._aup_sonder, self._aup_alpha)
        k3521_vorher = self._k3521
        self._apply_config(vorgabe)
        # Ein geaenderter Laufwerksschacht ODER ein geaendertes Modell bedeutet
        # eine NEUE Maschine (:meth:`_apply_drive_types`), und die ist noch
        # nicht eingeschaltet: beim Wiederherstellen kommt das Einschalten
        # sonst spaeter von selbst, hier laeuft die alte schon.  Ohne
        # Bestueckungs-/Modellwechsel bleibt die Maschine in Ruhe — ein
        # Zuruecksetzen der Ansicht soll kein CP/A abwuergen.
        if (self._drive_types != vorher or self._model != modell_vorher
                or self._hardware != hardware_vorher
                or self._raf != raf_vorher or self._ptape != ptape_vorher
                or self._tape != tape_vorher
                or self._karten_kern_zustand() != gide_vorher
                or self._xt["enabled"] != xt_vorher
                or self._k3521 != k3521_vorher
                or (self._aup, self._aup_sonder, self._aup_alpha) != aup_vorher):
            self._cold_restart()
        # Sofort schreiben, nicht ueber den sammelnden Autosave: der Anwender hat
        # das Ueberschreiben eben bestaetigt, es darf nicht an einem Absturz in den
        # naechsten 400 ms haengen.
        self._autosave_now()
        self.statusBar().showMessage("Standard-Konfiguration wiederhergestellt.", 4000)

    def _schedule_autosave(self):
        """Queue a debounced write of the current config to the default path."""
        # Nach closeEvent nicht mehr: das Abbauen der Kaesten meldet noch
        # Sichtbarkeitswechsel, und ein dann gestarteter Autosave schriebe den
        # Stand eines geschlossenen Fensters — womoeglich ueber die Datei, die
        # inzwischen ein anderes Fenster fuehrt.
        if (self._loading_config or getattr(self, "_geschlossen", False)
                or getattr(self, "_autosave_timer", None) is None):
            return
        self._autosave_timer.start()  # restarts the single-shot timer

    def _autosave_now(self):
        """Write the current configuration to the default config path."""
        try:
            config_io.save_config(self._konfig_pfad(), self._gather_config())
        except Exception as e:
            # Never let a persistence hiccup take down the UI.
            print(f"[config] Auto-Speichern fehlgeschlagen: {e}")

    def _on_save_config(self):
        path, _ = QFileDialog.getSaveFileName(
            self, "Save Configuration", "",
            "YAML-Konfiguration (*.yaml *.yml)")
        if not path:
            return
        if "." not in path.rsplit("/", 1)[-1]:
            path += ".yaml"
        try:
            config_io.save_config(path, self._gather_config(), erzwingen=True)
        except Exception as e:
            QMessageBox.critical(self, "Save Configuration", str(e))

    def _on_load_config(self):
        path, _ = QFileDialog.getOpenFileName(
            self, "Load Configuration", "",
            "YAML-Konfiguration (*.yaml *.yml)")
        if not path:
            return
        try:
            data = config_io.load_config(path)
            self._apply_config(data)
            # Cold-start so the newly mounted disks actually boot.
            self._cold_restart()
            # The loaded config is immediately adopted as the default config.
            self._autosave_now()
        except Exception as e:
            QMessageBox.critical(self, "Load Configuration", str(e))

    def _cold_restart(self):
        """Restart the machine from the boot ROM with the current disks (if on)."""
        if not self._emu_started or not self.act_power.isChecked():
            return
        self.drives_widget.remount_all()
        self._einschalten()
        self.cycles = 0
        self.frame_count = 0

    def _on_power_toggle(self, checked):
        """Netzschalter.

        EIN = Kaltstart (Boot-ROM neu aktiviert, ZVE1-Reset), Zykluszähler
        zurückgesetzt, Bildschirm an.  AUS = Röhre dunkel, Emulatorlauf
        angehalten.  Die Beschriftung im Menü sagt, was ein Klick TUT; das
        Kurzwort in der Leiste bleibt „Power", der Knopf zeigt den Zustand
        durch seine Rastung.
        """
        self.act_power.setText(aktionen.POWER_TEXT[bool(checked)])
        if checked:
            # Kaltstart: Images neu mounten (setzt den K5122-Laufwerkszustand
            # zurueck — sonst bootet das Boot-ROM nicht neu), dann power_on().
            self.drives_widget.remount_all()
            self._einschalten()
            self.cycles = 0
            self.frame_count = 0
            self.run_timer.start()
            self.screen_widget.set_powered(True)
            self.keyboard_widget.set_powered(True)
            self.statusBar().showMessage("Kaltstart — die Maschine läuft an.", 4000)
        else:
            self.run_timer.stop()
            # Die Uhrenkarte hat ihre Batterie: Stand + Aus-Zeit in die Batteriedatei, damit die Anzeige
            # „Startzeit" und das naechste Einschalten dieselbe Startregel des Kerns anwenden.
            self._rtc_netz_aus()
            self.screen_widget.set_powered(False)
            # Betriebsanzeige der Tastatur aus, Funktionsanzeigen mit ihr.
            self.keyboard_widget.set_powered(False)
            self.keyboard_widget.set_leds(0)
            self.statusBar().showMessage("Ausgeschaltet.", 4000)
        # Statusanzeige sofort aktualisieren (Tempo eingefroren bzw. auf „—").
        self._update_status()

    def _sicherheitsstecker_kennung(self) -> int:
        """Eingestellte Bedienerkennung (0 = keins; auch 0, wenn die Tastatur keine K7637 ist)."""
        if not self.profil.hardware_wirkt("sicherheitsstecker", self._model, self._hardware):
            return 0
        try:
            return int(self._hardware.get("sicherheitsstecker", "0"))
        except ValueError:
            return 0

    def _sicherheitsstecker_pflegen(self):
        """Aktion *Sicherheitsstecker gesteckt* an die frisch gebaute Maschine angleichen: wählbar nur
        mit eingestellter Kennung; die Maschine startet mit gestecktem Element (Konfiguration)."""
        akt = getattr(self, "act_sicherheitsstecker", None)
        if akt is None:
            return
        kennung = self._sicherheitsstecker_kennung()
        akt.blockSignals(True)
        akt.setEnabled(kennung != 0)
        akt.setChecked(kennung != 0)
        akt.blockSignals(False)

    def _on_sicherheitsstecker(self, gesteckt: bool):
        """Sicherheitsstecker zur Laufzeit stecken/ziehen (AP S3b): die K7637 meldet den Wechsel
        wie eine Taste über die serielle Strecke; ohne Rechenlauf wirkt es beim nächsten Takt."""
        kennung = self._sicherheitsstecker_kennung()
        if not kennung:
            return
        if not self.emulator.set_sicherheitsstecker(kennung if gesteckt else 0):
            return
        self.statusBar().showMessage(
            f"Sicherheitsstecker {kennung:02d} gesteckt." if gesteckt else "Sicherheitsstecker gezogen.", 4000)

    def _on_nmi(self):
        """NMI-Taster der Frontplatte (nur K8915, `app/ui/actions.py` NUR_FUER).

        Eine /NMI-Flanke, kein /RESET.  Mit eingeblendetem Boot-ROM: Lampen aus,
        Selbsttest von vorn (ROM 0066H).  Unter SCPX liegt bei 0066H RAM — die CPU
        springt dorthin wie am Gerät, meist in einen Absturz; das wird bewusst
        NICHT abgefangen (doc/design/16_k8915.md §3.6, Frage §6.12).
        """
        if not (self._emu_started and self.act_power.isChecked()):
            return
        self.emulator.nmi()
        self.statusBar().showMessage("NMI-Taster gedrückt.", 4000)
        self._update_frontplatte()

    def _on_reset(self):
        """Reset emulator (Neustart vom Boot-ROM)."""
        # Wie beim Kaltstart: Images neu mounten setzt den K5122-Laufwerks-
        # zustand zurueck, sonst laeuft der Boot-ROM-Neustart nicht an.
        self.drives_widget.remount_all()
        self.emulator.reset()
        self.cycles = 0
        self.statusBar().showMessage("Rückgestellt — Neustart vom Boot-ROM.", 4000)

    
    def _cycles_per_frame(self) -> int:
        """CPU cycles to run per timer tick.

        For a normal speed factor this is real-time * factor.  For unlimited
        (factor 0.0) the run_timer fires with interval 0, so one real-time
        frame worth of cycles per tick already fast-forwards as hard as the host
        allows while keeping the Qt event loop responsive."""
        factor = self.speed_factor if self.speed_factor > 0.0 else 1.0
        return int(self.CPU_HZ * self.frame_interval_ms / 1000 * factor)

    def _run_emulator(self):
        """Ein Bild lang synchron im GUI-Faden rechnen (für Tests, die den
        Emulationstakt angehalten haben und die Zeit selbst schalten)."""
        try:
            self._bild_nach_lauf(self.emulator.run(self._cycles_per_frame()))
        except Exception as e:
            self._on_error(f"Emulator error: {e}")

    def _bild_nach_lauf(self, cycles: int):
        """Bildtakt (GUI-Faden): gerechnete Takte zählen, Tastaturanzeigen holen."""
        self.cycles += cycles
        self.frame_count += 1
        # Die Tastaturanzeigen haengen am Kommandostrom zur Tastatur, aendern
        # sich also mitten im Lauf; einmal je Bild abholen (die
        # Bildschirmtastatur zeichnet nur bei echter Aenderung neu).
        if self.keyboard_dock.isVisible():
            self.keyboard_widget.set_leds(self.emulator.keyboard_leds())
    
    def _update_status(self):
        # Viele Kernabfragen hintereinander: unter einer Sperre (Emulationsfaden).
        with kern_sperre():
            self._update_status_gesperrt()

    def _update_status_gesperrt(self):
        """Statuszeile nachführen: eingestellter Takt und Laufwerke.

        Angezeigt wird der EINGESTELLTE Takt — wortgleich mit dem Auswahlfeld.
        Der tatsächlich erreichte wird zwar weiter gemessen (gelaufene Zyklen je
        verstrichener Sekunde Wanduhr, bezogen auf den Nenntakt), steht aber nur
        im Tooltip: als Anzeige schwankte er von Sekunde zu Sekunde und las sich
        wie ein Fehler, wo keiner war.
        """
        jetzt = time.monotonic()
        vergangen = jetzt - self._tempo_zeit
        gelaufen = self.cycles - self._tempo_cycles
        self._tempo_zeit, self._tempo_cycles = jetzt, self.cycles
        self.frame_count = 0

        laeuft = self._emu_started and self.act_power.isChecked()
        gemessen = (gelaufen / vergangen / self.CPU_HZ
                    if laeuft and vergangen > 0 else None)
        self.status_widget.set_takt(self.speed_factor if laeuft else None, gemessen)
        self._update_drive_status()
        self._update_em_status()
        self._update_verbindung()
        self._update_rtc()
        # Stand von Leser/Stanzer im selben Takt (kein eigener Zeitgeber).
        if self.lochstreifen_dock.isVisible():
            self.lochstreifen_widget.aktualisieren()
        if self.kassette_dock.isVisible():
            self.kassette_widget.aktualisieren()
        if self.aup_dock.isVisible():
            self.aup_widget.aktualisieren()

    def _update_em_status(self):
        """Die EM-Leuchten (V1/V2) und den Modus — nur wenn das Modell eins hat.

        Reine Abfrage im selben Sekundentakt wie der Rest der Statuszeile
        (``em_leds()``/``em_mode16()``, kein Rückruf) — Anschluss aus S5.
        """
        if not self.profil.modell_em(self._model, self._hardware):
            return
        try:
            v1, v2 = self.emulator.em_leds()
            mode16 = self.emulator.em_mode16()
        except Exception:
            v1, v2, mode16 = False, False, False
        self.status_widget.set_em(v1, v2, mode16)

    def _update_drive_status(self):
        """Die Laufwerksfelder der Statuszeile aus der Maschine nachziehen.

        Gefragt wird der KERN (Pfad, Schreibschutz, Zugriff), nicht die
        Oberfläche: er ist die Stelle, an der die Diskette wirklich liegt.  Nur
        wofür er keine Auskunft hat — dass ein Laufwerk ein echtes am
        Greaseweazle ist —, kommt aus dem Laufwerkskasten.
        """
        for feld in self.status_widget.felder():
            drive = feld.drive
            try:
                pfad = self.emulator.disk_path(drive)
                wp = self.emulator.is_disk_write_protected(drive)
            except Exception:
                pfad, wp = "", False
            physisch = self.drives_widget.is_physical(drive)
            if not pfad and not physisch:
                # Der Kern meldet bei manchen Behaeltern keinen Pfad zurueck; was
                # eingelegt wurde, weiss der Laufwerkskasten dann immer noch.
                pfad = self.drives_widget.mounted_path(drive)
            feld.zeige(pfad, wp, physisch=physisch)
        self._update_drive_lamps()

    def _update_drive_lamps(self):
        """Nur die Leuchten — im 120-ms-Takt, damit ein Zugriff sichtbar wird.

        Dieselbe Quelle wie die Leuchte im Laufwerkskasten (`is_disk_led_on`) —
        und dieselbe Aussage: **der Zugriff zaehlt, nicht der Inhalt**.  Ein
        angesprochenes LEERES Laufwerk leuchtet deshalb genauso rot wie ein
        belegtes.  Das ist kein Schoenheitsfehler, sondern die Auskunft, auf die
        es dann ankommt: wer sucht, warum das Gastsystem haengt, will sehen, dass
        es auf B: wartet — und dass dort nichts liegt.  Vorher blieb der Ring in
        genau diesem Fall leer und die Anzeige schwieg.

        Im Sekundentakt abgetastet blitzte hier praktisch nie etwas auf: ein
        Sektorzugriff ist in wenigen Zehntelsekunden vorbei.
        """
        self._update_frontplatte()
        self._update_gide()
        self._update_xt()
        self._update_usb()
        self._update_net()
        self._update_ton()
        for feld in self.status_widget.felder():
            drive = feld.drive
            lampe = self.status_widget.lampe(drive)
            if lampe is None:
                continue
            try:
                aktiv = self.emulator.is_disk_led_on(drive)
            except Exception:
                aktiv = False
            belegt = (self.drives_widget.is_mounted(drive)
                      or bool(self._disk_path(drive)))
            lampe.set_zustand(status_bar.ZUGRIFF if aktiv
                              else status_bar.BELEGT if belegt
                              else status_bar.LEER)

    def _update_frontplatte(self):
        """Die Lampen der K8915-Frontplatte (nur im Profil mit ``frontplatte``).

        Latch 61H aus dem Kern (Spiegel des letzten ``run()``), dazu **Power**
        (eingeschaltet) und **Run** (die Emulation läuft — am Gerät vermutlich
        ``/HALT`` [?], doc/design/16_k8915.md §3.6).
        """
        platte = self.status_widget.frontplatte
        if platte is None:
            return
        an = bool(self._emu_started and self.act_power.isChecked())
        try:
            latch = self.emulator.panel_lamps() if an else 0xFF
        except Exception:
            latch = 0xFF
        platte.zeige(latch, laeuft=an and self.run_timer.isActive(), eingeschaltet=an)

    # ── Uhrenkarte (P8000, Entwurf 38 R3) ────────────────────────────────────

    def _rtc_gesteckt(self) -> bool:
        """Traegt die Maschine eine Uhrenkarte?  Profil mit RTC, Modell mit Rechner UND 16-Bit-Teil
        (sonst wirkt die gemerkte Wahl nicht), Typ ungleich ``keine``."""
        return bool(self.profil.rtc_wahl
                    and self.profil.modell_hat_rechner(self._model)
                    and self.profil.hardware_wirkt(rtc.SCHLUESSEL_TYP, self._model, self._hardware)
                    and self._hardware.get(rtc.SCHLUESSEL_TYP, rtc.KEINE) != rtc.KEINE)

    def _rtc_netz_aus(self):
        """Netz-Aus an die Uhrenkarte der Maschine melden (ohne Karte folgenlos)."""
        try:
            with kern_sperre():
                self.emulator.rtc_netz_aus()
                if self.profil.erweiterungskarten and self._gide_rtc_aktiv():
                    self.emulator.gide_rtc_netz_aus()      # GIDE-Uhr: Stand + Wirtszeit in die Batteriedatei
        except Exception:
            pass

    def _rtc_versatz(self) -> int:
        return rtc.versatz_jahre(self._hardware.get(rtc.SCHLUESSEL_VERSATZ))

    def _rtc_zeit(self) -> int:
        """Uhrzeit der Karte, gastsichtig (mit Versatz); -1 = keine Karte.

        Eingeschaltet: der Stand der laufenden Karte.  Ausgeschaltet: die Zeit, mit der die Maschine
        jetzt starten wuerde -- die Startregel rechnet der Kern (``k1520_rtc_startzeit``).
        """
        if not self._rtc_gesteckt():
            return -1
        try:
            if self._emu_started and self.act_power.isChecked():
                with kern_sperre():
                    return int(self.emulator.rtc_zeit())
            return int(K1520Emulator.rtc_startzeit(
                rtc.zustand_pfad(self.profil.programm), self._rtc_versatz(), rtc.UTC))
        except Exception:
            return -1

    def _update_rtc(self):
        """Anzeige „Uhrzeit des Gastsystems“ (Einstellungen) und Feld „RTC:“ (Statuszeile).

        Wird mit dem Sekundentakt gerufen; gesetzt wird nur bei geaendertem Text, die Anzeige
        wechselt also einmal je Minute Maschinenzeit.
        """
        if getattr(self, "status_widget", None) is None or getattr(self, "settings_widget", None) is None:
            return
        if self.profil.erweiterungskarten:       # keine P8000-Uhr: hier zeigt das Feld die GIDE-Uhr
            self._update_gide_uhr()
            return
        t = self._rtc_zeit()
        text = rtc.anzeige(rtc.ortszeit(t, self._rtc_versatz()))
        tipp = ("Die Zeit, die das Gastsystem von der Uhrenkarte liest (mit Zeitversatz), in Ortszeit "
                "umgerechnet, wie WEGA sie mit date zeigt.  Die Karte selbst läuft in UTC."
                if t >= 0 else "Keine Uhrenkarte gesteckt.")
        if t >= 0 and not (self._emu_started and self.act_power.isChecked()):
            tipp = "Maschine aus: die Zeit, mit der sie jetzt starten würde."
        self.settings_widget.set_rtc_anzeige(text, tipp)
        self.status_widget.set_rtc(f"RTC: {text}" if t >= 0 else "", tipp)

    def _on_rtc_stellen(self):
        """Schaltflaeche „Uhr nach Wirtszeit stellen“.

        Gestellt wird auf die jetzige Zeit des Wirts in UTC (``rtc_stellen``; der Versatz wirkt wie beim
        Lesen).  Springt die Gastzeit dabei zurueck, vorher fragen: Dateien, die der Gast schon mit
        der spaeteren Zeit gestempelt hat, erscheinen sonst „aus der Zukunft“ (``make``).
        """
        if not self._rtc_gesteckt():
            return
        jetzt = rtc.wirtszeit_kodiert()
        alt = self._rtc_zeit()
        neu = rtc.um_jahre(jetzt, self._rtc_versatz())
        if alt >= 0 and neu < alt - 60:          # unter einer Minute Unterschied ist kein Ruecksprung
            antwort = QMessageBox.question(
                self, "Uhr stellen",
                f"Die Uhr des Gastsystems geht von {rtc.anzeige(rtc.ortszeit(alt, self._rtc_versatz()))} auf {rtc.anzeige(rtc.ortszeit(neu, self._rtc_versatz()))} zurück.\n\n"
                "Dateien, die das Gastsystem schon mit der späteren Zeit angelegt hat, tragen dann "
                "einen Zeitstempel aus der Zukunft; Werkzeuge wie make halten sie für neuer als alles, "
                "was jetzt entsteht.\n\nTrotzdem zurückstellen?",
                QMessageBox.Yes | QMessageBox.No, QMessageBox.No)
            if antwort != QMessageBox.Yes:
                return
        zustand = rtc.zustand_pfad(self.profil.programm)
        try:
            # Die Karte der Maschine (auch ausgeschaltet) stellen und die Batteriedatei schreiben
            # lassen; eine nur in die Datei gestellte Uhr schriebe die Karte beim Beenden zurueck.
            with kern_sperre():
                ok = bool(self.emulator.rtc_stellen(jetzt))
            if not ok:
                ok = bool(K1520Emulator.rtc_stellen_datei(zustand, jetzt))
        except Exception:
            ok = False
        self.statusBar().showMessage(
            "Uhr nach Wirtszeit gestellt." if ok else "Die Uhr konnte nicht gestellt werden.", 4000)
        self._update_rtc()

    def _disk_path(self, drive: int) -> str:
        """Pfad der eingelegten Diskette laut Kern (leer = nichts eingelegt)."""
        try:
            return self.emulator.disk_path(drive)
        except Exception:
            return ""

    
    def _on_speed_selected(self, speed: float):
        """Speed dropdown changed → apply live and persist."""
        self._apply_speed(speed)
        self._schedule_autosave()

    def _apply_speed(self, speed: float):
        """Set emulation speed. 1.0 = real time, >1.0 = fast-forward, 0.0 = unlimited.

        Der Emulationsfaden hält das Tempo selbst; schafft der Wirt es nicht, wird
        die Maschine langsamer, nicht die Oberfläche."""
        self.speed_factor = float(speed)
        self.run_timer.set_tempo(self.CPU_HZ, self.speed_factor)
        self._ton_echtzeit_melden()
        # Die Statuszeile nennt den eingestellten Takt — sie darf nicht bis zum
        # naechsten Sekundentakt hinterherhinken.
        if getattr(self, "status_widget", None) is not None:
            self.status_widget.set_takt(
                self.speed_factor
                if self._emu_started and self.act_power.isChecked() else None)
        if self._emu_started and self.act_power.isChecked():
            self.run_timer.start()

    def _on_drive_types_selected(self, types: list):
        """A drive-type dropdown changed → rebuild the machine and persist."""
        self._apply_drive_types(types, cold_restart=True)
        self._schedule_autosave()

    def _standard_laufwerke(self, bauart=None) -> list:
        """Diskettenschacht ab Werk; mit Bauarten der der Bauart (P8000: 2, Compact: 3 K5601)."""
        lw = self.profil.bauart_vorgabe(bauart or self._bauart).get("laufwerke")
        return dt.normalize_list(lw) if lw else self.profil.standard_laufwerke()

    def _on_bauart_selected(self, bauart: str):
        """Voreinstellung P8000 / P8000 Compact gewaehlt (Ticket #15): wie die Modellwahl des A5120
        UEBERNIMMT sie ihre Werte ohne Rueckfrage — MON-Fassungen, Hauptspeicher, RTC, Disketten-
        laufwerke, Platinenindex und Zahl der Winchester —, auch beim erneuten Waehlen derselben Bauart.  Danach
        ist jede Option einzeln aenderbar.  WDC-Firmware und Plattenparameter gehoeren
        nicht dazu und bleiben.  Die Maschine wird neu aufgebaut (Kaltstart)."""
        neu = self.profil.bauart_normalisieren(bauart)
        if neu != self._bauart and not self._eprom_rueckfrage("Wechsel der Voreinstellung"):
            self.settings_widget.set_bauart_value(self._bauart)
            return
        self._bauart = neu
        vorgabe = self.profil.bauart_vorgabe(neu)
        self._hardware = {**self._hardware,
                          **{k: v for k, v in self.profil.hardware_standard(self._model, neu).items()
                             if k in vorgabe}}
        self._winchester = max(1, min(3, int(vorgabe.get("winchester", 1))))
        self.settings_widget.set_hardware_value(self._hardware)
        self.settings_widget.set_winchester_value(self._winchester)
        self._apply_drive_types(self._standard_laufwerke(neu), cold_restart=True)
        self._schedule_autosave()

    def _on_winchester_selected(self, n: int):
        """Zahl der Winchester-Laufwerke (1–3).  Kein Neubau: der Kern fuehrt immer drei Laufwerke,
        ein neuer Kasten nimmt ein Abbild an (der WDC erkennt es nach Rueckstellen).  Ein
        weggenommenes Laufwerk wird abgetrennt."""
        n = max(1, min(3, int(n)))
        if n == self._winchester:
            return
        self._winchester = n
        if self.platten_gruppe is not None:
            self.platten_gruppe.set_anzahl(n)
        self._schedule_autosave()

    def _on_model_selected(self, model: str):
        """Das Modell-Auswahlfeld (A5120/A5120.16) geändert.

        Das Erweiterungsmodul ist am Kern ein Konstruktorparameter
        (``K1520Emulator(em=…)``, `app/modell.py`), ein Modellwechsel bedeutet
        also — genau wie ein geänderter Laufwerksschacht — eine **neue
        Maschine**.  Keine eigene Rückfrage: die vergleichbare Aktion (das
        Laufwerks-Auswahlfeld) fragt auch nicht nach, sondern startet direkt
        kalt neu.
        """
        neu = self.profil.modell_normalisieren(model)
        if neu != self._model and not self._eprom_rueckfrage("Modellwechsel"):
            # Abgebrochen: das Auswahlfeld zeigt wieder das Modell, das laeuft.
            self.settings_widget.set_model_value(self._model)
            return
        modell_alt = self._model
        self._model = neu
        self._karten_basis_nachziehen(modell_alt)
        types = self._drive_types
        if self.profil.modell_vorgaben:
            # Entwurf 33 §3a Regel 1: die Modellwahl UEBERNIMMT die Vorgaben (Optionen, Kassette,
            # Laufwerke), ohne Rueckfrage — auch beim erneuten Waehlen desselben Modells.
            vorgabe = self.profil.modell_vorgabe(neu)
            self._hardware = self.profil.hardware_standard(neu)
            self._schalter = "k7024"            # Modellwechsel: auch der Schalter zurueck
            self.settings_widget.set_bildschirm_schalter_value(self._schalter)
            self._tape = bool(int(vorgabe.get("kassette", 0))) and self.profil.tape_wahl
            types = dt.normalize_list(vorgabe.get("laufwerke") or self._drive_types)
            self.settings_widget.set_hardware_value(self._hardware)
            self.settings_widget.set_tape_value(self._tape)
            # Die AUP ist Teil der Vorgaben (bei allen drei Modellen aus): ein Modellwechsel
            # setzt auch sie zurueck.
            self._aup = bool(int(vorgabe.get("aup", 0))) and self.profil.aup_wahl
            self._aup_sonder, self._aup_alpha = False, "led"
            self.settings_widget.set_aup_value(self._aup)
            # Auch die K3521 gehoert zu den Vorgaben (bei allen Modellen keine Karte).
            self._k3521 = (int(vorgabe.get("k3521_anzahl", 0)) if self.profil.k3521_wahl else 0,
                           self._k3521[1])
            self.settings_widget.set_k3521_value(*self._k3521)
        self._apply_drive_types(types, cold_restart=True)
        self._schedule_autosave()

    def _betriebsart_vorwahl(self):
        """``--mode computer|terminal|computer-only`` (Umgebung ``K1520_BETRIEBSART``): die Betriebsart des P8000
        für diesen Start vorwählen — nach der Konfiguration, vor dem Einschalten."""
        art = os.environ.get("K1520_BETRIEBSART", "")
        if not self.profil.betriebsart_wahl or art not in ("computer", "terminal", "computer-only"):
            return
        if art == "terminal":
            ziel = self.profil.einheit_modell()
        elif art == "computer-only":
            ziel = self.profil.ohne_terminal_von(self.settings_widget.ausstattung_value())
        else:
            ziel = self.settings_widget.ausstattung_value()
        if ziel and ziel != self._model:
            modell_alt = self._model
            self._model = ziel
            self._karten_basis_nachziehen(modell_alt)
            self._apply_drive_types(self._drive_types, cold_restart=False, sichern=False)

    def _on_hardware_selected(self, schluessel: str, wert: str):
        """Eine Hardwarevariante (Zeichensatz, Tastatur-ROM) geändert → neue Maschine, wie
        beim Modellwechsel (die ROMs sind am Kern Konstruktorparameter)."""
        neu = self.profil.hardware_normalisieren({**self._hardware, schluessel: wert}, self._model)
        if neu == self._hardware:
            return
        if schluessel == "wdc" and not self._platte_rueckfrage(neu.get("wdc", "4.2")):
            self.settings_widget.set_hardware_value(self._hardware)
            return
        if not self._eprom_rueckfrage("Wechsel der Hardwarevariante"):
            self.settings_widget.set_hardware_value(self._hardware)
            return
        vorher = self._hardware
        self._hardware = neu
        if not self._apply_drive_types(self._drive_types, cold_restart=True):
            # Neubau fehlgeschlagen: die alte Maschine laeuft weiter, das Feld zeigt sie.
            self._hardware = vorher
            self.settings_widget.set_hardware_value(vorher)
            return
        self._schedule_autosave()

    def _farbbild_melden(self):
        """Dem CRT-Reiter sagen, ob das Bild farbig ist (Farb-BWS)."""
        holen = getattr(self.emulator, "framebuffer_palette", None)
        self.settings_widget.set_farbbild(bool(holen and holen()))

    def _on_bildschirm_schalter(self, karte: str):
        """Schiebeschalter umgelegt: sofort in den Kern (unter der Kernsperre, die Maschine
        rechnet im eigenen Faden), ohne Neustart.  Ohne zwei Karten ist er gesperrt und
        hat keine Wirkung."""
        self._schalter = karte
        if self._hardware.get("bildschirm") == "beide":
            with kern_sperre():
                self.emulator.bildschirm_schalter = karte
        self._schedule_autosave()

    def _schalter_nachlesen(self):
        """Stellung aus dem Kern uebernehmen: ein geladener Zwischenstand kann sie umgesetzt
        haben.  Ohne zwei Karten gilt die gemerkte."""
        if self._hardware.get("bildschirm") != "beide":
            return
        try:
            with kern_sperre():
                karte = self.emulator.bildschirm_schalter
        except Exception:
            return
        if karte in ("k7024", "k7023"):
            self._schalter = karte
            self.settings_widget.set_bildschirm_schalter_value(karte)

    def _platte_rueckfrage(self, firmware: str) -> bool:
        """P24: passt die angeschlossene Platte nicht zur neuen WDC-Firmware (bis 4.0 legt das EPROM
        das Laufwerk fest), vor dem Neustart fragen statt still zu trennen.  True = weitermachen."""
        if self.platten_gruppe is None:
            return True
        problem = self.platten_gruppe.passt_nicht_zu(firmware)
        if not problem:
            return True
        return QMessageBox.question(
            self, "WDC-Firmware",
            f"{problem}.\n\nMit dem Wechsel startet die Maschine neu und die Platte wird "
            "getrennt (die Datei bleibt unverändert).  Trotzdem wechseln?",
            QMessageBox.Yes | QMessageBox.No, QMessageBox.No) == QMessageBox.Yes

    def _maschine_erzeugen(self, types: list) -> K1520Emulator:
        """Eine neue Maschine mit Laufwerksschacht *types*, Modell und RAM-Disk.

        Der EINE Ort, an dem die Oberfläche ``K1520Emulator`` anlegt (Start und
        jeder Neuaufbau).  Mit Stand-by wird die Ablage gleich hier geladen
        (:meth:`_raf_laden`) — beim Einschalten noch einmal, denn ``power_on``
        verwirft den Inhalt wie ein Netz-Ein ohne Pufferung.
        """
        kern = self.profil.kern_parameter(self._model, self._hardware, self._schalter)
        if "konfig" in kern:
            # Einzeloptionen (A5120/A5130/K8924): Erweiterungsmodul und Kassette gehoeren ins
            # Woerterbuch, ``em=``/``tape=`` waeren daneben ein Fehler (Entwurf 33 N4).
            kern["konfig"] = {**kern["konfig"], "kassette": bool(self._tape)}
            if self._aup:
                kern["konfig"].update(aup=True, aup_alpha=self._aup_alpha)
                if self._aup_sonder:
                    kern["konfig"]["aup_sonder"] = True
            wert = k3521.konfig_wert(*self._k3521) if self.profil.k3521_wahl else None
            if wert:
                kern["konfig"]["k3521"] = wert
            einzel = {}
        else:
            einzel = {"em": self.profil.modell_em(self._model, self._hardware),
                      "tape": bool(self._tape)}
        snd = [sound.kern_param(self._sound) if self.profil.sound_wahl else None]

        xtp = [self._pm.kern_param(self._xt) if self._platte_moeglich() else None]

        def bauen(gide_param, usb_param, net_param):
            return K1520Emulator(types, **{self._platte_art or "xt": xtp[0]}, machine=self.profil.modell_maschine(self._model),
                                 raf=raf.core_param(self._raf) if self.profil.raf_wahl else None,
                                 ramfloppy=raf.ramfloppy_param(self._raf) if self.profil.raf_wahl else None,
                                 ptape=bool(self._ptape), gide=gide_param, usb=usb_param, net=net_param,
                                 sound=snd[0], **einzel, **kern)

        self._xt_fehler = ""
        if xtp[0] is not None:
            merk, snd[0] = snd[0], None          # ein Fehler der SOUND-Karte ist keiner des Adapters
            xtp[0] = self._xt_probe(bauen, xtp)
            snd[0] = merk
        self._sound_fehler = ""
        if snd[0] is not None:
            # Die SOUND-Karte allein probebauen: scheitert sie (Basis belegt u. a.), faellt sie mit dem
            # Grund weg, die Maschine laeuft ohne sie -- statt dass die Fehlerrueckfaelle der drei
            # anderen Karten ihretwegen alle verwerfen.
            try:
                bauen(None, None, None)
            except ValueError as e:
                self._sound_fehler = f"Soundkarte nicht gesteckt: {e}"
                self._sound = {**self._sound, "enabled": False}
                snd[0] = None
                self.statusBar().showMessage(self._sound_fehler, 10000)
        emu = self._karten_bauen(bauen)
        # Die Tastatur hat ihren eigenen Quarz — bei 10 × Rechnertakt darf sie
        # nicht zehnmal so frueh wiederholen (core/peripherals/tasten_uhr.h).
        emu.set_key_repeat_realtime(True)
        # Frisch = noch nie eingeschaltet: die RAF traegt die Ablage selbst oder gar
        # nichts (_raf_sichern schreibt dann nicht).
        self._raf_frisch = True
        self._raf_laden(emu)
        self._k3521_binden(emu)
        self._ton_anwenden(emu)
        return emu

    def _platte_moeglich(self) -> bool:
        """Nimmt das gewaehlte Modell den Adapter ueberhaupt?  (Die K8915 V2 nicht.)"""
        if self._platte_art == "hdc":
            return self.profil.modell_maschine(self._model) == "k8915"
        return bool(self._platte_art)

    def _pk(self, name: str):
        """Kernmethode der Festplatte: ``xt_*`` bzw. ``hdc_*``."""
        return getattr(self.emulator, f"{self._platte_art}_{name}")

    def _xt_probe(self, bauen, xtp):
        """Den XT-Adapter allein probebauen (wie die SOUND-Karte): ohne Abbild, dann ohne Karte."""
        grund = ""
        for i, p in enumerate((xtp[0], {**xtp[0], "abbild": ""})):
            xtp[0] = p
            try:
                bauen(None, None, None)
            except ValueError as e:
                grund = grund or str(e)
                continue
            if i:
                self._xt_fehler = f"Plattenabbild nicht eingelegt: {grund}"
                self.statusBar().showMessage(self._xt_fehler, 10000)
            return p
        self._xt_fehler = f"{self._pm.NAME} nicht gesteckt: {grund}"
        self._xt = {**self._xt, "enabled": False}
        self.statusBar().showMessage(self._xt_fehler, 10000)
        xtp[0] = None
        return None

    def _xt_gesteckt(self) -> bool:
        return bool(self._platte_art and self._pk("installed")())

    def _xt_zeigen(self) -> None:
        """Zeile in den Einstellungen und Plattenkasten an Zustand und Maschine angleichen."""
        if not self._platte_art:
            return
        g = self._xt_gesteckt()
        self.settings_widget.set_xt_value(self._xt, self._xt_fehler)
        self.xt_platte.set_zustand(self._xt["image"], self._xt["schreibschutz"], g, self._xt_fehler if g else "")
        self.xt_platte.setVisible(g)

    def _xt_abbild_freigeben(self) -> str:
        """Platte der laufenden Maschine trennen (schreibt sofort zurueck, Sperre frei); liefert den Pfad."""
        if not self._xt_gesteckt():
            return ""
        pfad = self._pk("image_path")()
        if pfad:
            self._pk("image_eject")()
        return pfad

    def _on_xt_changed(self, teil: dict):
        neu = {**self._xt, **dict(teil)}
        if neu == self._xt:
            return
        if not self._eprom_rueckfrage(f"Wechsel: {self._pm.NAME}"):
            self._xt_zeigen()
            return
        self._xt = neu
        self._apply_drive_types(self._drive_types, cold_restart=True)
        self._schedule_autosave()

    def _xt_abbild_wirken(self) -> bool:
        pfad = self._xt["image"]
        ok = bool(self._pk("image_mount")(pfad) if pfad else self._pk("image_eject")())
        self._xt_fehler = "" if ok else f"Plattenabbild: {self._pk('error')()}"
        if not ok:
            self._xt = {**self._xt, "image": self._pk("image_path")()}
        self._xt_zeigen()
        self._update_xt()
        return ok

    def _on_xt_abbild_gewaehlt(self, pfad: str):
        if pfad == self._xt["image"] or not self._xt_gesteckt():
            return
        self._xt = {**self._xt, "image": pfad}
        self._xt_abbild_wirken()
        self._schedule_autosave()

    def _on_xt_platte_neu(self, pfad: str, zylinder: int) -> bool:
        """„Neue Platte“: unformatiertes Abbild anlegen (nie ueber eine Datei) und einlegen."""
        if not self._xt_gesteckt():
            return False
        try:
            os.makedirs(os.path.dirname(pfad) or ".", exist_ok=True)
            fehler = ""
            extra = (self.xt_platte.formatiert,) if self._platte_art == "hdc" else ()
            if not self._pk("image_create")(pfad, zylinder, *extra):
                fehler = self._pk("error")()
        except OSError as e:
            fehler = str(e)
        if fehler:
            self._xt_fehler = f"Plattenabbild nicht angelegt: {fehler}"
            self._xt_zeigen()
            return False
        self._xt = {**self._xt, "image": pfad}
        ok = self._xt_abbild_wirken()
        self._schedule_autosave()
        return ok

    def _on_xt_schreibschutz(self, an: bool):
        self._xt = {**self._xt, "schreibschutz": bool(an)}
        if self._xt_gesteckt():
            self._pk("set_write_protect")(an)
        self._schedule_autosave()

    def _update_xt(self) -> None:
        """Leuchte „HD“ (folgt dem ZUGRIFF)."""
        sb = self.status_widget.xt
        st = self._pk("status")() if self._xt_gesteckt() else None
        if st is None:
            sb.zeige(False, status_bar.LEER)
            return
        summe = st["kommandos"] + st["gelesen"] + st["geschrieben"]
        aktiv = self._xt_zaehler is not None and summe != self._xt_zaehler
        self._xt_zaehler = summe
        belegt = bool(st["abbild_vorhanden"])
        tipp = [self._pm.STATUS_TITEL,
                f"Abbild: {os.path.basename(self._pk('image_path')())}" if belegt
                else "keine Platte eingelegt"]
        sb.zeige(True, status_bar.ZUGRIFF if aktiv else status_bar.BELEGT if belegt else status_bar.LEER,
                 "\n".join(tipp))

    def _gide_kern_zustand(self):
        """Was am Kern haengt (Neuaufbau noetig bei Aenderung): Karte, Basis, RTC -- nicht das Abbild."""
        if not self.profil.erweiterungskarten or not self._gide["enabled"]:
            return None
        return (self._gide["basis"], self._gide["rtc"], self._gide["rtc_versatz"])

    def _karten_kern_zustand(self):
        """Was an den Steckkarten am Kern haengt (Neuaufbau noetig bei Aenderung) -- GIDE, USB, Netz."""
        # nur die Basis: Takt, Chip, Kanaele, Tiefpass und Kaskade wirken live (sound_umstellen), kein Neuaufbau
        snd = (int(self._sound["basis"]),) if (self.profil.sound_wahl and self._sound["enabled"]) else None
        if not self.profil.erweiterungskarten:
            return snd
        u = (self._usb["basis"],) if self._usb["enabled"] else None
        n = (self._net["basis"], self._net["nur_loopback"]) if self._net["enabled"] else None
        return (self._gide_kern_zustand(), u, n, snd)

    def _karten_bauen(self, bauen):
        """Maschine mit den gesteckten Karten GIDE, USB und Netz bauen -- ein Fehler des Kerns stuerzt NICHT ab.

        ``bauen(gide, usb, net)`` legt die Maschine an.  Scheitert der Bau mit allen Karten, faellt JEDE Karte
        fuer sich zurueck: sie wird der Reihe nach zu den schon angenommenen hinzugenommen, zuerst voll
        (GIDE mit Abbild, USB mit Stick-Ordner), dann ohne Abbild bzw. Stick (Karte bleibt, Fehlertext), zuletzt
        gar nicht (Basis belegt u. a.; der Haken faellt, der Grund steht unter der Gruppe der Karte).  Scheitert
        auch der Bau mit den angenommenen Karten, war es keine Karte: der Fehler geht unveraendert weiter und
        der Zustand bleibt unangetastet.  Der Besitzer des Konflikts steht im Kernfehlertext.
        """
        self._gide_fehler = self._usb_fehler = self._net_fehler = ""
        if not self.profil.erweiterungskarten:
            return bauen(None, None, None)
        param = {"gide": gide.kern_param(self._gide, self.profil.programm),
                 "usb": usb.kern_param(self._usb), "net": netz.kern_param(self._net)}
        vorab = ""
        if param["usb"]:
            try:                                  # der Stick-Ordner wird bei Bedarf angelegt
                os.makedirs(param["usb"]["ordner"], exist_ok=True)
            except OSError as e:
                vorab = f"Stick-Ordner nicht angelegt: {e}"
                param["usb"] = {**param["usb"], "ordner": ""}
        if not any(param.values()):
            return bauen(None, None, None)
        try:
            emu = bauen(param["gide"], param["usb"], param["net"])
            self._usb_fehler = vorab
            return emu
        except ValueError:
            pass
        # (Schluessel, Titel, Rueckfall ohne Zubehoer, Meldung dazu)
        kandidaten = {}
        for k, titel, zubehoer, text in (("gide", "GIDE", "abbild", "Plattenabbild nicht eingelegt"),
                                         ("usb", "USB-Karte", "ordner", "Stick nicht eingelegt"),
                                         ("net", "Netzwerkkarte", None, "")):
            p = param[k]
            if not p:
                continue
            liste = [(p, "")]
            if zubehoer and p[zubehoer]:
                liste.append(({**p, zubehoer: ""}, text))
            kandidaten[k] = (titel, liste)
        angenommen = {"gide": None, "usb": None, "net": None}
        gruende, hinweise = {}, {}
        emu = None
        for k, (titel, liste) in kandidaten.items():
            grund = ""
            for p, text in liste:
                emu = None                        # die Probe davor freigeben (Abbild-Sperre!)
                try:
                    emu = bauen(*[p if x == k else angenommen[x] for x in ("gide", "usb", "net")])
                except ValueError as e:
                    grund = grund or str(e)
                    continue
                angenommen[k] = p
                if text:
                    hinweise[k] = f"{text}: {grund}"
                break
            else:
                gruende[k] = f"{titel} nicht gesteckt: {grund}"
        if emu is None:
            emu = bauen(angenommen["gide"], angenommen["usb"], angenommen["net"])   # scheitert er: keine Karte
        fehler = {**hinweise, **gruende}
        if vorab and "usb" not in fehler:
            fehler["usb"] = vorab
        for k, text in gruende.items():
            if k == "gide":
                self._gide = {**self._gide, "enabled": False}
            elif k == "usb":
                self._usb = {**self._usb, "enabled": False}
            else:
                self._net = {**self._net, "enabled": False}
            print(f"[{k}] {text}")
        self._gide_fehler = fehler.get("gide", "")
        self._usb_fehler = fehler.get("usb", "")
        self._net_fehler = fehler.get("net", "")
        if fehler:
            self.statusBar().showMessage(next(iter(fehler.values())), 10000)
        return emu

    def _gide_abbild_freigeben(self) -> str:
        """Plattenabbild der laufenden Maschine auswerfen (Kern schreibt sofort zurueck, Sperre frei).

        Returns:
            Den Pfad, der eingelegt war (``""`` = keiner oder keine Karte).
        """
        if not self._gide_gesteckt():
            return ""
        pfad = self.emulator.gide_image_path()
        if pfad:
            self.emulator.gide_image_eject()
        return pfad

    def _gide_gesteckt(self) -> bool:
        return bool(self.profil.erweiterungskarten and self.emulator.gide_installed())

    def _gide_anzeigen(self) -> None:
        """Gruppe und Statuszeile an die laufende Maschine angleichen (nach jedem Neuaufbau)."""
        if not self.profil.erweiterungskarten:
            return
        gesteckt = self._gide_gesteckt()
        self._gide_zeigen(self._gide, self._gide_fehler, gesteckt)
        self._gide_zaehler = None
        self._update_gide()

    def _karten_anzeigen(self) -> None:
        """Alle drei Gruppen und die Leuchten an die laufende Maschine angleichen (nach jedem Neuaufbau)."""
        if not self.profil.erweiterungskarten:
            return
        self._gide_anzeigen()
        self.settings_widget.set_usb_value(self._usb, self._usb_fehler, self._usb_gesteckt(), self._usb_stick())
        self.settings_widget.set_net_value(self._net, self._net_fehler, self._net_gesteckt())
        self._karten_basen_beschriften()
        self._usb_zaehler = self._net_zaehler = None
        self._update_usb()
        self._update_net()

    def _karten_basen_beschriften(self) -> None:
        """Auswahlfelder der Basis: Besitzer aus dem KERN (``io_owner``), Kollisionen mit den anderen im
        Dialog gewaehlten Karten aus :mod:`app.kartenwahl`."""
        if not self.profil.erweiterungskarten:
            return
        self._sound_basis_beschriften()
        gewaehlt = {"gide": self._gide, "usb": self._usb, "net": self._net}
        gruppen = {"gide": self.settings_widget.gide_gruppe, "usb": self.settings_widget.usb_gruppe,
                   "net": self.settings_widget.netz_gruppe}
        for k, art in kartenwahl.ARTEN.items():
            andere = {x: int(z["basis"]) for x, z in gewaehlt.items() if x != k and z["enabled"]}
            gruppen[k].set_basen(kartenwahl.eintraege(art, self.emulator.io_owner, andere))

    def _sound_basis_beschriften(self) -> None:
        """Auswahlfeld der Basis der SOUND-Karte: Besitzer aus dem Kern, Kollisionen mit den im Dialog
        gewaehlten Erweiterungskarten aus :mod:`app.kartenwahl`."""
        if not self.profil.sound_wahl:
            return
        andere = {}
        if self.profil.erweiterungskarten:
            andere = {k: int(z["basis"]) for k, z in
                      (("gide", self._gide), ("usb", self._usb), ("net", self._net)) if z["enabled"]}
        self.settings_widget.sound_gruppe.set_basen(
            kartenwahl.eintraege(kartenwahl.SOUND, self.emulator.io_owner, andere))

    def _sound_anzeigen(self) -> None:
        """Gruppe, Aktionen und Statuszeile an die laufende Maschine angleichen (nach jedem Neuaufbau)."""
        if not self.profil.sound_wahl:
            return
        self.settings_widget.set_sound_value(self._sound, self._sound_fehler, self._sound_gesteckt())
        self._sound_basis_beschriften()
        self._ton_aktionen_setzen()
        self._update_ton()

    def _karten_basis_nachziehen(self, modell_alt: str) -> None:
        """Nach einem Modellwechsel: eine Basis, die noch die Vorauswahl des alten Modells ist, folgt der
        des neuen (K8915 V3 -> V2: USB 84H -> 8CH).  Eine vom Anwender gewaehlte bleibt."""
        for schl, z in (("usb", self._usb), ("net", self._net), ("sound", self._sound)):
            if z["basis"] == self.profil.karten_vorauswahl(schl, modell_alt):
                z["basis"] = self.profil.karten_vorauswahl(schl, self._model)

    def _gide_zeigen(self, zustand: dict, fehler: str = "", gesteckt=None) -> None:
        """Kasten „IDE-Platte & Uhr“ (Karte, Basis, Uhr) und den Plattenkasten im Reiter Laufwerke setzen.

        Der Plattenkasten ist nur bei WIRKLICH gesteckter Karte sichtbar; Fehlertexte des Kerns stehen im
        Kartenkasten, bei gesteckter Karte (dann betreffen sie das Abbild) auch beim Plattenkasten."""
        self.settings_widget.set_gide_value(zustand, fehler, gesteckt)
        if getattr(self, "gide_platte", None) is None:
            return
        g = self._gide_gesteckt() if gesteckt is None else bool(gesteckt)
        self.gide_platte.set_zustand(zustand.get("image", ""), g, fehler if g else "")
        self.gide_platte.setVisible(g)

    def _on_gide_changed(self, teil: dict):
        """Eingaben der GIDE-Kasten (Teil-Zustand): Karte/Basis/RTC/Versatz bauen die Maschine neu.

        Das Plattenabbild kommt NICHT hierher, sondern aus dem Plattenkasten (:meth:`_on_gide_abbild_gewaehlt`)."""
        alt = self._gide
        neu = {**alt, **dict(teil)}
        if neu == alt:
            return
        kern_alt = (alt["enabled"], alt["basis"], alt["rtc"], alt["rtc_versatz"])
        kern_neu = (neu["enabled"], neu["basis"], neu["rtc"], neu["rtc_versatz"])
        if kern_neu != kern_alt and (neu["enabled"] or alt["enabled"]):
            if not self._eprom_rueckfrage("Wechsel der GIDE-Karte"):
                self._gide_zeigen(alt, self._gide_fehler, self._gide_gesteckt())
                return
            self._gide = neu
            self._apply_drive_types(self._drive_types, cold_restart=True)
            self._schedule_autosave()
            return
        self._gide = neu
        self._karten_basen_beschriften()
        self._schedule_autosave()

    def _on_gide_abbild_gewaehlt(self, pfad: str):
        """Plattenkasten: Abbild einlegen (``pfad``) bzw. auswerfen (``""``) -- wirkt sofort am Kern."""
        if pfad == self._gide["image"]:
            return
        self._gide = {**self._gide, "image": pfad}
        if self._gide_gesteckt():
            self._gide_abbild_wirken()
        self._schedule_autosave()

    def _usb_gesteckt(self) -> bool:
        return bool(self.profil.erweiterungskarten and self.emulator.usb_installed())

    def _usb_stick(self) -> bool:
        """Steckt in der laufenden Karte ein Stick?"""
        st = self.emulator.usb_status() if self._usb_gesteckt() else None
        return bool(st and st["stick_vorhanden"])

    def _net_gesteckt(self) -> bool:
        return bool(self.profil.erweiterungskarten and self.emulator.net_installed())

    def _on_usb_changed(self, neu: dict):
        """Eingaben der USB-Gruppe: Karte/Basis bauen die Maschine neu; Stick-Ordner und Schreibschutz
        wirken sofort (der Stick wird neu gesteckt), wie ein anderer Stick am echten Rechner."""
        neu = dict(neu)
        alt = self._usb
        if neu == alt:
            return
        if (neu["enabled"], neu["basis"]) != (alt["enabled"], alt["basis"]) and (neu["enabled"] or alt["enabled"]):
            if not self._eprom_rueckfrage("Wechsel der USB-Karte"):
                self.settings_widget.set_usb_value(alt, self._usb_fehler, self._usb_gesteckt(), self._usb_stick())
                return
            self._usb = neu
            self._apply_drive_types(self._drive_types, cold_restart=True)
            self._schedule_autosave()
            return
        self._usb = neu
        self._karten_basen_beschriften()
        if self._usb_gesteckt() and self._usb_stick() and (
                neu["ordner"] != alt["ordner"] or neu["schreibgeschuetzt"] != alt["schreibgeschuetzt"]):
            self._usb_stick_wirken(True)
        self._schedule_autosave()

    def _on_usb_stick(self, stecken: bool):
        """„Stick entfernen/stecken“: wirkt sofort."""
        if self._usb_gesteckt():
            self._usb_stick_wirken(stecken)

    def _usb_stick_wirken(self, stecken: bool) -> bool:
        if stecken:
            ordner = usb.ordner_wirksam(self._usb)
            try:
                os.makedirs(ordner, exist_ok=True)
            except OSError as e:
                self._usb_fehler = f"Stick-Ordner nicht angelegt: {e}"
                ok = False
            else:
                ok = bool(self.emulator.usb_stick_insert(ordner, self._usb["schreibgeschuetzt"]))
                self._usb_fehler = "" if ok else f"Stick nicht eingelegt: {self.emulator.usb_error()}"
        else:
            ok = bool(self.emulator.usb_stick_remove())
            self._usb_fehler = "" if ok else f"Stick nicht entfernt: {self.emulator.usb_error()}"
        self.settings_widget.set_usb_value(self._usb, self._usb_fehler, True, self._usb_stick())
        self._update_usb()
        return ok

    def _on_net_changed(self, neu: dict):
        """Eingaben der Netz-Gruppe: Karte/Basis/Loopback bauen die Maschine neu, das Kabel wirkt sofort."""
        neu = dict(neu)
        alt = self._net
        if neu == alt:
            return
        kern = ("enabled", "basis", "nur_loopback")
        if any(neu[k] != alt[k] for k in kern) and (neu["enabled"] or alt["enabled"]):
            if not self._eprom_rueckfrage("Wechsel der Netzwerkkarte"):
                self.settings_widget.set_net_value(alt, self._net_fehler, self._net_gesteckt())
                return
            self._net = neu
            self._apply_drive_types(self._drive_types, cold_restart=True)
            self._schedule_autosave()
            return
        self._net = neu
        self._karten_basen_beschriften()
        if neu["link"] != alt["link"] and self._net_gesteckt():
            self.emulator.net_set_link(neu["link"])
            self._update_net()
        self._schedule_autosave()

    def _gide_abbild_wirken(self) -> bool:
        """Das gewaehlte Abbild in die gesteckte Karte legen bzw. auswerfen (sofort, Kern schreibt zurueck)."""
        pfad = self._gide["image"]
        if pfad:
            ok = bool(self.emulator.gide_image_mount(pfad))
        else:
            ok = bool(self.emulator.gide_image_eject())
        self._gide_fehler = "" if ok else f"Plattenabbild: {self.emulator.gide_error()}"
        if not ok:
            # Im Kern liegt weiter das alte; die Gruppe zeigt, was wirklich liegt.
            self._gide = {**self._gide, "image": self.emulator.gide_image_path()}
        self._gide_zeigen(self._gide, self._gide_fehler, True)
        self._update_gide()
        return ok

    def _on_gide_platte_neu(self, pfad: str, mbyte: int) -> bool:
        """„Neue Platte": Abbild anlegen (nie ueber eine vorhandene Datei) und einlegen."""
        if not self._gide_gesteckt():
            return False
        try:
            os.makedirs(os.path.dirname(pfad) or ".", exist_ok=True)
        except OSError as e:
            self._gide_fehler = f"Plattenabbild nicht angelegt: {e}"
            self._gide_zeigen(self._gide, self._gide_fehler, True)
            return False
        if not self.emulator.gide_image_create(pfad, mbyte):
            self._gide_fehler = f"Plattenabbild nicht angelegt: {self.emulator.gide_error()}"
            self._gide_zeigen(self._gide, self._gide_fehler, True)
            return False
        self._gide = {**self._gide, "image": pfad}
        self._gide_abbild_wirken()
        self._schedule_autosave()
        return not self._gide_fehler

    def _update_gide(self) -> None:
        """Leuchte „IDE" (folgt dem ZUGRIFF, 120-ms-Takt) und Uhranzeige."""
        sb = self.status_widget
        if not self._gide_gesteckt():
            sb.ide.zeige(False, status_bar.LEER)
            return
        st = self.emulator.gide_status()
        if st is None:
            sb.ide.zeige(False, status_bar.LEER)
            return
        summe = st["daten_lesen"] + st["daten_schreiben"] + st["taskfile"] + st["befehle"]
        aktiv = self._gide_zaehler is not None and summe != self._gide_zaehler
        self._gide_zaehler = summe
        belegt = bool(st["abbild_vorhanden"])
        tipp = [f"IDE-Platte (GIDE), E/A-Basis {gide.basis_text(st['basis'])}"]
        tipp.append(f"Abbild: {os.path.basename(self.emulator.gide_image_path())}" if belegt
                    else "kein Plattenabbild eingelegt")
        sb.ide.zeige(True, status_bar.ZUGRIFF if aktiv else status_bar.BELEGT if belegt
                     else status_bar.LEER, "\n".join(tipp))

    def _update_usb(self) -> None:
        """Leuchte „USB“ (folgt dem ZUGRIFF): gefuellt = Stick steckt, rot = eben angesprochen, Ring = kein Stick."""
        sb = self.status_widget.usb
        st = self.emulator.usb_status() if self._usb_gesteckt() else None
        if st is None:
            sb.zeige(False, status_bar.LEER)
            return
        summe = st["gelesen"] + st["geschrieben"] + st["resets"]
        aktiv = self._usb_zaehler is not None and summe != self._usb_zaehler
        self._usb_zaehler = summe
        belegt = bool(st["stick_vorhanden"])
        tipp = [f"USB-Karte (GUN/VDIP1), E/A-Basis {gide.basis_text(st['basis'])}"]
        tipp.append(f"Stick-Ordner: {usb.ordner_wirksam(self._usb)}" if belegt else "kein Stick gesteckt")
        sb.zeige(True, status_bar.ZUGRIFF if aktiv else status_bar.BELEGT if belegt else status_bar.LEER,
                 "\n".join(tipp))

    def _update_net(self) -> None:
        """Leuchte „NET“ (folgt dem ZUGRIFF): gefuellt = Kabel verbunden, rot = Verkehr, Ring = Kabel ab."""
        sb = self.status_widget.net
        st = self.emulator.net_status() if self._net_gesteckt() else None
        if st is None:
            sb.zeige(False, status_bar.LEER)
            self.settings_widget.netz_gruppe.set_zaehler("")
            return
        summe = st["kommandos"] + st["bytes_zur_karte"] + st["bytes_zum_gast"]
        aktiv = self._net_zaehler is not None and summe != self._net_zaehler
        self._net_zaehler = summe
        belegt = bool(self._net["link"])
        tipp = [f"Netzwerkkarte (KCNet/W5100), E/A-Basis {gide.basis_text(st['basis'])}",
                "nur lokal (Loopback)" if self._net["nur_loopback"] else "Zugang zum echten Netz",
                "Kabel verbunden" if belegt else "Kabel abgezogen"]
        sb.zeige(True, status_bar.ZUGRIFF if aktiv else status_bar.BELEGT if belegt else status_bar.LEER,
                 "\n".join(tipp))
        self.settings_widget.netz_gruppe.set_zaehler(
            f"{st['kommandos']} Kommandos ({st['fehlerkommandos']} Fehler), "
            f"{st['bytes_zur_karte']} Byte zur Karte, {st['bytes_zum_gast']} Byte zum Rechner")

    # ── SOUND-Karte K1520 (Entwurf 51, AP S8) ────────────────────────────────

    def _sound_gesteckt(self) -> bool:
        return bool(self.profil.sound_wahl and self.emulator.sound_present())

    def _on_sound_changed(self, neu: dict):
        """Eingaben der Soundkarten-Gruppe: Stecken/Ziehen und Basis bauen die Maschine neu auf, alles andere
        (Takt, Quarz, Chip, Kanaele, Tiefpass, Kaskade) wirkt sofort an der laufenden Maschine."""
        neu = dict(neu)
        alt = self._sound
        if neu == alt:
            return
        if (neu["enabled"] and alt["enabled"] and neu["basis"] == alt["basis"] and self._sound_gesteckt()):
            param = sound.kern_param(neu)
            param.pop("basis")
            try:
                self.emulator.sound_umstellen(**param)
            except ValueError as e:
                self._sound_fehler = f"Soundkarte nicht umstellbar: {e}"
                self.settings_widget.set_sound_value(alt, self._sound_fehler, True)
                return
            self._sound_fehler = ""
            self._sound = neu
            self.settings_widget.set_sound_value(neu, "", True)
            self._schedule_autosave()
            return
        if neu["enabled"] or alt["enabled"]:
            if not self._eprom_rueckfrage("Wechsel der Soundkarte"):
                self.settings_widget.set_sound_value(alt, self._sound_fehler, self._sound_gesteckt())
                return
            self._sound = neu
            self._apply_drive_types(self._drive_types, cold_restart=True)
            self._schedule_autosave()
            return
        self._sound = neu                      # beide aus: nur die gemerkte Wahl aendert sich
        self._sound_basis_beschriften()
        self._schedule_autosave()

    def _ton_anwenden(self, emu) -> None:
        """Lautstaerke, Stumm und Echtzeit an die Maschine *emu* geben und die Wirtsausgabe starten.  Aufruf nach jedem
        Neuaufbau und bei Aenderungen.  Auch OHNE Soundkarte: der Kern spielt dort die Klingel (P8000-Terminal,
        K8915/MC80-Summer, Hupe der K7633) leise selbst (K1520Machine::klingelNachRun, 25 % Spitze) - Lautstaerke und
        Stumm gehoeren dann nicht dem Anwender (die Aktionen gibt es nur mit Karte)."""
        try:
            with kern_sperre():
                karte = bool(self.profil.sound_wahl and emu.sound_present())
                emu.audio_lautstaerke(self._lautstaerke / 100.0 if karte else 1.0)
                emu.audio_stumm(bool(self._ton_stumm) if karte else False)
                emu.audio_tempo(self._ton_tempo())
                emu.audio_start()
        except Exception as e:           # kein Ton darf die Maschine nicht kosten
            print(f"[sound] {e}")

    def _ton_tempo(self) -> float:
        """Faktor fuer die Tonstrecke: hoerbar bei jedem Faktor > 0 (der AY laeuft in echter Zeit), 0 = unbegrenzt."""
        return max(0.0, float(getattr(self, "speed_factor", 1.0)))

    def _ton_echtzeit_melden(self) -> None:
        """Beim Tempowechsel dem Kern den Faktor melden."""
        try:
            with kern_sperre():   # auch ohne Karte: die Klingel des Kerns spielt nur in Echtzeit
                self.emulator.audio_tempo(self._ton_tempo())
        except Exception as e:
            print(f"[sound] {e}")

    def _ton_aktionen_setzen(self) -> None:
        """Haken von „Ton stumm" nachfuehren (ohne Signal) und die Tonaktionen nur mit Karte freigeben."""
        a = getattr(self, "act_ton_stumm", None)
        if a is None:
            return
        gesteckt = self._sound_gesteckt()
        a.blockSignals(True)
        a.setChecked(bool(self._ton_stumm))
        a.blockSignals(False)
        grund = "" if gesteckt else "  (Nur mit gesteckter Soundkarte: Einstellungen ▸ Allgemein ▸ Soundkarte)"
        for n in ("ton_stumm", "ton_lautstaerke", "ton_mitschnitt"):
            x = getattr(self, f"act_{n}")
            x.setEnabled(gesteckt)
            if not hasattr(x, "_tipp_basis"):
                x._tipp_basis = x.toolTip()
            x.setToolTip(x._tipp_basis + grund)
        self.act_ton_mitschnitt.setText("Ton Mitschnitt &beenden" if self._wav_aktiv
                                        else "Ton &mitschneiden…")

    def _on_ton_stumm(self, an: bool):
        """Menü *Maschine ▸ Ton stumm* (rastend)."""
        self._ton_stumm = bool(an)
        try:
            if self._sound_gesteckt():
                with kern_sperre():
                    self.emulator.audio_stumm(self._ton_stumm)
        except Exception as e:
            print(f"[sound] {e}")
        self._update_ton()
        self._schedule_autosave()

    def _lautstaerke_setzen(self, prozent: int) -> None:
        """Lautstaerke 0–100 % setzen, an den Kern geben und merken."""
        self._lautstaerke = max(0, min(100, int(prozent)))
        try:
            if self._sound_gesteckt():
                with kern_sperre():
                    self.emulator.audio_lautstaerke(self._lautstaerke / 100.0)
        except Exception as e:
            print(f"[sound] {e}")
        self._schedule_autosave()

    def _lautstaerke_dialog(self):
        """Menü *Maschine ▸ Lautstärke…*: kleiner Regler, wirkt beim Ziehen sofort; Abbrechen stellt zurueck."""
        alt = self._lautstaerke
        dlg = QDialog(self)
        dlg.setWindowTitle("Lautstärke")
        lay = QVBoxLayout(dlg)
        wert = QLabel(f"{alt} %", dlg)
        regler = QSlider(Qt.Horizontal, dlg)
        regler.setRange(0, 100)
        regler.setValue(alt)
        regler.setMinimumWidth(260)

        def geaendert(v: int):
            wert.setText(f"{v} %")
            self._lautstaerke_setzen(v)
        regler.valueChanged.connect(geaendert)
        lay.addWidget(regler)
        lay.addWidget(wert, 0, Qt.AlignHCenter)
        knoepfe = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel, dlg)
        knoepfe.accepted.connect(dlg.accept)
        knoepfe.rejected.connect(dlg.reject)
        lay.addWidget(knoepfe)
        if dlg.exec() != QDialog.Accepted:
            self._lautstaerke_setzen(alt)

    def _wav_beenden(self) -> None:
        """Mitschnitt beenden (Maschine wird getauscht oder Aktion gedrueckt)."""
        if not self._wav_aktiv:
            return
        self._wav_aktiv = False
        try:
            with kern_sperre():
                self.emulator.audio_wav_stop()
        except Exception as e:
            print(f"[sound] {e}")

    def _ton_mitschnitt(self):
        """Menü *Maschine ▸ Ton mitschneiden…*: WAV-Datei waehlen und starten; noch einmal = beenden."""
        if self._wav_aktiv:
            self._wav_beenden()
            self.statusBar().showMessage("Tonmitschnitt beendet", 4000)
        elif self._sound_gesteckt():
            start = os.path.join(paths.user_disks_dir(), "ton.wav")
            pfad, _ = QFileDialog.getSaveFileName(self, "Ton mitschneiden", start, "WAV-Datei (*.wav)")
            if pfad:
                if not pfad.lower().endswith(".wav"):
                    pfad += ".wav"
                with kern_sperre():
                    ok = self.emulator.audio_wav_start(pfad)
                if ok:
                    self._wav_aktiv = True
                    self.statusBar().showMessage(f"Tonmitschnitt läuft: {pfad}", 6000)
                else:
                    self.statusBar().showMessage(f"Mitschnitt nicht gestartet: {self.emulator.audio_fehler()}", 8000)
        self._ton_aktionen_setzen()

    def _update_ton(self) -> None:
        """Feld „Ton: …" der Statuszeile (nur mit gesteckter Karte)."""
        feld = self.status_widget.ton
        if not self._sound_gesteckt():
            feld.zeige("", "")
            return
        status = self.emulator.audio_status()
        fehler = self.emulator.audio_fehler()
        tipp = fehler or {
            "aus": "Tonausgabe nicht gestartet",
            "stumm": "Tonausgabe stumm" + ("" if self._ton_stumm else " (kein Gerät oder unbegrenztes Tempo)"),
            "hoerbar": "Tonausgabe läuft (nur bei Takt 1×)",
            "kein_geraet": "kein Ausgabegerät"}.get(status, "")
        feld.zeige(f"Ton: {sound.STATUS_TEXT.get(status, status)}", tipp)

    def _gide_rtc_aktiv(self) -> bool:
        """Steckt eine GIDE MIT Uhr in der laufenden Maschine?"""
        return bool(self._gide_gesteckt() and self._gide.get("rtc"))

    def _gide_rtc_versatz(self) -> int:
        return rtc.versatz_jahre(self._gide.get("rtc_versatz"))

    def _gide_rtc_zeit(self) -> int:
        """Uhr der GIDE-Karte, gastsichtig (UTC, mit Versatz); -1 = keine Uhr.

        Eingeschaltet: der Stand der laufenden Karte.  Ausgeschaltet: die Zeit, mit der sie jetzt starten
        wuerde (Startregel des Kerns aus der Batteriedatei) -- wie bei der P8000-Uhr."""
        if not self._gide_rtc_aktiv():
            return -1
        try:
            if self._emu_started and self.act_power.isChecked():
                with kern_sperre():
                    t = self.emulator.gide_rtc_zeit()
                return -1 if t is None else int(t)
            return int(K1520Emulator.gide_rtc_startzeit(
                gide.batterie_pfad(self.profil.programm), self._gide_rtc_versatz(), rtc.UTC))
        except Exception:
            return -1

    def _update_gide_uhr(self) -> None:
        """Uhr der GIDE: Anzeige im Kasten (Gastzeit und Wirtszeit) und Feld „RTC:“ der Statuszeile."""
        if getattr(self, "status_widget", None) is None or getattr(self, "settings_widget", None) is None:
            return
        t = self._gide_rtc_zeit()
        text = rtc.anzeige(t) if t >= 0 else ""
        self.settings_widget.gide_rtc_gruppe.set_anzeige(
            text, rtc.anzeige(rtc.wirtszeit_kodiert()) if t >= 0 else "")
        tipp = ("Die Zeit, die das Gastsystem von der Uhr der GIDE liest (UTC, mit Zeitversatz).  "
                "Die Uhr läuft in Maschinenzeit." if t >= 0 else "")
        if t >= 0 and not (self._emu_started and self.act_power.isChecked()):
            tipp = "Maschine aus: die Zeit, mit der sie jetzt starten würde."
        self.status_widget.set_rtc(f"RTC: {text}" if t >= 0 else "", tipp)

    def _on_gide_rtc_stellen(self):
        """„Uhr nach Wirtszeit stellen“ am Kasten der GIDE: UTC der PC-Uhr, der Versatz wirkt wie beim Lesen.

        Springt die Gastzeit zurueck, vorher fragen (Zeitstempel aus der Zukunft, wie bei der P8000)."""
        if not self._gide_rtc_aktiv():
            return
        jetzt = rtc.wirtszeit_kodiert()
        alt = self._gide_rtc_zeit()
        neu = rtc.um_jahre(jetzt, self._gide_rtc_versatz())
        if alt >= 0 and neu < alt - 60:
            antwort = QMessageBox.question(
                self, "Uhr stellen",
                f"Die Uhr der GIDE geht von {rtc.anzeige(alt)} auf {rtc.anzeige(neu)} zurück.\n\n"
                "Dateien, die das Gastsystem schon mit der späteren Zeit angelegt hat, tragen dann "
                "einen Zeitstempel aus der Zukunft.\n\nTrotzdem zurückstellen?",
                QMessageBox.Yes | QMessageBox.No, QMessageBox.No)
            if antwort != QMessageBox.Yes:
                return
        try:
            with kern_sperre():
                ok = bool(self.emulator.gide_rtc_stellen(jetzt))
        except Exception:
            ok = False
        self.statusBar().showMessage(
            "Uhr nach Wirtszeit gestellt." if ok else "Die Uhr konnte nicht gestellt werden.", 4000)
        self._update_gide_uhr()

    def _k3521_binden(self, emu) -> None:
        """Ablagedatei je K3521-Karte binden (Inhalt dauerhaft, Entwurf 33 N10h).  Ein Fehler
        (falsche Dateigroesse) laesst die Karte im Speicher und meldet sich in der Statuszeile."""
        for n in range(int(getattr(emu, "k3521_anzahl", 0))):
            try:
                emu.k3521_datei_n(n, k3521.ablage_pfad(self.profil.programm, n))
            except ValueError as e:
                self.statusBar().showMessage(f"K3521 Karte {n + 1}: {e}", 10000)

    # ── RAM-Disk RAF: Auswahl und Stand-by (doc/design/22_raf512.md §7) ──────

    def _raf_variante(self, emu) -> str:
        """Gesteckte RAM-Disk von *emu*: RAF- oder RAM-Floppy-Schlüssel, ``""`` = keine."""
        return (emu.ramfloppy_variant or emu.raf_variant) if emu is not None else ""

    def _raf_ablage(self, emu=None) -> str:
        """Stand-by-Ablage dieses Programms (`app/raf.py::ablage_pfad`)."""
        emu = emu if emu is not None else getattr(self, "emulator", None)
        return raf.ablage_pfad(self.profil.programm, self._raf_variante(emu))

    def _raf_standby_wirkt(self, emu=None) -> bool:
        emu = emu if emu is not None else getattr(self, "emulator", None)
        return bool(self._raf_standby and raf.standby_moeglich(self._raf_variante(emu)))

    def _raf_laden(self, emu=None) -> bool:
        """Stand-by: die Ablage in die RAM-Disk von *emu* laden.

        Keine Datei ist kein Fehler (erster Start).  Passt ihre Größe nicht zum
        gewählten Typ, wird sie NICHT geladen — Hinweis in der Statuszeile, kein
        Meldungsfenster —, und das nächste Schreiben ersetzt sie.
        """
        emu = emu if emu is not None else self.emulator
        if not self._raf_standby_wirkt(emu):
            return False
        pfad = self._raf_ablage(emu)
        if not os.path.isfile(pfad):
            return False
        if (emu.ramfloppy_load if emu.ramfloppy_variant else emu.raf_load)(pfad):
            return True
        groesse = os.path.getsize(pfad)
        self._raf_hinweis = (f"RAM-Disk: die gesicherte Ablage ({groesse} Byte) passt "
                             f"nicht zu {self._raf_variante(emu).upper()} — nicht geladen, "
                             f"sie wird beim nächsten Sichern ersetzt.")
        self.statusBar().showMessage(self._raf_hinweis, 10000)
        return False

    def _raf_sichern(self) -> bool:
        """Stand-by: den Inhalt der laufenden RAM-Disk in die Ablage schreiben.

        Ohne Stand-by (oder ohne Karte) wird nichts geschrieben — eine vorhandene
        Ablage bleibt unangetastet.  Ebenso bei einer FRISCHEN, nie eingeschalteten
        Maschine: deren Karte hält die Ablage selbst oder nichts — eine eben wegen
        falscher Größe abgelehnte Ablage würde sonst schon beim ersten Einschalten
        durch Nullen ersetzt, nicht erst, wenn es etwas zu sichern gibt.
        """
        if getattr(self, "_raf_frisch", False) or not self._raf_standby_wirkt():
            return False
        emu = self.emulator
        pfad = self._raf_ablage(emu)
        try:
            os.makedirs(os.path.dirname(pfad), exist_ok=True)
        except OSError:
            pass
        ok = (emu.ramfloppy_save if emu.ramfloppy_variant else emu.raf_save)(pfad)
        if not ok:
            print(f"[raf] Ablage {pfad} nicht geschrieben")
        return ok

    def _einschalten(self):
        """Netz-Ein der Maschine — mit Stand-by bleibt der RAF-Inhalt erhalten.

        ``power_on`` verwirft den Inhalt (Netz-Ein ohne Pufferung, §3.4).  Mit
        Stand-by wird er deshalb vorher gesichert und danach zurückgeladen; das ist
        zugleich die Sicherung „beim Ausschalten".
        """
        self._raf_sichern()
        self._raf_frisch = False
        self.emulator.power_on()
        self._raf_laden()

    def _on_raf_selected(self, typ: str):
        """Das Auswahlfeld „RAM-Disk" geändert → neue Maschine (wie beim Modell).

        Eine Karte steckt man nicht im Betrieb: ``raf=`` ist ein
        Konstruktorparameter.  Dieselbe Rückfrage wie beim Modellwechsel (ein
        ungespeichertes PROM im EPROMmer-Sockel).
        """
        neu = raf.waehlbar(typ, self.profil.ramfloppy_typen)
        if neu == self._raf:
            return
        if not self._eprom_rueckfrage("Wechsel der RAM-Disk"):
            self.settings_widget.set_raf_value(self._raf)
            return
        self._raf = neu
        self._apply_drive_types(self._drive_types, cold_restart=True)
        self._schedule_autosave()

    def _on_raf_standby_changed(self, an: bool):
        """Stand-by-Kästchen: nur die Einstellung, die Maschine bleibt, wie sie ist."""
        self._raf_standby = bool(an)
        self._schedule_autosave()

    # ── Lochstreifen K6022 (doc/design/23_lochstreifen.md §7) ────────────────

    def _on_mitschrift_selected(self, pfad: str):
        """Dateiname der Mitschrift geändert (Feld oder Ordnerknopf)."""
        if not hasattr(self.screen_widget, "set_mitschrift"):
            return
        laeuft = self.screen_widget.set_mitschrift(pfad)
        if laeuft:
            self.statusBar().showMessage(f"Mitschrift läuft: {pfad}", 4000)
        elif not pfad.strip():
            self.statusBar().showMessage("Mitschrift aus", 3000)
        self._schedule_autosave()

    def _mitschrift_fehler(self, text: str):
        """Die Mitschrift ist ausgefallen (Datei nicht beschreibbar) — der Emulator läuft weiter."""
        self.statusBar().showMessage(f"Mitschrift gestoppt: {text}", 10000)

    def _on_ptape_selected(self, an: bool):
        """Kästchen „Lochstreifen" → neue Maschine (wie bei der RAF)."""
        an = bool(an)
        if an == self._ptape:
            return
        if not self._eprom_rueckfrage("Wechsel der Lochstreifen-Karte"):
            self.settings_widget.set_ptape_value(self._ptape)
            return
        self._ptape = an
        self._apply_drive_types(self._drive_types, cold_restart=True)
        self._lochstreifen_kasten(zeigen=an)
        self._schedule_autosave()

    def _on_tape_selected(self, an: bool):
        """Kästchen „Kassette" → neue Maschine (wie beim Lochstreifen)."""
        an = bool(an)
        if an == self._tape:
            return
        if not self._eprom_rueckfrage("Wechsel der Kassetten-Karte"):
            self.settings_widget.set_tape_value(self._tape)
            return
        self._tape = an
        self._apply_drive_types(self._drive_types, cold_restart=True)
        self._kassette_kasten(zeigen=an)
        self._schedule_autosave()

    def _on_aup_selected(self, an: bool, sonder: bool, alpha: str):
        """Option „AUP (Sparkasse)" -> neue Maschine (wie die Kassette)."""
        neu = (bool(an), bool(an and sonder), alpha if an else "led")
        if neu == (self._aup, self._aup_sonder, self._aup_alpha):
            return
        if not self._eprom_rueckfrage("Wechsel der AUP-Karte"):
            self.settings_widget.set_aup_value(self._aup, self._aup_sonder, self._aup_alpha)
            return
        zeigen = neu[0] and not self._aup
        self._aup, self._aup_sonder, self._aup_alpha = neu
        self._apply_drive_types(self._drive_types, cold_restart=True)
        self._aup_kasten(zeigen=zeigen)
        self._schedule_autosave()

    def _on_k3521_selected(self, anzahl: int, start: int):
        """Option „K3521" -> neue Maschine (wie die AUP)."""
        if (anzahl, start) == self._k3521:
            return
        if not self._eprom_rueckfrage("Wechsel der K3521-Karten"):
            self.settings_widget.set_k3521_value(*self._k3521)
            return
        self._k3521 = (anzahl, start)
        self._apply_drive_types(self._drive_types, cold_restart=True)
        self._schedule_autosave()

    def _aup_kasten(self, zeigen: bool = False):
        """Kasten und Menueeintrag nur bei gesteckter AUP; *zeigen* holt ihn nach vorn."""
        dock = getattr(self, "aup_dock", None)
        if dock is None:
            return
        gesteckt = bool(self.emulator.aup_installed)
        dock.toggleViewAction().setVisible(gesteckt)
        if not gesteckt:
            dock.hide()
        elif zeigen:
            dock.show()
            dock.raise_()
        self.aup_widget.aktualisieren()
        self._schluessel_aktionen_pflegen(gesteckt)

    def _schluessel_aktionen_pflegen(self, gesteckt: bool):
        """Menueaktionen der Schluesselschalter: nur bei gesteckter AUP sichtbar, Stand aus dem Kern."""
        for n, name in ((1, "schluessel_anwender"), (2, "schluessel_admin")):
            akt = getattr(self, "act_" + name, None)
            if akt is None:
                continue
            akt.setVisible(gesteckt)
            akt.blockSignals(True)
            akt.setChecked(bool(gesteckt and self.aup_widget.schluessel[n].isChecked()))
            akt.blockSignals(False)

    def _schluessel_angezeigt(self, n: int, an: bool):
        akt = getattr(self, "act_" + ("schluessel_anwender", "schluessel_admin")[n - 1], None)
        if akt is not None and akt.isChecked() != bool(an):
            akt.blockSignals(True)
            akt.setChecked(bool(an))
            akt.blockSignals(False)

    def _schluessel_drehen(self, n: int, an: bool):
        """Aktion -> Kasten (der ruft den Kern); der Kasten bleibt die EINE Stelle, die den Kern bedient."""
        self.aup_widget.schluessel[n].setChecked(bool(an))

    def _on_schluessel_anwender(self, an: bool):
        self._schluessel_drehen(1, an)

    def _on_schluessel_admin(self, an: bool):
        self._schluessel_drehen(2, an)

    def _pcmc_moeglich(self) -> bool:
        """Hat das Modell eine IFSS fuer PCMC?  (MC80.30; der MC80.2x hat keine serielle Schnittstelle.)"""
        return self.profil.maschine == "mc80" and self.profil.modell_normalisieren(self._model) == "mc80"

    def _pcmc_kasten(self) -> None:
        """Aktion und Kasten an Modell und EPROM-Wahl anpassen (nach jedem Neuaufbau/jeder Konfiguration)."""
        akt = getattr(self, "act_pcmc", None)
        if akt is None:
            return
        moeglich = self._pcmc_moeglich()
        self.pcmc_widget.set_rom(moeglich and self._hardware.get("pcmc") == "1")
        akt.setEnabled(moeglich)
        if not moeglich and self.pcmc_widget.an:
            self.pcmc_widget.ausschalten()
        if not self.pcmc_widget.an:
            self.pcmc_dock.hide()
        self._pcmc_aktion_setzen(self.pcmc_widget.an)

    def _pcmc_aktion_setzen(self, an: bool) -> None:
        akt = getattr(self, "act_pcmc", None)
        if akt is not None and akt.isChecked() != an:
            akt.blockSignals(True)
            akt.setChecked(an)
            akt.blockSignals(False)

    def _pcmc_umschalten(self, an: bool) -> None:
        """Aktion *PCMC-Gegenstelle*: IFSS als Telnet-Server oeffnen und den Kasten zeigen."""
        if an:
            if not self.pcmc_widget.einschalten():
                self._pcmc_aktion_setzen(False)
                QMessageBox.warning(self, "PCMC", self.pcmc_widget.status.text())
        else:
            self.pcmc_widget.ausschalten()

    def _pcmc_angezeigt(self, an: bool) -> None:
        self._pcmc_aktion_setzen(an)
        if an:
            self.pcmc_dock.show()
            self.pcmc_dock.raise_()
        else:
            self.pcmc_dock.hide()

    def _kassette_kasten(self, zeigen: bool = False):
        """Kasten und Menüeintrag nur bei gesteckter Karte; *zeigen* holt ihn nach vorn."""
        dock = getattr(self, "kassette_dock", None)
        if dock is None:
            return
        gesteckt = bool(self.emulator.tape_installed())
        dock.toggleViewAction().setVisible(gesteckt)
        if not gesteckt:
            dock.hide()
        elif zeigen:
            dock.show()
            dock.raise_()
        self.kassette_widget.aktualisieren()

    def _tape_zustand_lesen(self) -> dict:
        """Laufwerke für die Konfiguration — ohne Karte der zuletzt bekannte Stand."""
        if self.emulator.tape_installed():
            self._tape_zustand = self.kassette_widget.zustand_lesen()
        return dict(self._tape_zustand or {})

    def _tape_zustand_anwenden(self, z) -> None:
        self._tape_zustand = dict(z) if isinstance(z, dict) else {}
        hinweise = self.kassette_widget.zustand_anwenden(self._tape_zustand)
        if hinweise:
            print("[kassette] " + " ".join(hinweise))
            self.statusBar().showMessage(" ".join(hinweise), 10000)

    def _lochstreifen_kasten(self, zeigen: bool = False):
        """Kasten und Menüeintrag nur bei gesteckter Karte; *zeigen* holt ihn nach vorn."""
        dock = getattr(self, "lochstreifen_dock", None)
        if dock is None:
            return
        gesteckt = bool(self.emulator.ptape_installed())
        dock.toggleViewAction().setVisible(gesteckt)
        if not gesteckt:
            dock.hide()
        elif zeigen:
            dock.show()
            dock.raise_()
        self.lochstreifen_widget.aktualisieren()

    def _ptape_zustand_lesen(self) -> dict:
        """Leser/Stanzer für die Konfiguration — ohne Karte der zuletzt bekannte Stand."""
        if self.emulator.ptape_installed():
            self._ptape_zustand = self.lochstreifen_widget.zustand_lesen()
        return dict(self._ptape_zustand or {})

    def _ptape_zustand_anwenden(self, z) -> None:
        self._ptape_zustand = dict(z) if isinstance(z, dict) else {}
        hinweise = self.lochstreifen_widget.zustand_anwenden(self._ptape_zustand)
        if hinweise:
            print("[lochstreifen] " + " ".join(hinweise))
            self.statusBar().showMessage(" ".join(hinweise), 10000)

    def _apply_drive_types(self, types: list, cold_restart: bool, sichern: bool = True):
        """Adopt a new drive-bay configuration (and/or a changed model).

        The core sets the per-slot ``DriveProfile`` **and** the Erweiterungsmodul
        (``em=``, aus ``self._model``) at construction time, so a changed bay OR
        a changed model means a **fresh machine**: the emulator is recreated,
        every reference is rewired, the drive panels are rebuilt and the disks
        that still have a drive are remounted.  With *cold_restart* the new
        machine is powered on immediately (boot ROM restarts); during a config
        restore it is ``False`` (power-on happens once, later).
        """
        types = dt.normalize_list(types)
        em = self.profil.modell_em(self._model, self._hardware)
        # Stand-by: der Inhalt der ALTEN Maschine geht in die Ablage, bevor die neue
        # sie laedt (*sichern* = False, wenn der Aufrufer das schon mit der alten
        # Einstellung getan hat — _apply_config).
        if sichern:
            self._raf_sichern()

        # Disks whose slot still carries a drive survive the reconfiguration.
        surviving = [m for m in self.drives_widget.get_mounts()
                     if 0 <= int(m.get("drive", -1)) < dt.NUM_SLOTS
                     and dt.is_present(types[int(m["drive"])])]

        # Die alte Uhrenkarte schreibt ihren Stand JETZT in die Batteriedatei -- die neue Maschine liest
        # sie beim Anlegen.  (Zerstoert wird die alte erst danach; der Kern ueberschreibt eine inzwischen
        # fortgeschriebene Datei ohnehin nicht, R3b.)
        self._rtc_netz_aus()

        # Die alte Maschine gibt ihr Plattenabbild FREI (zurueckschreiben + Sperrdatei), bevor die neue
        # es oeffnet -- sonst meldet der Kern „schon in Benutzung".
        gide_abbild = self._gide_abbild_freigeben()
        xt_abbild = self._xt_abbild_freigeben()

        # Recreate the machine with the new drive bay / model.
        try:
            new_emu = self._maschine_erzeugen(types)
        except Exception as e:
            if gide_abbild:
                self.emulator.gide_image_mount(gide_abbild)       # die alte Maschine laeuft weiter
            if xt_abbild:
                self._pk("image_mount")(xt_abbild)
            if self._platte_art:
                self._xt = {**self._xt, "enabled": self._xt_gesteckt()}
            QMessageBox.critical(self, "Laufwerke",
                                 f"Konnte Maschine nicht neu erzeugen:\n{e}")
            # Keep the settings dropdowns consistent with the machine still in use.
            self.settings_widget.set_drive_types(self._drive_types)
            self.settings_widget.set_model_value(self._model)
            self.settings_widget.set_raf_value(self._raf)
            if self.profil.erweiterungskarten:
                self._gide = {**self._gide, "enabled": self._gide_gesteckt()}   # was wirklich steckt
                self._usb = {**self._usb, "enabled": self._usb_gesteckt()}
                self._net = {**self._net, "enabled": self._net_gesteckt()}
            self._karten_anzeigen()
            self._xt_zeigen()
            if self.profil.sound_wahl:
                self._sound = {**self._sound, "enabled": self._sound_gesteckt()}
            self._sound_anzeigen()
            self._ptape = bool(self.emulator.ptape_installed())
            self.settings_widget.set_ptape_value(self._ptape)
            self._tape = bool(self.emulator.tape_installed())
            self.settings_widget.set_tape_value(self._tape)
            self._aup = bool(self.emulator.aup_installed)
            self._aup_sonder = bool(self.emulator.aup_sonder)
            self.settings_widget.set_aup_value(self._aup, self._aup_sonder, self._aup_alpha)
            self._k3521 = (int(getattr(self.emulator, "k3521_anzahl", 0)), self._k3521[1])
            self.settings_widget.set_k3521_value(*self._k3521)
            return False

        # Die Schnittstellen gehoeren zur Maschine (der Kern haengt den Hub an sie):
        # Stand merken, die alten beenden (Kabel ab, Port frei), an der neuen
        # wieder aufnehmen — ein Wechsel der Laufwerke soll keine Verbindung kosten.
        pcmc_an = self.pcmc_widget.an
        self.pcmc_widget.ausschalten()      # stellt die IFSS-Einstellung des Anwenders wieder her
        serielle = self.serial_widget.zustand_lesen()
        self.serial_widget.alles_beenden()
        # Der EPROMmer-Sockel gehoert zur Maschine — das gesteckte PROM samt Inhalt
        # und „geaendert“ wandert mit (wie eine eingelegte Diskette).
        eprom = self.eprom_widget.sockel_lesen() if self.eprom_widget else None
        # Lochstreifen: Stanzband in die gebundene Datei, Dateien merken — die neue
        # Maschine bindet sie wieder (Leser von vorn, Stanzer setzt die Datei fort).
        self._ptape_zustand_lesen()
        self.emulator.ptape_punch_flush()
        # Kassette: gebundene .k52 zurueckschreiben, Dateien merken.
        self._tape_zustand_lesen()
        self.kassette_widget.sichern()
        self.aup_widget.alle_loslassen()

        self._wav_beenden()
        try:
            self.emulator.audio_stop()
            self.emulator.stop()
        except Exception:
            pass

        self._drive_types = types
        self.emulator = new_emu
        self._tastatur_tauschen()
        self.serial_widget.hinweis = self.profil.schnittstellen_hinweis(self._model)
        self.serial_widget.set_emulator(new_emu)
        self.serial_widget.zustand_anwenden(serielle)
        self.screen_widget.set_emulator(new_emu)
        self._farbbild_melden()
        if self.eprom_widget is not None:
            self.eprom_widget.set_emulator(new_emu)
            self.eprom_widget.sockel_anwenden(eprom)
        self.lochstreifen_widget.set_emulator(new_emu)
        self._ptape_zustand_anwenden(self._ptape_zustand)
        self.kassette_widget.set_emulator(new_emu)
        self._tape_zustand_anwenden(self._tape_zustand)
        self.aup_widget.set_emulator(new_emu)
        self.drives_widget.set_drive_types(types, new_emu)  # rebuild panels, clear mounts
        self.drives_widget.load_mounts(surviving)           # remount into new machine
        if self.platten_gruppe is not None:
            # Die Platten gehoeren der Maschine: die neue bekommt dieselben Dateien (wenn das Modell
            # einen WDC hat — sonst bleiben die Kaesten gesperrt, die Wahl aber gemerkt).
            self.platten_gruppe.set_verfuegbar(self.profil.modell_hat_wdc(self._model))
            self.platten_gruppe.set_firmware(self._hardware.get("wdc", "4.2"))
            self.platten_gruppe.set_anzahl(self._winchester)
            self.platten_gruppe.set_emulator(new_emu)
            self.settings_widget.set_winchester_value(self._winchester)
        self.settings_widget.set_drive_types(types)         # keep dropdowns in sync (no re-emit)
        self.settings_widget.set_model_value(self._model)   # dito
        self.settings_widget.set_hardware_value(self._hardware)
        self.settings_widget.set_bildschirm_schalter_value(self._schalter)
        # Der Takt haengt am Modell (PC 1715W: 3,9936 MHz).
        self.CPU_HZ, nenntakt = self.profil.modell_nenntakt(self._model)
        if getattr(self, "run_timer", None) is not None:      # der Faden rechnet mit dem NEUEN Nenntakt
            self.run_timer.set_tempo(self.CPU_HZ, self.speed_factor)
        self.settings_widget.set_nenntakt(nenntakt)
        self.status_widget.set_nenntakt(nenntakt)
        self.settings_widget.set_raf_value(self._raf)       # dito
        self._karten_anzeigen()
        self._xt_zeigen()
        self._sound_anzeigen()
        self.settings_widget.set_ptape_value(self._ptape)   # dito
        self._lochstreifen_kasten()
        self.settings_widget.set_tape_value(self._tape)
        self._kassette_kasten()
        self.pcmc_widget.set_emulator(new_emu)
        self._pcmc_kasten()
        self._sicherheitsstecker_pflegen()
        if pcmc_an and self._pcmc_moeglich():
            self.pcmc_widget.einschalten()
        self.settings_widget.set_aup_value(self._aup, self._aup_sonder, self._aup_alpha)
        self._aup_kasten()
        # Die Statuszeile fuehrt je bestuecktem Steckplatz ein Feld — ein
        # abgemeldetes Laufwerk muss auch dort verschwinden.  Die EM-Leuchten
        # (V1/V2) erscheinen nur, wenn das neue Modell ein Erweiterungsmodul hat.
        self.status_widget.set_drive_types(types)
        self.status_widget.set_em_sichtbar(bool(em))
        self._rechner_anzeigen()
        self._update_verbindung()
        self._update_drive_status()

        if cold_restart and self._emu_started and self.act_power.isChecked():
            self._einschalten()
            self.cycles = 0
            self.frame_count = 0
            self.run_timer.start()
            self.screen_widget.set_powered(True)
        return True

    def _on_error(self, message: str):
        """Handle error."""
        QMessageBox.critical(self, "Error", message)
        self.emulator.stop()
        self.run_timer.stop()
        self.act_power.setChecked(False)
    
    # ── Nachbarprogramme ────────────────────────────────────────────────────

    def _disktool_starten(self):
        """Das k1520DiskTool als eigenständiges Programm daneben öffnen.

        Bewusst ein zweiter Prozess und kein zweites Fenster in diesem hier: die
        beiden benutzen verschiedene Bibliotheken (``libk1520core`` gegen
        ``libk1520disk``), und ein hängendes Diskettenwerkzeug soll die laufende
        Maschine nicht mitreissen.
        """
        try:
            programme.programm_starten(programme.DISKTOOL)
        except RuntimeError as e:
            QMessageBox.warning(self, "k1520DiskTool", str(e))

    def _kermit_starten(self):
        """K1520 Kermit als eigenständiges Programm daneben öffnen (eigener Prozess, eigene Bibliothek)."""
        try:
            programme.programm_starten(programme.KERMIT)
        except RuntimeError as e:
            QMessageBox.warning(self, "K1520 Kermit", str(e))

    def _printer_starten(self):
        """K1520 Printer als eigenständiges Programm daneben öffnen (eigener Prozess)."""
        try:
            programme.programm_starten(programme.PRINTER)
        except RuntimeError as e:
            QMessageBox.warning(self, "K1520 Printer", str(e))

    def _diskkatalog_starten(self):
        """DiskKatalog als eigenständiges Programm daneben öffnen (eigener Prozess)."""
        try:
            programme.programm_starten(programme.DISKKATALOG)
        except RuntimeError as e:
            QMessageBox.warning(self, "DiskKatalog", str(e))

    def _emulator_starten(self, maschine: str):
        """Einen der ANDEREN Emulatoren starten (A5120, K8915, PRG710).

        Dasselbe Programm mit dem anderen Profil, als eigener Prozess mit
        eigener Konfiguration — sie laufen nebeneinander.
        """
        kennung = programme.EMULATOR_JE_MASCHINE[maschine]
        try:
            programme.programm_starten(kennung)
        except RuntimeError as e:
            QMessageBox.warning(self, profile.profil(maschine).titel, str(e))

    def _a5120emu_starten(self):
        self._emulator_starten("a5120")

    def _k8915emu_starten(self):
        self._emulator_starten("k8915")

    def _prg710emu_starten(self):
        self._emulator_starten("prg710")

    def _pc1715emu_starten(self):
        self._emulator_starten("pc1715")

    def _p8000emu_starten(self):
        self._emulator_starten("p8000")

    def _mc80emu_starten(self):
        self._emulator_starten("mc80")

    # ── Speicherabzug laden (nur MC80, AP M6) ────────────────────────────────

    def _speicherabzug_laden(self, pfad: str = "", adresse=None) -> int:
        """Menü *Maschine ▸ Speicherabzug laden…*: eine Binärdatei ab einer Adresse in den RAM.

        Ohne Kassette (M7) der Weg, Spiele und Programme in den MC80 zu bringen (Entwurf 31
        §4, ``doc/mc80/spiele/``).  Vorher muss EGOS ``INIT`` ausgeführt haben (sonst gibt es
        die RAM-Kette nicht); gestartet wird mit dem EGOS-Kommando des Programms.  Die
        Adresse wird erfragt (Vorgabe 4000H, der Anfang des RAM-Segments der SPE 2).
        ``pfad``/``adresse`` überspringen die Dialoge (Tests).  Rückgabe: geladene Bytes
        (0 = abgebrochen oder Fehler).
        """
        if not pfad:
            pfad, _ = QFileDialog.getOpenFileName(
                self, "Speicherabzug laden", self._stand_ordner(),
                "Speicherabzüge (*.bin *.com *.rom *.mem);;Alle Dateien (*)")
            if not pfad:
                return 0
        if adresse is None:
            from PySide6.QtWidgets import QInputDialog
            text, ok = QInputDialog.getText(
                self, "Speicherabzug laden",
                "Ladeadresse (hexadezimal, z. B. 4000):",
                text=ladeadresse_aus_namen(pfad))
            if not ok:
                return 0
            try:
                adresse = int(text.strip().rstrip("hH"), 16)
            except ValueError:
                QMessageBox.warning(self, "Speicherabzug laden",
                                    f"„{text}“ ist keine hexadezimale Adresse.")
                return 0
        try:
            with kern_sperre():
                n = self.emulator.mem_load(adresse, pfad)
        except (OSError, ValueError, RuntimeError) as e:
            QMessageBox.warning(self, "Speicherabzug laden", str(e))
            return 0
        self.statusBar().showMessage(
            f"{n} Byte ab {adresse:04X}H geladen ({os.path.basename(pfad)})", 8000)
        return n

    # ── Zwischenstand (nur P8000, P8KS) ──────────────────────────────────────

    def _stand_ordner(self) -> str:
        return str(paths.user_disks_dir())

    def _stand_speichern(self):
        """Den Zustand der Maschine in eine P8KS-Datei sichern.

        Zuverlässig NUR am Prompt (Merkposten p8000 Nr. 16): Hub-Wandler und Zeichen im Flug an
        den seriellen Schnittstellen stehen nicht im Stand.  Die Platte wird vorher
        zurückgeschrieben, damit Datei und Zwischenstand zusammenpassen; Disketten und Platte
        selbst stehen NICHT im Stand — beim Laden müssen dieselben Abbilder liegen.
        """
        pfad, _ = QFileDialog.getSaveFileName(
            self, "Zwischenstand sichern",
            os.path.join(self._stand_ordner(), "p8000.p8ks"),
            "P8000-Zwischenstand (*.p8ks);;Alle Dateien (*)")
        if not pfad:
            return False
        if "." not in os.path.basename(pfad):
            pfad += ".p8ks"
        return self.stand_sichern(pfad)

    def stand_sichern(self, pfad: str) -> bool:
        if self.platten_gruppe is not None:
            self.platten_gruppe.sichern()
        self.emulator.flush_disks()
        ok = self.emulator.state_save(pfad)
        self.statusBar().showMessage(
            f"Zwischenstand gesichert: {os.path.basename(pfad)}" if ok
            else f"Zwischenstand nicht gesichert: {pfad}", 6000)
        return ok

    def _stand_laden(self):
        pfad, _ = QFileDialog.getOpenFileName(
            self, "Zwischenstand laden", self._stand_ordner(),
            "P8000-Zwischenstand (*.p8ks);;Alle Dateien (*)")
        if pfad:
            self.stand_laden(pfad)

    def stand_laden(self, pfad: str) -> bool:
        """Einen Zwischenstand laden; bei abweichender Konfiguration bleibt die Maschine, wie sie ist."""
        ok = self.emulator.state_load(pfad)
        if ok:
            self._schalter_nachlesen()
            self.statusBar().showMessage(
                f"Zwischenstand geladen: {os.path.basename(pfad)}", 6000)
        else:
            QMessageBox.warning(
                self, "Zwischenstand laden",
                f"Der Zwischenstand passt nicht zu dieser Maschine:\n"
                f"{self.emulator.state_error()}\n\nDie Maschine läuft unverändert weiter.  "
                f"Modell, ROM-Fassungen, Hauptspeicher und Laufwerke müssen mit denen "
                f"übereinstimmen, mit denen er gesichert wurde.")
        return ok

    # ── EPROMmer (nur PRG 710, AP-P7c) ───────────────────────────────────────

    def _eprom_ordner(self) -> str:
        pfad = self.emulator.eprom_path()
        return os.path.dirname(pfad) if pfad else str(paths.user_disks_dir())

    def _eprom_zustand(self) -> dict:
        """Der Sockel für die Konfiguration: nur, was eine DATEI hat (``path`` + ``type``).

        Ein PROM ohne Datei (frisch angelegt, nie gespeichert) hat nichts, wohin
        man zurückfinden könnte — er wird nicht gemerkt, deshalb die Rückfrage beim
        Beenden.  Leerer Sockel = ``{}`` (beim Laden: leeren).
        """
        emu = self.emulator
        pfad = emu.eprom_path()
        typ = emu.eprom_type()
        if typ <= 0 or not pfad:
            return {}
        return {"path": pfad, "type": int(typ)}

    def _eprom_zustand_anwenden(self, z) -> None:
        """Den gemerkten Sockel wieder stecken; eine fehlende Datei = still leer
        (eine Protokollzeile, keine Meldung — das Programm soll starten)."""
        if self.emulator.eprom_type() > 0:
            self.emulator.eprom_remove()
        pfad = (z or {}).get("path") if isinstance(z, dict) else None
        if not pfad:
            self.eprom_widget.aktualisieren()
            return
        try:
            self.emulator.eprom_insert(str(pfad), int(z.get("type") or 0))
        except (OSError, ValueError) as e:
            self.eprom_widget.meldung(
                f"Gemerktes PROM {pfad} nicht eingelegt, Sockel bleibt leer: {e}")
        self.eprom_widget.aktualisieren()

    def _eprom_rueckfrage(self, anlass: str) -> bool:
        """Ungespeicherter PROM-Inhalt: Speichern / Verwerfen / Abbrechen.

        True = weitermachen (gespeichert oder verworfen), False = der Anwender will
        nicht weiter (Abbrechen oder die Speicherauswahl abgebrochen).  Verworfen
        heißt: zurück auf den Stand der Datei, an die das PROM gebunden ist — ohne
        Datei wird der Sockel leer (ein ungespeichertes PROM wandert nicht
        stillschweigend in die nächste Maschine).
        """
        emu = self.emulator
        if self.eprom_widget is None or emu.eprom_type() <= 0 or not emu.eprom_modified():
            return True
        antwort = QMessageBox.question(
            self, "EPROMmer",
            f"Das PROM im Sockel hat Änderungen, die nicht gespeichert sind.\n"
            f"Vor dem {anlass} speichern?",
            QMessageBox.Save | QMessageBox.Discard | QMessageBox.Cancel,
            QMessageBox.Save)
        if antwort == QMessageBox.Save:
            return self._eprom_speichern()
        if antwort == QMessageBox.Discard:
            pfad, typ = emu.eprom_path(), emu.eprom_type()
            emu.eprom_remove()
            if pfad:
                try:
                    emu.eprom_insert(pfad, typ)
                except OSError as e:
                    self.eprom_widget.meldung(f"PROM {pfad} nicht neu eingelegt: {e}")
            self.eprom_widget.aktualisieren()
            return True
        return False

    def _eprom_einlegen(self):
        """Ein rohes ``.bin`` in den Sockel stecken; der Typ folgt aus der Größe."""
        pfad, _ = QFileDialog.getOpenFileName(
            self, "PROM-Abbild einlegen", self._eprom_ordner(),
            "PROM-Abbild (*.bin *.rom);;Alle Dateien (*)")
        if not pfad:
            return
        try:
            self.emulator.eprom_insert(pfad)
        except OSError as e:
            QMessageBox.warning(self, "EPROMmer", f"Abbild nicht eingelegt:\n{e}")
        self.eprom_widget.aktualisieren()
        self._schedule_autosave()

    def _eprom_leer(self, typ: int):
        self.emulator.eprom_insert_blank(typ)
        self.eprom_widget.aktualisieren()
        self._schedule_autosave()

    def _eprom_speichern(self) -> bool:
        """Inhalt als ``.bin`` sichern; der Sockel bleibt danach an diese Datei gebunden.

        True, wenn gespeichert wurde (oder nichts zu speichern war)."""
        if self.emulator.eprom_type() <= 0:
            self.statusBar().showMessage("EPROMmer: der Sockel ist leer", 4000)
            return True
        vorschlag = self.emulator.eprom_path() or os.path.join(self._eprom_ordner(), "prom.bin")
        pfad, _ = QFileDialog.getSaveFileName(
            self, "PROM-Abbild speichern", vorschlag,
            "PROM-Abbild (*.bin);;Alle Dateien (*)")
        if not pfad:
            return False
        try:
            self.emulator.eprom_save(pfad)
        except OSError as e:
            QMessageBox.warning(self, "EPROMmer", f"Abbild nicht gespeichert:\n{e}")
            self.eprom_widget.aktualisieren()
            return False
        self.eprom_widget.aktualisieren()
        self._schedule_autosave()
        return True

    def _eprom_loeschen(self):
        if not self.emulator.eprom_erase():
            self.statusBar().showMessage("EPROMmer: der Sockel ist leer", 4000)
        self.eprom_widget.aktualisieren()

    def _eprom_entnehmen(self):
        self.emulator.eprom_remove()
        self.eprom_widget.aktualisieren()
        self._schedule_autosave()

    def _konsole_starten(self):
        """Ein Konsolenfenster mit den K1520-Kommandozeilenwerkzeugen öffnen.

        Der Debugger mountet seine Diskette standardmässig als Kopie
        (Copy-on-Write, siehe ``tools/k1520dbg.md`` §1), eine hier eingelegte
        Diskette nimmt also keinen Schaden, wenn sie dort zugleich offen ist.
        """
        try:
            programme.konsole_starten()
        except RuntimeError as e:
            QMessageBox.warning(self, "Werkzeugkonsole", str(e))

    def _on_about(self):
        """Fassung und Herkunft — die Fassung kommt aus der Bibliothek selbst."""
        from app.core_binding.k1520 import K1520Emulator as _E
        try:
            fassung = _E.version()
        except Exception:
            fassung = "unbekannt"
        from app import version as _version
        rechner = self.profil.ueber_rechner
        QMessageBox.about(
            self, f"Über {self.profil.programm}",
            f"<h3>{self.profil.programm}</h3>"
            f"<p>Emulator {rechner} — "
            f"Karten und Bus werden nachgebildet, der Z80-Code von Boot-ROM, "
            f"BIOS und Betriebssystem läuft unverändert.</p>"
            f"<p>Version: {_version.fassung()}<br>"
            f"Bibliothek: {fassung}</p>"
            f"<p>Das Handbuch steht unter <i>Hilfe ▸ Handbuch</i> (F1).</p>")
    
    def closeEvent(self, event):
        """Cleanup on close."""
        # Ungespeichertes PROM: erst fragen — Abbrechen haelt das Fenster offen.
        if not self._eprom_rueckfrage("Beenden"):
            event.ignore()
            return
        # Erst die Maschine anhalten (Emulationsfaden aufloesen), dann sichern.
        self.run_timer.beenden()
        # Den Stand beim Beenden IMMER wegschreiben, nicht nur eine anstehende
        # Aenderung: die letzte Aufteilung der Kaesten kann von einem Ereignis
        # stammen, das kein Speichern ausgeloest hat.
        self._autosave_timer.stop()
        self._autosave_now()
        self.pcmc_widget.ausschalten()
        # GIDE: das Abbild jetzt zurueckschreiben und freigeben (gepackte Abbilder schreibt der Kern
        # sonst erst verzoegert; die Konfiguration ist oben schon mit dem Abbildnamen gesichert).
        self._gide_abbild_freigeben()
        self._xt_abbild_freigeben()
        # Uhren mit Batterie (P8000, GIDE): Stand + Wirtszeit JETZT sichern, nicht erst beim (nicht
        # garantierten) Abbau des Kernobjekts -- sonst bliebe nur der Stand des letzten 60-s-Schreibens.
        self._rtc_netz_aus()
        # Stand-by: RAF-Inhalt in die Ablage (doc/design/22_raf512.md §7.1).
        self._raf_sichern()
        # Lochstreifen: was gestanzt ist, gehoert jetzt in die gebundene Datei.
        self.emulator.ptape_punch_flush()
        # Kassette: gebundene Dateien zurueckschreiben (der Kern tut es verzoegert).
        self.kassette_widget.sichern()
        # Winchester: geaenderte Spuren zurueckschreiben (der Kern tut es verzoegert).
        if self.platten_gruppe is not None:
            self.platten_gruppe.sichern()
            self.platten_gruppe.freigeben()
        self._geschlossen = True
        # Erst NACH dem Speichern: `aktiv` soll den Zustand beim Beenden festhalten.
        self.serial_widget.beenden()
        self.run_timer.stop()
        self.status_timer.stop()
        self._lamp_timer.stop()
        if hasattr(self.screen_widget, "mitschrift_abschliessen"):
            self.screen_widget.mitschrift_abschliessen()
        self.screen_widget.stop_display()
        self.emulator.stop()
        # Der Fokuswaechter filtert ANWENDUNGSWEIT jedes Ereignis; ein geschlossenes
        # Fenster darf ihn nicht haengen lassen (mehrere Fenster nacheinander, z. B.
        # in den GUI-Tests: jeder weitere Aufbau wurde sonst merklich teurer).
        self._focus_guard.abhaengen()
        # Echte Laufwerke abmelden: ausstehende Spuren zurueckschreiben und den
        # Arbeitsfaden anhalten.  Ohne das bliebe eine Aenderung im Abbild liegen,
        # die auf der eingelegten Diskette nie ankaeme
        # (doc/design/14_physische_diskette.md §7).
        try:
            self.drives_widget.close_physical_sessions()
        except Exception:
            pass
        event.accept()
