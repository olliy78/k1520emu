"""Der Launcher von DiskKatalog: kleines Fenster um den Dienst (Entwurf 54 §8).

Zwei Zusagen tragen den Aufbau: kein Dienstaufruf im GUI-Faden (:mod:`.steuerung`), und der
Startlink enthaelt einen Einmalschluessel - er wird je Oeffnen frisch geholt und nie
protokolliert.
"""

from __future__ import annotations

import copy
import logging
import os
import signal
import threading
import time
import webbrowser
from pathlib import Path

from PySide6.QtCore import QTimer, QUrl
from PySide6.QtGui import QAction, QDesktopServices, QFont, QIcon
from PySide6.QtWidgets import (QApplication, QDialog, QDialogButtonBox, QFileDialog,
                               QFormLayout, QHBoxLayout, QLabel, QLineEdit, QMainWindow,
                               QMessageBox, QPlainTextEdit, QProgressBar, QPushButton,
                               QVBoxLayout, QWidget)

from app import programme, version
from app.diskkatalog import konfig as konfiguration
from app.diskkatalog.dienst import Dienst, laufende_instanz
from app.diskkatalog.modelle import SammlungFehler
from app.ui_dateidialoge import qt_dateidialoge
from app.ui_help import HelpWindow

from .einstellungen import EinstellungenDialog
from .steuerung import Steuerung

_log = logging.getLogger(__name__)

TITEL = "DiskKatalog"
_PAKET = Path(__file__).resolve().parents[1]
HANDBUCH = _PAKET / "help" / "handbuch.md"
SYMBOL = _PAKET / "web" / "symbol.svg"

#: Wie oft der Zustand abgefragt wird (ms).
TAKT_MS = 1500
#: Bleibt der Start so lange ohne Antwort, erscheint das Fenster trotzdem (ms).
ZEIGEN_NACH_MS = 2000
#: So lange wird bei zwei gleichzeitigen Starts auf den Sieger gewartet (s).
INSTANZ_WARTEN = 15.0


# ─── Browser ──────────────────────────────────────────────────────────────────

def browser_oeffnen(adresse: str) -> bool:
    """``adresse`` im Browser oeffnen.  Die Adresse ist geheim: nie protokollieren."""
    try:
        if QDesktopServices.openUrl(QUrl(adresse)):
            return True
    except Exception:                                                # noqa: BLE001
        pass
    try:
        return bool(webbrowser.open(adresse))
    except Exception:                                                # noqa: BLE001
        return False


class AdresseDialog(QDialog):
    """Ersatzweg, wenn sich kein Browser oeffnen laesst: Adresse zum Kopieren."""

    def __init__(self, adresse: str, parent=None):
        super().__init__(parent)
        self.setWindowTitle(TITEL)
        self.feld = QLineEdit(adresse)
        self.feld.setReadOnly(True)
        self.feld.setCursorPosition(0)
        knoepfe = QDialogButtonBox(QDialogButtonBox.Close)
        knoepfe.button(QDialogButtonBox.Close).setText("Schließen")
        self.btn_kopieren = knoepfe.addButton("Kopieren", QDialogButtonBox.ActionRole)
        self.btn_kopieren.clicked.connect(
            lambda: QApplication.clipboard().setText(self.feld.text()))
        knoepfe.rejected.connect(self.reject)
        lay = QVBoxLayout(self)
        text = QLabel("Der Browser ließ sich nicht öffnen.  Diese Adresse in den Browser "
                      "kopieren (sie gilt einmal und nur wenige Minuten):")
        text.setWordWrap(True)
        lay.addWidget(text)
        lay.addWidget(self.feld)
        lay.addWidget(knoepfe)
        self.setMinimumWidth(520)


def im_browser_zeigen(adresse: str, parent=None) -> None:
    if not browser_oeffnen(adresse):
        AdresseDialog(adresse, parent).exec()


# ─── Fenster ──────────────────────────────────────────────────────────────────

