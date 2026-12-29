"""Format- und Dateisystemnamen aus ``data/formats.yaml`` - ohne native Bibliothek.

Alte Archive nennen fruehere Namen (``tar720``, ``scpx640``); der Katalog fuehrt sie
unter ``aliases``.  Gelesen wird einmal je Prozess; fehlt der Katalog, bleibt jeder
Name, wie er ist.
"""

from __future__ import annotations

from functools import lru_cache

import yaml

from app import katalog_anzeige, paths

#: Vom Kern errechnete Profile, die in keinem Katalog stehen.
_ABGELEITET = {"cpa_auto": "cpm"}
#: Familienname der Schnittstelle, wo er vom ``type:`` des Katalogs abweicht.
_FAMILIE = {"wega_mutos": "wega"}


@lru_cache(maxsize=1)
def _katalog():
    """(Formate, Format-Aliase, Profile, Profil-Aliase) als Tabellen."""
    daten = {}
    try:
        pfad = paths.formats_file()
        if pfad:
            lader = getattr(yaml, "CSafeLoader", yaml.SafeLoader)
            daten = yaml.load(pfad.read_text(encoding="utf-8"), Loader=lader) or {}
    except (OSError, ValueError, yaml.YAMLError):
        daten = {}
    ergebnis = []
    for abschnitt in ("formats", "filesystems"):
        eintraege, aliase = {}, {}
        for e in daten.get(abschnitt) or []:
            eintraege[e["name"]] = e
            for a in e.get("aliases") or []:
                aliase.setdefault(a, e["name"])
        ergebnis += [eintraege, aliase]
    return tuple(ergebnis)


def format_aufloesen(name: str) -> str:
    formate, aliase, _, _ = _katalog()
    return name if name in formate else aliase.get(name, name)


def dateisystem_aufloesen(name: str) -> str:
    _, _, profile, aliase = _katalog()
    return name if name in profile else aliase.get(name, name)


def familie(typ: str) -> str:
    return _FAMILIE.get(typ, typ)


def fs_typ(profil: str) -> str:
    """'cpm', 'udos', 'wega', 'tar', ...; '' bei unbekanntem Profil."""
    name = dateisystem_aufloesen(profil or "")
    if name in _ABGELEITET:
        return _ABGELEITET[name]
    eintrag = _katalog()[2].get(name)
    return familie(eintrag.get("type") or "cpm") if eintrag else ""


def anzeige(name: str) -> str:
    """``Kapazitaet · Rechner · Titel`` eines Profils oder Formats; sonst der Name."""
    formate, _, profile, _ = _katalog()
    e = profile.get(dateisystem_aufloesen(name)) or formate.get(format_aufloesen(name))
    if not e:
        return name
    return katalog_anzeige.zeile(e.get("capacity"), e.get("machines"), e.get("title")) or name
