"""Auftragswarteschlange von DiskKatalog (doc/design/54_diskkatalog.md §6, 54a §3.5/§3.6).

Die eigentliche Arbeit macht je Archiv ein Unterprozess (DiskTool), der Zeilen in JSON
meldet.  Hier liegen nur Reihenfolge, Zustaende, Rueckfragen und Zielnamen.
"""

from __future__ import annotations

import importlib
import json
import logging
import os
import queue
import subprocess
import sys
import threading
import time
import unicodedata
from collections import deque
from pathlib import Path, PurePosixPath
from typing import Callable, Deque, Dict, List, Optional

from app import paths
from app.diskkatalog.datenbank import jetzt
from app.diskkatalog.modelle import ANGABEN, SammlungFehler

_LOG = logging.getLogger(__name__)

LAUFWERK, ABBILD = "laufwerk", "abbild"
_BAHN = {"abbild_archivieren": ABBILD, "diskette_archivieren": LAUFWERK, "neu_auslesen": ABBILD}
_PLAETZE = {LAUFWERK: 1, ABBILD: 2}
_OFFEN = ("wartet", "laeuft", "rueckfrage")
_SPALTEN = ("id", "art", "angaben", "zustand", "anteil", "meldung", "frage", "ergebnis",
            "protokoll", "erstellt", "begonnen", "beendet")

ENDUNGEN = (".hfe", ".dmk", ".img", ".cqm", ".td0", ".imd")
PROTOKOLL_GRENZE = 64 * 1024
#: Mindestabstand zweier Fortschrittsmeldungen (5 je Sekunde).
ABSTAND = 0.2
_ZEILE_MAX = 16 * 1024 * 1024
_REIHE_MAX = 1000


# ─── Befehlszeilen (in den Tests ersetzbar) ──────────────────────────────────

def python_programm() -> str:
    """Der Interpreter MIT stdout: ``pythonw.exe`` hat keines."""
    exe = Path(sys.executable or "python3")
    if exe.name.lower() == "pythonw.exe":
        mit_konsole = exe.with_name("python.exe")
        if mit_konsole.is_file():
            return str(mit_konsole)
    return str(exe)


def argv_abbild(abbilder: List[Path], ziel: Path, beschriftung: str) -> List[str]:
    """Mehrere Abbilder = ein tar-Satz in dieser Reihenfolge."""
    befehl = [python_programm(), "-m", "app.disktool.archive", str(abbilder[0]), str(ziel)]
    befehl += [f"--satz={p}" for p in abbilder[1:]]
    if beschriftung:
        # Mit "=": eine Beschriftung darf mit "-" beginnen.
        befehl.append(f"--bezeichnung={beschriftung}")
    befehl.append("--progress=json")
    return befehl


def argv_diskette(ziel: Path, beschriftung: str, laufwerk: dict) -> List[str]:
    befehl = [python_programm(), str(paths.base_dir() / "app" / "disktool" / "main.py"),
              "--physical"]
    for name in ("drive", "cyls", "heads", "rate", "rpm", "drive_rpm"):
        wert = laufwerk.get(name)
        if wert not in (None, ""):
            befehl.append(f"--{name.replace('_', '-')}={wert}")
    if laufwerk.get("double_step"):
        befehl.append("--double-step")
    if beschriftung:
        befehl.append(f"--label={beschriftung}")
    # Schalter vor den Positionsargumenten, sonst zerreisst argparse "befehl rest".
    befehl += ["--progress=json", "archive", str(ziel)]
    return befehl


def argv_neu_auslesen(archiv: Path, probelauf: bool, verlust_erlaubt: bool) -> List[str]:
    befehl = [python_programm(), "-m", "app.disktool.archiv_aendern", "neu-auslesen",
              str(archiv)]
    if probelauf:
        befehl.append("--probelauf")
    if verlust_erlaubt:
        befehl.append("--verlust-erlaubt")
    befehl.append("--progress=json")
    return befehl


def _umgebung() -> dict:
    env = dict(os.environ)
    env["PYTHONIOENCODING"] = "utf-8"
    env["PYTHONUTF8"] = "1"
    alt = env.get("PYTHONPATH")
    env["PYTHONPATH"] = str(paths.base_dir()) + (os.pathsep + alt if alt else "")
    return env


# ─── Pruefen der Angaben ─────────────────────────────────────────────────────

def _falsch(text: str) -> SammlungFehler:
    return SammlungFehler("angaben_ungueltig", text)


def _text(wert, name: str) -> str:
    if wert is None:
        return ""
    if not isinstance(wert, str) or "\x00" in wert:
        raise _falsch(f"{name}: Text erwartet.")
    return wert


