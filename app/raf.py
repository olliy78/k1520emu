"""
K1520 Emulator - RAM-Floppy RAF (RAF 128 / RAF 512 / RAF-2M)
=============================================================

Single source of truth für die wählbare RAM-Disk, geteilt vom Auswahlfeld unter
*Einstellungen ▸ Allgemein* (:class:`~app.ui.settings_widget.SettingsWidget`) und
der Konfiguration (Abschnitt ``machine``: ``raf``/``raf_standby``,
doc/design/22_raf512.md §7) — nach demselben Schnitt wie :mod:`app.modell`.

Am Kern ist die RAF ein Konstruktorparameter von ``K1520Emulator(raf=…)``; ein
Wechsel erzeugt also die Maschine neu (eine Karte steckt man nicht im Betrieb).

**Stand-by-Ablage** (§7.1, Stand-by-Versorgung 5PG): der Inhalt liegt als Rohdatei
im Konfigurationsordner.  Der Ordner (:func:`app.paths.config_dir`) ist für ALLE
drei Programme derselbe (``~/.config/k1520emu``) — die Datei heißt deshalb je
Programm anders: ``raf_a5120emu.bin``, ``raf_k8915emu.bin``, ``raf_prg710emu.bin``
(:func:`ablage_pfad`).  Sonst lüde der K8915 die RAM-Disk, die der A5120 eben
beschrieben hat — und eine laufende zweite Instanz überschriebe sie.  EINE Datei je
Programm, nicht je Typ: passt die Größe nicht zum gewählten Typ, wird sie nicht
geladen und beim nächsten Schreiben ersetzt (so verlangt es §7.1).
"""

import os

from app import paths

#: Interne Schluessel — stehen so in der Konfiguration (``machine.raf``).
KEINE = "none"

#: (Schluessel, Anzeigename) in der Reihenfolge des Auswahlfelds.
TYPEN = [
    (KEINE, "keine"),
    ("raf128", "RAF 128 (128 KByte)"),
    ("raf512", "RAF 512 (512 KByte)"),
    ("raf2m", "RAF-2M (2 MByte)"),
]

#: Hinweistext am Auswahlfeld (§7.1).
TIPP = ("RAM-Floppy des ZWG der AdW auf E/A 88H/89H.  Unter CP/A und SCPX mit "
        "RAF512.COM (Laufwerk P:) oder RAFCPM.COM (M:) einbinden; das CP/A mit "
        "eingebautem RAF-Treiber legt M: selbst an.  Der Inhalt übersteht RESET.  "
        "Ein Wechsel schaltet die Maschine aus und neu ein.")

#: Hinweistext am Stand-by-Kaestchen.
STANDBY_TIPP = ("Wie die Stand-by-Versorgung 5PG: der Inhalt der RAM-Disk wird beim "
                "Beenden, beim Ausschalten und vor jedem Neuaufbau der Maschine in "
                "den Konfigurationsordner geschrieben und beim Einschalten wieder "
                "geladen.  Aus: keine Datei wird gelesen oder geschrieben.")

#: RAM-Floppys mit Speicherfenster (doc/design/55_k1520_karten.md): Schluessel des Kerns.
#: Welche ein Programm anbietet, sagt ``Programmprofil.ramfloppy_typen``; sie stehen im
#: selben Auswahlfeld wie die RAF (nie beide zugleich) und in der Konfiguration unter
#: ``machine.ramfloppy``.
RAMFLOPPY_TYPEN = {
    "nanos1": "NANOS-RAF, 1 Karte (256 KByte)",
    "nanos2": "NANOS-RAF, 2 Karten (512 KByte)",
    "nanos3": "NANOS-RAF, 3 Karten (768 KByte)",
    "nanos4": "NANOS-RAF, 4 Karten (1 MByte)",
    "oss": "OSS 062-8471 (48 KByte)",
    "mkd256": "MKD256 (256 KByte)",
    "mkd512": "MKD256 (512 KByte)",
}

