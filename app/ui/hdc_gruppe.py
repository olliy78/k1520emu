"""
K1520 Emulator - Festplatte des K8915 (Controller 045-8767) in der Oberflaeche
=============================================================================

Dieselben Widgets wie beim XT-Adapter (:mod:`app.ui.xt_gruppe`, :mod:`app.ui.xt_platte_widget`) mit
den Angaben aus :mod:`app.hdc`; „Neue Platte“ hat zusaetzlich den Haken „formatiert“.
"""

from __future__ import annotations

import os
from typing import Optional, Tuple

from PySide6.QtWidgets import (
    QCheckBox, QComboBox, QDialog, QDialogButtonBox, QFormLayout, QLabel, QLineEdit, QVBoxLayout,
)

from app import hdc
from app.ui.xt_gruppe import XtGruppe
from app.ui.xt_platte_widget import XtPlatteWidget


class HdcGruppe(XtGruppe):
    """Zeile „Festplatte (HDC)“ unter *Einstellungen ▸ Allgemein*."""

    def __init__(self, parent=None):
        super().__init__(parent, haken="Controller 045-8767 stecken (70H–7FH)",
                         zeile="Festplatte (HDC):", tipp=hdc.TIPP_KARTE)


class NeueHdcPlatteDialog(QDialog):
    """Name, Groesse und „formatiert“ einer neuen Platte."""

    def __init__(self, ordner: str, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Neue Festplatte")
        lay = QVBoxLayout(self)
        form = QFormLayout()
        self.name_edit = QLineEdit(os.path.join(ordner, "k8915" + hdc.ENDUNG), self)
        self.name_edit.setToolTip("Endung .img.gz = gepackt, .img = roh.")
        form.addRow("Datei:", self.name_edit)
        self.zylinder_combo = QComboBox(self)
        for z in hdc.ZYLINDER:
            self.zylinder_combo.addItem(f"{z} Zylinder ({hdc.mbyte(z):.0f} MB, {hdc.laufwerke(z)} Laufwerke)", z)
        self.zylinder_combo.setCurrentIndex(self.zylinder_combo.findData(hdc.ZYLINDER_VORGABE))
        form.addRow("Größe:", self.zylinder_combo)
        self.formatiert_box = QCheckBox("formatiert anlegen", self)
        self.formatiert_box.setChecked(True)
        form.addRow("", self.formatiert_box)
        lay.addLayout(form)
        hinweis = QLabel(hdc.HINWEIS_NEU, self)
        hinweis.setWordWrap(True)
        lay.addWidget(hinweis)
        tasten = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel, self)
        tasten.accepted.connect(self.accept)
        tasten.rejected.connect(self.reject)
        lay.addWidget(tasten)

    def ergebnis(self) -> Tuple[str, int]:
        pfad = self.name_edit.text().strip()
        if pfad and not pfad.lower().endswith((".img", ".gz")):
            pfad += hdc.ENDUNG
        return pfad, int(self.zylinder_combo.currentData())


class HdcPlatteWidget(XtPlatteWidget):
    """Kasten „Festplatte“ im Reiter *Laufwerke* des K8915."""

    def __init__(self, parent=None):
        super().__init__(parent, titel="Festplatte K5504 (SCPX: F: bis M:)")
        #: Wahl des letzten „Neue Platte“-Dialogs.
        self.formatiert = True

    def _ordner(self) -> str:
        return hdc.platten_ordner()

    def _neue_platte_abfragen(self) -> Optional[Tuple[str, int]]:
        dlg = NeueHdcPlatteDialog(self._ordner(), self)
        if dlg.exec() != QDialog.Accepted:
            return None
        self.formatiert = dlg.formatiert_box.isChecked()
        return dlg.ergebnis()
