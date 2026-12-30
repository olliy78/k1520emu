#!/usr/bin/env python3
"""Rauchtest von DiskKatalog in einer Installation (install.sh, Setup, release.yml).

    python diskkatalog_probe.py WURZEL [--fenster]

Startet ``app/diskkatalog/main.py dienst --port 0`` aus WURZEL mit eigener,
weggeworfener Konfiguration und Datenbank, meldet sich ueber den Startlink an,
holt ``/api/v1/status`` und die Startseite und beendet den Dienst.  Kein Netz
ausser 127.0.0.1, keine Spur in der Benutzerumgebung.  ``--fenster`` laedt
zusaetzlich das Fenstermodul (braucht Qt).
"""

import argparse
import http.client
import importlib
import json
import os
import queue
import sqlite3
import subprocess
import sys
import tempfile
import threading
from pathlib import Path
from urllib.parse import urlsplit

FRIST = 60


def fehler(text):
    raise SystemExit("DiskKatalog: " + text)


def fts_pruefen():
    """Das ausgelieferte sqlite3 muss FTS5 mit dem trigram-Zerleger tragen."""
    db = sqlite3.connect(":memory:")
    try:
        db.execute("CREATE VIRTUAL TABLE t USING fts5(x, tokenize='trigram')")
    except sqlite3.Error as e:
        fehler(f"sqlite {sqlite3.sqlite_version} ohne FTS5/trigram ({e})")
    finally:
        db.close()


def holen(port, pfad, cookie=None):
    # http.client kennt keine Proxy-Umgebungsvariablen.
    verbindung = http.client.HTTPConnection("127.0.0.1", port, timeout=FRIST)
    try:
        verbindung.request("GET", pfad, headers={"Cookie": cookie} if cookie else {})
        antwort = verbindung.getresponse()
        return antwort.status, antwort.getheader("Set-Cookie"), antwort.read()
    finally:
        verbindung.close()


def startlink_lesen(prozess):
    zeilen = queue.Queue()
    threading.Thread(target=lambda: zeilen.put(prozess.stdout.readline()), daemon=True).start()
    try:
        return zeilen.get(timeout=FRIST).strip()
    except queue.Empty:
        fehler("der Dienst meldet keine Adresse")


def dienst_pruefen(wurzel, temp):
    archiv = temp / "archiv"
    archiv.mkdir()
    konfig = temp / "diskkatalog.yaml"
    # JSON ist gueltiges YAML: kein Quoting von Windows-Pfaden von Hand.
    konfig.write_text(json.dumps({"archiv_ordner": str(archiv), "port": 0,
                                  "datenbank": str(temp / "index.sqlite")}), encoding="utf-8")
    umgebung = dict(os.environ, K1520_DATA=str(temp / "daten"), DISKKATALOG_KONFIG=str(konfig),
                    PYTHONIOENCODING="utf-8", PYTHONDONTWRITEBYTECODE="1")
    protokoll = open(temp / "stderr.txt", "w+", encoding="utf-8", errors="replace")
    prozess = subprocess.Popen(
        [sys.executable, str(wurzel / "app" / "diskkatalog" / "main.py"),
         "--konfig", str(konfig), "dienst", "--port", "0"],
        stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=protokoll,
        encoding="utf-8", errors="replace", cwd=str(temp), env=umgebung)
    try:
        adresse = startlink_lesen(prozess)
        teile = urlsplit(adresse)
        if teile.hostname != "127.0.0.1" or not teile.port:
            protokoll.seek(0)
            fehler(f"kein Dienst: {adresse!r} {protokoll.read()[-2000:]}")
        _, cookie, _ = holen(teile.port, f"{teile.path}?{teile.query}")
        if not cookie:
            fehler("der Startlink meldet nicht an")
        status, _, inhalt = holen(teile.port, "/api/v1/status", cookie.split(";")[0])
        if status != 200:
            fehler(f"/api/v1/status antwortet {status}: {inhalt[:200]!r}")
        json.loads(inhalt)
        status, _, inhalt = holen(teile.port, "/")
        if status != 200 or b"<html" not in inhalt.lower():
            fehler(f"Startseite fehlt ({status})")
        status, _, _ = holen(teile.port, "/js/main.js")
        if status != 200:
            fehler(f"Webdateien fehlen (/js/main.js: {status})")
    finally:
        prozess.terminate()
        try:
            prozess.wait(FRIST)
        except subprocess.TimeoutExpired:
            prozess.kill()
            prozess.wait()
        prozess.stdout.close()
        protokoll.close()


def main(argv=None):
    p = argparse.ArgumentParser(description="Rauchtest von DiskKatalog")
    p.add_argument("wurzel", type=Path)
    p.add_argument("--fenster", action="store_true")
    a = p.parse_args(argv)
    wurzel = a.wurzel.resolve()
    fts_pruefen()
    for datei in ("app/diskkatalog/schema.sql", "app/diskkatalog/web/index.html",
                  "app/diskkatalog/help/handbuch.md"):
        if not (wurzel / datei).is_file():
            fehler(f"{datei} fehlt")
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temp:
        dienst_pruefen(wurzel, Path(temp))
    if a.fenster:
        sys.dont_write_bytecode = True
        sys.path.insert(0, str(wurzel))
        importlib.import_module("app.diskkatalog.ui.fenster")
    print("DiskKatalog: Dienst und Suchindex laufen")


if __name__ == "__main__":
    main()