class Launcher(QMainWindow):
    """``starten()`` faehrt den Dienst hoch, ``beenden()`` faehrt alles herunter.

    ``nach_ende`` wird gerufen, wenn kein Faden des Dienstes mehr lebt.
    """

    def __init__(self, konfig: konfiguration.Konfig, *, nach_ende=None):
        super().__init__()
        self.dienst = Dienst(konfig)
        self.konfig = copy.deepcopy(konfig)
        self.steuerung = Steuerung(self.dienst, self)
        self.nach_ende = nach_ende
        self.laeuft = False                 # laeuft der Dienst
        self.fertig = False                 # alles abgebaut
        self.status: dict = {}
        self._stoppt = False
        self._fragt = False
        self._beschaeftigt = False          # Start/Stopp/Uebernehmen unterwegs
        self._status_offen = False
        self._gezeigt = False
        self._abbruch = threading.Event()
        self._hilfe = None

        self.setWindowTitle(TITEL)
        self.setWindowIcon(QIcon(str(SYMBOL)))
        self._baue_menue()
        self._baue_inhalt()
        groesse = konfig.fenster
        breite, hoehe = groesse.get("breite"), groesse.get("hoehe")
        if isinstance(breite, int) and isinstance(hoehe, int):
            self.resize(min(max(breite, 420), 4000), min(max(hoehe, 360), 3000))
        else:
            self.resize(560, 520)

        self.steuerung.ereignis.connect(self._ereignis)
        self.takt = QTimer(self)
        self.takt.setInterval(TAKT_MS)
        self.takt.timeout.connect(self.status_holen)
        self._anzeigen()
        if konfig.gesperrt:
            self.melden("Die Konfiguration ist nicht lesbar; Änderungen werden nicht gespeichert.")

    # ── Aufbau ───────────────────────────────────────────────────────────────

    def _aktion(self, text: str, ziel) -> QAction:
        a = QAction(text, self)
        a.triggered.connect(lambda *_: ziel())
        return a

    def _baue_menue(self) -> None:
        # Bewusst ohne Tastenkuerzel.
        self.act_archiv = self._aktion("&Archivordner wählen…", self.archiv_waehlen)
        self.act_eingang = self._aktion("&Eingangsordner wählen…", self.eingang_waehlen)
        self.act_einstellungen = self._aktion("Ein&stellungen…", self.einstellungen)
        self.act_beenden = self._aktion("&Beenden", self.close)
        self.act_disktool = self._aktion("&k1520DiskTool starten", self.disktool_starten)
        self.act_hilfe = self._aktion("&Handbuch…", self.open_help)
        self.act_ueber = self._aktion("Ü&ber DiskKatalog…", self.ueber)
        m = self.menuBar().addMenu("&Datei")
        m.addActions([self.act_archiv, self.act_eingang, self.act_einstellungen])
        m.addSeparator()
        m.addAction(self.act_beenden)
        m = self.menuBar().addMenu("&Werkzeuge")
        m.addAction(self.act_disktool)
        m = self.menuBar().addMenu("&Hilfe")
        m.addActions([self.act_hilfe, self.act_ueber])

    def _ordnerzeile(self, ziel):
        feld = QLineEdit()
        feld.setReadOnly(True)
        feld.setPlaceholderText("noch nicht gewählt")
        knopf = QPushButton("Wählen…")
        knopf.clicked.connect(lambda *_: ziel())
        zeile = QHBoxLayout()
        zeile.addWidget(feld, 1)
        zeile.addWidget(knopf)
        return feld, knopf, zeile

    def _baue_inhalt(self) -> None:
        mitte = QWidget()
        lay = QVBoxLayout(mitte)

        self.hinweis = QLabel(
            "Willkommen.  Wählen Sie zuerst den <b>Archivordner</b>: den Ordner, in dem die "
            "Diskettenarchive (.zip) liegen oder künftig liegen sollen.")
        self.hinweis.setWordWrap(True)
        self.hinweis.setStyleSheet("QLabel { border: 1px solid palette(highlight); "
                                   "border-radius: 4px; padding: 8px; }")
        lay.addWidget(self.hinweis)

        ordner = QFormLayout()
        self.feld_archiv, self.btn_archiv, zeile = self._ordnerzeile(self.archiv_waehlen)
        ordner.addRow("Archivordner:", zeile)
        self.feld_eingang, self.btn_eingang, zeile = self._ordnerzeile(self.eingang_waehlen)
        ordner.addRow("Eingangsordner:", zeile)
        lay.addLayout(ordner)

        stand = QFormLayout()
        self.st_zustand = QLabel()
        fett = QFont(self.st_zustand.font())
        fett.setBold(True)
        self.st_zustand.setFont(fett)
        self.st_bestand = QLabel("–")
        self.st_abgleich = QLabel("–")
        self.st_auftraege = QLabel("–")
        stand.addRow("Zustand:", self.st_zustand)
        stand.addRow("Bestand:", self.st_bestand)
        stand.addRow("Abgleich:", self.st_abgleich)
        stand.addRow("Offene Aufträge:", self.st_auftraege)
        lay.addLayout(stand)

        self.balken = QProgressBar()
        self.balken.setFormat("%v von %m")
        self.balken.hide()
        lay.addWidget(self.balken)

        self.btn_fehlende = QPushButton()
        self.btn_fehlende.clicked.connect(lambda *_: self.fehlende_entfernen())
        self.btn_fehlende.hide()
        lay.addWidget(self.btn_fehlende)

        self.btn_browser = QPushButton("Im Browser öffnen")
        gross = QFont(self.btn_browser.font())
        gross.setPointSizeF(gross.pointSizeF() * 1.3)
        gross.setBold(True)
        self.btn_browser.setFont(gross)
        self.btn_browser.setMinimumHeight(52)
        self.btn_browser.setDefault(True)
        self.btn_browser.clicked.connect(lambda *_: self.im_browser())
        lay.addWidget(self.btn_browser)

        reihe = QHBoxLayout()
        self.btn_abgleich = QPushButton("Jetzt abgleichen")
        self.btn_abgleich.clicked.connect(lambda *_: self.abgleichen())
        self.btn_dienst = QPushButton("Dienst beenden")
        self.btn_dienst.clicked.connect(lambda *_: self.dienst_umschalten())
        self.btn_einstellungen = QPushButton("Einstellungen…")
        self.btn_einstellungen.clicked.connect(lambda *_: self.einstellungen())
        self.btn_hilfe = QPushButton("Handbuch")
        self.btn_hilfe.clicked.connect(lambda *_: self.open_help())
        for knopf in (self.btn_abgleich, self.btn_dienst, self.btn_einstellungen, self.btn_hilfe):
            reihe.addWidget(knopf)
        lay.addLayout(reihe)

        self.meldungen = QPlainTextEdit()
        self.meldungen.setReadOnly(True)
        self.meldungen.setMaximumBlockCount(200)
        self.meldungen.setPlaceholderText("Meldungen")
        lay.addWidget(self.meldungen, 1)
        self.setCentralWidget(mitte)

    # ── Anzeige ──────────────────────────────────────────────────────────────

    def melden(self, text: str) -> None:
        self.meldungen.appendPlainText(f"{time.strftime('%H:%M')}  {text}")

    def _zustandstext(self) -> str:
        if self._stoppt:
            return "wird beendet …"
        if self._beschaeftigt:
            return "bitte warten …"
        if not self.laeuft:
            return "gestoppt"
        if not self.konfig.archiv_ordner:
            return "läuft – kein Archivordner gewählt"
        if self.status.get("ordner_da") is False:
            return "Ordner fehlt"
        return "läuft"

    def _anzeigen(self) -> None:
        self.feld_archiv.setText(self.konfig.archiv_ordner)
        self.feld_eingang.setText(self.konfig.eingang_ordner)
        self.feld_archiv.setToolTip(self.konfig.archiv_ordner)
        self.feld_eingang.setToolTip(self.konfig.eingang_ordner)
        self.hinweis.setVisible(not self.konfig.archiv_ordner)
        self.st_zustand.setText(self._zustandstext())

        frei = not (self._beschaeftigt or self._stoppt)
        for w in (self.btn_archiv, self.btn_eingang, self.btn_einstellungen, self.act_archiv,
                  self.act_eingang, self.act_einstellungen, self.btn_dienst):
            w.setEnabled(frei)
        self.btn_dienst.setText("Dienst beenden" if self.laeuft else "Dienst starten")
        self.btn_browser.setEnabled(frei and self.laeuft)
        self.btn_abgleich.setEnabled(frei and self.laeuft and bool(self.konfig.archiv_ordner))

        s = self.status if self.laeuft else {}
        z = s.get("zaehler")
        if z:
            text = f"{z['archive']} Disketten, {z['dateien']} Dateien"
            if z.get("fehler"):
                text += f", {z['fehler']} fehlerhaft"
            self.st_bestand.setText(text)
        else:
            self.st_bestand.setText("–")
        abgleich = s.get("abgleich", {})
        letzter = abgleich.get("letzter", {})
        if not s or not self.konfig.archiv_ordner:
            text = "–"
        elif abgleich.get("laeuft"):
            text = "läuft …"
        elif s.get("ordner_da") is False:
            text = "Ordner nicht erreichbar"
        elif "neu" in letzter:
            text = (f"{letzter['neu']} neu, {letzter['geaendert']} geändert, "
                    f"{letzter['geloescht']} entfernt")
            if letzter.get("wartend"):         # erst beim naechsten Lauf gelesen
                text += f", {letzter['wartend']} folgen"
        else:
            text = "–"
        self.st_abgleich.setText(text)
        self.st_auftraege.setText(str(s["offen"]) if "offen" in s else "–")
        fehlend = letzter.get("rueckfrage", 0) if s else 0
        self.btn_fehlende.setText(f"{fehlend} fehlende Archive aus dem Index entfernen…")
        self.btn_fehlende.setVisible(bool(fehlend))
        self.btn_fehlende.setEnabled(frei)
        if not abgleich.get("laeuft"):
            self.balken.hide()

    def _ereignis(self, name: str, daten: dict) -> None:
        if self._stoppt:
            return
        if name == "abgleich_fortschritt":
            gesamt = daten.get("gesamt", 0)
            if gesamt:
                self.balken.setRange(0, gesamt)
                self.balken.setValue(daten.get("erledigt", 0))
                self.balken.setVisible(daten.get("erledigt", 0) < gesamt)
        elif name == "abgleich":
            self.balken.hide()
            if daten.get("fehler"):
                self.melden(f"Abgleich: {daten['fehler']} Archive sind fehlerhaft.")
            self.status_holen()
        elif name == "auftrag":
            zustand = daten.get("zustand")
            text = {"fertig": "ist fertig", "fehler": "ist gescheitert",
                    "rueckfrage": "wartet auf eine Antwort im Browser"}.get(zustand)
            if text:
                grund = f": {daten['meldung']}" if zustand == "fehler" and daten.get("meldung") else ""
                self.melden(f"Auftrag {daten.get('id')} {text}{grund}")
                self.status_holen()

    def status_holen(self) -> None:
        if self._status_offen or self._beschaeftigt or self._stoppt or not self.laeuft:
            return
        self._status_offen = True
        self.steuerung.auftrag(self._status_arbeit, self._status_fertig)

    def _status_arbeit(self):
        d = self.dienst
        if d.http is None:
            return None
        da = bool(d.archiv_ordner) and os.path.isdir(d.archiv_ordner)
        if da:
            d.auftraege_starten()           # ein spaet erschienenes Netzlaufwerk
        status = d.status()
        status["ordner_da"] = da if d.archiv_ordner else None
        status["offen"] = self._offene()
        return status

    def _status_fertig(self, status, fehler) -> None:
        self._status_offen = False
        if self._stoppt:
            return
        if fehler is None and status is not None:
            self.status = status
            self._anzeigen()

    def _offene(self) -> int:
        """Nur im Arbeitsfaden rufen."""
        a = self.dienst.auftraege
        return len(a.liste(offen=True, grenze=1000)) if a is not None else 0

    def zeigen(self) -> None:
        if not (self._gezeigt or self._stoppt):
            self._gezeigt = True
            self.show()

    # ── Start und Ende ───────────────────────────────────────────────────────

    def starten(self) -> None:
        if self._beschaeftigt or self._stoppt or self.laeuft:
            return
        self._beschaeftigt = True
        self._anzeigen()
        QTimer.singleShot(ZEIGEN_NACH_MS, self.zeigen)
        self.steuerung.auftrag(self._start_arbeit, self._start_fertig)

    def _start_arbeit(self):
        try:
            self.dienst.start()
        except SammlungFehler as e:
            if e.kennung != "laeuft_schon":
                raise
            # Zwei gleichzeitige Starts: der Sieger schreibt seine Instanzdatei gleich.
            ende = time.monotonic() + INSTANZ_WARTEN
            while not self._abbruch.is_set():
                adresse = laufende_instanz(self.dienst.konfig)
                if adresse:
                    return adresse
                if time.monotonic() >= ende:
                    raise
                self._abbruch.wait(0.1)
        return None

    def _start_fertig(self, fremde, fehler) -> None:
        self._beschaeftigt = False
        if self._stoppt:
            return
        if fremde:                          # ein anderer war schneller: nur seinen Browser
            self.hide()
            im_browser_zeigen(fremde)
            self.beenden(fragen=False)
            return
        self.laeuft = fehler is None
        if self.laeuft:
            self.takt.start()
        self._anzeigen()
        self.zeigen()
        if fehler is None:
            self.status_holen()
        else:
            text = _fehlertext(fehler)
            self.melden(f"Der Dienst ließ sich nicht starten: {text}")
            QMessageBox.warning(self, TITEL, f"Der Dienst ließ sich nicht starten.\n\n{text}")

    def dienst_umschalten(self) -> None:
        if not self.laeuft:
            self.starten()
            return
        self._nach_offenen(self._dienst_beenden, "Dienst beenden")

    def _dienst_beenden(self) -> None:
        self._beschaeftigt = True
        self.takt.stop()
        self._anzeigen()
        self.steuerung.auftrag(self.dienst.stop, self._gestoppt)

    def _gestoppt(self, _erg, fehler) -> None:
        self._beschaeftigt = False
        self.laeuft = False
        self.status = {}
        if fehler is not None:
            self.melden(f"Beim Beenden des Dienstes: {_fehlertext(fehler)}")
        if not self._stoppt:
            self._anzeigen()

    def _nach_offenen(self, weiter, titel: str, abgelehnt=None) -> None:
        """``weiter()`` rufen; sind Auftraege offen, vorher nachfragen."""
        def geprueft(offen, fehler):
            if self._stoppt:
                return
            if fehler is None and offen:
                antwort = QMessageBox.question(
                    self, titel,
                    f"Es sind noch {offen} Aufträge offen.  Laufende werden dabei abgebrochen, "
                    "wartende bleiben für den nächsten Start.\n\nTrotzdem beenden?",
                    QMessageBox.Yes | QMessageBox.No, QMessageBox.No)
                if antwort != QMessageBox.Yes or self._stoppt:
                    if abgelehnt:
                        abgelehnt()
                    return
            weiter()

        self.steuerung.auftrag(self._offene, geprueft)

    def beenden(self, *, fragen: bool = True) -> None:
        if self.fertig or self._stoppt:
            return
        if not fragen:
            self._stoppen()
            return
        if self._fragt:
            return
        self._fragt = True

        def abgelehnt():
            self._fragt = False

        self._nach_offenen(self._stoppen, "DiskKatalog beenden", abgelehnt)

    def _stoppen(self) -> None:
        if self._stoppt:
            return
        self._stoppt = True
        self._abbruch.set()
        self.takt.stop()
        groesse = {"breite": self.width(), "hoehe": self.height()} if self._gezeigt else None
        self._anzeigen()

        def arbeit():
            try:
                if groesse and self.dienst.konfig.fenster != groesse:
                    self.dienst.konfig.fenster = groesse
                    konfiguration.schreiben(self.dienst.konfig)
            except OSError as e:
                _log.warning("Fenstergroesse nicht gespeichert: %s", e)
            finally:
                self.dienst.stop()

        self.steuerung.auftrag(arbeit, self._ende)

    def _ende(self, _erg, fehler) -> None:
        if fehler is not None:
            _log.error("Beenden: %s", fehler)
        self.steuerung.ende()
        self.fertig = True
        self.laeuft = False
        if self._hilfe is not None:
            self._hilfe.close()
        self.close()
        if self.nach_ende:
            self.nach_ende()

    def abschliessen(self) -> None:
        """Nach der Ereignisschleife: falls sie anders endete, hier (blockierend) abbauen."""
        if not self.fertig:
            self._stoppt = True
            self._abbruch.set()
            self.takt.stop()
            self.steuerung.ende()
            self.dienst.stop()
            self.fertig = True

    def closeEvent(self, ereignis) -> None:                          # noqa: N802
        if self.fertig:
            ereignis.accept()
            return
        ereignis.ignore()
        self.beenden()

    # ── Bedienung ────────────────────────────────────────────────────────────

    def im_browser(self) -> None:
        if not self.laeuft or self._stoppt:
            return

        def fertig(adresse, fehler):
            if self._stoppt:
                return
            if fehler is not None:
                self.melden(f"Kein Startlink: {_fehlertext(fehler)}")
                return
            im_browser_zeigen(adresse, self)

        self.steuerung.auftrag(self.dienst.startlink, fertig)

    def abgleichen(self, bestaetigt: bool = False) -> None:
        def arbeit():
            ueberwacher = self.dienst.ueberwacher
            if ueberwacher is None:
                raise SammlungFehler("ordner_fehlt", "Es ist kein Archivordner eingestellt.")
            ueberwacher.anstossen(bestaetigt)

        def fertig(_erg, fehler):
            if fehler is not None:
                self.melden(_fehlertext(fehler))
            elif not self._stoppt:
                self.melden("Abgleich angestoßen.")
                self.status_holen()

        self.steuerung.auftrag(arbeit, fertig)

    def fehlende_entfernen(self) -> None:
        antwort = QMessageBox.question(
            self, "Fehlende Archive",
            "Die fehlenden Archive aus dem Index entfernen?\n\nNur bejahen, wenn sie wirklich "
            "gelöscht sind – nicht, wenn ein Laufwerk oder NAS gerade fehlt.",
            QMessageBox.Yes | QMessageBox.No, QMessageBox.No)
        if antwort == QMessageBox.Yes and not self._stoppt:
            self.abgleichen(bestaetigt=True)

    def _ordner_dialog(self, titel: str, bisher: str) -> str:
        start = bisher if bisher and os.path.isdir(bisher) else str(Path.home())
        return QFileDialog.getExistingDirectory(self, titel, start)

    def archiv_waehlen(self) -> None:
        self._ordner_waehlen("archiv_ordner", "Archivordner wählen")

    def eingang_waehlen(self) -> None:
        self._ordner_waehlen("eingang_ordner", "Eingangsordner wählen")

    def _ordner_waehlen(self, feld: str, titel: str) -> None:
        if self._beschaeftigt or self._stoppt:
            return
        ordner = self._ordner_dialog(titel, getattr(self.konfig, feld))
        if ordner and not self._stoppt:
            neu = copy.deepcopy(self.konfig)
            setattr(neu, feld, os.path.abspath(ordner))
            self.uebernehmen(neu)

    def einstellungen(self) -> None:
        if self._beschaeftigt or self._stoppt:
            return
        dialog = EinstellungenDialog(self.konfig, self)
        if dialog.exec() == QDialog.Accepted and not self._stoppt:
            self.uebernehmen(dialog.konfig())

    def uebernehmen(self, neu: konfiguration.Konfig) -> None:
        """Einstellungen wirksam machen und speichern; bei Ablehnung bleibt alles beim Alten."""
        if neu == self.konfig or self._beschaeftigt or self._stoppt:
            return
        self._beschaeftigt = True
        self._anzeigen()
        self.steuerung.auftrag(lambda: self._uebernehmen_arbeit(neu), self._uebernommen)

    def _uebernehmen_arbeit(self, neu):
        d = self.dienst
        alt = copy.deepcopy(d.konfig)
        try:
            d.konfig_uebernehmen(neu)
        except SammlungFehler as e:
            if e.kennung != "auftraege_laufen":
                self._zurueck(alt)
            raise
        except Exception:
            self._zurueck(alt)
            raise
        try:
            konfiguration.schreiben(d.konfig)
        except OSError as e:
            return copy.deepcopy(d.konfig), f"Einstellungen nicht gespeichert: {e}"
        return copy.deepcopy(d.konfig), ""

    def _zurueck(self, alt) -> None:
        d = self.dienst
        try:
            if d.http is None:
                d.konfig = alt
                if self.laeuft:
                    d.start()
            else:
                d.konfig_uebernehmen(alt)
        except Exception:                                            # noqa: BLE001
            _log.exception("Alte Einstellungen nicht wiederhergestellt")

    def _uebernommen(self, erg, fehler) -> None:
        self._beschaeftigt = False
        if self._stoppt:
            return
        if fehler is None:
            self.konfig, warnung = erg
            self.status = {}
            if warnung:
                self.melden(warnung)
        else:
            self.laeuft = self.dienst.http is not None
        self._anzeigen()
        self.status_holen()
        if fehler is not None:
            text = _fehlertext(fehler)
            self.melden(f"Nicht übernommen: {text}")
            QMessageBox.warning(self, TITEL, f"Die Änderung wurde nicht übernommen.\n\n{text}")

    def disktool_starten(self) -> None:
        try:
            programme.programm_starten(programme.DISKTOOL)
        except RuntimeError as e:
            QMessageBox.warning(self, "k1520DiskTool", str(e))

    def open_help(self) -> HelpWindow:
        if self._hilfe is None or not self._hilfe.isVisible():
            self._hilfe = HelpWindow(self, "DiskKatalog — Handbuch", HANDBUCH)
            self._hilfe.show()
        else:
            self._hilfe.raise_()
            self._hilfe.activateWindow()
        return self._hilfe

    def ueber(self) -> None:
        QMessageBox.about(
            self, "Über DiskKatalog",
            f"<h3>DiskKatalog</h3><p>Index, Suche und Pflege der Diskettenarchive des "
            f"k1520DiskTool.</p><p>Fassung {version.fassung()}</p>")


