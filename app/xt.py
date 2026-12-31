"""
K1520 Emulator - XT-Festplattenadapter (Einstellungen, Konfiguration)
=====================================================================

Single source of truth fuer den XT-Adapter (WD1002S-WX2/OMTI auf 40H-43H) in der Oberflaeche, nach
demselben Schnitt wie :mod:`app.gide`.  Importiert kein Qt.  Entwurf: ``doc/design/55_k1520_karten.md``
(K9).

**Konfiguration** (``general.xt``)::

    general:
      xt:
        enabled: false        # Adapter gesteckt?  (Vorgabe aus)
        image: ''             # Plattenabbild ('' = keine Platte)
        schreibschutz: false

Ein fehlender Abschnitt heisst „nicht anfassen“; ein kaputter Einzelwert faellt auf die Vorgabe.
"""

from __future__ import annotations

import os
from typing import Optional

from app import paths

#: Schluessel in ``general`` der Konfiguration.
SCHLUESSEL = "xt"
NAME = "XT-Adapter"
STATUS_TITEL = "Festplatte am XT-Adapter (40H–43H)"

#: Zylinderzahlen von „Neue Platte“ (4 Koepfe, 17 Sektoren zu 512 Byte); Vorgabe 612 wie HDPARAM.DAT.
ZYLINDER = (306, 612, 820, 1024)
ZYLINDER_VORGABE = 612
ENDUNG = ".img.gz"

TIPP_KARTE = (
    "Steckt den Festplattenadapter mit einem PC/XT-Controller (WD1002S-WX2/OMTI) auf den E/A-Adressen "
    "40H–43H.  CP/A mit Festplattentreiber (hdsk=1) bietet die Platte als Laufwerk H: an.  Nicht "
    "zusammen mit der AUP (gleiche Adressen).  Ein Wechsel schaltet die Maschine aus und neu ein.")
HINWEIS_NEU = (
    "Die neue Platte ist unformatiert wie ab Werk: erst HDFORMAT unter CP/A formatiert sie und "
    "schreibt den MasterBootRecord.")


def mbyte(zylinder: int) -> float:
    return zylinder * 4 * 17 * 512 / (1024 * 1024)


def vorgabe() -> dict:
    return {"enabled": False, "image": "", "schreibschutz": False}


def normalize(wert, alt: Optional[dict] = None) -> dict:
    """Ein ``general.xt``-Abschnitt als gueltiger Zustand (nur ein echtes ``true`` zaehlt)."""
    z = dict(alt) if alt else vorgabe()
    if not isinstance(wert, dict):
        return z
    z["enabled"] = wert.get("enabled") is True
    img = wert.get("image", "")
    z["image"] = str(img).strip() if isinstance(img, (str, os.PathLike)) else ""
    z["schreibschutz"] = wert.get("schreibschutz") is True
    return z


def fuer_konfig(zustand: dict) -> dict:
    return {"enabled": bool(zustand["enabled"]), "image": str(zustand.get("image") or ""),
            "schreibschutz": bool(zustand.get("schreibschutz"))}


def platten_ordner() -> str:
    """Standardordner: ``<Dokumentenordner>/K1520emu/XT_Platten``."""
    return str(paths.user_data_dir() / "XT_Platten")


def kern_param(zustand: dict) -> Optional[dict]:
    """Der ``xt=``-Parameter fuer ``K1520Emulator`` (``None`` = keine Karte)."""
    if not zustand.get("enabled"):
        return None
    return {"abbild": str(zustand.get("image") or ""), "schreibschutz": bool(zustand.get("schreibschutz"))}
