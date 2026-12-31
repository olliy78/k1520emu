"""
K1520 Emulator - Kasten „XT-Festplatte“ im Reiter *Laufwerke*
=============================================================

Wie :mod:`app.ui.gide_platte_widget` nur bei gesteckter Karte sichtbar; dazu ein
Schreibschutz-Haken.  Das Widget kennt den Kern nicht und meldet Wuensche als Signale; Dialoge laufen
ueber ``_datei_waehlen`` / ``_neue_platte_abfragen`` / ``_frage`` (Tests ersetzen sie).
"""

from __future__ import annotations

import os
from typing import Optional, Tuple

from PySide6.QtCore import Qt, Signal
from PySide6.QtWidgets import (
    QCheckBox, QComboBox, QDialog, QDialogButtonBox, QFileDialog, QFormLayout, QHBoxLayout, QLabel,
    QLineEdit, QMessageBox, QPushButton, QVBoxLayout, QWidget,
)

from app import xt


class NeueXtPlatteDialog(QDialog):
    """Name und Zylinderzahl einer neuen Platte."""

    def __init__(self, ordner: str, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Neue Festplatte")
        lay = QVBoxLayout(self)
        form = QFormLayout()
        self.name_edit = QLineEdit(os.path.join(ordner, "xt" + xt.ENDUNG), self)
        self.name_edit.setToolTip("Endung .img.gz = gepackt, .img = roh.")
        form.addRow("Datei:", self.name_edit)
        self.zylinder_combo = QComboBox(self)
        for z in xt.ZYLINDER:
            self.zylinder_combo.addItem(f"{z} Zylinder ({xt.mbyte(z):.0f} MB)", z)
        self.zylinder_combo.setCurrentIndex(self.zylinder_combo.findData(xt.ZYLINDER_VORGABE))
        form.addRow("Größe:", self.zylinder_combo)
        lay.addLayout(form)
        hinweis = QLabel(xt.HINWEIS_NEU, self)
        hinweis.setWordWrap(True)
        lay.addWidget(hinweis)
        tasten = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel, self)
        tasten.accepted.connect(self.accept)
        tasten.rejected.connect(self.reject)
        lay.addWidget(tasten)

    def ergebnis(self) -> Tuple[str, int]:
        pfad = self.name_edit.text().strip()
        if pfad and not pfad.lower().endswith((".img", ".gz")):
            pfad += xt.ENDUNG
        return pfad, int(self.zylinder_combo.currentData())