#: Karten, die den Inhalt bei RESET und Netz-Aus verlieren: keine Stand-by-Ablage.
OHNE_STANDBY = ("oss",)

#: Zusatz zum Hinweistext in Programmen mit diesen Karten.
RAMFLOPPY_TIPP = ("  NANOS-RAF: E/A ab C0H, Fenster F700H, Laufwerk M: (CP/A mit NANOS-Treiber).  "
                  "Die Netzwerkkarte liegt ab Werk ebenfalls auf C0H und braucht dann eine "
                  "andere Basis; ab drei NANOS-Karten gilt das auch für die GIDE auf D0H.  "
                  "OSS: E/A EEH/EFH, 4000H–FFFFH, Laufwerk M: (CP/A mit OSS-Treiber); der "
                  "Inhalt geht bei RESET verloren.  MKD256: E/A 88H (wie die RAF), Laufwerk M: "
                  "(CP/A mit MKD256-Treiber).")

_SCHLUESSEL = {k for k, _ in TYPEN} | set(RAMFLOPPY_TYPEN)


def normalize(typ) -> str:
    """Ein bekannter RAF-Schlüssel — Fehlendes/Unbekanntes wird ``"none"``.

    Trägt ältere/fremde Konfigurationen: ohne Eintrag keine RAF.
    """
    typ = str(typ).strip().lower() if typ else ""
    return typ if typ in _SCHLUESSEL else KEINE


def core_param(typ):
    """Der ``raf=``-Parameter für ``K1520Emulator`` (``None`` = keine Karte)."""
    typ = normalize(typ)
    return None if typ == KEINE or typ in RAMFLOPPY_TYPEN else typ


def ramfloppy_param(typ):
    """Der ``ramfloppy=``-Parameter für ``K1520Emulator`` (``None`` = keine Karte)."""
    typ = normalize(typ)
    return typ if typ in RAMFLOPPY_TYPEN else None


def waehlbar(typ, ramfloppy_typen) -> str:
    """Wie :func:`normalize`, aber nur Karten, die das Programm anbietet."""
    typ = normalize(typ)
    return KEINE if typ in RAMFLOPPY_TYPEN and typ not in ramfloppy_typen else typ


def aus_konfig(machine: dict, ramfloppy_typen) -> str:
    """Die Wahl aus dem Abschnitt ``machine``: ``ramfloppy`` geht ``raf`` vor."""
    fenster = ramfloppy_param(machine.get("ramfloppy"))
    if fenster in ramfloppy_typen:
        return fenster
    return waehlbar(machine.get("raf"), ())


def fuer_konfig(typ, standby: bool) -> dict:
    """Abschnitt ``machine``.  ``ramfloppy`` steht nur bei gewaehlter Karte dort, damit
    Konfigurationen ohne sie unveraendert bleiben."""
    typ = normalize(typ)
    d = {"raf": core_param(typ) or KEINE, "raf_standby": bool(standby)}
    if ramfloppy_param(typ):
        d["ramfloppy"] = typ
    return d


def standby_moeglich(typ) -> bool:
    """Ob *typ* eine Karte ist, deren Inhalt man sichern kann."""
    typ = normalize(typ)
    return typ != KEINE and typ not in OHNE_STANDBY


def standby_normalize(wert) -> bool:
    """``machine.raf_standby`` — nur ein echtes ``true`` schaltet ein."""
    return wert is True


def ablage_pfad(programm: str, typ: str = "") -> str:
    """Pfad der Stand-by-Ablage des Programms *programm*.

    ``raf_<programm>.bin`` fuer die RAF; die Karten mit Speicherfenster haben je Typ eine
    eigene Datei (``nanos2_<programm>.bin``).
    """
    stamm = typ if typ in RAMFLOPPY_TYPEN else "raf"
    return os.path.join(str(paths.config_dir()), f"{stamm}_{programm}.bin")
