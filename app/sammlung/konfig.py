"""Konfiguration der K1520 Sammlung - ``k1520sammlung.yaml`` im Konfigurationsordner (Entwurf 54a §3.7).

Schutzregeln: unbekannte Schluessel bleiben erhalten, ein Wert falschen Typs wird zur Vorgabe,
eine unlesbare Datei wird als ``.defekt`` beiseitegelegt statt ueberschrieben.
"""

from __future__ import annotations

import logging
import math
import os
import tempfile
import uuid
from dataclasses import dataclass, field, fields
from pathlib import Path

import yaml

from app import paths

KONFIG_DATEI = "k1520sammlung.yaml"
UMGEBUNG = "K1520_SAMMLUNG_KONFIG"
LAUFWERK_VORGABE = {"drive": "a", "cyls": 80, "heads": 2}

_log = logging.getLogger(__name__)


@dataclass
class Konfig:
    archiv_ordner: str = ""
    eingang_ordner: str = ""
    unterordner: bool = True
    intervall: float = 10.0
    volltext: bool = True
    port: int = 0
    sammler_id: str = ""
    sammler_name: str = ""
    datenbank: str = ""
    laufwerk: dict = field(default_factory=lambda: dict(LAUFWERK_VORGABE))
    fenster: dict = field(default_factory=dict)
    #: Schluessel der Datei, die diese Fassung nicht kennt (werden zurueckgeschrieben).
    unbekannt: dict = field(default_factory=dict)
    #: Die Datei liess sich weder lesen noch beiseitelegen: dann nie ueberschreiben.
    gesperrt: bool = False


_INTERN = ("unbekannt", "gesperrt")
_SCHLUESSEL = tuple(f.name for f in fields(Konfig) if f.name not in _INTERN)


def konfig_pfad(pfad=None) -> Path:
    if pfad:
        return Path(pfad)
    env = os.environ.get(UMGEBUNG)
    if env:
        return Path(env).expanduser()
    return paths.config_dir() / KONFIG_DATEI


def _ganz(wert, kleinst, groesst) -> bool:
    return isinstance(wert, int) and not isinstance(wert, bool) and kleinst <= wert <= groesst


def _laufwerk(wert: dict) -> dict:
    erg = dict(wert)                       # unbekannte Unterschluessel behalten
    pruefungen = {
        "drive": lambda w: isinstance(w, str) and bool(w),
        "cyls": lambda w: _ganz(w, 1, 255),
        "heads": lambda w: _ganz(w, 1, 2),
    }
    for name, ok in pruefungen.items():
        if name not in erg or not ok(erg[name]):
            erg[name] = LAUFWERK_VORGABE[name]
    return erg


def _aus(daten: dict) -> Konfig:
    konfig = Konfig()
    for name, wert in daten.items():
        if name not in _SCHLUESSEL:
            konfig.unbekannt[name] = wert
            continue
        vorgabe = getattr(konfig, name)
        if name == "intervall":
            if (isinstance(wert, (int, float)) and not isinstance(wert, bool)
                    and 0 < wert < math.inf):
                konfig.intervall = float(wert)
        elif name == "port":
            if _ganz(wert, 0, 65535):
                konfig.port = wert
        elif name == "laufwerk":
            if isinstance(wert, dict):
                konfig.laufwerk = _laufwerk(wert)
        elif type(wert) is type(vorgabe):
            setattr(konfig, name, wert)
    return konfig


def _beiseite(datei: Path) -> bool:
    ziel = datei.with_name(datei.name + ".defekt")
    nr = 1
    while ziel.exists():                   # auch eine aeltere Sicherung nicht ueberschreiben
        nr += 1
        ziel = datei.with_name(f"{datei.name}.defekt{nr}")
    try:
        os.replace(datei, ziel)
    except OSError as e:
        _log.error("Defekte Konfiguration %s nicht verschiebbar: %s", datei, e)
        return False
    _log.warning("Defekte Konfiguration %s liegt jetzt als %s", datei, ziel)
    return True


def laden(pfad=None) -> Konfig:
    """Konfiguration lesen; erzeugt beim ersten Mal die ``sammler_id`` und speichert sie."""
    datei = konfig_pfad(pfad)
    konfig = Konfig()
    try:
        daten = yaml.safe_load(datei.read_text(encoding="utf-8"))
        if daten is not None and not isinstance(daten, dict):
            raise ValueError("oberste Ebene ist keine Abbildung")
        konfig = _aus(daten or {})
    except FileNotFoundError:
        pass
    except OSError as e:
        _log.error("Konfiguration %s nicht lesbar: %s", datei, e)
        konfig.gesperrt = True
    except Exception as e:                  # YAML-, Kodierungs-, Wertfehler
        _log.warning("Konfiguration %s defekt: %s", datei, e)
        konfig.gesperrt = not _beiseite(datei)
    if not konfig.sammler_id:
        konfig.sammler_id = str(uuid.uuid4())
        try:
            schreiben(konfig, datei)
        except OSError as e:
            _log.error("Konfiguration %s nicht schreibbar: %s", datei, e)
    return konfig


def schreiben(konfig: Konfig, pfad=None) -> None:
    """Unteilbar schreiben (Nachbardatei + ``os.replace``)."""
    if konfig.gesperrt:
        _log.error("Konfiguration wird nicht ueberschrieben: sie war nicht lesbar")
        return
    datei = konfig_pfad(pfad)
    datei.parent.mkdir(parents=True, exist_ok=True)
    daten = dict(konfig.unbekannt)
    daten.update({name: getattr(konfig, name) for name in _SCHLUESSEL})
    nr, neben = tempfile.mkstemp(prefix=datei.name + ".", suffix=".part", dir=str(datei.parent))
    try:
        with os.fdopen(nr, "w", encoding="utf-8") as f:
            yaml.safe_dump(daten, f, sort_keys=False, allow_unicode=True)
            f.flush()
            os.fsync(f.fileno())
        os.replace(neben, datei)
    finally:
        if os.path.exists(neben):
            os.unlink(neben)


def datenbank_pfad(konfig: Konfig) -> Path:
    if konfig.datenbank:
        return Path(konfig.datenbank).expanduser()
    return paths.user_data_dir() / "sammlung" / "sammlung.sqlite"
