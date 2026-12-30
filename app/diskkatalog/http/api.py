"""Die Endpunkte unter ``/api/v1`` (Entwurf 54 §7, 54a §4; Beschreibung in ``openapi.yaml``).

Adressiert wird nur ueber Kennungen; ein Pfad kommt nie vom Browser.  Keine Antwort nennt
einen absoluten Pfad ausser den beiden Ordnern im Status: Fehlertexte werden bereinigt.
"""

from __future__ import annotations

import datetime
import importlib
import importlib.util
import json
import logging
import os
import re
import tempfile
import unicodedata
import uuid
from functools import wraps
from pathlib import Path, PurePosixPath

from app import paths, programme
from app.diskkatalog import abfrage, archivleser, export, textinhalt
from app.diskkatalog.auftraege import ENDUNGEN
from app.diskkatalog.modelle import ANGABEN, KEIN_ARCHIV, OK, SammlungFehler

from .router import Antwort, HttpFehler, ungueltig

_log = logging.getLogger(__name__)

VORSCHAU_TEXT = 256 * 1024
VORSCHAU_HEX = 16 * 1024
EINTRAG_GRENZE = 64 << 20

_STATUS = {"anfrage_ungueltig": 400, "angaben_ungueltig": 400, "antwort_ungueltig": 400,
           "nicht_gefunden": 404, "veraltet": 409, "auftrag_beendet": 409, "keine_frage": 409,
           "vorhanden": 409, "beschaeftigt": 409, "zu_gross": 413, "intern": 500,
           "start": 500, "export_schreiben": 500}

_ABSOLUT = re.compile(r"(?<![\w.~\-/\\])(?:[A-Za-z]:[\\/]|\\\\|/)(?:[^\s/\\'\":]+[\\/])+")
_HEX64 = re.compile(r"[0-9a-fA-F]{64}")


# ─── Bereinigen ──────────────────────────────────────────────────────────────

def _benutzerordner(name: str) -> Path:
    return paths.user_data_dir() / "diskkatalog" / name


def _ohne_pfade(dienst, text: str) -> str:
    """Ordner des Rechners aus einem Programm- oder Fehlertext nehmen; Namen bleiben."""
    wurzeln = {dienst.archiv_ordner, dienst.eingang_ordner, str(paths.user_data_dir()),
               str(paths.base_dir()), str(Path.home()), tempfile.gettempdir()}
    if dienst.db is not None:
        wurzeln.add(str(dienst.db.pfad.parent))
    wurzeln |= {os.path.realpath(w) for w in wurzeln if w}
    for wurzel in sorted((w for w in wurzeln if len(w) > 1), key=len, reverse=True):
        text = text.replace(wurzel + os.sep, "").replace(wurzel, ".")
    return _ABSOLUT.sub("", text)


def _alles(dienst, wert):
    """Jeden Text eines Werts bereinigen (Auftragsmeldungen, Vergleiche)."""
    if isinstance(wert, str):
        return _ohne_pfade(dienst, wert)
    if isinstance(wert, dict):
        return {k: _alles(dienst, v) for k, v in wert.items()}
    if isinstance(wert, list):
        return [_alles(dienst, v) for v in wert]
    return wert


def _auftrag_sauber(dienst, auftrag: dict) -> dict:
    aus = dict(auftrag)
    for k in ("meldung", "protokoll", "ergebnis"):
        aus[k] = _alles(dienst, aus.get(k))
    frage = aus.get("frage")
    if isinstance(frage, dict):                 # die Beschriftung ist Text des Anwenders
        aus["frage"] = {k: v if k == "beschriftung" else _alles(dienst, v)
                        for k, v in frage.items()}
    return aus


def _archive_sauber(dienst, wert):
    """``fehler`` und eine als Pfad geschriebene ``quelle`` in ArchivKurz/Archiv bereinigen."""
    if isinstance(wert, list):
        return [_archive_sauber(dienst, v) for v in wert]
    if not isinstance(wert, dict):
        return wert
    aus = {k: _archive_sauber(dienst, v) for k, v in wert.items()}
    if isinstance(aus.get("fehler"), str) and aus["fehler"]:
        aus["fehler"] = _ohne_pfade(dienst, aus["fehler"])
    quelle = aus.get("quelle")
    if isinstance(quelle, str) and re.match(r"[A-Za-z]:[\\/]|[\\/]|~", quelle):
        aus["quelle"] = re.split(r"[\\/]", quelle)[-1]
    return aus


