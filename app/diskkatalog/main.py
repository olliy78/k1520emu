#!/usr/bin/env python3
"""
DiskKatalog
==============

Index, Suche und Pflege der Diskettenarchive des DiskTools.

Aufruf:
    python app/diskkatalog/main.py                       Fenster (Launcher)
    python app/diskkatalog/main.py dienst [--port N] [--browser]
    python app/diskkatalog/main.py index [ORDNER]        ein Abgleich
    python app/diskkatalog/main.py suche WORTE... [--json]

``--konfig DATEI`` waehlt eine andere Konfiguration.  Nur das Fenster braucht Qt.
"""

from __future__ import annotations

import argparse
import json
import logging
import os
import signal
import sys
import threading
import time
from pathlib import Path

# Als Skript steht der eigene Ordner vorn im Suchpfad, und sein Paket ``http``
# verdeckte das der Standardbibliothek.
_HIER = Path(__file__).resolve().parent
sys.path[:] = [p for p in sys.path if Path(p or ".").resolve() != _HIER or not p]
sys.path.insert(0, str(_HIER.parents[1]))

from app.diskkatalog import abfrage, konfig as konfiguration          # noqa: E402
from app.diskkatalog.datenbank import Datenbank                       # noqa: E402
from app.diskkatalog.dienst import (Dienst, Instanzsperre,            # noqa: E402
                                 index_zuordnen, laufende_instanz)
from app.diskkatalog.ereignisse import Ereignisse                     # noqa: E402
from app.diskkatalog.index import Abgleich                            # noqa: E402
from app.diskkatalog.modelle import SammlungFehler                    # noqa: E402

FENSTER_MODUL = "app.diskkatalog.ui.fenster"


def _parser() -> argparse.ArgumentParser:
    gemeinsam = argparse.ArgumentParser(add_help=False)
    # SUPPRESS: sonst ueberschriebe die Vorgabe des Unterbefehls ein vorher genanntes --konfig.
    gemeinsam.add_argument("--konfig", default=argparse.SUPPRESS, help="Konfigurationsdatei")
    p = argparse.ArgumentParser(prog="diskkatalog", parents=[gemeinsam],
                                description="Index und Suche der Diskettenarchive")
    unter = p.add_subparsers(dest="befehl")
    d = unter.add_parser("dienst", parents=[gemeinsam], help="Dienst ohne Fenster")
    d.add_argument("--port", type=int, help="Wunschport (0 = beliebig)")
    d.add_argument("--browser", action="store_true", help="im Browser oeffnen")
    i = unter.add_parser("index", parents=[gemeinsam], help="einmal abgleichen")
    i.add_argument("ordner", nargs="?", help="Archivordner (sonst aus der Konfiguration)")
    s = unter.add_parser("suche", parents=[gemeinsam], help="im Index suchen")
    s.add_argument("worte", nargs="+")
    s.add_argument("--json", action="store_true")
    return p


def _fenster() -> int:
    import importlib

    try:
        fenster = importlib.import_module(FENSTER_MODUL)
    except ImportError as e:
        print(f"Das Fenster von DiskKatalog steht nicht zur Verfuegung ({e}).\n"
              "Ohne Fenster geht es mit: dienst --browser", file=sys.stderr)
        return 1
    return fenster.main() or 0


def _browser(adresse: str) -> None:
    import webbrowser

    webbrowser.open(adresse)


def _dienst(konfig, port, browser: bool, ende: threading.Event) -> int:
    if port is not None:
        if not 0 <= port <= 65535:
            print("Ungueltiger Port.", file=sys.stderr)
            return 2
        konfig.port = port
    dienst = Dienst(konfig)
    adresse = laufende_instanz(konfig)
    if adresse is None:
        try:
            dienst.start()
        except SammlungFehler as e:
            if e.kennung != "laeuft_schon":
                print(e.text, file=sys.stderr)
                return 1
            # Zwei gleichzeitige Starts: der Sieger schreibt seine Instanzdatei gleich.
            for _ in range(50):
                adresse = laufende_instanz(konfig)
                if adresse:
                    break
                time.sleep(0.1)
            if adresse is None:
                print(e.text, file=sys.stderr)
                return 1
    if adresse is not None:
        print(f"DiskKatalog laeuft schon: {adresse}", flush=True)
        if browser:
            _browser(adresse)
        return 0
    try:
        adresse = dienst.startlink()
        print(adresse, flush=True)
        if not dienst.archiv_ordner:
            print("Es ist noch kein Archivordner eingestellt.", file=sys.stderr)
        if browser:
            _browser(adresse)
        while not ende.wait(0.5):
            pass
    finally:
        dienst.stop()
    return 0


def _index(konfig, ordner) -> int:
    ordner = ordner or konfig.archiv_ordner
    if not ordner or not os.path.isdir(os.path.expanduser(ordner)):
        print("Kein erreichbarer Archivordner.", file=sys.stderr)
        return 1
    ordner = os.path.abspath(os.path.expanduser(ordner))
    pfad = konfiguration.datenbank_pfad(konfig)
    sperre = Instanzsperre(pfad)
    if not sperre.nehmen():
        print("DiskKatalog laeuft schon; es gleicht selbst ab.", file=sys.stderr)
        return 1
    try:
        db = Datenbank(pfad)
        try:
            if index_zuordnen(db, ordner):
                print("Der Index gehoerte zu einem anderen Ordner und wird neu aufgebaut.")
            erg = Abgleich(db, ordner, Ereignisse(), unterordner=konfig.unterordner,
                           volltext=konfig.volltext).lauf()
        finally:
            db.schliessen()
    finally:
        sperre.loesen()
    print(", ".join(f"{k} {erg[k]}" for k in
                    ("neu", "geaendert", "verschoben", "geloescht", "unveraendert", "fehler",
                     "wartend")) + f" ({erg['dauer']} s)")
    if erg["rueckfrage"]:
        print(f"{erg['rueckfrage']} Archive fehlen; sie bleiben im Index.")
    return 1 if erg["ordner_fehlt"] else 0


def _suche(konfig, worte, als_json: bool) -> int:
    db = Datenbank(konfiguration.datenbank_pfad(konfig))
    try:
        erg = abfrage.suche(db.lesen(), " ".join(worte))
    finally:
        db.schliessen()
    if als_json:
        print(json.dumps(erg, ensure_ascii=False, indent=2))
        return 0
    for t in erg["treffer"]:
        print(f"{t['archiv']['anzeige']}  [{t['archiv']['pfad']}]")
        for d in t["dateien"]:
            print(f"    {d['ordner'] + '/' if d['ordner'] else ''}{d['name']}  {d['groesse']} B")
    print(f"{erg['gesamt']} Treffer")
    return 0


def main(argv=None, *, ende: threading.Event = None) -> int:
    args = _parser().parse_args(argv)
    logging.basicConfig(level=logging.WARNING, format="%(levelname)s: %(message)s")
    datei = getattr(args, "konfig", None)
    if args.befehl is None:
        if datei:
            os.environ[konfiguration.UMGEBUNG] = str(Path(datei).resolve())
        return _fenster()
    konfig = konfiguration.laden(datei)
    try:
        if args.befehl == "index":
            return _index(konfig, args.ordner)
        if args.befehl == "suche":
            return _suche(konfig, args.worte, args.json)
        if ende is None:
            ende = threading.Event()
            for name in ("SIGINT", "SIGTERM", "SIGBREAK"):
                if hasattr(signal, name):
                    signal.signal(getattr(signal, name), lambda *_: ende.set())
        return _dienst(konfig, args.port, args.browser, ende)
    except SammlungFehler as e:
        print(e.text, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
