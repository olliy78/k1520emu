"""Hauptfenster von K1520 Printer (Entwurf 49 §4.5, §5d).

Aufbau wie die Emulatoren: in der Mitte statt des Bildschirms das **Blatt** (`blatt_widget.py`),
rechts als Docks das **Bedienfeld** (aus der Typbeschreibung gebaut, `bedienfeld.py`) und die
**Einstellungen** mit den Reitern *Drucker* und *Schnittstellen* (der vorhandene Baustein
`app/ui/serial_widget.py`, nicht nachgebaut).  Unten die Statuszeile.

Eigenes Fenster statt `main_window.py` (3 200 Zeilen, gebaut fuer Rechner mit Bildschirm,
Laufwerken und Tastatur): das Druckerfenster importiert nur Bausteine - Emulationstakt,
Seriell-Reiter, Statuszeilen-Lampe, Handbuch -, und die sechs anderen Programme bleiben
unberuehrt.

**Der Kern rechnet im EIGENEN Faden** (`app/emulationstakt.py`); alle Kernaufrufe laufen ueber
die Kernsperre der Bindung.  Die Oberflaeche zieht Blatt, Kopf und Lampen im Bildtakt nach.

**Neuanlage.**  Grundgeraet, Interface-Kassette und Speicherkassette (ROM) sind Eigenschaften der Maschine, die
beim Anlegen feststehen (`k1520_create_printer(geraet, interface, konfig)`): ihr Wechsel legt den
Drucker neu an, nach Rueckfrage.  Das Blatt liegt im Kern; es geht dabei verloren (die Rueckfrage
sagt es und bietet vorher PDF an).  Ein "Blatt bleibt" waere nur mit einer C-ABI-Funktion zum
Einspielen von Zeilen moeglich - Abweichung von Entwurf 49 §4.5, dort nachgezogen.
"""

from __future__ import annotations

import base64
import math
from pathlib import Path
from typing import Optional

import shiboken6
from PySide6.QtCore import QByteArray, QObject, QSize, Qt, QTimer
from PySide6.QtGui import QStandardItem, QStandardItemModel
from PySide6.QtPrintSupport import QPrintDialog, QPrinter
from PySide6.QtWidgets import (
    QApplication,
    QComboBox, QDockWidget, QFileDialog, QFormLayout, QGridLayout, QHBoxLayout, QLabel, QMainWindow, QMessageBox,
    QPushButton, QScrollBar, QSpinBox, QTabWidget, QToolBar, QVBoxLayout, QWidget,
)

from app import paths, programme
from app import version as _version
from app.core_binding import k1520 as K
from app.emulationstakt import Emulationstakt
from app.printertool import aktionen, ausgabe, konfig, typen
from app.printertool.bedienfeld import Bedienfeld
from app.printertool.blatt_widget import BlattWidget
from app.printertool.dil import DilEinstellungen
from app.printertool.rollbereich import MausradSperre, Rollbereich, schmal
from app.ui.serial_widget import SerialWidget
from app.ui.status_bar import SeriellFeld
from app.ui_help import HelpWindow

#: Das Handbuch liegt unter ``app/`` - ``doc/`` ist nicht im Paket.
HANDBUCH = Path(__file__).resolve().parent / "help" / "handbuch.md"

#: Wie lange ein "getippter" Tastendruck (PV1/PV2/TEST aus dem Menue) gehalten wird.


class BlattAnsicht(QWidget):
    """Blatt mit Rollbalken (senkrecht und - bei Zoom ueber der Fensterbreite - waagerecht)."""

    def __init__(self, parent=None, bahn: int = 0):
        super().__init__(parent)
        self.blatt = BlattWidget(bahn=bahn)
        self.vbar = QScrollBar(Qt.Vertical)
        self.hbar = QScrollBar(Qt.Horizontal)
        lay = QGridLayout(self)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.setSpacing(0)
        lay.addWidget(self.blatt, 0, 0)
        lay.addWidget(self.vbar, 0, 1)
        lay.addWidget(self.hbar, 1, 0)
        self._sync = False
        self.vbar.valueChanged.connect(self._gerollt)
        self.hbar.valueChanged.connect(self._gerollt)
        self.blatt.ansicht_geaendert.connect(self._nachziehen)
        self._nachziehen()

    def _gerollt(self, _=None):
        if self._sync:
            return
        ox, oy = self.hbar.value(), self.vbar.value()      # vor dem Signal merken: es zieht die Balken nach
        if oy >= self.vbar.maximum():                      # ganz unten = Ausschnitt des Folgens (ganze Zahl gerundet)
            oy = self.blatt.ende_oy()
        self.blatt.rollen_nach(ox, oy)                     # schaltet "Blatt folgen" aus bzw. am Ende wieder ein

    def _nachziehen(self):
        b = self.blatt
        sb, sh = b.ansicht_masse()
        ox, oy = b.ansicht_ursprung()
        self._sync = True
        lo, hi = b.roll_bereich()
        self.vbar.setRange(math.floor(lo), math.ceil(hi))
        self.vbar.setPageStep(max(1, int(sh)))
        self.vbar.setValue(self.vbar.maximum() if b.folgen() else round(oy))
        self.hbar.setRange(0, max(0, int(b.blatt_breite() - sb)))
        self.hbar.setPageStep(max(1, int(sb)))
        self.hbar.setValue(int(ox))
        self.hbar.setVisible(b.blatt_breite() - sb > 1)
        self._sync = False


class BelegKasten(QWidget):
    """K6316: Vorsteckschacht.  Masse waehlen, Beleg einlegen/entnehmen, das Belegblatt (Bahn 1) mit Kopf.

    Einziehen, Positionieren und Auswerfen macht die FIRMWARE (BEZ/BAU vom Rechner, S4 offline) - der Kasten
    steckt den Beleg nur vor die Lichtschranke FSO bzw. nimmt ihn heraus (hardware.md §11)."""

    def __init__(self, fenster: "PrinterWindow"):
        super().__init__()
        self._fenster = fenster
        self._abgelehnt = False
        lay = QVBoxLayout(self)
        form = QFormLayout()
        self.laenge = QSpinBox()
        self.laenge.setRange(74, 297)              # Handbuch: 74...297 x 74...210 mm, Mindestlaenge 72 mm
        self.laenge.setValue(148)
        self.laenge.setSuffix(" mm")
        self.breite = QSpinBox()
        self.breite.setRange(74, 210)
        self.breite.setValue(105)
        self.breite.setSuffix(" mm")
        form.addRow("Länge:", self.laenge)
        form.addRow("Breite:", self.breite)
        lay.addLayout(form)
        knoepfe = QHBoxLayout()
        self.einlegen = QPushButton("Beleg einlegen")
        self.entnehmen = QPushButton("Beleg entnehmen")
        for k in (self.einlegen, self.entnehmen):
            k.setFocusPolicy(Qt.NoFocus)
            knoepfe.addWidget(k)
        lay.addLayout(knoepfe)
        self.zustand = QLabel()
        self.zustand.setWordWrap(True)
        lay.addWidget(self.zustand)
        self.ansicht = BlattAnsicht(bahn=1)
        self.ansicht.setMinimumHeight(180)
        lay.addWidget(self.ansicht, 1)
        self.einlegen.clicked.connect(self._einlegen)
        self.entnehmen.clicked.connect(self._entnehmen)

    def _einlegen(self) -> None:
        emu = self._fenster.emu
        self._abgelehnt = emu is not None and not emu.printer_beleg_insert(self.laenge.value(), self.breite.value())
        self._fenster.aktualisieren()

    def _entnehmen(self) -> None:
        emu = self._fenster.emu
        if emu is not None:
            emu.printer_beleg_remove()
        self._abgelehnt = False
        self._fenster.aktualisieren()

    def aktualisieren(self, emu) -> None:
        st = emu.printer_beleg_state()
        if st is None:
            return
        if not st["eingelegt"]:
            text = "Schacht leer."
        elif st["druck_y"] >= 0:
            text = "Beleg eingezogen, liegt unter der Druckzeile."
        elif st["u"] <= 0:
            text = "Beleg steckt vor der Lichtschranke."
        else:
            text = "Beleg im Schacht."
        if self._abgelehnt:
            text = "Einlegen nicht möglich: es liegt schon ein Beleg im Schacht."
        if text != self.zustand.text():
            self.zustand.setText(text)
        self.einlegen.setEnabled(not st["eingelegt"])
        self.entnehmen.setEnabled(bool(st["eingelegt"]))
        self.ansicht.blatt.aktualisieren(emu)