class BereinigteEreignisse:
    """Was die Auftraege melden, geht ueber den Ereignisstrom ebenfalls an den Browser."""

    def __init__(self, dienst):
        self.dienst = dienst

    def melden(self, name: str, daten: dict) -> None:
        if name == "auftrag":
            daten = _auftrag_sauber(self.dienst, daten)
        self.dienst.ereignisse.melden(name, daten)


def greaseweazle_da() -> bool:
    """Ist das Paket installiert?  Ohne Import und ohne USB anzufassen."""
    try:
        return importlib.util.find_spec("greaseweazle") is not None
    except (ImportError, ValueError):
        return False


# ─── Pruefen ─────────────────────────────────────────────────────────────────

def _text(wert, name: str, grenze: int) -> str:
    if not isinstance(wert, str) or len(wert) > grenze or "\x00" in wert:
        raise ungueltig(f"„{name}“: Text mit höchstens {grenze} Zeichen erwartet.")
    try:
        wert.encode("utf-8")
    except UnicodeEncodeError:
        raise ungueltig(f"„{name}“: ungültige Zeichen.") from None
    return wert


def _worte(wert, name: str) -> list:
    if not isinstance(wert, list) or len(wert) > 100:
        raise ungueltig(f"„{name}“: Liste mit höchstens 100 Einträgen erwartet.")
    return [_text(w, name, 200) for w in wert]


def pruefe_aenderung(wert, *, sammel: bool = False) -> dict:
    erlaubt = set(ANGABEN) | ({"schlagworte_dazu"} if sammel else set())
    if not isinstance(wert, dict) or not wert:
        raise ungueltig("„aenderung“: Objekt mit mindestens einer Angabe erwartet.")
    fremd = set(wert) - erlaubt
    if fremd:
        raise ungueltig("Unbekannte Angaben: " + ", ".join(sorted(fremd)))
    aus = {}
    for k, v in wert.items():
        if k in ("schlagworte", "rechner", "schlagworte_dazu"):
            aus[k] = _worte(v, k)
        elif k == "privat":
            if not isinstance(v, bool):
                raise ungueltig("„privat“: true oder false erwartet.")
            aus[k] = v
        elif k == "herkunft":
            if not isinstance(v, dict) or len(v) > 100:
                raise ungueltig("„herkunft“: Objekt erwartet.")
            for name in v:
                _text(name, "herkunft", 100)
                if not name:
                    raise ungueltig("„herkunft“: leerer Name.")
            try:
                roh = json.dumps(v, ensure_ascii=False, allow_nan=False).encode("utf-8")
            except (ValueError, RecursionError, UnicodeError):
                raise ungueltig("„herkunft“: unzulässiger Wert.") from None
            if len(roh) > 20000:
                raise ungueltig("„herkunft“ ist zu groß.")
            aus[k] = v
        else:
            aus[k] = _text(v, k, 20000 if k == "beschreibung" else 500)
    return aus


def _koerper(anfrage, erlaubt: set) -> dict:
    daten = anfrage.json()
    fremd = set(daten) - erlaubt
    if fremd:
        raise ungueltig("Unbekannte Schlüssel: " + ", ".join(sorted(fremd)))
    return daten


def _ja(daten: dict, name: str) -> bool:
    wert = daten.get(name, False)
    if not isinstance(wert, bool):
        raise ungueltig(f"„{name}“: true oder false erwartet.")
    return wert


def _nicht_da(was: str = "Nicht gefunden.") -> HttpFehler:
    return HttpFehler(404, "nicht_gefunden", was)


