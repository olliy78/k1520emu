"""Verteiler fuer Ereignisse (Abgleich, Auftraege) an SSE-Leser und den Launcher."""

from __future__ import annotations

import queue
import threading
from typing import List, Tuple

#: Ein Leser, der nicht abholt, verliert die aeltesten Ereignisse statt Speicher zu fressen.
MAX_WARTEND = 500


class Ereignisse:
    def __init__(self) -> None:
        self._sperre = threading.Lock()
        self._leser: List["queue.Queue[Tuple[str, dict]]"] = []

    def abonnieren(self) -> "queue.Queue[Tuple[str, dict]]":
        q: "queue.Queue[Tuple[str, dict]]" = queue.Queue(MAX_WARTEND)
        with self._sperre:
            self._leser.append(q)
        return q

    def abmelden(self, q) -> None:
        with self._sperre:
            if q in self._leser:
                self._leser.remove(q)

    def melden(self, name: str, daten: dict) -> None:
        with self._sperre:
            for q in self._leser:
                while True:
                    try:
                        q.put_nowait((name, daten))
                        break
                    except queue.Full:
                        try:
                            q.get_nowait()
                        except queue.Empty:
                            pass
