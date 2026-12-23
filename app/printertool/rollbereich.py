"""Rollbereich der Kaesten und Mausrad-Sperre fuer Auswahlfelder.

**Rollbereich.**  ``QScrollArea`` mit ``setWidgetResizable(True)`` fragt den Inhalt nur nach
``minimumSizeHint`` - und der rechnet umbrechende Texte (``QLabel.setWordWrap``) bei einer
anderen Breite als der tatsaechlichen.  Ist der Kasten schmal, bekommt der Inhalt dadurch
weniger Hoehe, als er braucht, und Qt schiebt die Bedienelemente uebereinander (im Reiter
*Schnittstellen* lagen *Anhalten/Leeren/Sichern* im Textfeld des Monitors).  Hier wird die
Mindesthoehe aus ``heightForWidth`` bei der Breite des Sichtfensters gesetzt; reicht der Platz
nicht, rollt der Kasten, statt zu quetschen.  Quer gerollt wird nie: der Rollbereich verlangt die Mindestbreite
seines Inhalts (samt senkrechtem Rollbalken) als eigene Mindestbreite, der Kasten wird also breit genug (unter
Windows sind Schriften und Auswahlfelder breiter - dort erschien sonst ein waagerechter Rollbalken, CI 2026-12-21).

**Mausrad.**  Ein Auswahlfeld (``QComboBox``, Drehfeld) unter der Maus aenderte beim Rollen
des Kastens seinen Wert.  ``MausradSperre`` leitet das Mausrad an den Rollbalken des
umgebenden Rollbereichs weiter; ein Wert aendert sich nur durch bewusste Auswahl.
"""

from __future__ import annotations

from PySide6.QtCore import QEvent, QObject, Qt, QTimer
from PySide6.QtWidgets import (QAbstractScrollArea, QAbstractSpinBox, QApplication, QComboBox, QFrame, QScrollArea,
                               QWidget)


class Rollbereich(QScrollArea):
    """Rollbereich, der die Hoehe umbrechender Texte bei der tatsaechlichen Breite beachtet."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWidgetResizable(True)
        self.setFrameShape(QFrame.NoFrame)
        self.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        self._geplant = False

    def setWidget(self, w: QWidget) -> None:      # noqa: N802 - Qt-Name
        super().setWidget(w)
        w.installEventFilter(self)
        self._anpassen()

    def eventFilter(self, obj, ev) -> bool:       # noqa: N802 - Qt-Name
        if obj is self.widget() and ev.type() == QEvent.LayoutRequest and not self._geplant:
            self._geplant = True                  # nach dem Layoutlauf, sonst rechnet heightForWidth mit dem alten Stand
            QTimer.singleShot(0, self._anpassen)
        return False

    def resizeEvent(self, ev) -> None:            # noqa: N802 - Qt-Name
        super().resizeEvent(ev)
        self._anpassen()

    def _anpassen(self) -> None:
        self._geplant = False
        w = self.widget()
        if w is None:
            return
        w.setMinimumHeight(0)                     # den eigenen Wert nicht als Untergrenze in die Rechnung tragen
        # Breite: Inhalt + senkrechter Rollbalken (immer eingerechnet, sonst schaukelt es beim Ein-/Ausblenden)
        breite = w.minimumSizeHint().width() + self.verticalScrollBar().sizeHint().width() + 2 * self.frameWidth()
        if self.minimumWidth() != breite:
            self.setMinimumWidth(breite)
        hoehe = w.minimumSizeHint().height()
        if w.hasHeightForWidth():
            hoehe = max(hoehe, w.heightForWidth(self.viewport().width()))
        w.setMinimumHeight(hoehe)


class MausradSperre(QObject):
    """Anwendungsweiter Filter: Mausrad ueber einem Auswahlfeld rollt den Kasten, statt den Wert zu aendern."""

    def eventFilter(self, obj, ev) -> bool:       # noqa: N802 - Qt-Name
        if ev.type() != QEvent.Wheel or not isinstance(obj, QWidget):
            return False
        feld = obj
        while feld is not None and not isinstance(feld, (QComboBox, QAbstractSpinBox)):
            if isinstance(feld, QAbstractScrollArea):        # z. B. die Liste eines aufgeklappten Auswahlfelds
                return False
            feld = feld.parentWidget()
        if feld is None:
            return False
        bereich = feld.parentWidget()
        while bereich is not None and not isinstance(bereich, QAbstractScrollArea):
            bereich = bereich.parentWidget()
        if bereich is not None:
            QApplication.sendEvent(bereich.verticalScrollBar(), ev)
        return True


def schmal(feld: QComboBox, zeichen: int = 12) -> QComboBox:
    """Auswahlfeld, das sich der Breite des Kastens anpasst statt ihn mit seinem laengsten Eintrag zu sprengen; die
    aufgeklappte Liste zeigt die Eintraege trotzdem ganz."""
    feld.setSizeAdjustPolicy(QComboBox.AdjustToMinimumContentsLengthWithIcon)
    feld.setMinimumContentsLength(zeichen)
    pol = feld.sizePolicy()
    pol.setHorizontalPolicy(pol.Policy.Expanding)
    feld.setSizePolicy(pol)
    _liste_breit(feld)
    feld.model().rowsInserted.connect(lambda *_: _liste_breit(feld))
    return feld


def _liste_breit(feld: QComboBox) -> None:
    v = feld.view()
    v.setMinimumWidth(v.sizeHintForColumn(0) + 24 if feld.count() else 0)