def _pruefe_eingangsname(name: str) -> str:
    """Dieselben Regeln wie bei den Auftraegen, dazu nichts Verstecktes."""
    if (not name or name.startswith(".") or len(name.encode("utf-8", "replace")) > 200
            or any(c in "/\\" or c < " " for c in name) or (os.name == "nt" and ":" in name)):
        raise ungueltig("Das ist kein zulässiger Dateiname.")
    if Path(name).suffix.lower() not in ENDUNGEN:
        raise ungueltig(f"Unbekannte Endung (erlaubt {' '.join(ENDUNGEN)}).")
    return name


def _frei_ablegen(teil: str, ziel: Path) -> None:
    """``teil`` unter ``ziel`` sichtbar machen, ohne je etwas zu ueberschreiben."""
    if os.name == "nt":
        os.rename(teil, ziel)                   # scheitert, wenn das Ziel da ist
        return
    try:
        os.link(teil, ziel)
    except FileExistsError:
        raise
    except OSError:                             # Dateisystem ohne harte Verknuepfungen
        os.close(os.open(ziel, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o644))
        os.replace(teil, ziel)
    else:
        os.unlink(teil)


# ─── Endpunkte ───────────────────────────────────────────────────────────────

class Api:
    def __init__(self, dienst):
        self.dienst = dienst

    def _con(self):
        return self.dienst.db.lesen()

    def _ordner(self) -> Path:
        ordner = self.dienst.archiv_ordner
        if not ordner or not os.path.isdir(ordner):
            raise HttpFehler(400, "kein_archivordner",
                             "Der Archivordner ist nicht eingestellt oder nicht erreichbar.")
        return Path(ordner)

    def _zeile(self, id: str):
        r = self._con().execute("SELECT * FROM archiv WHERE id=?", (int(id),)).fetchone()
        if r is None:
            raise _nicht_da("Dieses Archiv gibt es nicht.")
        return r

    def _archivpfad(self, rel: str) -> Path:
        """Pfad aus der Datenbank; er muss im Archivordner liegen."""
        ordner = self._ordner()
        teile = PurePosixPath(rel).parts
        if not teile or rel.startswith("/") or ".." in teile or Path(rel).is_absolute():
            raise _nicht_da()
        pfad = ordner
        for teil in teile:
            naechster = pfad / teil
            if not os.path.lexists(naechster) and pfad.is_dir():
                nfc = unicodedata.normalize("NFC", teil)
                naechster = next((p for p in pfad.iterdir()
                                  if unicodedata.normalize("NFC", p.name) == nfc), naechster)
            pfad = naechster
        wurzel = os.path.normcase(os.path.realpath(ordner))
        ziel = os.path.normcase(os.path.realpath(pfad))
        if not ziel.startswith(wurzel.rstrip(os.sep) + os.sep) or not os.path.isfile(ziel):
            raise _nicht_da("Die Datei ist nicht mehr im Archivordner.")
        return pfad

    def _archiv(self, id: int) -> dict:
        d = abfrage.archiv(self._con(), id)
        if d is None:
            raise _nicht_da("Dieses Archiv gibt es nicht.")
        return d

    def _filter(self, a) -> dict:
        # Nur wiederholte Parameter, kein Komma: Schlagworte duerfen eines enthalten.
        f = {name: [w for w in a.query.get(name, []) if w] for name in abfrage.FILTER_LISTEN}
        f["von"], f["bis"] = a.q("von"), a.q("bis")
        return f

    def _seite(self, a) -> dict:
        return {"seite": a.qn("seite", 1, 1, 10 ** 9),
                "je_seite": a.qn("je_seite", 50, 1, abfrage.JE_SEITE_MAX)}

    def _liste(self, daten) -> Antwort:
        return Antwort.json(_archive_sauber(self.dienst, daten))

    # --- Lesen -------------------------------------------------------------

    def status(self, a):
        return Antwort.json(self.dienst.status())

    def suche(self, a):
        return self._liste(abfrage.suche(
            self._con(), a.q("q"), a.ql("in") or abfrage.BEREICHE, self._filter(a),
            a.q("sort") or "relevanz", **self._seite(a)))

    def archive(self, a):
        return self._liste(abfrage.archiv_liste(
            self._con(), self._filter(a), a.q("sort") or "anzeige", zustand=a.q("zustand") or None,
            **self._seite(a)))

    def archiv(self, a):
        return self._liste(self._archiv(int(a.werte["id"])))

    def dateien(self, a):
        self._zeile(a.werte["id"])
        return self._liste(abfrage.dateien(self._con(), int(a.werte["id"])))

    def verzeichnis(self, a):
        r = self._zeile(a.werte["id"])
        if not r["verzeichnis_pfad"]:
            raise _nicht_da("Dieses Archiv hat kein Verzeichnis.")
        roh = archivleser.lies_eintrag(self._archivpfad(r["pfad"]), r["verzeichnis_pfad"],
                                       grenze=EINTRAG_GRENZE)
        text = roh.decode("utf-8", "replace")
        return Antwort.bytes_(text.encode("utf-8"), "text/plain; charset=utf-8",
                              PurePosixPath(r["verzeichnis_pfad"]).name, anhang=False)

    def download(self, a):
        pfad = self._archivpfad(self._zeile(a.werte["id"])["pfad"])
        return Antwort.datei(pfad, "application/zip", pfad.name)

    def _abbild(self, id: int, nr: int):
        r = self._zeile(str(id))
        b = self._con().execute("SELECT * FROM abbild WHERE archiv_id=? AND nr=?",
                                (id, nr)).fetchone()
        if b is None:
            raise _nicht_da("Dieses Abbild gibt es nicht.")
        roh = archivleser.lies_eintrag(self._archivpfad(r["pfad"]), b["pfad"], b["sha256"],
                                       grenze=EINTRAG_GRENZE)
        return PurePosixPath(b["pfad"]).name, roh

    def abbild(self, a):
        name, roh = self._abbild(int(a.werte["id"]), a.qn("nr", 1, 1, 10 ** 6))
        return Antwort.bytes_(roh, "application/octet-stream", name)

    def datei(self, a):
        d = abfrage.datei(self._con(), int(a.werte["id"]))
        if d is None:
            raise _nicht_da("Diese Datei gibt es nicht.")
        return Antwort.json(d)

    def _dateiinhalt(self, id: str):
        d = abfrage.datei(self._con(), int(id))
        if d is None:
            raise _nicht_da("Diese Datei gibt es nicht.")
        pfad = self._archivpfad(self._zeile(str(d["archiv_id"]))["pfad"])
        return d, archivleser.lies_eintrag(pfad, d["pfad"], d["sha256"], grenze=EINTRAG_GRENZE)

    def vorschau(self, a):
        als = a.q("als") or "text"
        if als not in ("text", "hex"):
            raise ungueltig("„als“ ist text oder hex.")
        ab = a.qn("ab", 0, 0, 10 ** 12)
        _, roh = self._dateiinhalt(a.werte["id"])
        if als == "hex":
            zeilen = []
            stueck = roh[ab:ab + VORSCHAU_HEX]
            for i in range(0, len(stueck), 16):
                z = stueck[i:i + 16]
                zeilen.append({"adresse": ab + i, "hex": " ".join(f"{b:02x}" for b in z),
                               "zeichen": "".join(chr(b) if 32 <= b < 127 else "." for b in z)})
            return Antwort.json({"zeilen": zeilen, "gekuerzt": ab + VORSCHAU_HEX < len(roh)})
        text, kodierung = textinhalt.vorschau_text(roh)
        kurz = text.encode("utf-8", "replace")
        gekuerzt = len(kurz) > VORSCHAU_TEXT or len(roh) > textinhalt.GRENZE_TEXT
        return Antwort.json({"text": kurz[:VORSCHAU_TEXT].decode("utf-8", "ignore"),
                             "kodierung": kodierung, "gekuerzt": gekuerzt})

    def inhalt_datei(self, a):
        d, roh = self._dateiinhalt(a.werte["id"])
        return Antwort.bytes_(roh, "application/octet-stream", d["name"])

    def inhalte(self, a):
        sha = a.werte["sha256"]
        d = abfrage.inhalt(self._con(), sha) if _HEX64.fullmatch(sha) else None
        if d is None:
            raise _nicht_da("Diesen Inhalt gibt es nicht.")
        return self._liste(d)

    def fassungen(self, a):
        name = a.q("name")
        if not name:
            raise ungueltig("„name“ fehlt.")
        return self._liste(abfrage.fassungen(self._con(), name))

    def dubletten(self, a):
        return self._liste(abfrage.dubletten(self._con(), a.q("art") or "diskette",
                                             **self._seite(a)))

    def filterwerte(self, a):
        return Antwort.json(abfrage.filterwerte(self._con()))

    def pflege(self, a):
        return self._liste(abfrage.pflege(self._con(), a.q("art"), **self._seite(a)))

    # --- Angaben aendern ---------------------------------------------------

    def _wird_ausgelesen(self, id: int) -> bool:
        return any(x["art"] == "neu_auslesen" and not x["angaben"].get("probelauf")
                   and id in x["angaben"].get("archive", ())
                   for x in self.dienst.auftraege.liste(offen=True, grenze=1_000_000))

    def _aendern(self, id: int, aenderung: dict, erwartet) -> dict:
        """Ein Archiv neu schreiben und wieder aufnehmen.  Nur unter der Schreibsperre."""
        r = self._zeile(str(id))
        if r["zustand"] != OK:
            grund = "kein Archiv" if r["zustand"] == KEIN_ARCHIV else "fehlerhaft"
            raise ungueltig(f"Die Datei ist {grund} und lässt sich nicht ändern.")
        if self._wird_ausgelesen(id):
            raise HttpFehler(409, "beschaeftigt",
                             "Dieses Archiv wird gerade neu ausgelesen.")
        pfad = self._archivpfad(r["pfad"])
        aenderung = dict(aenderung)
        dazu = aenderung.pop("schlagworte_dazu", None)
        if dazu is not None:
            vorhanden = aenderung.get("schlagworte")
            if vorhanden is None:
                vorhanden = self._archiv(id)["schlagworte"]
                erwartet = erwartet or r["sha256"]   # vereinigt wird nur mit diesem Stand
            aenderung["schlagworte"] = list(dict.fromkeys([*vorhanden, *dazu]))
        kennung = None
        if r["kennung_abgeleitet"] and self._con().execute(
                "SELECT count(*) FROM archiv WHERE kennung=?", (r["kennung"],)).fetchone()[0] > 1:
            kennung = str(uuid.uuid4())        # Kopien: ab jetzt auseinanderhalten
        modul = importlib.import_module("app.disktool.archiv_aendern")
        modul.angaben_aendern(pfad, aenderung, kennung=kennung, erwartet_sha256=erwartet)
        try:
            self.dienst.abgleich.aufnehmen(r["pfad"])
        except SammlungFehler as e:            # geschrieben ist es; der naechste Lauf holt auf
            _log.warning("Index nicht aktualisiert (%s): %s", r["pfad"], e)
        return self._archiv(id)

    def angaben(self, a):
        daten = _koerper(a, {"aenderung", "erwartet_sha256"})
        erwartet = daten.get("erwartet_sha256")
        if not isinstance(erwartet, str) or not _HEX64.fullmatch(erwartet):
            raise ungueltig("„erwartet_sha256“ fehlt.")
        aenderung = pruefe_aenderung(daten.get("aenderung"))
        with self.dienst.schreibsperre:
            self._ordner()
            return self._liste(self._aendern(int(a.werte["id"]), aenderung, erwartet.lower()))

    def angaben_mehrere(self, a):
        daten = _koerper(a, {"archive", "aenderung"})
        ids = daten.get("archive")
        if (not isinstance(ids, list) or not ids or len(ids) > 10000
                or not all(type(i) is int and 0 <= i < 1 << 62 for i in ids)):
            raise ungueltig("„archive“: Liste von Nummern erwartet.")
        aenderung = pruefe_aenderung(daten.get("aenderung"), sammel=True)
        ergebnisse = []
        for id in dict.fromkeys(ids):
            eintrag = {"id": id, "ok": False, "kennung": "", "fehler": "", "archiv": None}
            try:
                with self.dienst.schreibsperre:
                    self._ordner()
                    eintrag["archiv"] = self._aendern(id, aenderung, None)
                eintrag["ok"] = True
            except (HttpFehler, SammlungFehler) as e:
                eintrag["kennung"], eintrag["fehler"] = e.kennung, e.text
            except Exception:                  # eines darf die uebrigen nicht aufhalten
                _log.exception("Angaben von Archiv %s nicht geschrieben", id)
                eintrag["kennung"], eintrag["fehler"] = "intern", "Schreiben gescheitert."
            eintrag["fehler"] = _ohne_pfade(self.dienst, eintrag["fehler"])
            ergebnisse.append(eintrag)
        return self._liste({"ergebnisse": ergebnisse})

    # --- Auftraege ---------------------------------------------------------

    def _auftrag_antwort(self, auftrag: dict) -> Antwort:
        return Antwort.json(_auftrag_sauber(self.dienst, auftrag))

    def _anlegen(self, art: str, angaben) -> Antwort:
        with self.dienst.schreibsperre:
            self._ordner()
            self.dienst.auftraege_starten()
            return self._auftrag_antwort(self.dienst.auftraege.anlegen(art, angaben))

    def auftrag_anlegen(self, a):
        daten = _koerper(a, {"art", "angaben"})
        art = daten.get("art")
        if not isinstance(art, str):
            raise ungueltig("„art“ fehlt.")
        return self._anlegen(art, daten.get("angaben", {}))

    def neu_auslesen(self, a):
        probelauf = _ja(_koerper(a, {"probelauf"}), "probelauf")
        id = int(a.werte["id"])
        self._zeile(a.werte["id"])
        return self._anlegen("neu_auslesen", {"archive": [id], "probelauf": probelauf})

    def auftraege(self, a):
        offen = {"": None, "1": True, "0": False}.get(a.q("offen"), "?")
        if offen == "?":
            raise ungueltig("„offen“ ist 0 oder 1.")
        liste = self.dienst.auftraege.liste(offen, a.qn("grenze", 100, 1, 1000))
        return Antwort.json([_auftrag_sauber(self.dienst, x) for x in liste])

    def _auftrag(self, id: str) -> dict:
        x = self.dienst.auftraege.auftrag(int(id))
        if x is None:
            raise _nicht_da("Diesen Auftrag gibt es nicht.")
        return x

    def auftrag(self, a):
        return self._auftrag_antwort(self._auftrag(a.werte["id"]))

    def abbrechen(self, a):
        a.json()
        self._auftrag(a.werte["id"])
        return self._auftrag_antwort(self.dienst.auftraege.abbrechen(int(a.werte["id"])))

    def antwort(self, a):
        daten = a.json()
        self._auftrag(a.werte["id"])
        return self._auftrag_antwort(self.dienst.auftraege.antworten(int(a.werte["id"]), daten))

    # --- Eingang -----------------------------------------------------------

    def _eingang(self):
        ordner = self.dienst.eingang_ordner
        return Path(ordner) if ordner and os.path.isdir(ordner) else None

    def eingang(self, a):
        ordner, eintraege = self._eingang(), []
        if ordner is not None:
            wurzel = ordner.resolve()
            for p in sorted(ordner.iterdir(), key=lambda p: p.name):
                try:
                    _pruefe_eingangsname(p.name)
                    if not p.is_file() or p.resolve().parent != wurzel:
                        continue
                    p.name.encode("utf-8")
                    st = p.stat()
                except (HttpFehler, OSError, UnicodeError):
                    continue
                zeit = datetime.datetime.fromtimestamp(st.st_mtime, datetime.timezone.utc)
                eintraege.append({"name": p.name, "groesse": st.st_size,
                                  "zeit": zeit.strftime("%Y-%m-%dT%H:%M:%SZ")})
        return Antwort.json(eintraege)

    def hochladen(self, a):
        typ = (a.kopf.get("Content-Type") or "").split(";")[0].strip().lower()
        if typ != "application/octet-stream":
            raise ungueltig("Erwartet wird application/octet-stream.")
        name = _pruefe_eingangsname(a.q("name"))
        ordner = self._eingang()
        if ordner is None:
            raise HttpFehler(400, "kein_eingangsordner",
                             "Der Eingangsordner ist nicht eingestellt oder nicht erreichbar.")
        if not a.laenge:
            raise ungueltig("Die Datei ist leer.")
        ziel = ordner / name
        vorhanden = HttpFehler(409, "vorhanden", f"„{name}“ liegt schon im Eingangsordner.")
        if os.path.lexists(ziel):
            raise vorhanden
        nr, teil = tempfile.mkstemp(dir=ordner, prefix=".", suffix=".part")
        try:
            with os.fdopen(nr, "wb") as f:
                rest = a.laenge
                while rest:
                    stueck = a.strom.read(min(rest, 1 << 16))
                    f.write(stueck)
                    rest -= len(stueck)
            os.chmod(teil, 0o644)
            try:
                _frei_ablegen(teil, ziel)
            except FileExistsError:
                raise vorhanden from None
        finally:
            if os.path.lexists(teil):
                os.unlink(teil)
        return Antwort.json({"name": name, "groesse": a.laenge})

    # --- Index, Export, Oeffnen --------------------------------------------

    def abgleich(self, a):
        bestaetigt = _ja(_koerper(a, {"loeschen_bestaetigt"}), "loeschen_bestaetigt")
        ueberwacher = self.dienst.ueberwacher
        if ueberwacher is None:
            self._ordner()                     # meldet den Grund
        ueberwacher.anstossen(bestaetigt)
        return Antwort.json({"angestossen": True})

    def export_vorschau(self, a):
        abbilder = a.q("abbilder") in ("1", "true")
        return Antwort.json(export.vorschau(self._con(), abbilder=abbilder))

    def export(self, a):
        abbilder = _ja(_koerper(a, {"abbilder"}), "abbilder")
        k = self.dienst.konfig
        ziele = _benutzerordner("export")
        ordner = self._ordner() if abbilder or self.dienst.archiv_ordner else ziele
        sammler = re.sub(r"[^A-Za-z0-9_-]+", "_", k.sammler_name).strip("_")[:40]
        stamm = f"diskkatalog_{sammler or k.sammler_id[:8]}_{datetime.date.today().isoformat()}"
        ziel, n = ziele / f"{stamm}.zip", 1
        while ziel.exists():
            n += 1
            ziel = ziele / f"{stamm}_{n}.zip"
        return Antwort.json(export.exportiere(
            self._con(), ziel, sammler_id=k.sammler_id, sammler_name=k.sammler_name,
            archiv_ordner=ordner, abbilder=abbilder))

    def export_datei(self, a):
        name = a.werte["name"]
        ordner = _benutzerordner("export")
        if not name.startswith("diskkatalog_") or not name.endswith(".zip"):
            raise _nicht_da()
        pfad = ordner / name
        if pfad.is_symlink() or not pfad.is_file():
            raise _nicht_da()
        return Antwort.datei(pfad, "application/zip", name)

    def oeffnen(self, a):
        nr = _koerper(a, {"nr"}).get("nr", 1)
        if type(nr) is not int or not 1 <= nr <= 10 ** 6:
            raise ungueltig("„nr“: Nummer des Abbilds erwartet.")
        id = int(a.werte["id"])
        self._zeile(a.werte["id"])
        nummern = [r[0] for r in self._con().execute(
            "SELECT nr FROM abbild WHERE archiv_id=? ORDER BY nr", (id,))]
        if nr not in nummern:
            raise _nicht_da("Dieses Abbild gibt es nicht.")
        # Kopie: das DiskTool schreibt, das Archiv bleibt unberuehrt.
        ablage = _benutzerordner("offen")
        ablage.mkdir(parents=True, exist_ok=True)
        ordner = Path(tempfile.mkdtemp(prefix=f"archiv{id}-", dir=ablage))
        gewaehlt = None
        for n in nummern:                      # ein tar-Satz braucht alle
            name, roh = self._abbild(id, n)
            ziel = ordner / name
            if ziel.exists():
                ziel = ordner / f"{n}_{name}"
            ziel.write_bytes(roh)
            if n == nr:
                gewaehlt = ziel
        try:
            programme.programm_starten(programme.DISKTOOL, [str(gewaehlt)])
        except (RuntimeError, OSError) as e:
            raise SammlungFehler("start", str(e)) from e
        return Antwort.json({"geoeffnet": True, "name": gewaehlt.name})