class XtPlatteWidget(QWidget):
    """Waehlen, Neu anlegen, Trennen und Schreibschutz der XT-Festplatte."""

    #: Abbild einlegen (``""`` = trennen).
    abbildGewaehlt = Signal(str)
    #: (Pfad, Zylinder): das Hauptfenster legt an und legt ein.
    neuePlatteGewuenscht = Signal(str, int)
    schreibschutzGeaendert = Signal(bool)

    def __init__(self, parent=None, titel: str = "XT-Festplatte (CP/A: H:)"):
        super().__init__(parent)
        self._image = ""
        self._gesteckt = False
        self._guard = False
        lay = QVBoxLayout(self)
        lay.setContentsMargins(6, 6, 6, 6)
        lay.addWidget(QLabel(f"<b>{titel}</b>", self))
        self.name = QLabel(self)
        self.name.setWordWrap(True)
        self.name.setTextInteractionFlags(Qt.TextSelectableByMouse)
        lay.addWidget(self.name)
        self.fehler_label = QLabel(self)
        self.fehler_label.setWordWrap(True)
        self.fehler_label.setStyleSheet("color: #c00;")
        self.fehler_label.setVisible(False)
        lay.addWidget(self.fehler_label)
        self.schutz_box = QCheckBox("Schreibschutz", self)
        self.schutz_box.setFocusPolicy(Qt.NoFocus)
        self.schutz_box.setToolTip("Schreiben und Formatieren meldet der Controller als Schreibfehler.")
        lay.addWidget(self.schutz_box)
        reihe = QHBoxLayout()
        self.waehlen_knopf = QPushButton("Einlegen …", self)
        self.neu_knopf = QPushButton("Neue Platte …", self)
        self.trennen_knopf = QPushButton("Trennen", self)
        for k in (self.waehlen_knopf, self.neu_knopf, self.trennen_knopf):
            k.setFocusPolicy(Qt.NoFocus)
            reihe.addWidget(k)
        lay.addLayout(reihe)
        self.waehlen_knopf.clicked.connect(lambda _c=False: self._on_waehlen())
        self.neu_knopf.clicked.connect(lambda _c=False: self._on_neu())
        self.trennen_knopf.clicked.connect(lambda _c=False: self._on_trennen())
        self.schutz_box.toggled.connect(self._on_schutz)
        self._anzeigen()

    def pfad(self) -> str:
        return self._image

    def set_zustand(self, image: str, schreibschutz: bool, gesteckt: bool, fehler: str = "") -> None:
        """Anzeige setzen (ohne Signal)."""
        self._image = str(image or "")
        self._gesteckt = bool(gesteckt)
        self._guard = True
        self.schutz_box.setChecked(bool(schreibschutz))
        self._guard = False
        self.set_fehler(fehler)
        self._anzeigen()

    def set_fehler(self, text: str) -> None:
        self.fehler_label.setText(text or "")
        self.fehler_label.setVisible(bool(text))

    def _anzeigen(self) -> None:
        g = self._gesteckt
        for k in (self.waehlen_knopf, self.neu_knopf, self.schutz_box):
            k.setEnabled(g)
        self.trennen_knopf.setEnabled(g and bool(self._image))
        self.name.setText(os.path.basename(self._image) if self._image else "keine Platte eingelegt")
        self.name.setToolTip(self._image)

    def _ordner(self) -> str:
        return xt.platten_ordner()

    def _datei_waehlen(self) -> str:
        pfad, _ = QFileDialog.getOpenFileName(
            self, "Plattenabbild einlegen", self._ordner(), "Plattenabbilder (*.img *.img.gz *.gz)")
        return pfad

    def _neue_platte_abfragen(self) -> Optional[Tuple[str, int]]:
        dlg = NeueXtPlatteDialog(self._ordner(), self)
        if dlg.exec() != QDialog.Accepted:
            return None
        return dlg.ergebnis()

    def _frage(self, titel: str, text: str) -> bool:
        return QMessageBox.question(self, titel, text, QMessageBox.Yes | QMessageBox.No,
                                    QMessageBox.No) == QMessageBox.Yes

    def _on_waehlen(self) -> None:
        pfad = self._datei_waehlen()
        if pfad:
            self.abbildGewaehlt.emit(os.path.abspath(os.path.expanduser(pfad)))

    def _on_trennen(self) -> None:
        self.set_fehler("")
        self.abbildGewaehlt.emit("")

    def _on_schutz(self, an: bool) -> None:
        if not self._guard:
            self.schreibschutzGeaendert.emit(bool(an))

    def _on_neu(self) -> None:
        wahl = self._neue_platte_abfragen()
        if wahl and wahl[0]:
            self.neue_platte(*wahl)

    def neue_platte(self, pfad: str, zylinder: int) -> None:
        """Neue Platte anlegen lassen — eine VORHANDENE Datei wird nie ueberschrieben."""
        pfad = os.path.abspath(os.path.expanduser(pfad))
        if os.path.exists(pfad):
            if self._frage("Neue Platte", f"Die Datei {pfad} gibt es schon.  Sie wird NICHT überschrieben.\n\n"
                                          "Stattdessen diese Platte einlegen?"):
                self.abbildGewaehlt.emit(pfad)
            return
        self.set_fehler("")
        self.neuePlatteGewuenscht.emit(pfad, int(zylinder))