def _fehlertext(fehler: Exception) -> str:
    return fehler.text if isinstance(fehler, SammlungFehler) else str(fehler)


# ─── Einstieg ─────────────────────────────────────────────────────────────────

def main() -> int:
    """Fenster zeigen; laeuft schon eine Instanz, nur deren Browser oeffnen."""
    qt_dateidialoge()
    app = QApplication.instance() or QApplication(["diskkatalog"])
    app.setOrganizationName("k1520emu")
    app.setApplicationName(TITEL)
    app.setQuitOnLastWindowClosed(False)    # beendet wird erst, wenn der Dienst steht

    signale = []
    vorher = {}
    for name in ("SIGINT", "SIGTERM", "SIGBREAK"):
        if hasattr(signal, name):
            nr = getattr(signal, name)
            vorher[nr] = signal.signal(nr, lambda *_: signale.append(True))
    fenster = None

    def signal_pruefen():
        # Der Takt holt Python zugleich aus Qts Schleife, damit die Handler laufen.
        if not signale:
            return
        for w in app.topLevelWidgets():
            if isinstance(w, QDialog) and w.isVisible():
                w.reject()
        if fenster is not None:
            fenster.beenden(fragen=False)

    ticker = QTimer()
    ticker.timeout.connect(signal_pruefen)
    ticker.start(200)
    try:
        konfig = konfiguration.laden()
        adresse = laufende_instanz(konfig)
        if adresse:
            im_browser_zeigen(adresse)
            return 0
        if signale:
            return 0
        fenster = Launcher(konfig, nach_ende=app.quit)
        fenster.starten()
        try:
            app.exec()
        finally:
            fenster.abschliessen()
        return 0
    finally:
        ticker.stop()
        for nr, alt in vorher.items():
            signal.signal(nr, alt if alt is not None else signal.SIG_DFL)