class DruckerEinstellungen(QWidget):
    """Reiter *Drucker*: Grundgeraet, Interface-Kassette, Speicherkassette (Neuanlage), Tempo, Papier, Formularlaenge (SD 1157).

    Die drei Auswahlfelder haengen voneinander ab (Entwurf 49 §14): *Grundgeraet* -> *Interface-Kassette* (nur die, die es dafuer
    gibt) -> *Speicherkassette* (nur EPROM-Saetze, die zu Geraet UND Interface passen)."""

    def __init__(self, fenster: "PrinterWindow"):
        super().__init__(fenster)
        self.f = fenster
        lay = QVBoxLayout(self)
        form = QFormLayout()
        self.form = form
        lay.addLayout(form)

        self.geraet = QComboBox()
        modell = QStandardItemModel(self.geraet)
        for g in typen.GERAETE:
            modell.appendRow(self._eintrag(g.titel, g.schluessel, None))
        for schluessel, titel, grund in typen.GESPERRT:
            modell.appendRow(self._eintrag(f"{titel} - nicht waehlbar", schluessel, grund))
        self.geraet.setModel(modell)
        self.geraet.setToolTip("Grundgeraet.  Der Wechsel legt den Drucker neu an (das Blatt wird dabei geleert).")
        form.addRow("Grundgerät:", self.geraet)

        self.interface = QComboBox()
        self.interface.setToolTip("Interface-Kassette: nur die, die es für das Grundgerät gibt.  Beim SD 1157 ist das der "
                                  "Schalterblock (PIO 3 A.0), beim K6316 das Schnittstellenmodul.  Der Wechsel startet "
                                  "den Drucker neu.")
        form.addRow("Interface-Kassette:", self.interface)

        # Speicherkassette (EPROM-Satz + Zusatz-RAM): nur die Saetze, die zu Grundgeraet UND Interface passen; immer sichtbar.
        self.rom = QComboBox()
        self._rom_eintraege: dict = {}
        self.rom.setToolTip("Speicherkassette (EPROM-Satz): nur Abzüge, die in diesem Grundgerät an dieser Interface-Kassette laufen.")
        form.addRow("Speicherkassette:", self.rom)
        self.rom_text = QLabel("Hinweise siehe Handbuch")       # Beschreibung der Saetze: Handbuch, nicht hier
        form.addRow(self.rom_text)

        self.tempo = QComboBox()
        for f in konfig.TEMPO_STUFEN:
            self.tempo.addItem("unbegrenzt" if f <= 0 else ("Echtzeit" if f == 1 else f"{f:g} x"), f)
        self.tempo.setToolTip("Rechengeschwindigkeit gegenüber dem Drucker (1 x = Nenntakt 2,4576 MHz).")
        form.addRow("Tempo:", self.tempo)

        self.papier = QComboBox()
        self.papier.setToolTip("Eingelegtes Papier: nur die Formate, die das Grundgerät aufnimmt.  Bestimmt Breite und "
                               "Seitenhöhe im Bild, das Format von PDF und Ausdruck.")
        form.addRow("Papier:", self.papier)
        self.seite = QComboBox()
        for z in konfig.FORMULARLAENGEN_ZOLL:
            self.seite.addItem(f"{z} Zoll", z)
        self.seite.setToolTip("Schalter BCH.5..4 des SD 1157: wie weit der Formularvorschub (FF) der Firmware fährt.  Die "
                              "Seitenhöhe im Bild, im PDF und im Ausdruck ist die des Papiers.")
        self.seite_label = QLabel("Formularlänge:")
        form.addRow(self.seite_label, self.seite)

        # Kompakt (2026-12-21): Zeilen dicht untereinander, der Rest des Kastens bleibt unten frei.  Die Hinweiszeile darf
        # NICHT dehnbar sein (vorher MinimumExpanding: sie schluckte die freie Hoehe und zog die Felder auseinander).
        form.setVerticalSpacing(4)
        form.setFieldGrowthPolicy(QFormLayout.AllNonFixedFieldsGrow)
        lay.addStretch(1)
        self.rom_text.setStyleSheet("color: gray;")
        for feld in (self.geraet, self.interface, self.rom, self.tempo, self.papier, self.seite):
            schmal(feld)

    @staticmethod
    def _eintrag(text: str, schluessel: str, sperrgrund: Optional[str]) -> QStandardItem:
        item = QStandardItem(text)
        item.setData(schluessel, Qt.UserRole)
        if sperrgrund:
            item.setEnabled(False)
            item.setToolTip(sperrgrund)
        return item

    def interface_anbieten(self, interfaces, gewaehlt: str, sd1157: bool) -> None:
        """Die Interface-Kassetten des Grundgeraets (Liste (Schluessel, Anzeige)) ins Auswahlfeld."""
        self.interface.blockSignals(True)
        self.interface.clear()
        for k, a in interfaces:
            self.interface.addItem(a, k)
        self.interface.setCurrentIndex(max(0, self.interface.findData(gewaehlt)))
        self.interface.blockSignals(False)

    def rom_anbieten(self, eintraege, gewaehlt: str, interface: str) -> None:
        """Die Speicherkassetten, die zu Grundgeraet UND Interface passen; die Vorgabe der Kombination ist markiert."""
        self.rom.blockSignals(True)
        self.rom.clear()
        self._rom_eintraege = {e.schluessel: e for e in eintraege}
        for e in eintraege:
            self.rom.addItem(e.titel + (" (Vorgabe)" if e.ist_vorgabe(interface) else ""), e.schluessel)
        self.rom.setCurrentIndex(max(0, self.rom.findData(gewaehlt)))
        self.rom.blockSignals(False)

    def sperrgrund(self, schluessel: str) -> str:
        return next((g for s, _t, g in typen.GESPERRT if s == schluessel), "")


