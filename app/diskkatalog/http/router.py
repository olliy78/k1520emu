"""Routentabelle, Anfrage und Antwort des HTTP-Dienstes (Entwurf 54a §3.7).

Ein Handler ist ``f(anfrage) -> Antwort``; Fehler meldet er als :class:`HttpFehler` oder
``SammlungFehler``.  Routen liegen ausschliesslich unter ``/api/`` (der Rest sind Dateien).
"""

from __future__ import annotations

import json as _json
import re
from dataclasses import dataclass
from typing import Callable, Dict, List, Optional, Tuple
from urllib.parse import unquote


class HttpFehler(Exception):
    def __init__(self, status: int, kennung: str, text: str):
        super().__init__(text)
        self.status = status
        self.kennung = kennung
        self.text = text


def ungueltig(text: str) -> HttpFehler:
    return HttpFehler(400, "anfrage_ungueltig", text)


class Anfrage:
    """Eine Anfrage; ``strom`` liefert hoechstens ``laenge`` Bytes."""

    def __init__(self, methode: str, pfad: str, werte: Dict[str, str], query: Dict[str, List[str]],
                 kopf, strom=None, laenge: int = 0):
        self.methode = methode
        self.pfad = pfad
        self.werte = werte
        self.query = query
        self.kopf = kopf
        self.strom = strom
        self.laenge = laenge

    def json(self) -> dict:
        """Der Koerper als JSON-Objekt; ein leerer Koerper ist ``{}``."""
        if not self.laenge:
            return {}
        typ = (self.kopf.get("Content-Type") or "").split(";")[0].strip().lower()
        if typ != "application/json":
            raise ungueltig("Erwartet wird application/json.")
        roh = self.strom.read(self.laenge)
        try:
            daten = _json.loads(roh.decode("utf-8"))
        except (ValueError, RecursionError):
            raise ungueltig("Der Inhalt ist kein gültiges JSON.") from None
        if not isinstance(daten, dict):
            raise ungueltig("Erwartet wird ein JSON-Objekt.")
        return daten

    def q(self, name: str, vorgabe: str = "") -> str:
        werte = self.query.get(name)
        return werte[0] if werte else vorgabe

    def qn(self, name: str, vorgabe: int, min: int, max: int) -> int:
        """Ganze Zahl; ausserhalb von ``min``..``max`` wird auf die Grenze gesetzt."""
        text = self.q(name).strip()
        if not text:
            return vorgabe
        if not re.fullmatch(r"[+-]?[0-9]{1,18}", text):
            raise ungueltig(f"„{name}“ muss eine ganze Zahl sein.")
        zahl = int(text)
        return min if zahl < min else max if zahl > max else zahl

    def ql(self, name: str) -> List[str]:
        """Liste: mehrfach angegeben oder mit Komma getrennt."""
        return [t for w in self.query.get(name, []) for t in (s.strip() for s in w.split(",")) if t]


class Antwort:
    """Erzeugt ueber :meth:`json`, :meth:`bytes_`, :meth:`datei`, :meth:`leer`."""

    def __init__(self, status: int = 200, typ: str = "", daten: bytes = b"", *, pfad=None,
                 name: Optional[str] = None, anhang: bool = True, art: str = "bytes"):
        self.status = status
        self.typ = typ
        self.daten = daten
        self.pfad = pfad
        self.name = name
        self.anhang = anhang
        self.art = art                     # 'bytes' | 'datei' | 'leer' | 'ereignisse'
        self.kopf: Dict[str, str] = {}

    @classmethod
    def json(cls, daten, status: int = 200) -> "Antwort":
        roh = _json.dumps(daten, ensure_ascii=False, allow_nan=False, separators=(",", ":"))
        # Namen von der Diskette koennen einzelne Surrogate tragen.
        return cls(status, "application/json; charset=utf-8", roh.encode("utf-8", "replace"))

    @classmethod
    def bytes_(cls, daten: bytes, typ: str, name: Optional[str] = None,
               anhang: bool = True) -> "Antwort":
        return cls(200, typ, daten, name=name, anhang=anhang)

    @classmethod
    def datei(cls, pfad, typ: str, name: str) -> "Antwort":
        return cls(200, typ, pfad=pfad, name=name, art="datei")

    @classmethod
    def leer(cls) -> "Antwort":
        return cls(204, art="leer")


@dataclass(frozen=True)
class Route:
    methode: str
    muster: str
    funktion: Callable
    kurz: str
    regex: "re.Pattern"


_PLATZHALTER = re.compile(r"\{([A-Za-z_]\w*)(:int)?\}")


def _uebersetzen(muster: str) -> "re.Pattern":
    teile = []
    for teil in muster.split("/"):
        m = _PLATZHALTER.fullmatch(teil)
        if m:
            zeichen = "[0-9]{1,18}" if m.group(2) else "[^/]+"
            teile.append(f"(?P<{m.group(1)}>{zeichen})")
        else:
            teile.append(re.escape(teil))
    return re.compile("/".join(teile))


class Router:
    def __init__(self) -> None:
        self._routen: List[Route] = []

    @property
    def routen(self) -> List[Route]:
        return list(self._routen)

    def route(self, methode: str, muster: str, kurz: str = ""):
        if not muster.startswith("/api/"):
            raise ValueError(f"Route ausserhalb von /api/: {muster}")
        methode = methode.upper()

        def anmelden(funktion):
            if any(r.methode == methode and r.muster == muster for r in self._routen):
                raise ValueError(f"Route doppelt: {methode} {muster}")
            self._routen.append(Route(methode, muster, funktion, kurz, _uebersetzen(muster)))
            return funktion
        return anmelden

    def finden(self, methode: str, roh_pfad: str) -> Tuple[Route, Dict[str, str]]:
        """``roh_pfad`` noch kodiert: ein ``%2F`` darf keine Segmente erzeugen."""
        try:
            teile = [unquote(t, errors="strict") for t in roh_pfad.split("/")]
        except UnicodeDecodeError:
            teile = None
        if teile is None or any(t in (".", "..") or "/" in t or "\\" in t or "\0" in t
                                for t in teile):
            raise HttpFehler(404, "nicht_gefunden", "Nicht gefunden.")
        pfad = "/".join(teile)
        gesucht = "GET" if methode == "HEAD" else methode
        andere = False
        for route in self._routen:
            m = route.regex.fullmatch(pfad)
            if m:
                if route.methode == gesucht:
                    return route, m.groupdict()
                andere = True
        if andere:
            raise HttpFehler(405, "anfrage_ungueltig", "Diese Methode ist hier nicht erlaubt.")
        raise HttpFehler(404, "nicht_gefunden", "Nicht gefunden.")