ROUTEN = (
    ("GET", "/status", "status", "Fassung, Ordner, Zaehler, Abgleich"),
    ("GET", "/suche", "suche", "Suche, Treffer nach Diskette"),
    ("GET", "/archive", "archive", "Liste der Disketten"),
    ("POST", "/archive/angaben", "angaben_mehrere", "Angaben mehrerer Disketten aendern"),
    ("GET", "/archive/{id:int}", "archiv", "Eine Diskette"),
    ("GET", "/archive/{id:int}/dateien", "dateien", "Dateiliste"),
    ("GET", "/archive/{id:int}/verzeichnis", "verzeichnis", "Das .txt"),
    ("GET", "/archive/{id:int}/download", "download", "Die .zip"),
    ("GET", "/archive/{id:int}/abbild", "abbild", "Ein Abbild"),
    ("PATCH", "/archive/{id:int}/angaben", "angaben", "Angaben aendern"),
    ("POST", "/archive/{id:int}/neu-auslesen", "neu_auslesen", "Neu auslesen (Auftrag)"),
    ("POST", "/archive/{id:int}/oeffnen", "oeffnen", "Kopie im DiskTool oeffnen"),
    ("GET", "/dateien/{id:int}", "datei", "Eine Datei"),
    ("GET", "/dateien/{id:int}/vorschau", "vorschau", "Vorschau als Text oder Hex"),
    ("GET", "/dateien/{id:int}/inhalt", "inhalt_datei", "Datei herunterladen"),
    ("GET", "/inhalte/{sha256}", "inhalte", "Alle Vorkommen eines Inhalts"),
    ("GET", "/fassungen", "fassungen", "Dateien gleichen Namens"),
    ("GET", "/dubletten", "dubletten", "Doppelte Disketten oder Dateien"),
    ("GET", "/filterwerte", "filterwerte", "Werte der Auswahlfelder"),
    ("GET", "/pflege", "pflege", "Unbeschriftete, fehlerhafte, veraltete"),
    ("GET", "/eingang", "eingang", "Abbilder im Eingangsordner"),
    ("POST", "/eingang", "hochladen", "Abbild hochladen"),
    ("GET", "/auftraege", "auftraege", "Warteschlange und Verlauf"),
    ("POST", "/auftraege", "auftrag_anlegen", "Auftrag anlegen"),
    ("GET", "/auftraege/{id:int}", "auftrag", "Ein Auftrag"),
    ("POST", "/auftraege/{id:int}/abbrechen", "abbrechen", "Auftrag abbrechen"),
    ("POST", "/auftraege/{id:int}/antwort", "antwort", "Rueckfrage beantworten"),
    ("POST", "/index/abgleich", "abgleich", "Sofort abgleichen"),
    ("GET", "/export/vorschau", "export_vorschau", "Was der Export enthielte"),
    ("POST", "/export", "export", "Export erzeugen"),
    ("GET", "/export/{name}", "export_datei", "Export herunterladen"),
)


def _absichern(dienst, funktion):
    """Fehler der Module in Status und bereinigten Text uebersetzen."""
    @wraps(funktion)
    def handler(anfrage):
        try:
            return funktion(anfrage)
        except HttpFehler as e:
            raise HttpFehler(e.status, e.kennung, _ohne_pfade(dienst, e.text)) from None
        except SammlungFehler as e:
            raise HttpFehler(_STATUS.get(e.kennung, 400), e.kennung,
                             _ohne_pfade(dienst, e.text)) from None
        except FileNotFoundError:
            raise _nicht_da("Die Datei ist nicht mehr da.") from None
    return handler


def eintragen(router, dienst) -> None:
    """Alle Routen in ``router`` eintragen (ausser startlink/ereignisse: die bringt HttpDienst)."""
    api = Api(dienst)
    for methode, muster, name, kurz in ROUTEN:
        router.route(methode, "/api/v1" + muster, kurz=kurz)(
            _absichern(dienst, getattr(api, name)))
