"""Zugang zur Indexdatei: eine schreibende Verbindung, je Faden eine lesende (WAL)."""

from __future__ import annotations

import datetime
import sqlite3
import threading
from contextlib import contextmanager
from pathlib import Path
from typing import Iterator, List

#: Fassung von ``schema.sql``; eine andere in der Datei heisst: neu aufbauen (Entwurf 54, E1).
SCHEMA_FASSUNG = 1

_SCHEMA = Path(__file__).with_name("schema.sql")


def jetzt() -> str:
    """Zeitstempel ISO 8601 in UTC, sekundengenau."""
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


class Datenbank:
    """``lesen()`` liefert die Verbindung DIESES Fadens, ``schreiben()`` eine Transaktion.

    ``neu_aufgebaut`` ist wahr, wenn die Datei beim Oeffnen angelegt oder verworfen wurde.
    """

    def __init__(self, pfad):
        self.pfad = Path(pfad)
        self.pfad.parent.mkdir(parents=True, exist_ok=True)
        self._faden = threading.local()
        self._alle: List[sqlite3.Connection] = []
        self._alle_sperre = threading.Lock()
        self._schreibsperre = threading.RLock()
        self._tiefe = 0
        self.neu_aufgebaut = False
        self._schreiber = self._oeffnen_oder_neu()

    def _verbinden(self) -> sqlite3.Connection:
        con = sqlite3.connect(str(self.pfad), timeout=30, isolation_level=None,
                              check_same_thread=False)
        con.row_factory = sqlite3.Row
        con.execute("PRAGMA foreign_keys=ON")
        return con

    def _oeffnen_oder_neu(self) -> sqlite3.Connection:
        con = None
        try:
            con = self._verbinden()
            fassung = con.execute("PRAGMA user_version").fetchone()[0]
            if fassung == SCHEMA_FASSUNG:
                con.execute("PRAGMA journal_mode=WAL")
                con.execute("PRAGMA synchronous=NORMAL")
                return con
        except sqlite3.DatabaseError as e:
            # Nur eine unlesbare DATEI wird verworfen; gesperrt/kein Platz ist kein Schaden.
            if isinstance(e, sqlite3.OperationalError):
                if con is not None:
                    con.close()
                raise
        if con is not None:
            con.close()
        for endung in ("", "-wal", "-shm"):
            Path(str(self.pfad) + endung).unlink(missing_ok=True)
        con = self._verbinden()
        con.execute("PRAGMA journal_mode=WAL")
        con.execute("PRAGMA synchronous=NORMAL")
        con.executescript("BEGIN;\n" + _SCHEMA.read_text(encoding="utf-8")
                          + f"\nPRAGMA user_version={SCHEMA_FASSUNG};\nCOMMIT;")
        self.neu_aufgebaut = True
        return con

    def lesen(self) -> sqlite3.Connection:
        """Verbindung des aufrufenden Fadens, nur lesend."""
        con = getattr(self._faden, "con", None)
        if con is None:
            con = self._verbinden()
            con.execute("PRAGMA query_only=ON")
            self._faden.con = con
            with self._alle_sperre:
                self._alle.append(con)
        return con

    def faden_beenden(self) -> None:
        """Lesende Verbindung dieses Fadens schliessen (am Ende eines HTTP-Fadens rufen)."""
        con = getattr(self._faden, "con", None)
        if con is not None:
            self._faden.con = None
            with self._alle_sperre:
                if con in self._alle:
                    self._alle.remove(con)
            con.close()

    @contextmanager
    def schreiben(self) -> Iterator[sqlite3.Connection]:
        """Eine Transaktion; Ausnahme = zurueckrollen.  Verschachtelt zaehlt die aeussere."""
        with self._schreibsperre:
            aussen = self._tiefe == 0
            if aussen:
                self._schreiber.execute("BEGIN IMMEDIATE")
            self._tiefe += 1
            try:
                yield self._schreiber
            except BaseException:
                if aussen:
                    self._schreiber.execute("ROLLBACK")
                raise
            else:
                if aussen:
                    self._schreiber.execute("COMMIT")
            finally:
                self._tiefe -= 1

    def schliessen(self) -> None:
        with self._schreibsperre:
            with self._alle_sperre:
                for con in self._alle:
                    con.close()
                self._alle.clear()
            self._schreiber.close()