def _pruefe_aenderung(wert) -> dict:
    if wert is None:
        return {}
    if not isinstance(wert, dict):
        raise _falsch("angaben: Tabelle erwartet.")
    for k, v in wert.items():
        if k not in ANGABEN:
            raise _falsch(f"angaben: unbekannter Schlüssel '{k}'.")
        if v is None:
            continue
        if k in ("schlagworte", "rechner"):
            gut = isinstance(v, list) and all(isinstance(x, str) for x in v)
        elif k == "privat":
            gut = isinstance(v, bool)
        elif k == "herkunft":
            gut = isinstance(v, dict)
        else:
            gut = isinstance(v, str)
        if not gut:
            raise _falsch(f"angaben: falscher Wert bei '{k}'.")
    return dict(wert)


def _pruefe_ziel(archiv_ordner: Path, ziel: str) -> Path:
    """Relatives Ziel im Archivordner; liefert den vollen Pfad."""
    teile = ziel.split("/")
    if (not ziel or "\\" in ziel or ":" in ziel or "\x00" in ziel
            or PurePosixPath(ziel).is_absolute() or any(t in ("", ".", "..") for t in teile)):
        raise _falsch(f"Ziel '{ziel}' ist kein Pfad im Archivordner.")
    if not ziel.lower().endswith(".zip") or len(teile[-1]) <= 4:
        raise _falsch(f"Ziel '{ziel}' muss auf .zip enden.")
    voll = archiv_ordner.joinpath(*teile)
    wurzel = archiv_ordner.resolve()
    eltern = voll.parent.resolve()
    if eltern != wurzel and wurzel not in eltern.parents:
        raise _falsch(f"Ziel '{ziel}' führt aus dem Archivordner hinaus.")
    return voll


def _eingangsdatei(eingang: Optional[Path], name) -> Path:
    if eingang is None:
        raise _falsch("Es ist kein Eingangsordner eingestellt.")
    if (not isinstance(name, str) or name in ("", ".", "..") or "\x00" in name
            or "/" in name or "\\" in name or (os.name == "nt" and ":" in name)):
        raise _falsch(f"'{name}' ist kein Dateiname im Eingangsordner.")
    if Path(name).suffix.lower() not in ENDUNGEN:
        raise _falsch(f"'{name}': unbekannte Endung (erlaubt {' '.join(ENDUNGEN)}).")
    pfad = Path(eingang).absolute() / name
    if not pfad.is_file():
        raise _falsch(f"'{name}' liegt nicht im Eingangsordner.")
    if pfad.resolve().parent != Path(eingang).resolve():
        raise _falsch(f"'{name}' verweist aus dem Eingangsordner hinaus.")
    return pfad


def _mit_nummer(muster: str, nr: int, reihe: bool, trenner: str) -> str:
    if "{nr}" in muster:
        return muster.replace("{nr}", str(nr))
    if not reihe:
        return muster
    return f"{muster}{trenner}{nr}" if muster else str(nr)


def _antwort_passt(frage: dict, antwort) -> bool:
    if not isinstance(antwort, dict):
        return False
    if frage["art"] == "verlust":
        return set(antwort) == {"uebernehmen"} and isinstance(antwort["uebernehmen"], bool)
    wahl = {"einlegen": ("weiter", "ueberspringen", "ende"),
            "lesefehler": ("wiederholen", "ueberspringen", "ende")}[frage["art"]]
    erlaubt = set(wahl) | ({"beschriftung"} if "weiter" in antwort else set())
    gewaehlt = [k for k in wahl if k in antwort]
    b = antwort.get("beschriftung", "")
    return (len(gewaehlt) == 1 and antwort[gewaehlt[0]] is True and set(antwort) <= erlaubt
            and isinstance(b, str) and "\x00" not in b)


# ─── Laufzeitzustand ─────────────────────────────────────────────────────────

class _Abbruch(Exception):
    pass


class _Lauf:
    """Ein laufender Auftrag: Spiegel der Tabellenzeile und die Wege, ihn zu erreichen."""

    def __init__(self, satz: dict):
        self.satz = satz                       # wie ``_als_dict``
        self.abbruch = threading.Event()
        self.beim_beenden = False
        self.frage: Optional[dict] = None
        self.antwort: Optional[dict] = None
        self.beantwortet = threading.Event()
        self.gesendet = 0.0
        self.schmutzig = False
        self.zeilen: Deque[tuple] = deque()
        self.laenge = 0
        self.ergebnis: Optional[dict] = None

    def protokollieren(self, text: str) -> None:
        roh = (text + "\n").encode("utf-8", "replace")[-PROTOKOLL_GRENZE:]
        self.zeilen.append((roh.decode("utf-8", "ignore"), len(roh)))
        self.laenge += len(roh)
        while self.laenge > PROTOKOLL_GRENZE:
            self.laenge -= self.zeilen.popleft()[1]
        self.schmutzig = True

    def pruefen(self) -> None:
        if self.abbruch.is_set():
            raise _Abbruch()


