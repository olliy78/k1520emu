"""Reiter *DIL-Schalter* der Einstellungen (K6313, K6314, K6316, K6311; am K6311 IFSS nur ein Text mit den festen Werten).

Gebaut aus ``Typbeschreibung.dil_belegung`` (``typen.py``): ein Einzelschalter wird zur Zeile
``6-1 [x] Papierendekontakt  OFF: wirksam, ON: nicht wirksam`` (Haken = ON), eine Gruppe
(Zeichensatz, Schriftart, Formatlaenge, Baudrate) zum Auswahlfeld.  Der Kern ist Quelle der
Wahrheit: ``aktualisieren`` zieht die Stellungen aus ``printer_switch_get`` nach.  Eine Stellung
einer Gruppe, die in der Handbuchtabelle nicht vorkommt, wird als eigener (gesperrter) Eintrag
gezeigt statt auf einen Tabellenwert gerundet.
"""

from __future__ import annotations

from typing import Dict, List, Optional

from PySide6.QtCore import Qt, Signal
from PySide6.QtGui import QStandardItem
from PySide6.QtWidgets import (QCheckBox, QComboBox, QGridLayout, QLabel, QVBoxLayout, QWidget)

from app.printertool import typen
from app.printertool.rollbereich import Rollbereich, schmal


