"""Einstellungen von DiskKatalog (ohne die beiden Ordner, die stehen im Hauptfenster)."""

from __future__ import annotations

import copy

from PySide6.QtWidgets import (QCheckBox, QComboBox, QDialog, QDialogButtonBox, QDoubleSpinBox,
                               QFormLayout, QLineEdit, QSpinBox, QVBoxLayout)

from app.diskkatalog.konfig import Konfig


class EinstellungenDialog(QDialog):
    def __init__(self, konfig: Konfig, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Einstellungen")
        self._konfig = konfig

        self.sammler = QLineEdit(konfig.sammler_name)
        self.sammler.setPlaceholderText("steht im Export")
        self.port = QSpinBox()
        self.port.setRange(0, 65535)
        self.port.setSpecialValueText("automatisch")
        self.port.setValue(konfig.port)
        self.intervall = QDoubleSpinBox()
        self.intervall.setRange(0.1, max(86400.0, konfig.intervall))
        self.intervall.setSuffix(" s")
        self.intervall.setValue(konfig.intervall)
        self.unterordner = QCheckBox("Unterordner des Archivordners durchsuchen")
        self.unterordner.setChecked(konfig.unterordner)
        self.volltext = QCheckBox("Volltextsuche in den Dateien")
        self.volltext.setChecked(konfig.volltext)
        self.laufwerk = QComboBox()
        self.laufwerk.setEditable(True)
        self.laufwerk.addItems(["a", "b", "0", "1", "2"])
        self.laufwerk.setCurrentText(str(konfig.laufwerk.get("drive", "a")))
        self.zylinder = QSpinBox()
        self.zylinder.setRange(1, 255)
        self.zylinder.setValue(konfig.laufwerk.get("cyls", 80))
        self.koepfe = QSpinBox()
        self.koepfe.setRange(1, 2)
        self.koepfe.setValue(konfig.laufwerk.get("heads", 2))

        form = QFormLayout()
        form.addRow("Name des Sammlers:", self.sammler)
        form.addRow("Port:", self.port)
        form.addRow("Abgleich alle:", self.intervall)
        form.addRow("", self.unterordner)
        form.addRow("", self.volltext)
        form.addRow("Greaseweazle-Laufwerk:", self.laufwerk)
        form.addRow("Zylinder:", self.zylinder)
        form.addRow("Köpfe:", self.koepfe)

        knoepfe = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel)
        knoepfe.button(QDialogButtonBox.Ok).setText("Übernehmen")
        knoepfe.button(QDialogButtonBox.Cancel).setText("Abbrechen")
        knoepfe.accepted.connect(self.accept)
        knoepfe.rejected.connect(self.reject)

        lay = QVBoxLayout(self)
        lay.addLayout(form)
        lay.addWidget(knoepfe)
        self.setMinimumWidth(440)

    def konfig(self) -> Konfig:
        neu = copy.deepcopy(self._konfig)
        neu.sammler_name = self.sammler.text().strip()
        neu.port = self.port.value()
        neu.intervall = self.intervall.value()
        neu.unterordner = self.unterordner.isChecked()
        neu.volltext = self.volltext.isChecked()
        neu.laufwerk.update(drive=self.laufwerk.currentText().strip()
                            or neu.laufwerk.get("drive", "a"),
                            cyls=self.zylinder.value(), heads=self.koepfe.value())
        return neu
