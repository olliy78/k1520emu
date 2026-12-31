"""
K1520 Emulator - Festplattencontroller 045-8767 des K8915 (Einstellungen, Konfiguration)
=======================================================================================

Gleiche Schnittstelle wie :mod:`app.xt` (das Hauptfenster waehlt nur das Modul).  Importiert kein Qt.
Entwurf: ``doc/design/55a_k8915_festplatte.md``.

**Konfiguration** (``general.hdc``, nur ``k8915emu.yaml``)::

    general:
      hdc:
        enabled: false        # Controller gesteckt?  (Vorgabe aus)
        image: ''             # Plattenabbild ('' = keine Platte)
        schreibschutz: false

Ein fehlender Abschnitt heisst „nicht anfassen“; ein kaputter Einzelwert faellt auf die Vorgabe.
"""

from __future__ import annotations

from app import paths
from app.xt import fuer_konfig, kern_param, normalize, vorgabe  # noqa: F401  (gleiche Form)

SCHLUESSEL = "hdc"
NAME = "Festplattencontroller 045-8767"
STATUS_TITEL = "Festplatte am Controller 045-8767 (70H–7FH)"

#: Zylinderzahlen von „Neue Platte“ (5 Koepfe, 17 Sektoren zu 512 Byte); 128 Zylinder je Laufwerk.
ZYLINDER = (384, 640, 1024)
ZYLINDER_VORGABE = 1024
ENDUNG = ".img.gz"

TIPP_KARTE = (
    "Steckt den Festplattencontroller 045-8767 (E/A 70H–7FH) mit einer Platte K5504.  SCPX 8915 mit "
    "BIOS 8.3 bietet sie als Laufwerke F: bis M: an.  Nur K8915 V3.  Ein Wechsel schaltet die Maschine "
    "aus und neu ein.")
HINWEIS_NEU = (
    "Eine formatierte Platte ist sofort benutzbar.  Ohne „formatiert“ ist sie leer wie ab Werk: erst "
    "INTE12 („Initialisierungs- und Testprogramm K5504“) formatiert sie.")


def laufwerke(zylinder: int) -> int:
    return zylinder // 128


def mbyte(zylinder: int) -> float:
    return zylinder * 5 * 17 * 512 / (1024 * 1024)


def platten_ordner() -> str:
    """Standardordner: ``<Dokumentenordner>/K1520emu/K8915_Platten``."""
    return str(paths.user_data_dir() / "K8915_Platten")