class _Prozessergebnis:
    def __init__(self):
        self.fertig: Optional[dict] = None
        self.fehler: Optional[str] = None


def _als_dict(zeile) -> dict:
    d = {k: zeile[k] for k in _SPALTEN}
    d["angaben"] = json.loads(d["angaben"])
    d["frage"] = json.loads(d["frage"]) if d["frage"] else None
    d["ergebnis"] = json.loads(d["ergebnis"]) if d["ergebnis"] else None
    return d


class Auftraege:
    """Zwei Bahnen: ``laufwerk`` (ein Auftrag) und ``abbild`` (hoechstens zwei).

    ``nach_archiv(rel_pfad)`` wird nach jedem geschriebenen Archiv gerufen.
    """

    #: Sekunden zwischen terminate und kill.
    kill_frist = 5.0

    argv_abbild = staticmethod(argv_abbild)
    argv_diskette = staticmethod(argv_diskette)
    argv_neu_auslesen = staticmethod(argv_neu_auslesen)

    def __init__(self, db, ereignisse, *, archiv_ordner: Path, eingang_ordner: Optional[Path],
                 nach_archiv: Optional[Callable[[str], object]] = None,
                 laufwerk: Optional[dict] = None):
        self.db = db
        self.ereignisse = ereignisse
        self.archiv_ordner = Path(archiv_ordner).absolute()
        self.eingang_ordner = Path(eingang_ordner).absolute() if eingang_ordner else None
        self.nach_archiv = nach_archiv
        self.laufwerk = dict(laufwerk or {"drive": "a", "cyls": 80, "heads": 2})
        self._sperre = threading.RLock()
        self._neu = threading.Condition(self._sperre)
        self._frei = threading.Condition(self._sperre)
        self._warte: Dict[str, Deque[int]] = {b: deque() for b in _PLAETZE}
        self._laeufe: Dict[int, _Lauf] = {}
        self._belegt: set = set()              # Archive, an denen gerade geschrieben wird
        self._faeden: List[threading.Thread] = []
        self._aktiv = False

    # ── Schnittstelle ────────────────────────────────────────────────────────

    def start(self) -> None:
        with self._sperre:
            if self._aktiv:
                return
            with self.db.schreiben() as con:
                alte = [r["id"] for r in con.execute(
                    "SELECT id FROM auftrag WHERE zustand IN ('laeuft','rueckfrage')")]
            for i in alte:
                self._setzen(i, zustand="fehler", frage="", beendet=jetzt(),
                             meldung="durch Neustart unterbrochen")
            for q in self._warte.values():
                q.clear()
            for r in self.db.lesen().execute(
                    "SELECT id, art FROM auftrag WHERE zustand='wartet' ORDER BY id").fetchall():
                if r["art"] in _BAHN:
                    self._warte[_BAHN[r["art"]]].append(r["id"])
            self._aktiv = True
            self._faeden = [threading.Thread(target=self._arbeiter, args=(bahn,), daemon=True,
                                             name=f"auftrag-{bahn}-{n}")
                            for bahn, zahl in _PLAETZE.items() for n in range(zahl)]
            for f in self._faeden:
                f.start()

    def stop(self) -> None:
        with self._sperre:
            self._aktiv = False
            for lauf in self._laeufe.values():
                if not lauf.abbruch.is_set():
                    lauf.beim_beenden = True
                    lauf.abbruch.set()
                lauf.beantwortet.set()
            self._neu.notify_all()
            self._frei.notify_all()
            faeden, self._faeden = self._faeden, []
        ende = time.monotonic() + self.kill_frist + 5.0
        for f in faeden:
            f.join(max(0.0, ende - time.monotonic()))

    def anlegen(self, art: str, angaben: dict) -> dict:
        angaben = self._pruefen(art, angaben)
        with self._sperre:
            erstellt = jetzt()
            with self.db.schreiben() as con:
                nr = con.execute(
                    "INSERT INTO auftrag(art, angaben, zustand, erstellt) VALUES(?,?,?,?)",
                    (art, json.dumps(angaben, ensure_ascii=False), "wartet", erstellt)).lastrowid
                satz = _als_dict(con.execute("SELECT * FROM auftrag WHERE id=?",
                                             (nr,)).fetchone())
            self.ereignisse.melden("auftrag", dict(satz))
            if self._aktiv:
                self._warte[_BAHN[art]].append(nr)
                self._neu.notify_all()
            return satz

    def abbrechen(self, id: int) -> dict:
        with self._sperre:
            lauf = self._laeufe.get(id)
            if lauf is not None:
                lauf.abbruch.set()
                lauf.beantwortet.set()
                self._frei.notify_all()
                return dict(lauf.satz)
            satz = self.auftrag(id)
            if satz is None:
                raise SammlungFehler("nicht_gefunden", f"Auftrag {id} gibt es nicht.")
            if satz["zustand"] not in _OFFEN:
                raise SammlungFehler("auftrag_beendet", f"Auftrag {id} ist schon beendet.")
            for q in self._warte.values():
                if id in q:
                    q.remove(id)
            return self._setzen(id, zustand="abgebrochen", frage="", beendet=jetzt(),
                                meldung="abgebrochen")

    def antworten(self, id: int, antwort: dict) -> dict:
        with self._sperre:
            lauf = self._laeufe.get(id)
            if lauf is None or lauf.frage is None or lauf.abbruch.is_set():
                raise SammlungFehler("keine_frage", f"Auftrag {id} hat keine offene Frage.")
            if not _antwort_passt(lauf.frage, antwort):
                raise SammlungFehler("antwort_ungueltig",
                                     f"Die Antwort passt nicht zur Frage "
                                     f"'{lauf.frage['art']}'.")
            lauf.frage = None
            lauf.antwort = dict(antwort)
            lauf.satz.update(zustand="laeuft", frage=None)
            self._schreiben(lauf)
            lauf.beantwortet.set()
            return dict(lauf.satz)

    def auftrag(self, id: int) -> Optional[dict]:
        r = self.db.lesen().execute("SELECT * FROM auftrag WHERE id=?", (id,)).fetchone()
        return _als_dict(r) if r else None

    def liste(self, offen: Optional[bool] = None, grenze: int = 100) -> list:
        """Neueste zuerst; ``offen`` waehlt unerledigte bzw. erledigte."""
        sql = "SELECT * FROM auftrag"
        if offen is not None:
            sql += (" WHERE zustand " + ("IN" if offen else "NOT IN")
                    + " ('wartet','laeuft','rueckfrage')")
        sql += " ORDER BY id DESC LIMIT ?"
        return [_als_dict(r) for r in self.db.lesen().execute(sql, (max(0, grenze),))]

    # ── Angaben ──────────────────────────────────────────────────────────────

    def _pruefen(self, art: str, angaben) -> dict:
        schluessel = {
            "abbild_archivieren": {"dateien", "beschriftung", "ziel", "angaben"},
            "diskette_archivieren": {"beschriftung", "reihe", "ziel", "angaben"},
            "neu_auslesen": {"archive", "probelauf"},
        }.get(art)
        if schluessel is None:
            raise _falsch(f"Unbekannte Auftragsart '{art}'.")
        if not isinstance(angaben, dict):
            raise _falsch("Angaben: Tabelle erwartet.")
        fremd = set(angaben) - schluessel
        if fremd:
            raise _falsch("Unbekannte Angaben: " + ", ".join(sorted(map(str, fremd))))

        if art == "neu_auslesen":
            ids = angaben.get("archive")
            if (not isinstance(ids, list) or not ids
                    or not all(type(i) is int for i in ids)):
                raise _falsch("archive: Liste von Nummern erwartet.")
            ids = list(dict.fromkeys(ids))
            for i in ids:
                if not self.db.lesen().execute("SELECT 1 FROM archiv WHERE id=?",
                                               (i,)).fetchone():
                    raise _falsch(f"Archiv {i} gibt es nicht.")
            if not isinstance(angaben.get("probelauf", False), bool):
                raise _falsch("probelauf: ja oder nein erwartet.")
            return {"archive": ids, "probelauf": angaben.get("probelauf", False)}

        aenderung = _pruefe_aenderung(angaben.get("angaben"))
        beschriftung = _text(angaben.get("beschriftung"), "beschriftung")
        if not beschriftung:
            beschriftung = aenderung.get("beschriftung") or ""
        aenderung.pop("beschriftung", None)
        ziel = _text(angaben.get("ziel"), "ziel")
        if ziel:
            _pruefe_ziel(self.archiv_ordner, ziel.replace("{nr}", "1"))
        aus = {"beschriftung": beschriftung, "ziel": ziel, "angaben": aenderung}

        if art == "abbild_archivieren":
            dateien = angaben.get("dateien")
            if not isinstance(dateien, list) or not dateien:
                raise _falsch("dateien: Liste von Namen erwartet.")
            for name in dateien:
                _eingangsdatei(self.eingang_ordner, name)
            aus["dateien"] = list(dateien)
        else:
            reihe = angaben.get("reihe")
            if reihe is not None:
                if not isinstance(reihe, dict) or set(reihe) - {"anzahl", "start"}:
                    raise _falsch("reihe: {anzahl, start} erwartet.")
                anzahl, start = reihe.get("anzahl"), reihe.get("start", 1)
                if type(anzahl) is not int or not 1 <= anzahl <= _REIHE_MAX:
                    raise _falsch(f"reihe.anzahl: 1 bis {_REIHE_MAX}.")
                if type(start) is not int or start < 0:
                    raise _falsch("reihe.start: Zahl ab 0.")
                reihe = {"anzahl": anzahl, "start": start}
            aus["reihe"] = reihe
        return aus

    # ── Zustand schreiben ────────────────────────────────────────────────────

    def _setzen(self, id: int, **werte) -> dict:
        """Zeile eines NICHT laufenden Auftrags aendern (nur unter ``_sperre``)."""
        with self.db.schreiben() as con:
            con.execute(f"UPDATE auftrag SET {', '.join(k + '=?' for k in werte)} WHERE id=?",
                        (*werte.values(), id))
            satz = _als_dict(con.execute("SELECT * FROM auftrag WHERE id=?", (id,)).fetchone())
        self.ereignisse.melden("auftrag", dict(satz))
        return satz

    def _schreiben(self, lauf: _Lauf) -> None:
        with self._sperre:
            lauf.satz["protokoll"] = "".join(z for z, _ in lauf.zeilen)
            s = lauf.satz
            with self.db.schreiben() as con:
                con.execute(
                    "UPDATE auftrag SET zustand=?, anteil=?, meldung=?, frage=?, ergebnis=?, "
                    "protokoll=?, begonnen=?, beendet=? WHERE id=?",
                    (s["zustand"], s["anteil"], s["meldung"],
                     json.dumps(s["frage"], ensure_ascii=False) if s["frage"] else "",
                     json.dumps(s["ergebnis"], ensure_ascii=False) if s["ergebnis"] else "",
                     s["protokoll"], s["begonnen"], s["beendet"], s["id"]))
            self.ereignisse.melden("auftrag", dict(s))
            lauf.gesendet = time.monotonic()
            lauf.schmutzig = False

    def _gedrosselt(self, lauf: _Lauf) -> None:
        if lauf.schmutzig and time.monotonic() - lauf.gesendet >= ABSTAND:
            self._schreiben(lauf)

    # ── Arbeiter ─────────────────────────────────────────────────────────────

    def _arbeiter(self, bahn: str) -> None:
        try:
            while True:
                with self._sperre:
                    while self._aktiv and not self._warte[bahn]:
                        self._neu.wait()
                    if not self._aktiv:
                        return
                    satz = self.auftrag(self._warte[bahn].popleft())
                    if satz is None or satz["zustand"] != "wartet":
                        continue
                    lauf = _Lauf(satz)
                    self._laeufe[satz["id"]] = lauf
                    satz.update(zustand="laeuft", begonnen=jetzt())
                try:
                    self._ausfuehren(lauf)
                except Exception:                                    # noqa: BLE001
                    # Die Tabelle liess sich nicht schreiben; die Bahn muss weiterlaufen.
                    _LOG.exception("Auftrag %s: Zustand nicht gespeichert", satz["id"])
                finally:
                    with self._sperre:
                        self._laeufe.pop(satz["id"], None)
        finally:
            self.db.faden_beenden()

    def _ausfuehren(self, lauf: _Lauf) -> None:
        try:
            self._schreiben(lauf)
            lauf.pruefen()
            zustand, meldung = getattr(self, "_" + lauf.satz["art"])(lauf)
            lauf.pruefen()
        except _Abbruch:
            zustand, meldung = (("fehler", "beim Beenden unterbrochen") if lauf.beim_beenden
                                else ("abgebrochen", "abgebrochen"))
        except SammlungFehler as e:
            zustand, meldung = "fehler", e.text
        except Exception as e:                                       # noqa: BLE001
            zustand, meldung = "fehler", f"Interner Fehler: {type(e).__name__}: {e}"
        with self._sperre:
            lauf.frage = None
            if zustand == "fertig":
                lauf.satz["anteil"] = 1.0
            elif zustand == "fehler":
                lauf.protokollieren(meldung)
            lauf.satz.update(zustand=zustand, meldung=meldung, frage=None,
                             ergebnis=lauf.ergebnis, beendet=jetzt())
            # Vor dem Schreiben austragen: wer "fertig" liest, darf nicht mehr abbrechen koennen.
            self._laeufe.pop(lauf.satz["id"], None)
            self._schreiben(lauf)

    def _fragen(self, lauf: _Lauf, frage: dict) -> dict:
        with self._sperre:
            lauf.pruefen()
            lauf.frage, lauf.antwort = frage, None
            lauf.beantwortet.clear()
            lauf.satz.update(zustand="rueckfrage", frage=frage, ergebnis=lauf.ergebnis)
            self._schreiben(lauf)
        lauf.beantwortet.wait()
        lauf.pruefen()
        return lauf.antwort

    # ── Ziele ────────────────────────────────────────────────────────────────

    @staticmethod
    def _schluessel(pfad: Path) -> str:
        return os.path.normcase(unicodedata.normalize("NFC", str(pfad.resolve())))

    def _ziel_reservieren(self, ziel: str) -> Path:
        """Freien Namen (``_2``, ``_3`` …) waehlen und bis zur Freigabe belegen."""
        voll = _pruefe_ziel(self.archiv_ordner, ziel)
        voll.parent.mkdir(parents=True, exist_ok=True)
        with self._sperre:
            kandidat, n = voll, 1
            while (os.path.lexists(kandidat) or os.path.lexists(str(kandidat) + ".part")
                   or self._schluessel(kandidat) in self._belegt):
                n += 1
                kandidat = voll.with_name(f"{voll.stem}_{n}{voll.suffix}")
            self._belegt.add(self._schluessel(kandidat))
        return kandidat

    def _belegen(self, lauf: _Lauf, pfad: Path) -> None:
        """Zwei Auftraege duerfen nie dasselbe Archiv zugleich neu schreiben."""
        with self._sperre:
            while self._schluessel(pfad) in self._belegt:
                lauf.pruefen()
                self._frei.wait(0.1)
            lauf.pruefen()
            self._belegt.add(self._schluessel(pfad))

    def _freigeben(self, pfad: Path) -> None:
        with self._sperre:
            self._belegt.discard(self._schluessel(pfad))
            self._frei.notify_all()

    def _rel(self, pfad: Path) -> str:
        return pfad.relative_to(self.archiv_ordner).as_posix()

    def _geschrieben(self, lauf: _Lauf, pfad: Path) -> None:
        if self.nach_archiv is None:
            return
        try:
            self.nach_archiv(self._rel(pfad))
        except Exception as e:                                       # noqa: BLE001
            lauf.protokollieren(f"Index nicht aktualisiert ({self._rel(pfad)}): {e}")

    def angaben_anwenden(self, pfad: Path, aenderung: dict) -> str:
        modul = importlib.import_module("app.disktool.archiv_aendern")
        return modul.angaben_aendern(pfad, aenderung)

    # ── Unterprozess ─────────────────────────────────────────────────────────

    def _prozess(self, lauf: _Lauf, befehl: List[str], basis: float = 0.0,
                 spanne: float = 1.0) -> _Prozessergebnis:
        """Befehl ausfuehren und sein Protokoll lesen.  Wirft ``_Abbruch``."""
        lauf.pruefen()
        kw = {}
        if os.name == "nt":
            kw["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0x08000000)
        try:
            p = subprocess.Popen(befehl, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                 stderr=subprocess.PIPE, cwd=str(paths.base_dir()),
                                 env=_umgebung(), **kw)
        except (OSError, ValueError) as e:
            raise SammlungFehler("start", f"Programm liess sich nicht starten: {e}") from e

        zeilen: "queue.Queue" = queue.Queue(1000)
        schluss = threading.Event()

        def abgeben(eintrag):
            while not schluss.is_set():
                try:
                    zeilen.put(eintrag, timeout=0.1)
                    return
                except queue.Full:
                    pass

        def lesen(strom, fehlerkanal):
            try:
                with strom:
                    for roh in iter(lambda: strom.readline(_ZEILE_MAX), b""):
                        abgeben((fehlerkanal, roh.decode("utf-8", "replace").rstrip("\r\n")))
            except (OSError, ValueError):
                pass
            finally:
                abgeben((fehlerkanal, None))

        for strom, fehlerkanal in ((p.stdout, False), (p.stderr, True)):
            threading.Thread(target=lesen, args=(strom, fehlerkanal), daemon=True).start()

        erg = _Prozessergebnis()
        offen, frist, tot_seit = 2, None, None
        try:
            while offen or p.poll() is None:
                try:
                    fehlerkanal, zeile = zeilen.get(timeout=0.05)
                except queue.Empty:
                    pass
                else:
                    if zeile is None:
                        offen -= 1
                    elif fehlerkanal:
                        lauf.protokollieren(zeile)
                    else:
                        self._zeile(lauf, zeile, erg, basis, spanne)
                jetzt_ = time.monotonic()
                if lauf.abbruch.is_set() and p.poll() is None:
                    if frist is None:
                        p.terminate()
                        frist = jetzt_ + self.kill_frist
                    elif jetzt_ >= frist:
                        p.kill()
                if p.poll() is not None:
                    # Ein Enkelprozess koennte die Roehren offen halten.
                    tot_seit = tot_seit or jetzt_
                    if jetzt_ - tot_seit > 2.0:
                        break
                self._gedrosselt(lauf)
        finally:
            schluss.set()
            if p.poll() is None:
                p.kill()
            p.wait()
        if erg.fehler is None:
            if p.returncode != 0:
                erg.fehler = f"Programm endete mit Fehler {p.returncode}."
            elif erg.fertig is None:
                erg.fehler = "Programm endete ohne Erfolgsmeldung."
        return erg

    def _zeile(self, lauf: _Lauf, zeile: str, erg: _Prozessergebnis, basis: float,
               spanne: float) -> None:
        try:
            d = json.loads(zeile)
            art = d["art"]
        except (ValueError, KeyError, TypeError, RecursionError):
            lauf.protokollieren(zeile)
            return
        text = d.get("text")
        text = text if isinstance(text, str) else ""
        if art == "fortschritt":
            anteil = d.get("anteil")
            if isinstance(anteil, (int, float)) and 0 <= anteil <= 1:
                lauf.satz["anteil"] = basis + spanne * anteil
            if text:
                lauf.satz["meldung"] = text
            lauf.schmutzig = True
        elif art == "meldung":
            lauf.satz["meldung"] = text
            lauf.protokollieren(text)
        elif art == "fertig":
            erg.fertig = d
        elif art == "fehler":
            erg.fehler = text or str(d.get("kennung") or "Fehler")
            lauf.protokollieren(erg.fehler)
        else:
            lauf.protokollieren(zeile)

    # ── Auftragsarten ────────────────────────────────────────────────────────

    def _archivieren(self, lauf: _Lauf, befehl_fuer, ziel: str, aenderung: dict,
                     basis: float = 0.0, spanne: float = 1.0):
        """Ein Archiv schreiben.  ``(eintrag, None)`` oder ``(None, fehlertext)``."""
        pfad = self._ziel_reservieren(ziel)
        teil = Path(str(pfad) + ".part")
        erg = None
        try:
            erg = self._prozess(lauf, befehl_fuer(pfad), basis, spanne)
            if erg.fertig is None:
                lauf.pruefen()
                return None, erg.fehler
            if not pfad.is_file():
                lauf.pruefen()
                return None, erg.fehler or "Es wurde kein Archiv geschrieben."
            eintrag = {"pfad": self._rel(pfad), "sha256": str(erg.fertig.get("sha256") or "")}
            if aenderung and erg.fehler is None:
                try:
                    eintrag["sha256"] = self.angaben_anwenden(pfad, aenderung)
                except Exception as e:                               # noqa: BLE001
                    eintrag["angaben_fehler"] = str(e)
                    lauf.protokollieren(f"Angaben nicht übernommen ({eintrag['pfad']}): {e}")
            self._geschrieben(lauf, pfad)
            lauf.ergebnis["archive"].append(eintrag)
            lauf.pruefen()
            return (eintrag, None) if erg.fehler is None else (None, erg.fehler)
        finally:
            if erg is None or erg.fehler is not None:
                teil.unlink(missing_ok=True)
            self._freigeben(pfad)

    def _abbild_archivieren(self, lauf: _Lauf):
        a = lauf.satz["angaben"]
        abbilder = [_eingangsdatei(self.eingang_ordner, n) for n in a["dateien"]]
        from app.disktool.archive import NAMENLOS, dateiname

        ziel = a["ziel"].replace("{nr}", "1") or (
            (dateiname(a["beschriftung"]) or dateiname(abbilder[0].stem) or NAMENLOS) + ".zip")
        lauf.ergebnis = {"archive": [], "fehlschlaege": []}
        eintrag, fehler = self._archivieren(
            lauf, lambda z: self.argv_abbild(abbilder, z, a["beschriftung"]), ziel, a["angaben"])
        if fehler is not None:
            lauf.ergebnis["fehlschlaege"].append({"text": fehler})
            return "fehler", fehler
        if "angaben_fehler" in eintrag:
            return "fehler", ("Archiv geschrieben, Angaben nicht übernommen: "
                              + eintrag["angaben_fehler"])
        return "fertig", f"archiviert: {eintrag['pfad']}"

    def _diskette_archivieren(self, lauf: _Lauf):
        from app.disktool.archive import NAMENLOS, dateiname

        a = lauf.satz["angaben"]
        reihe = a["reihe"] is not None
        anzahl, start = ((a["reihe"]["anzahl"], a["reihe"]["start"]) if reihe else (1, 1))
        lauf.ergebnis = {"archive": [], "fehlschlaege": [], "uebersprungen": []}
        for i in range(anzahl):
            nr = start + i
            lauf.satz["anteil"] = i / anzahl
            vorschlag = _mit_nummer(a["beschriftung"], nr, reihe, " ")
            antwort = self._fragen(lauf, {"art": "einlegen", "nr": nr,
                                          "beschriftung": vorschlag})
            if antwort.get("ende"):
                break
            if antwort.get("ueberspringen"):
                lauf.ergebnis["uebersprungen"].append(nr)
                continue
            beschriftung = antwort.get("beschriftung", vorschlag).replace("{nr}", str(nr))
            if a["ziel"]:
                ziel = a["ziel"]
                if reihe and "{nr}" not in ziel:
                    ziel = f"{ziel[:-4]}_{{nr}}{ziel[-4:]}"
                ziel = ziel.replace("{nr}", str(nr))
            else:
                ziel = (dateiname(beschriftung) or NAMENLOS) + ".zip"
            ende = False
            while True:
                try:
                    _, fehler = self._archivieren(
                        lauf,
                        lambda z: self.argv_diskette(z, beschriftung, self.laufwerk),
                        ziel, a["angaben"], i / anzahl, 1 / anzahl)
                except (SammlungFehler, OSError) as e:
                    fehler = str(e)
                if fehler is None:
                    break
                antwort = self._fragen(lauf, {"art": "lesefehler", "nr": nr, "text": fehler})
                if antwort.get("wiederholen"):
                    continue
                lauf.ergebnis["fehlschlaege"].append({"nr": nr, "text": fehler})
                ende = bool(antwort.get("ende"))
                break
            if ende:
                break
        zahl, fehl = len(lauf.ergebnis["archive"]), len(lauf.ergebnis["fehlschlaege"])
        meldung = f"{zahl} archiviert, {fehl} fehlgeschlagen"
        return ("fehler" if fehl and not zahl else "fertig"), meldung

    def _neu_auslesen(self, lauf: _Lauf):
        a = lauf.satz["angaben"]
        ids = a["archive"]
        lauf.ergebnis = {"vergleiche": [], "fehlschlaege": []}
        for i, nr in enumerate(ids):
            lauf.pruefen()
            lauf.satz["anteil"] = i / len(ids)
            try:
                self._eines_neu(lauf, nr, a["probelauf"], i / len(ids), 1 / len(ids))
            except (SammlungFehler, OSError) as e:
                lauf.ergebnis["fehlschlaege"].append({"id": nr, "text": str(e)})
                lauf.protokollieren(f"Archiv {nr}: {e}")
        fehl = len(lauf.ergebnis["fehlschlaege"])
        meldung = f"{len(ids) - fehl} von {len(ids)} ausgelesen"
        if fehl:
            meldung += f", {fehl} fehlgeschlagen"
        return ("fehler" if fehl == len(ids) else "fertig"), meldung

    def _eines_neu(self, lauf: _Lauf, nr: int, probelauf: bool, basis: float,
                   spanne: float) -> None:
        r = self.db.lesen().execute("SELECT pfad FROM archiv WHERE id=?", (nr,)).fetchone()
        if r is None:
            raise SammlungFehler("nicht_gefunden", f"Archiv {nr} gibt es nicht mehr.")
        rel = r["pfad"]
        pfad = _pruefe_ziel(self.archiv_ordner, rel)
        if not pfad.is_file():
            raise SammlungFehler("nicht_gefunden", f"{rel} fehlt.")
        self._belegen(lauf, pfad)
        try:
            vergleich = self._auslesen(lauf, pfad, probelauf, False, basis, spanne)
            if (not probelauf and vergleich.get("verlust")
                    and not vergleich.get("uebernommen")):
                antwort = self._fragen(lauf, {"art": "verlust", "archiv": nr,
                                              "vergleich": vergleich})
                if antwort["uebernehmen"]:
                    vergleich = self._auslesen(lauf, pfad, False, True, basis, spanne)
            lauf.ergebnis["vergleiche"].append({"id": nr, "pfad": rel, "vergleich": vergleich})
            if not probelauf and vergleich.get("uebernommen"):
                self._geschrieben(lauf, pfad)
            lauf.pruefen()
        finally:
            self._freigeben(pfad)

    def _auslesen(self, lauf: _Lauf, pfad: Path, probelauf: bool, verlust_erlaubt: bool,
                  basis: float, spanne: float) -> dict:
        teil = Path(str(pfad) + ".part")
        fremd = os.path.lexists(teil)
        erg = None
        try:
            erg = self._prozess(lauf, self.argv_neu_auslesen(pfad, probelauf, verlust_erlaubt),
                                basis, spanne)
        finally:
            if not fremd and (erg is None or erg.fehler is not None):
                teil.unlink(missing_ok=True)
        if erg.fehler is None and not isinstance(erg.fertig.get("vergleich"), dict):
            erg.fehler = "Programm lieferte keinen Vergleich."
        if erg.fehler is not None:
            lauf.pruefen()
            raise SammlungFehler("neu_auslesen", erg.fehler)
        return erg.fertig["vergleich"]
