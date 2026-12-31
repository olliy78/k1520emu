"""
K1520 Emulator - Zeile „XT-Festplattenadapter“ unter *Einstellungen ▸ Allgemein*
================================================================================

Wie :class:`app.ui.gide_gruppe.GideGruppe`, ohne Basiswahl (die Adressen 40H–43H sind fest).  Die
Gruppe sammelt nur die Eingabe; das Hauptfenster steckt die Karte.
"""

from __future__ import annotations

from PySide6.QtCore import Signal
from PySide6.QtWidgets import QCheckBox, QFormLayout, QLabel, QWidget

from app import xt


class XtGruppe(QWidget):
    #: Teil-Zustand ``{enabled}`` nach einer Eingabe des Anwenders.
    xtChanged = Signal(dict)

    def __init__(self, parent=None, haken: str = "XT-Adapter stecken (40H–43H)",
                 zeile: str = "Festplatte (XT):", tipp: str = xt.TIPP_KARTE):
        super().__init__(parent)
        self._guard = False
        form = QFormLayout(self)
        form.setContentsMargins(0, 0, 0, 0)
        self.karte_box = QCheckBox(haken, self)
        self.karte_box.setToolTip(tipp)
        form.addRow(zeile, self.karte_box)
        self.fehler_label = QLabel("", self)
        self.fehler_label.setStyleSheet("color: #c00;")
        self.fehler_label.setWordWrap(True)
        self.fehler_label.setVisible(False)
        form.addRow("", self.fehler_label)
        self.karte_box.toggled.connect(self._on_toggled)

    def _on_toggled(self, an: bool) -> None:
        if not self._guard:
            self.xtChanged.emit({"enabled": bool(an)})

    def zustand(self) -> dict:
        return {"enabled": self.karte_box.isChecked()}

    def set_zustand(self, zustand: dict, fehler: str = "") -> None:
        self._guard = True
        self.karte_box.setChecked(bool(zustand.get("enabled")))
        self._guard = False
        self.fehler_label.setText(fehler or "")
        self.fehler_label.setVisible(bool(fehler))