class DilEinstellungen(QWidget):
    #: (kern_id, an) je geaendertem Schalter - dasselbe Signal wie ``Bedienfeld.schalter``.
    schalter = Signal(int, bool)

    def __init__(self, beschreibung: typen.Typbeschreibung, parent=None):
        super().__init__(parent)
        self.beschreibung = beschreibung
        self._laden = False
        self._boxen: Dict[str, QCheckBox] = {}          # Nummer ("6-1") -> Haken
        self._gruppen: List[tuple] = []                  # (DilGruppe, QComboBox)
        self._stand: Dict[int, bool] = {}                # kern_id -> zuletzt gesehene Stellung

        aussen = QVBoxLayout(self)
        aussen.setContentsMargins(0, 0, 0, 0)
        flaeche = Rollbereich()
        aussen.addWidget(flaeche)
        innen = QWidget()
        lay = QVBoxLayout(innen)

        kopf = QLabel("" if not beschreibung.dil_belegung else "Haken = ON.  Am Gerät stellt man die Schalter bei ausgeschaltetem Netz um; ein Neustart "
                      "(Netz aus/ein) übernimmt auch die, die die Firmware nur beim Einschalten liest.")
        kopf.setWordWrap(True)
        kopf.setStyleSheet("color: gray;")
        if beschreibung.dil_belegung:             # ohne Schalter (K6311 IFSS) nur der Hinweis mit den festen Werten
            lay.addWidget(kopf)

        gitter = QGridLayout()
        gitter.setColumnStretch(2, 1)
        gitter.setHorizontalSpacing(10)
        lay.addLayout(gitter)
        zeile = 0
        for e in beschreibung.dil_belegung:
            if isinstance(e, typen.DilSchalter):
                nr = QLabel(e.nummer)
                box = QCheckBox()
                box.toggled.connect(lambda an, k=e.kern_id: self._umgeschaltet(k, an))
                text = f"<b>{e.funktion}</b>"
                if e.aus or e.an:
                    text += f"&nbsp;&nbsp; OFF: {e.aus}, ON: {e.an}"
                beschr = QLabel(text)
                beschr.setWordWrap(True)
                for w in (nr, box, beschr):
                    w.setToolTip(e.tipp)
                self._boxen[e.nummer] = box
                gitter.addWidget(nr, zeile, 0)
                gitter.addWidget(box, zeile, 1)
                gitter.addWidget(beschr, zeile, 2)
            else:
                nr = QLabel(f"{e.schalter[0][0]} … {e.schalter[-1][0]}")
                auswahl = schmal(QComboBox(), 8)        # passt sich der Breite des Kastens an
                for text, stellung in e.optionen:
                    auswahl.addItem(f"{text}   ({self._stellung_text(e, stellung)})", stellung)
                auswahl.activated.connect(lambda i, g=e, a=auswahl: self._gewaehlt(g, a, i))
                titel = QLabel(f"<b>{e.funktion}</b>")
                for w in (nr, auswahl, titel):
                    w.setToolTip(e.tipp)
                self._gruppen.append((e, auswahl))
                gitter.addWidget(nr, zeile, 0)
                gitter.addWidget(titel, zeile, 1, 1, 2)
                zeile += 1
                gitter.addWidget(auswahl, zeile, 1, 1, 2)
            zeile += 1

        if beschreibung.dil_hinweis:
            h = QLabel(beschreibung.dil_hinweis)
            h.setWordWrap(True)
            if beschreibung.dil_belegung:
                h.setStyleSheet("color: gray;")
            lay.addWidget(h)
        lay.addStretch()
        flaeche.setWidget(innen)                 # erst gefuellt einsetzen: Rollbereich rechnet die Hoehe sofort

    # ── Zugriff fuer Tests und Fenster ───────────────────────────────────────

    def box(self, nummer: str) -> QCheckBox:
        return self._boxen[nummer]

    def auswahl(self, funktion: str) -> QComboBox:
        return next(a for g, a in self._gruppen if g.funktion == funktion)

    # ── Bedienung ────────────────────────────────────────────────────────────

    @staticmethod
    def _stellung_text(g: typen.DilGruppe, stellung) -> str:
        return ", ".join(f"{nr} {'beliebig' if s is None else ('ON' if s else 'OFF')}"
                         for (nr, _k), s in zip(g.schalter, stellung))

    def _umgeschaltet(self, kern_id: int, an: bool) -> None:
        if self._laden:
            return
        self._stand[kern_id] = bool(an)
        self.schalter.emit(kern_id, bool(an))

    def _gewaehlt(self, g: typen.DilGruppe, auswahl: QComboBox, index: int) -> None:
        stellung = auswahl.itemData(index)
        if stellung is None:                         # der Eintrag "nicht in der Tabelle" ist nicht waehlbar
            return
        for (_nr, k), s in zip(g.schalter, stellung):
            if s is not None and self._stand.get(k) != s:
                self._stand[k] = s
                self.schalter.emit(k, s)
        self._gruppe_zeigen(g, auswahl)

    # ── Anzeige aus dem Kern ─────────────────────────────────────────────────

    def aktualisieren(self, emu) -> None:
        if emu is None:
            return
        neu = {}
        for e in self.beschreibung.dil_belegung:
            ids = [e.kern_id] if isinstance(e, typen.DilSchalter) else [k for _n, k in e.schalter]
            for k in ids:
                w = emu.printer_switch_get(k)
                if w >= 0:
                    neu[k] = bool(w)
        if neu == self._stand:
            return
        self._stand = neu
        self._laden = True
        try:
            for e in self.beschreibung.dil_belegung:
                if isinstance(e, typen.DilSchalter) and e.kern_id in neu:
                    box = self._boxen[e.nummer]
                    if box.isChecked() != neu[e.kern_id]:
                        box.blockSignals(True)
                        box.setChecked(neu[e.kern_id])
                        box.blockSignals(False)
            for g, a in self._gruppen:
                self._gruppe_zeigen(g, a)
        finally:
            self._laden = False

    def _gruppe_zeigen(self, g: typen.DilGruppe, auswahl: QComboBox) -> None:
        ist = tuple(self._stand.get(k) for _n, k in g.schalter)
        treffer: Optional[int] = None
        for i, (_t, stellung) in enumerate(g.optionen):
            if all(s is None or s == w for s, w in zip(stellung, ist)):
                treffer = i
                break
        auswahl.blockSignals(True)
        if auswahl.count() > len(g.optionen):            # alter Eintrag "nicht in der Tabelle"
            auswahl.removeItem(len(g.optionen))
        if treffer is None:
            text = ", ".join(f"{nr} {'ON' if w else 'OFF'}" for (nr, _k), w in zip(g.schalter, ist))
            auswahl.addItem(f"nicht in der Tabelle des Handbuchs   ({text})", None)
            item: QStandardItem = auswahl.model().item(len(g.optionen))
            item.setEnabled(False)
            treffer = len(g.optionen)
        auswahl.setCurrentIndex(treffer)
        auswahl.blockSignals(False)