class PrinterWindow(QMainWindow):
    DEFAULT_WIDTH = 1280
    DEFAULT_HEIGHT = 760
    #: Fassung der gespeicherten Kastenaufteilung (``saveState``).  Erhoeht 2026-12-21 (Bedienfeld war in der Auslieferung so
    #: hoch wie die Einstellungen): eine aeltere Aufteilung gilt nicht mehr, es gilt die Vorgabe.
    KAESTEN_STAND = 2
    #: Breite der Kaesten rechts in der Auslieferung und kleinste Breite.
    KASTEN_BREITE = 460
    KASTEN_MIN_BREITE = 300

    def __init__(self, konfig_daten: Optional[dict] = None, konfig_pfad: Optional[str] = None,
                 autostart: bool = True):
        super().__init__()
        self._selbsttest_schritte: list = []      # laufender Selbsttest-Ablauf (_selbsttest_starten)
        self._konfig_pfad = konfig_pfad
        daten = konfig.laden(konfig_pfad) if konfig_daten is None else konfig_daten
        allg, dr = daten.get("general", {}) or {}, daten.get("printer", {}) or {}

        # Grundgeraet + Interface-Kassette + Speicherkassette (general.geraet/.interface/.rom); Unbekanntes -> Vorgabe.
        self._roms = K.drucker_roms()          # vom Kern gelesen (k1520_printer_rom_*), nicht von der Oberflaeche
        self._geraet = typen.geraet(str(allg.get("geraet", ""))).schluessel
        self._interface = self._interface_waehlbar(self._geraet, allg.get("interface"))
        self._rom_wahl = str(allg.get("rom", "") or "")
        self.beschreibung = typen.beschreibung(self._geraet, self._interface)
        self._betriebsart = dr.get("betriebsart") if dr.get("betriebsart") in ("aufwickeln", "schneiden", "endlos") else "endlos"
        try:
            self._dil = int(dr.get("dil", self.beschreibung.dil_vorgabe)) & ((1 << self.beschreibung.dil_anzahl) - 1)
        except (TypeError, ValueError):
            self._dil = self.beschreibung.dil_vorgabe
        self._tempo = konfig.tempo_waehlbar(allg.get("speed", 1.0))
        self._ton = bool(dr.get("ton", True))
        self._formular_zoll = konfig.zoll_waehlbar(dr.get("formular_zoll", 12))
        self._papier_wahl = str(dr.get("papier", "") or "")      # eingelegtes Format (Unbekanntes -> Vorgabe des Geraets)
        self._pdf_ordner = str(dr.get("pdf_ordner", "") or "")   # zuletzt benutzter Ordner fuer PDF (leer = Vorgabe)
        self._netz = True
        self._hilfe: Optional[HelpWindow] = None
        self._laden = True
        self._druckdialog = QPrintDialog          # Tests setzen einen Ersatz
        self.emu = self._emulator_anlegen()
        self.emu.printer_switch(K.DRUCKER_SW_ONLINE, bool(dr.get("online", True)))
        self._formular_an_kern()

        aktionen.erzeuge_aktionen(self)
        self.act_power.blockSignals(True)           # das Netz ist an: Haken setzen, ohne Neustart auszuloesen
        self.act_power.setChecked(True)
        self.act_power.setText("&Netz aus")
        self.act_power.blockSignals(False)
        self._menues_bauen()
        self._leiste_bauen()

        # ── Mitte: das Blatt ────────────────────────────────────────────────
        self.ansicht = BlattAnsicht()
        self.blatt = self.ansicht.blatt
        # Rechtsklick auf das Blatt: dieselbe Aktion wie im Menue (Datei ▸ Text kopieren).
        self.blatt.setContextMenuPolicy(Qt.ActionsContextMenu)
        self.blatt.addAction(self.act_text_kopieren)
        self.setCentralWidget(self.ansicht)
        self.blatt.folgen_beendet.connect(lambda: self.act_folgen.setChecked(False))
        self.blatt.folgen_begonnen.connect(lambda: self.act_folgen.setChecked(True))
        self._papier_an_blatt()
        self.blatt.set_endlos(bool(dr.get("endlos", True)))
        self.blatt.set_leselinien(bool(dr.get("leselinien", False)))

        # ── Rechts: Bedienfeld und Einstellungen ────────────────────────────
        self.bedienfeld = Bedienfeld(self.beschreibung)
        self.bedienfeld.taste.connect(self._taste)
        self.bedienfeld.schalter.connect(self._schalter)
        self.bedienfeld.netz.connect(self._netz_aus_bedienfeld)
        self.bedienfeld.neustart.connect(self._neustart)
        self.dock_bedienfeld = self._dock("Bedienfeld", self.bedienfeld, "dock_bedienfeld")

        self.einst_drucker = DruckerEinstellungen(self)
        self.seriell = SerialWidget(self.emu, nur={self._schnittstelle_name()},
                                    hinweis="Der Drucker hat eine serielle Schnittstelle: die der gewählten Interface-Kassette "
                                            "(IFSS oder V.24, Reiter <i>Drucker</i>).  Ein Rechner-Emulator "
                                            "verbindet sich als Telnet-/RFC-2217-Client mit dem Port dieses Servers.")
        self.seriell.statuszeile.connect(self._seriell_status)
        self.reiter = QTabWidget()
        self.reiter.addTab(self.einst_drucker, "Drucker")
        self.einst_dil = DilEinstellungen(self.beschreibung)
        self.einst_dil.schalter.connect(self._schalter)
        self.reiter.addTab(self.einst_dil, "DIL-Schalter")
        self.reiter.addTab(self.seriell, "Schnittstellen")
        self.dock_einstellungen = self._dock("Einstellungen", self.reiter, "dock_einstellungen")
        self.beleg = BelegKasten(self)
        self.dock_beleg = self._dock("Vorsteckbeleg", self.beleg, "dock_beleg")
        # Auslieferung: rechts von oben nach unten Einstellungen, Vorsteckbeleg (nur K6316), Bedienfeld (unten rechts)
        self.splitDockWidget(self.dock_einstellungen, self.dock_beleg, Qt.Vertical)
        self.splitDockWidget(self.dock_beleg, self.dock_bedienfeld, Qt.Vertical)
        # Breite: die Auswahlfelder passen sich dem Kasten an (rollbereich.schmal) und fordern keine Breite mehr; der Kasten
        # bekommt sie hier.  Das Bedienfeld so hoch wie sein Inhalt, den Rest bekommen die Einstellungen (DIL, Monitor).
        for d in (self.dock_einstellungen, self.dock_beleg, self.dock_bedienfeld):
            d.setMinimumWidth(self.KASTEN_MIN_BREITE)
        self._kaesten_vorgabe()
        self._kaesten_nachziehen = True     # nach dem ersten Anzeigen genau (showEvent)
        # Mausrad ueber einem Auswahlfeld rollt den Kasten, statt den Wert zu aendern (rollbereich.py).
        self._radsperre = MausradSperre(self)
        QApplication.instance().installEventFilter(self._radsperre)

        # ── Statuszeile ─────────────────────────────────────────────────────
        sb = self.statusBar()
        # Wie bei den Rechner-Emulatoren: Zustand rechtsbuendig als dauerhafte Felder; links stehen nur kurze Meldungen
        # (showMessage).  addWidget-Felder blendet Qt bei jeder Meldung aus - das sah aus, als ueberschreibe sich die Zeile.
        self.st_typ = SeriellFeld()
        self.st_komm = SeriellFeld()                     # Baud/Format (vom Gast programmiert) und Protokoll (DIL)
        self.st_zustand = SeriellFeld()
        self.st_blatt = SeriellFeld()                    # Groesse des bedruckten Blatts (frueher Reiter *Drucker*)
        self.st_verbindung = SeriellFeld()
        for w in (self.st_typ, self.st_komm, self.st_zustand, self.st_blatt, self.st_verbindung):
            sb.addPermanentWidget(w)

        # ── Zustand aus der Konfiguration ───────────────────────────────────
        self._standard_kaesten = self.saveState(self.KAESTEN_STAND)       # Kastenaufteilung der Auslieferung (Standard zuruecksetzen)
        self._einstellungen_anzeigen()
        w = daten.get("window", {}) or {}
        self.resize(int(w.get("width", self.DEFAULT_WIDTH)), int(w.get("height", self.DEFAULT_HEIGHT)))
        if isinstance(w.get("dock_state"), str):
            try:
                if self.restoreState(QByteArray(base64.b64decode(w["dock_state"])), self.KAESTEN_STAND):
                    self._kaesten_nachziehen = False   # die Aufteilung des Anwenders gilt
            except Exception:                                     # noqa: BLE001 - kaputter Zustand: Vorgabe
                pass
        self.act_einpassen.setChecked(bool(dr.get("einpassen", True)))
        self.act_folgen.setChecked(bool(dr.get("folgen", True)))
        self.act_endlos.setChecked(self.blatt.endlos())
        self.act_leselinien.setChecked(self.blatt.leselinien())
        self.dock_beleg.setVisible(self.beschreibung.hat_vorsteck)   # restoreState kennt den Typ nicht
        if not dr.get("einpassen", True) and dr.get("zoom"):
            self.blatt.set_zoom(float(dr["zoom"]))
        self.seriell.zustand_anwenden(self._seriell_einstellung(daten.get("schnittstellen", {}) or {}))
        self._laden = False

        # ── Takt ────────────────────────────────────────────────────────────
        self.takt = Emulationstakt(lambda: self.emu, self.beschreibung.nenntakt_hz, bild_ms=30)
        self.takt.set_tempo(self.beschreibung.nenntakt_hz, self._tempo)
        self.act_ton.setChecked(self._ton)
        self._ton_anwenden()
        self.takt.bild.connect(self._bild)
        self.takt.fehler.connect(self._lauffehler)
        self.aktualisieren()
        if autostart:
            self.takt.start()

    # ── Aufbau ───────────────────────────────────────────────────────────────

    def _dock(self, titel: str, widget: QWidget, name: str) -> QDockWidget:
        d = QDockWidget(titel, self)
        d.setObjectName(name)
        rolle = Rollbereich()                       # zu wenig Hoehe: rollen statt Knoepfe zusammenquetschen
        rolle.setWidget(widget)
        d.setWidget(rolle)
        d.setFeatures(QDockWidget.DockWidgetMovable | QDockWidget.DockWidgetFloatable)
        d.setFocusPolicy(Qt.NoFocus)
        self.addDockWidget(Qt.RightDockWidgetArea, d)
        return d

    def _kaesten_vorgabe(self) -> None:
        """Aufteilung der Auslieferung: Kaesten rechts ``KASTEN_BREITE`` breit; Bedienfeld so hoch wie sein Inhalt, der
        Vorsteckbeleg (K6316) hoechstens 140 Punkte (er rollt), den Rest bekommen die Einstellungen (DIL, Monitor)."""
        self.resizeDocks([self.dock_einstellungen], [self.KASTEN_BREITE], Qt.Horizontal)
        bedien = self.bedienfeld.minimumSizeHint().height() + 30          # + Titelzeile des Kastens
        beleg = min(140, self.beleg.minimumSizeHint().height() + 30) if self.beschreibung.hat_vorsteck else 0
        rest = max(200, max(self.height(), self.DEFAULT_HEIGHT) - 140 - bedien - beleg)
        if beleg:
            self.resizeDocks([self.dock_einstellungen, self.dock_beleg, self.dock_bedienfeld], [rest, beleg, bedien],
                             Qt.Vertical)
        else:
            self.resizeDocks([self.dock_einstellungen, self.dock_bedienfeld], [rest, bedien], Qt.Vertical)

    def showEvent(self, ev) -> None:                # noqa: N802 - Qt-Name
        super().showEvent(ev)
        if self._kaesten_nachziehen:                # resizeDocks vor dem ersten Anzeigen trifft die Hoehen nicht genau
            self._kaesten_nachziehen = False
            QTimer.singleShot(0, self._kaesten_vorgabe)

    def _menues_bauen(self) -> None:
        mb = self.menuBar()
        m = mb.addMenu("&Datei")
        for n in ("pdf", "drucken", "text_kopieren", None, "standard", None, "diskkatalog", None, "beenden"):
            m.addSeparator() if n is None else m.addAction(getattr(self, f"act_{n}"))
        m = mb.addMenu("D&rucker")
        for n in ("power", "reset", None, "selbsttest", "ton", None, "blatt_leeren"):
            m.addSeparator() if n is None else m.addAction(getattr(self, f"act_{n}"))
        self.menu_ansicht = mb.addMenu("&Ansicht")
        for n in ("einpassen", "zoom_ein", "zoom_aus", "folgen", None, "endlos", "leselinien"):
            self.menu_ansicht.addSeparator() if n is None else self.menu_ansicht.addAction(getattr(self, f"act_{n}"))
        m = mb.addMenu("&Hilfe")
        m.addAction(self.act_hilfe)
        m.addAction(self.act_ueber)

    def _leiste_bauen(self) -> None:
        self.leiste = QToolBar("Werkzeuge", self)
        self.leiste.setObjectName("leiste")
        self.leiste.setIconSize(QSize(20, 20))
        self.leiste.setToolButtonStyle(Qt.ToolButtonTextUnderIcon)
        for n in aktionen.LEISTE:
            if n:
                self.leiste.addAction(getattr(self, f"act_{n}"))
            else:
                self.leiste.addSeparator()
        self.addToolBar(self.leiste)

    @property
    def _rom(self) -> str:
        """Schluessel der gewaehlten Speicherkassette zu Grundgeraet UND Interface (Unbekanntes -> Vorgabe der Kombination;
        ohne Katalog leer: der Kern verweigert dann das Anlegen mit einer klaren Meldung, es gibt keinen Rueckfall)."""
        eintrag = typen.rom_aufloesen(self._roms, self._rom_wahl, self._geraet, self._interface)
        return eintrag.schluessel if eintrag is not None else ""

    def _interfaces(self, geraet: str) -> list:
        """Die Interface-Kassetten des Grundgeraets nach dem Katalog (ohne Katalog alle, damit das Feld nicht leer ist)."""
        return typen.interfaces_fuer(self._roms, geraet) or list(typen.INTERFACES)

    def _interface_waehlbar(self, geraet: str, wunsch) -> str:
        """Gewuenschte Kassette, wenn es sie fuer das Geraet gibt; sonst die Vorgabe (IFSS), sonst die erste vorhandene."""
        namen = [k for k, _a in self._interfaces(geraet)]
        if wunsch in namen:
            return wunsch
        return typen.VORGABE_INTERFACE if typen.VORGABE_INTERFACE in namen else namen[0]

    def _titel(self) -> str:
        """Anzeige in Statuszeile und Fenstertitel: Grundgeraet mit Interface-Kassette."""
        if self.beschreibung.interface is not None:
            return self.beschreibung.titel
        return f"{self.beschreibung.titel} ({dict(typen.INTERFACES)[self._interface]})"

    def _einstellungen_anzeigen(self) -> None:
        e = self.einst_drucker
        e.interface_anbieten(self._interfaces(self._geraet), self._interface, self._geraet == "sd1157")
        e.rom_anbieten(typen.roms_fuer(self._roms, self._geraet, self._interface), self._rom, self._interface)
        for combo, wert in ((e.geraet, self._geraet), (e.tempo, self._tempo), (e.seite, self._formular_zoll)):
            combo.blockSignals(True)
            i = combo.findData(wert)
            combo.setCurrentIndex(max(0, i))
            combo.blockSignals(False)
        e.geraet.currentIndexChanged.connect(self._geraet_gewaehlt)
        e.interface.currentIndexChanged.connect(self._interface_gewaehlt)
        e.rom.currentIndexChanged.connect(self._rom_gewaehlt)
        e.tempo.currentIndexChanged.connect(self._tempo_gewaehlt)
        e.seite.currentIndexChanged.connect(self._seite_gewaehlt)
        self._papier_anbieten()
        e.papier.currentIndexChanged.connect(self._papier_gewaehlt)
        self.st_typ.zeige(self._titel())
        self.setWindowTitle(f"Drucker {self._titel().split(' - ')[0]}")
        self._verbindung_anzeigen()
        self._bedienfeld_neu()

    # ── Maschine ─────────────────────────────────────────────────────────────

    def _emulator_anlegen(self) -> K.K1520Emulator:
        return K.K1520Emulator(machine="printer", geraet=self._geraet, interface=self._interface,
                               drucker=typen.konfig_text(self.beschreibung, self._rom, self._betriebsart, self._dil))

    def _schnittstelle_name(self) -> str:
        """Name der Schnittstelle im Kern (``IFSS``/``V.24``) - die der gewaehlten Interface-Kassette, die einzige im Reiter."""
        return dict(typen.INTERFACES)[self._interface]

    def _seriell_einstellung(self, daten: dict) -> dict:
        """Gespeicherte Einstellung fuer die EINE Schnittstelle: die unter ihrem Namen, sonst die einer anderen (die
        Leitung bleibt beim Wechsel IFSS <-> V.24 auf demselben Port)."""
        if not isinstance(daten, dict) or not daten:
            return {}
        name = self._schnittstelle_name()
        return {name: daten[name] if name in daten else next(iter(daten.values()))}

    def _formular_an_kern(self) -> None:
        """Formularlaenge an den Schalter des SD 1157 (BCH.5..4): die Firmware liest ihn beim Formularvorschub."""
        code = {4: 0, 6: 1, 8: 2, 12: 3}.get(self._formular_zoll, 3)
        self.emu.printer_switch_value(K.DRUCKER_SW_FORMULAR1, code)

    def _neu_anlegen(self, geraet=None, interface=None, rom=None) -> None:
        """Drucker mit anderen Anlageparametern neu bauen; Takt, Schnittstellen und Blatt ziehen mit."""
        self._selbsttest_schritte = []           # gehoerte zum alten Kern
        online = self.emu.printer_switch_get(K.DRUCKER_SW_ONLINE) == 1
        zustand = self.seriell.zustand_lesen()             # nur die eine Schnittstelle (unter ihrem alten Namen)
        self.takt.stop()
        self.seriell.alles_beenden()
        if geraet is not None and geraet != self._geraet:
            self._geraet = geraet
            self._rom_wahl = ""                    # die Speicherkassette eines anderen Geraets passt nicht
            interface = self._interface_waehlbar(geraet, interface or self._interface)
        if interface is not None and interface != self._interface:
            self._interface = interface
            if rom is None:
                self._rom_wahl = self._rom         # der gewaehlte Satz bleibt, wenn er an der neuen Kassette laeuft, sonst Vorgabe
        if rom:
            self._rom_wahl = rom
        alt_beschreibung = self.beschreibung
        self.beschreibung = typen.beschreibung(self._geraet, self._interface)
        if (self.beschreibung.geraet != alt_beschreibung.geraet
                or self.beschreibung.dil_belegung is not alt_beschreibung.dil_belegung):
            # Die Schalter eines anderen Geraets (oder einer Kassette mit anderer Schaltertabelle, K6311 V.24 gegen IFSS) haben
            # eine andere Bedeutung; K6313/K6316 behalten ihre Stellung beim Wechsel der Kassette (gleiche Tabelle).
            self._dil = self.beschreibung.dil_vorgabe
        alt, self.emu = self.emu, self._emulator_anlegen()
        alt.audio_stop()
        del alt
        self._ton_anwenden()
        self.emu.printer_switch(K.DRUCKER_SW_ONLINE, online)
        self.blatt.leeren()
        self.beleg.ansicht.blatt.leeren()
        self.seriell.nur = {self._schnittstelle_name()}
        self.seriell.set_emulator(self.emu)
        self.seriell.zustand_anwenden(self._seriell_einstellung(zustand))
        self.st_typ.zeige(self._titel())
        self.setWindowTitle(f"Drucker {self._titel().split(' - ')[0]}")
        self._verbindung_anzeigen()
        self._formular_an_kern()
        self._papier_anbieten()
        self._papier_an_blatt()
        self._bedienfeld_neu()
        self._netz_setzen(True, neu_starten=False)
        self.aktualisieren()
        self.takt.start()

    def _bedienfeld_neu(self) -> None:
        """Bedienfeld und Einstellungen zum (neuen) Typ: ein K6316 hat Drehschalter und DIL-Schalter, keine ROM-Wahl."""
        if self.bedienfeld.beschreibung is not self.beschreibung:
            alt = self.bedienfeld
            self.bedienfeld = Bedienfeld(self.beschreibung)
            self.bedienfeld.taste.connect(self._taste)
            self.bedienfeld.schalter.connect(self._schalter)
            self.bedienfeld.netz.connect(self._netz_aus_bedienfeld)
            self.bedienfeld.neustart.connect(self._neustart)
            # In den Rollbereich des Kastens, nicht an seine Stelle (sonst rollte das Bedienfeld nach einem Geraetewechsel
            # nicht mehr).  takeWidget zuerst: setWidget loeschte das alte selbst, deleteLater dann ein zweites Mal.
            rolle = self.dock_bedienfeld.widget()
            rolle.takeWidget()
            rolle.setWidget(self.bedienfeld)
            alt.deleteLater()
            QTimer.singleShot(0, self._kaesten_vorgabe)   # anderes Geraet, anderes Bedienfeld: Hoehen neu verteilen
        if hasattr(self, "einst_dil") and self.einst_dil.beschreibung is not self.beschreibung:
            alt, self.einst_dil = self.einst_dil, DilEinstellungen(self.beschreibung)
            self.einst_dil.schalter.connect(self._schalter)
            i = self.reiter.indexOf(alt)
            aktuell = self.reiter.currentIndex()
            self.reiter.removeTab(i)
            self.reiter.insertTab(i, self.einst_dil, "DIL-Schalter")
            self.reiter.setCurrentIndex(aktuell)
            alt.deleteLater()
        if hasattr(self, "einst_dil"):
            # Typen ohne DIL-Schalter (SD 1157, K6311) zeigen den Reiter nicht
            self.reiter.setTabVisible(self.reiter.indexOf(self.einst_dil),
                                      bool(self.beschreibung.dil_belegung or self.beschreibung.dil_hinweis))
            self.einst_dil.aktualisieren(self.emu)
        e = self.einst_drucker
        e.geraet.blockSignals(True)
        e.geraet.setCurrentIndex(max(0, e.geraet.findData(self._geraet)))
        e.geraet.blockSignals(False)
        e.interface_anbieten(self._interfaces(self._geraet), self._interface, self._geraet == "sd1157")
        e.rom_anbieten(typen.roms_fuer(self._roms, self._geraet, self._interface), self._rom, self._interface)
        if hasattr(self, "dock_beleg"):
            self.dock_beleg.setVisible(self.beschreibung.hat_vorsteck)

    def _frage(self, titel: str, text: str) -> bool:
        return QMessageBox.question(self, titel, text, QMessageBox.Yes | QMessageBox.No,
                                    QMessageBox.No) == QMessageBox.Yes

    _NEUANLAGE = ("Der Drucker wird dafür neu angelegt.  Das Blatt wird dabei geleert; "
                  "speichern Sie es vorher ggf. als PDF.\n\nFortfahren?")

    def _geraet_gewaehlt(self, index: int) -> None:
        e = self.einst_drucker
        schluessel = e.geraet.itemData(index)
        grund = e.sperrgrund(schluessel)
        if grund or schluessel == self._geraet:
            e.geraet.blockSignals(True)
            e.geraet.setCurrentIndex(max(0, e.geraet.findData(self._geraet)))
            e.geraet.blockSignals(False)
            return
        if self._frage("Grundgerät wechseln", self._NEUANLAGE):
            self._neu_anlegen(geraet=schluessel)
        else:
            e.geraet.blockSignals(True)
            e.geraet.setCurrentIndex(max(0, e.geraet.findData(self._geraet)))
            e.geraet.blockSignals(False)

    def _interface_gewaehlt(self, _=None) -> None:
        e = self.einst_drucker
        neu = e.interface.currentData()
        if self._laden or neu == self._interface:
            return
        if self._frage("Interface-Kassette wechseln", self._NEUANLAGE):
            self._neu_anlegen(interface=neu)
        else:
            e.interface.blockSignals(True)
            e.interface.setCurrentIndex(max(0, e.interface.findData(self._interface)))
            e.interface.blockSignals(False)

    def _rom_gewaehlt(self, _=None) -> None:
        e = self.einst_drucker
        neu = e.rom.currentData()
        if self._laden or neu == self._rom:
            return
        if self._frage("Speicherkassette wechseln", self._NEUANLAGE):
            self._neu_anlegen(rom=neu)
        else:
            e.rom.blockSignals(True)
            e.rom.setCurrentIndex(max(0, e.rom.findData(self._rom)))
            e.rom.blockSignals(False)

    def _tempo_gewaehlt(self, _=None) -> None:
        self._tempo = float(self.einst_drucker.tempo.currentData())
        self.takt.set_tempo(self.beschreibung.nenntakt_hz, self._tempo)
        self._ton_anwenden()

    def _ton_aktion(self, an: bool) -> None:
        self._ton = bool(an)
        self._ton_anwenden()

    def _ton_anwenden(self) -> None:
        """Summer (Entwurf 49 §17): die Tonstrecke der Maschine hoerbar, wenn gewuenscht und ein Tempo gewaehlt ist (bei
        'unbegrenzt' gibt es keine Wirtszeit, an der ein Ton haengen koennte).  Der Kern rechnet nur, solange jemand zuhoert."""
        if self.emu is None or not hasattr(self, "act_ton"):
            return
        if self._ton and self._tempo > 0:
            if self.emu.audio_status() == "aus" and not self.emu.audio_start():
                self.statusBar().showMessage(f"Summer nicht hörbar: {self.emu.audio_fehler()}", 8000)
            self.emu.audio_tempo(self._tempo)
        else:
            self.emu.audio_stop()

    def _seite_gewaehlt(self, _=None) -> None:
        self._formular_zoll = int(self.einst_drucker.seite.currentData())
        self._formular_an_kern()

    # ── Papier ───────────────────────────────────────────────────────────────

    @property
    def papier(self) -> typen.Papier:
        return typen.geraet(self._geraet).papier

    def papierformat(self) -> typen.Papierformat:
        """Das eingelegte Format (ein am Geraet nicht moegliches wird zur Vorgabe des Geraets)."""
        return self.papier.format(self._papier_wahl)

    def _papier_anbieten(self) -> None:
        """Auswahl *Papier* (nur die Formate des Geraets) und *Formularlaenge* (nur SD 1157) zum aktuellen Grundgeraet."""
        e = self.einst_drucker
        e.papier.blockSignals(True)
        e.papier.clear()
        for s in self.papier.formate:
            fmt = typen.PAPIERFORMATE[s]
            e.papier.addItem(f"{fmt.text} ({fmt.breite_mm:g} × {fmt.hoehe_mm:g} mm)", s)
        e.papier.setCurrentIndex(max(0, e.papier.findData(self.papierformat().schluessel)))
        e.papier.setEnabled(len(self.papier.formate) > 1)
        e.papier.blockSignals(False)
        sd = self._geraet == "sd1157"
        for w in (e.seite_label, e.seite):
            w.setVisible(sd)

    def _papier_gewaehlt(self, _=None) -> None:
        self._papier_wahl = str(self.einst_drucker.papier.currentData())
        self._papier_an_blatt()

    def _papier_an_blatt(self) -> None:
        """Breite, linke Kante und Seitenhoehe des Papiers an die Blattansicht (in Blattpixeln/-zeilen des Kerns)."""
        xdpi, ydpi = (self.emu.printer_geometry() or (200, 144, 1))[:2]
        fmt = self.papierformat()
        self.blatt.set_papier(self.papier.x0_zoll * xdpi, fmt.breite_zoll * xdpi)
        self.blatt.set_formular_zeilen(int(round(fmt.hoehe_zoll * ydpi)))

    def _endlos_aktion(self, an: bool) -> None:
        self.blatt.set_endlos(an)

    def _leselinien_aktion(self, an: bool) -> None:
        self.blatt.set_leselinien(an)

    # ── Netz, Neustart, Bedienung ────────────────────────────────────────────

    def _netz_setzen(self, an: bool, neu_starten: bool = True) -> None:
        """Netz ein/aus.  Aus: Takt steht, Lampen dunkel, Blatt bleibt.  Ein: /RESET und weiter."""
        self._netz = bool(an)
        for a, w in ((self.act_power, an),):
            a.blockSignals(True)
            a.setChecked(w)
            a.blockSignals(False)
        self.act_power.setText("&Netz aus" if an else "&Netz ein")
        if not an:
            self._selbsttest_abbrechen()
        self.bedienfeld.set_netz(an)
        if an:
            if neu_starten:
                self.takt.stop()
                self.emu.reset()
            self.takt.start()
        else:
            self.takt.stop()
        self.aktualisieren()

    def _netz_aktion(self, an: bool) -> None:
        self._netz_setzen(an)

    def _netz_aus_bedienfeld(self, an: bool) -> None:
        self._netz_setzen(an)

    def _neustart(self) -> None:
        self._netz_setzen(True)

    def _taste(self, kern_id: int, gedrueckt: bool) -> None:
        if self._netz:
            self.emu.printer_key(kern_id, gedrueckt)

    def _dil_vorgabe_stellen(self) -> None:
        """DIL-Schalter auf die Vorgabe der Beschreibung (je Schalter wie von Hand: Kern und ``_dil``)."""
        b = self.beschreibung
        for i in range(b.dil_anzahl):
            self._schalter(b.dil_basis + i, bool(b.dil_vorgabe >> i & 1))
        if hasattr(self, "einst_dil") and self.emu is not None:
            self.einst_dil.aktualisieren(self.emu)

    def _schalter(self, kern_id: int, an) -> None:
        b = self.beschreibung
        ist_dil = b.dil_basis <= kern_id < b.dil_basis + b.dil_anzahl
        if not self._netz and not ist_dil:      # DIL-Schalter stellt man am Geraet gerade bei ausgeschaltetem Netz um
            return
        if kern_id == K.DRUCKER_SW_BETRIEBSART:
            self.emu.printer_switch_value(kern_id, int(an))
            self._betriebsart = ("aufwickeln", "schneiden", "endlos")[int(an)]
            return
        an = bool(an)
        self.emu.printer_switch(kern_id, an)
        if ist_dil:
            bit = 1 << (kern_id - b.dil_basis)
            self._dil = (self._dil | bit) if an else (self._dil & ~bit)

    # ── Selbsttest: die Tastengriffe des Geraets als Ablauf in Maschinenzeit ─

    def _selbsttest_starten(self) -> None:
        """*Drucker ▸ Selbsttest*: loest den Selbsttest so aus, wie es am Geraet mit den Tasten geht.

        Mit der Maus kann man keine Taste beim Einschalten halten; der Ablauf tut es.  Wartezeiten zaehlen in
        Maschinentakten (``gelaufene_takte``), nicht in Wirtszeit - bei jedem Tempo und im Test (``lauf``) gleich.
        Schritte: (frühestens nach Takten, spätestens nach Takten, Funktion, vorzeitig sobald gedruckt wird).
        """
        b, t = self.beschreibung, self.beschreibung.nenntakt_hz
        taste = lambda k, an: (lambda: self.emu.printer_key(k, an))           # noqa: E731
        self._selbsttest_abbrechen()
        if b.selbsttest == "einschalten":
            for k in b.selbsttest_tasten:
                self.emu.printer_key(k, True)
            self._netz_setzen(True)                                          # /RESET mit gehaltener Taste
            self._selbsttest_schritte = [
                (2 * t, 40 * t, lambda: [self.emu.printer_key(k, False) for k in b.selbsttest_tasten], True)]
        elif b.selbsttest == "offline_taste":
            aus, test = b.selbsttest_tasten
            schritte = []
            if self.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1:          # erst OFF LINE schalten
                self.emu.printer_key(aus, True)
                schritte += [(t // 4, t // 4, taste(aus, False), False)]
            # nach dem Loslassen von ON/OFF LINE eine halbe Sekunde Ruhe: frueher gedrueckt nimmt die Firmware TEST nicht an
            schritte += [(t // 2, t // 2, taste(test, True), False), (t // 2, t // 2, taste(test, False), False)]
            self._selbsttest_schritte = schritte
        else:                                                                # SD 1157: offline einschalten, dann TEST
            self.emu.printer_switch(K.DRUCKER_SW_ONLINE, False)
            self._netz_setzen(True)
            self._selbsttest_schritte = [(2 * t, 2 * t, taste(K.DRUCKER_TASTE_TEST, True), False),
                                         (t, 4 * t, taste(K.DRUCKER_TASTE_TEST, False), True)]
        self._selbsttest_marke = (self.emu.gelaufene_takte(), self.emu.printer_sheet_version())
        self.statusBar().showMessage("Selbsttest wird ausgelöst …", 5000)

    def _selbsttest_weiter(self) -> None:
        takte0, version0 = self._selbsttest_marke
        vergangen = self.emu.gelaufene_takte() - takte0
        mindest, hoechst, tun, bei_druck = self._selbsttest_schritte[0]
        gedruckt = bei_druck and self.emu.printer_sheet_version() != version0
        if vergangen >= hoechst or (vergangen >= mindest and gedruckt):
            self._selbsttest_schritte.pop(0)
            tun()
            self._selbsttest_marke = (self.emu.gelaufene_takte(), self.emu.printer_sheet_version())

    def _selbsttest_abbrechen(self) -> None:
        """Einen laufenden Ablauf beenden; gehaltene Tasten loslassen (Typwechsel, Netz aus, neuer Selbsttest)."""
        if self._selbsttest_schritte:
            for k in (*self.beschreibung.selbsttest_tasten, K.DRUCKER_TASTE_TEST):
                self.emu.printer_key(k, False)
        self._selbsttest_schritte = []

    def _blatt_leeren(self) -> None:
        self.emu.printer_sheet_clear()
        self.blatt.leeren()
        self.aktualisieren()

    # ── Ansicht ──────────────────────────────────────────────────────────────

    def _einpassen_aktion(self, an: bool) -> None:
        self.blatt.set_einpassen(an)

    def _zoom_plus(self) -> None:
        self.blatt.set_zoom(self.blatt.zoom() * 1.25)
        self.act_einpassen.blockSignals(True)
        self.act_einpassen.setChecked(False)
        self.act_einpassen.blockSignals(False)

    def _zoom_minus(self) -> None:
        self.blatt.set_zoom(self.blatt.zoom() / 1.25)
        self.act_einpassen.blockSignals(True)
        self.act_einpassen.setChecked(False)
        self.act_einpassen.blockSignals(False)

    def _folgen_aktion(self, an: bool) -> None:
        self.blatt.set_folgen(an)

    # ── Takt: Oberflaeche nachziehen ─────────────────────────────────────────

    def _bild(self, _n: int = 0) -> None:
        self.aktualisieren()

    def aktualisieren(self) -> None:
        """Blatt, Lampen und Statuszeile aus dem Kern nachziehen (auch von Tests gerufen)."""
        if self.emu is None:
            return
        self.blatt.aktualisieren(self.emu)
        self.bedienfeld.aktualisieren(self.emu)
        self.einst_dil.aktualisieren(self.emu)
        if self._selbsttest_schritte:
            self._selbsttest_weiter()
        if self.beschreibung.hat_vorsteck:
            self.beleg.aktualisieren(self.emu)
        if not self._netz:
            zustand = "Netz aus"
        else:
            zustand = "online" if self.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1 else "offline"
            if self.emu.printer_lamp(K.DRUCKER_LAMPE_FEHLER) == 1:
                zustand += " - FEHLER"
        self.st_zustand.zeige(zustand)
        self._komm_anzeigen()
        groesse = self.emu.printer_sheet_size()
        if groesse is not None:
            x, y = self.blatt.raster()
            self.st_blatt.zeige(f"Blatt {groesse[0] / x:.1f} × {groesse[1] / y:.1f} Zoll",
                                f"Bedrucktes Blatt: {groesse[0]} × {groesse[1]} Punkte, Raster {x} × {y} je Zoll")

    def _komm_text(self) -> str:
        """Schnittstellenwerte fuer die Statuszeile: Baudrate und Format so, wie die Firmware die SIO programmiert hat (die
        Firmware liest dafuer die DIL-Schalter beim Netz-Ein), dazu das Protokoll nach den DIL-Schaltern."""
        block = next(iter(self.seriell.bloecke()), None) if hasattr(self, "seriell") else None
        st = block._status if block is not None else None
        teile = []
        if st is not None and st.format_gueltig and st.baud_nenn:
            par = "NOEMS"[st.paritaet] if 0 <= st.paritaet <= 4 else "?"
            stopp = {2: "1", 3: "1.5", 4: "2"}.get(st.stopp_halbe, "?")
            teile.append(f"{st.baud_nenn} {st.daten}{par}{stopp}")
        p = typen.protokoll(self.beschreibung, self._dil)
        if p:
            teile.append(p)
        return " ".join(teile)

    def _komm_anzeigen(self) -> None:
        if hasattr(self, "st_komm"):
            self.st_komm.zeige(self._komm_text(), "Schnittstelle: Baudrate und Format, wie die Firmware die SIO eingestellt hat "
                                                  "(aus den DIL-Schaltern beim Netz-Ein), und die Flusssteuerung nach den DIL-Schaltern.")

    def _seriell_status(self, server: str, server_tipp: str, verbindung: str, verbindung_tipp: str) -> None:
        self._verbindung_anzeigen(server, "\n".join(t for t in (server_tipp, verbindung_tipp) if t))

    def _verbindung_anzeigen(self, server: str = "", tipp: str = "") -> None:
        """Statuszeile: die EINE Schnittstelle, immer mit "verbunden" oder "nicht verbunden" (Datei zaehlt als verbunden)."""
        if not hasattr(self, "st_verbindung"):
            return
        block = next(iter(self.seriell.bloecke()), None) if hasattr(self, "seriell") else None
        st = block._status if block is not None else None
        verbunden = st is not None and st.zustand == K.SER_VERBUNDEN
        tipp = "\n".join(t for t in (server, tipp) if t) or "Keine Verbindung - Einstellungen im Reiter Schnittstellen."
        self.st_verbindung.zeige(f"{self._schnittstelle_name()}: {'verbunden' if verbunden else 'nicht verbunden'}", tipp)

    def _lauffehler(self, text: str) -> None:
        self.statusBar().showMessage(f"Lauf angehalten: {text}", 10000)

    # ── Ausgabe ──────────────────────────────────────────────────────────────

    def _pdf_speichern(self, pfad: Optional[str] = None) -> bool:
        if pfad is None:
            vorschlag = str(Path(self._pdf_startordner()) / "blatt.pdf")
            pfad, _ = QFileDialog.getSaveFileName(self, "Blatt als PDF speichern", vorschlag, "PDF (*.pdf)")
        if not pfad:
            return False
        if not pfad.lower().endswith(".pdf"):
            pfad += ".pdf"
        self._pdf_ordner = str(Path(pfad).resolve().parent)
        kopie = self._kopie_mit_text()
        n = ausgabe.pdf_speichern(pfad, kopie, self.papier, self.papierformat().schluessel, self.blatt.leselinien())
        self.statusBar().showMessage(f"{n} Punkte nach {pfad} geschrieben", 8000)
        return True

    def _kopie_mit_text(self):
        """Blatt samt Textschicht (Entwurf 49 §16) - fuer PDF und Zwischenablage."""
        kopie = self.blatt.kopie()
        kopie.text = self.emu.printer_text() if self.emu is not None else []
        kopie.text_luecken = self._geraet == "sd1157"   # liest die Zelle des Leerzeichens nicht immer (Merkposten 52)
        return kopie

    def _text_kopieren(self) -> str:
        text = ausgabe.blatt_text(self._kopie_mit_text())
        QApplication.clipboard().setText(text)
        n = text.count("\n")
        self.statusBar().showMessage(f"{n} Zeilen Text in die Zwischenablage kopiert" if n
                                     else "Das Blatt enthält keinen Text", 8000)
        return text

    def _pdf_startordner(self) -> str:
        """Ordner des Speicherdialogs: der zuletzt benutzte, sonst der Arbeitsordner des Anwenders
        (``~/Dokumente/K1520emu``, wie Disketten und DiskTool-Dateien) - nie das Programmverzeichnis."""
        if self._pdf_ordner and Path(self._pdf_ordner).is_dir():
            return self._pdf_ordner
        daten = paths.user_data_dir()
        if daten.is_dir():
            return str(daten)
        docs = paths.documents_dir()
        return str(docs if docs is not None and docs.is_dir() else Path.home())

    def _drucken(self) -> bool:
        printer = QPrinter(QPrinter.HighResolution)
        kopie, fmt = self.blatt.kopie(), self.papierformat().schluessel
        ausgabe.seite_einrichten(printer, self.papier, fmt)      # eingelegtes Format statt der Systemvorgabe (oft US Letter)
        dlg = self._druckdialog(printer, self)
        try:
            if dlg.exec() != QPrintDialog.Accepted:
                return False
            n = ausgabe.drucken(printer, kopie, self.papier, fmt, self.blatt.leselinien())
        finally:
            # Windows: der QPrinter haelt eine Ausgabedatei (Druck in PDF) bis zu SEINEM Ende offen, painter.end() reicht
            # nicht (WinError 32, CI 2026-12-21).  Dialog (ein Kind des Fensters, haelt den Drucker) und Drucker freigeben.
            if isinstance(dlg, QObject) and shiboken6.isValid(dlg):
                shiboken6.delete(dlg)
            del dlg
            shiboken6.delete(printer)
        self.statusBar().showMessage(f"{n} Punkte gedruckt", 8000)
        return True

    # ── Hilfe ────────────────────────────────────────────────────────────────

    def _diskkatalog_starten(self) -> None:
        """DiskKatalog als eigenes Programm daneben oeffnen."""
        try:
            programme.programm_starten(programme.DISKKATALOG)
        except RuntimeError as e:
            QMessageBox.warning(self, "DiskKatalog", str(e))

    def open_help(self) -> HelpWindow:
        if self._hilfe is not None and self._hilfe.isVisible():
            self._hilfe.raise_()
            self._hilfe.activateWindow()
            return self._hilfe
        self._hilfe = HelpWindow(self, "K1520 Printer - Handbuch", HANDBUCH)
        self._hilfe.show()
        return self._hilfe

    def _ueber_dialog(self) -> None:
        try:
            lib = K.K1520Emulator.version()
        except Exception as e:                                   # noqa: BLE001
            lib = f"nicht geladen ({e})"
        QMessageBox.about(self, "Über K1520 Printer",
                          f"<h3>K1520 Printer</h3><p>Hardware-Emulator der Nadeldrucker aus den Produktlinien K631x und SD 1157: "
                          f"die Original-Firmware läuft, das Blatt entsteht Punkt für Punkt.</p>"
                          f"<p>Version: {_version.fassung()}<br>Kern: {lib}</p>")

    # ── Konfiguration, Schliessen ────────────────────────────────────────────

    def _standard_zuruecksetzen(self, fragen: bool = True) -> None:
        """*Datei ▸ Standard zurücksetzen*: Fenster, Kästen, Ansicht, Tempo, Seitenlänge und DIL-Schalter wie nach der Installation
        (V.24: 9600 Baud 8N1 DTR, Festlegung des Anwenders 2026-12-21).  Die DIL-Schalter stellt der Kern ohne Neuanlage um; die
        Firmware liest sie beim naechsten Netz-Ein - wie am Geraet.

        Grundgeraet, Interface-Kassette, Speicherkassette und Schnittstellen bleiben: sie zu aendern legte den Drucker neu an und
        leerte das Blatt.  Die gespeicherte Konfiguration wird sofort überschrieben - deshalb die Rückfrage.
        """
        if fragen and not self._frage(
                "Standard zurücksetzen",
                "Fenstergröße, Kästen, Ansicht (Einpassen, Folgen), Tempo, Seitenlänge und DIL-Schalter auf die Auslieferung "
                "zurücksetzen?\n\nDie gespeicherte Konfiguration wird dabei überschrieben.  Die DIL-Schalter wirken ab dem nächsten "
                "Netz-Ein.  Grundgerät, Interface-Kassette, Speicherkassette und Schnittstellen bleiben, das Blatt bleibt."):
            return
        vorgabe = konfig.standard()
        allg, dr, w = (vorgabe.get(k, {}) or {} for k in ("general", "printer", "window"))
        self.restoreState(self._standard_kaesten, self.KAESTEN_STAND)
        QTimer.singleShot(0, self._kaesten_vorgabe)
        for d in (self.dock_einstellungen, self.dock_bedienfeld):
            d.setVisible(True)
            d.setFloating(False)
        self.dock_beleg.setVisible(self.beschreibung.hat_vorsteck)
        if self.isMaximized() or self.isFullScreen():
            self.showNormal()
        self.resize(int(w.get("width", self.DEFAULT_WIDTH)), int(w.get("height", self.DEFAULT_HEIGHT)))
        e = self.einst_drucker
        e.tempo.setCurrentIndex(max(0, e.tempo.findData(konfig.tempo_waehlbar(allg.get("speed", 1.0)))))
        e.seite.setCurrentIndex(max(0, e.seite.findData(konfig.zoll_waehlbar(dr.get("formular_zoll", 12)))))
        self.act_einpassen.setChecked(bool(dr.get("einpassen", True)))
        self.act_folgen.setChecked(bool(dr.get("folgen", True)))
        self.act_endlos.setChecked(bool(dr.get("endlos", True)))
        self.act_leselinien.setChecked(bool(dr.get("leselinien", False)))
        self.act_ton.setChecked(bool(dr.get("ton", True)))
        self._dil_vorgabe_stellen()
        try:
            konfig.speichern(self.konfig_lesen(), self._konfig_pfad)
        except Exception as ex:                                  # noqa: BLE001
            self.statusBar().showMessage(f"Konfiguration nicht gespeichert: {ex}", 8000)

    def konfig_lesen(self) -> dict:
        return {
            "general": {"geraet": self._geraet, "interface": self._interface, "rom": self._rom, "speed": self._tempo},
            "printer": {"betriebsart": self._betriebsart, "dil": self._dil,
                        "online": self.emu.printer_switch_get(K.DRUCKER_SW_ONLINE) == 1,
                        "formular_zoll": self._formular_zoll, "zoom": round(self.blatt.zoom(), 4),
                        "einpassen": self.blatt.einpassen(), "folgen": self.blatt.folgen(),
                        "papier": self.papierformat().schluessel, "endlos": self.blatt.endlos(),
                        "leselinien": self.blatt.leselinien(), "ton": self._ton,
                        "pdf_ordner": self._pdf_ordner},
            "schnittstellen": self.seriell.zustand_lesen(),
            "window": {"width": self.width(), "height": self.height(),
                       "dock_state": base64.b64encode(bytes(self.saveState(self.KAESTEN_STAND))).decode("ascii")},
        }

    def closeEvent(self, ev) -> None:
        try:
            konfig.speichern(self.konfig_lesen(), self._konfig_pfad)
        except Exception as e:                                   # noqa: BLE001 - Schliessen darf nicht scheitern
            print(f"[config] nicht gespeichert: {e}")
        self.takt.beenden()
        self.seriell.beenden()
        if self.emu is not None:
            self.emu.audio_stop()
        super().closeEvent(ev)
