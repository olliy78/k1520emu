"""Alles, was den Dienst anfasst, laeuft hier in einem eigenen Faden.

``start``, ``stop`` und ``konfig_uebernehmen`` koennen Sekunden dauern (Netzlaufwerk, Abgleich,
Auftraege).  Genau EIN Arbeitsfaden haelt die Reihenfolge; Ergebnisse und die Ereignisse des
Dienstes kommen ueber Qt-Signale im GUI-Faden an.
"""

from __future__ import annotations

import logging
import queue
import threading

from PySide6.QtCore import QObject, Signal

_log = logging.getLogger(__name__)


class Steuerung(QObject):
    #: (Name, Daten) eines Dienstereignisses, im GUI-Faden.
    ereignis = Signal(str, dict)
    _fertig = Signal(object, object, object)

    def __init__(self, dienst, parent=None):
        super().__init__(parent)
        self.dienst = dienst
        self._auftraege: "queue.Queue" = queue.Queue()
        self._ende = threading.Event()
        self._fertig.connect(self._ausliefern)
        self._meldungen = dienst.ereignisse.abonnieren()
        self._faeden = [
            threading.Thread(target=self._arbeiten, name="diskkatalog-gui-dienst", daemon=True),
            threading.Thread(target=self._lauschen, name="diskkatalog-gui-ereignisse",
                             daemon=True)]
        for faden in self._faeden:
            faden.start()

    def auftrag(self, arbeit, fertig=None) -> None:
        """``arbeit()`` im Arbeitsfaden, danach ``fertig(ergebnis, fehler)`` im GUI-Faden."""
        if not self._ende.is_set():
            self._auftraege.put((arbeit, fertig))

    def ende(self) -> None:
        """Beide Faeden beenden; schon eingereihte Auftraege werden noch ausgefuehrt."""
        if self._ende.is_set():
            return
        self._ende.set()
        self._auftraege.put(None)
        for faden in self._faeden:
            faden.join(60)
        self.dienst.ereignisse.abmelden(self._meldungen)

    def lebt(self) -> bool:
        return any(f.is_alive() for f in self._faeden)

    def _arbeiten(self) -> None:
        while True:
            eintrag = self._auftraege.get()
            if eintrag is None:
                return
            arbeit, fertig = eintrag
            ergebnis = fehler = None
            try:
                ergebnis = arbeit()
            except Exception as e:                                   # noqa: BLE001
                _log.debug("Auftrag der Oberflaeche gescheitert", exc_info=True)
                fehler = e
            if fertig is not None:
                self._fertig.emit(fertig, ergebnis, fehler)

    def _lauschen(self) -> None:
        while not self._ende.is_set():
            try:
                name, daten = self._meldungen.get(timeout=0.2)
            except queue.Empty:
                continue
            self.ereignis.emit(name, dict(daten))

    def _ausliefern(self, fertig, ergebnis, fehler) -> None:
        fertig(ergebnis, fehler)
