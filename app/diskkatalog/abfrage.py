"""Suche und Listen ueber den Index (doc/design/54a_diskkatalog_arbeitspakete.md §3.3, §4).

Alle Funktionen bekommen eine lesende ``sqlite3.Connection`` (row_factory=Row) und liefern nur
einfache Python-Typen.  Eingaben des Anwenders gehen nie roh in MATCH oder LIKE.

Suchsprache: Woerter sind UND-verknuepft, ``"..."`` ist eine genaue Wortfolge, ``*``/``?`` ein
Muster auf den ganzen Dateinamen, ``-wort`` schliesst aus.  Treffer ist ein Archiv, wenn in
EINEM Bereich alle Woerter passen (Name/Text: in derselben Datei; Angaben: im Archiv).
"""

from __future__ import annotations

import json
import re
import sqlite3
import unicodedata
from typing import Dict, Iterable, List, NamedTuple, Optional

from app.diskkatalog.katalog import anzeige as _anzeige
from app.diskkatalog.modelle import OK, SammlungFehler

BEREICHE = ("name", "text", "angaben")
SORTEN = ("relevanz", "anzeige", "erstellt", "dateizahl", "belegt")
FILTER_LISTEN = ("fs", "format", "rechner", "schlagwort", "typ")
DATEIEN_JE_TREFFER = 10
JE_SEITE_MAX = 500
WOERTER_MAX = 32

_FS_TYPEN = {"cpm": "CP/M", "udos": "UDOS", "udos1715": "UDOS 1715", "wega": "WEGA",
             "tar": "tar", "fat": "MS-DOS (FAT)", "sios": "SIOS", "bs600": "BS600"}

# Marken der Fundstellen im Auszug: private Zeichen, die kein Diskettentext sinnvoll enthaelt.
_AUF, _ZU = "\ue000", "\ue001"
_WORT = re.compile(r'(-?)"([^"]*)"?|(\S+)')

_KURZ_SPALTEN = (
    "a.id, a.kennung, a.anzeige, a.titel, a.beschriftung, a.pfad, a.zustand, a.fehler, "
    "a.format, a.dateisystem, a.fs_typ, a.betriebssystem, a.erstellt, a.dateizahl, "
    "a.belegt, a.frei, a.gesamt, a.privat")
_DATEI_SPALTEN = (
    "d.id, d.archiv_id, d.ordner, d.name, d.disk_name, d.pfad, i.groesse, i.sha256, d.typ, "
    "d.attribute, d.datum, d.beschaedigt, i.art, i.kodierung, d.inhalt_id")


def _ungueltig(text: str) -> SammlungFehler:
    return SammlungFehler("anfrage_ungueltig", text)


# --------------------------------------------------------------------------- Suchsprache

class _Begriff(NamedTuple):
    text: str
    phrase: bool = False
    muster: bool = False
    praefix: bool = False       # in fts_text/fts_archiv auch als Wortanfang


class _Anfrage(NamedTuple):
    woerter: List[_Begriff]
    muster: List[_Begriff]
    ohne_woerter: List[_Begriff]
    ohne_muster: List[_Begriff]

    @property
    def leer(self) -> bool:
        return not any(self)


def _saeubern(text: str) -> str:
    return "".join(" " if unicodedata.category(c) in ("Cc", "Cs") else c for c in text)


def _zerlegen(q: str) -> _Anfrage:
    if not isinstance(q, str):
        raise _ungueltig("q muss ein Text sein")
    a = _Anfrage([], [], [], [])
    zahl = 0
    for m in _WORT.finditer(_saeubern(q)):
        minus, phrase, wort = m.group(1), m.group(2), m.group(3)
        if wort is None:
            text, ist_phrase, ist_muster = phrase.strip(), True, False
        else:
            if len(wort) > 1 and wort.startswith("-"):
                minus, wort = "-", wort[1:]
            text, ist_phrase = wort, False
            ist_muster = "*" in wort or "?" in wort
        if not text:
            continue
        zahl += 1
        if zahl > WOERTER_MAX:
            raise _ungueltig(f"hoechstens {WOERTER_MAX} Suchwoerter")
        ziel = ((a.ohne_muster if minus else a.muster) if ist_muster
                else (a.ohne_woerter if minus else a.woerter))
        ziel.append(_Begriff(text, ist_phrase, ist_muster))
    if a.woerter and not a.woerter[-1].phrase:
        a.woerter[-1] = a.woerter[-1]._replace(praefix=True)
    return a


def _escape(text: str) -> str:
    return text.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_")


def _teil(text: str) -> str:
    return "%" + _escape(text) + "%"


def _like_muster(text: str) -> str:
    return _escape(text).replace("*", "%").replace("?", "_")


def _fts_wort(text: str) -> str:
    return '"' + text.replace('"', '""') + '"'


def _fts_begriff(b: _Begriff) -> Optional[str]:
    """MATCH-Ausdruck fuer unicode61; None = kein Token darin (kann dort nichts finden)."""
    if not any(unicodedata.category(c)[0] in "LN" or unicodedata.category(c) == "Co"
               for c in b.text):
        return None
    return _fts_wort(b.text) + ("*" if b.praefix else "")


# --------------------------------------------------------------------------- Mengen

def _name_bedingung(b: _Begriff, werte: list) -> str:
    """SQL-Bedingung auf ``datei d``: der Begriff passt auf Name, Ordner oder disk_name."""
    if b.muster:
        m = _like_muster(b.text)
        werte += [m, m]
        return "(d.name LIKE ? ESCAPE '\\' OR d.disk_name LIKE ? ESCAPE '\\')"
    t = _teil(b.text)
    if len(b.text) >= 3:
        # trigram braucht drei Zeichen; disk_name steht nicht in fts_name
        werte += [_fts_wort(b.text), t]
        return ("d.id IN (SELECT rowid FROM fts_name WHERE fts_name MATCH ? UNION ALL "
                "SELECT id FROM datei WHERE disk_name<>'' AND disk_name LIKE ? ESCAPE '\\')")
    werte += [t, t, t]
    return ("(d.name LIKE ? ESCAPE '\\' OR d.ordner LIKE ? ESCAPE '\\' "
            "OR d.disk_name LIKE ? ESCAPE '\\')")


def _dateien_mit_namen(con, begriffe: Iterable[_Begriff], verbinder: str) -> list:
    werte: list = []
    teile = [_name_bedingung(b, werte) for b in begriffe]
    return con.execute("SELECT d.id, d.archiv_id, d.inhalt_id, d.name, d.disk_name FROM datei d "
                       "WHERE " + verbinder.join(teile), werte).fetchall()


def _inhalte_mit_text(con, ausdruck: str) -> Dict[int, float]:
    return {r[0]: r[1] for r in con.execute(
        "SELECT rowid, bm25(fts_text) FROM fts_text WHERE fts_text MATCH ?", (ausdruck,))}


def _dateien_mit_inhalt(con, ids: Iterable[int], zusatz: str = "", werte: list = ()) -> list:
    return con.execute(
        "SELECT d.id, d.archiv_id, d.inhalt_id, d.name, d.disk_name FROM datei d "
        "WHERE d.inhalt_id IN (SELECT value FROM json_each(?))" + zusatz,
        [json.dumps(list(ids)), *werte]).fetchall()


def _angaben_bedingung(con, b: _Begriff, werte: list) -> str:
    """Bedingung auf ``archiv a``: fts_archiv oder eines der ArchivKurz-Felder."""
    t = _teil(b.text)
    teile = []
    fts = _fts_begriff(b)
    if fts:
        teile.append("a.id IN (SELECT rowid FROM fts_archiv WHERE fts_archiv MATCH ?)")
        werte.append(fts)
    for spalte in ("anzeige", "titel", "beschriftung", "pfad", "format", "dateisystem",
                   "betriebssystem", "fs_typ"):
        teile.append(f"a.{spalte} LIKE ? ESCAPE '\\'")
        werte.append(t)
    for tabelle, spalte in (("archiv_rechner", "rechner"), ("archiv_schlagwort", "schlagwort")):
        teile.append(f"a.id IN (SELECT archiv_id FROM {tabelle} WHERE {spalte} LIKE ? ESCAPE '\\')")
        werte.append(t)
    # Die Anzeigenamen des Katalogs stehen nicht in der Datenbank.
    klein = b.text.casefold()
    for spalte in ("format", "dateisystem"):
        namen = [r[0] for r in con.execute(f"SELECT DISTINCT {spalte} FROM archiv")
                 if r[0] and klein in str(_anzeige(r[0])).casefold()]
        if namen:
            teile.append(f"a.{spalte} IN (SELECT value FROM json_each(?))")
            werte.append(json.dumps(namen))
    return "(" + " OR ".join(teile) + ")"


class _Fund:
    """Was die Suche ueber ein Archiv weiss."""

    def __init__(self):
        self.gruende = set()
        self.dateien: Dict[int, list] = {}      # datei.id -> [klasse, bm25, name, grund, inhalt_id]
        self.bm25 = 0.0                          # kleiner ist besser

    def datei(self, zeile, klasse: int, bm: float, grund: str):
        d = self.dateien.get(zeile["id"])
        if d is None:
            self.dateien[zeile["id"]] = [klasse, bm, zeile["name"], grund, zeile["inhalt_id"]]
        else:
            d[0], d[1] = min(d[0], klasse), min(d[1], bm)
            if grund == "text":                  # der Auszug aus dem Text sagt mehr als der Name
                d[3] = grund
        self.bm25 = min(self.bm25, bm)

    def rang(self) -> int:
        namen = [d[0] for d in self.dateien.values() if d[0] <= 2]
        if namen:
            return min(namen)
        return 3 if "angaben" in self.gruende else 4


def _namensklasse(zeile, woerter: List[_Begriff]) -> int:
    namen = [zeile["name"].casefold(), zeile["disk_name"].casefold()]
    klasse = 2
    for b in woerter:
        w = b.text.casefold()
        if w in namen:
            return 0
        if any(n.startswith(w) for n in namen):
            klasse = 1
    return klasse


def _finden(con, a: _Anfrage, bereiche, kandidaten) -> Dict[int, _Fund]:
    """Archiv-id -> Fund, eingeschraenkt auf ``kandidaten`` (ok und gefiltert)."""
    positiv = bool(a.woerter or a.muster)
    nur_muster = bool(a.muster) and not a.woerter

    # Ausgeschlossenes
    ohne_dateien: set = set()
    ohne_archive: set = set()
    ohne_datei_archive: set = set()
    ohne_namen = list(a.ohne_muster) + (a.ohne_woerter if "name" in bereiche else [])
    zeilen = _dateien_mit_namen(con, ohne_namen, " OR ") if ohne_namen else []
    if "text" in bereiche:
        ausdruecke = [x for x in map(_fts_begriff, a.ohne_woerter) if x]
        if ausdruecke:
            zeilen += _dateien_mit_inhalt(con, _inhalte_mit_text(con, " OR ".join(ausdruecke)))
    for z in zeilen:
        ohne_dateien.add(z["id"])
        ohne_datei_archive.add(z["archiv_id"])
    if "angaben" in bereiche:
        for b in a.ohne_woerter:
            werte: list = []
            bed = _angaben_bedingung(con, b, werte)
            ohne_archive.update(r[0] for r in con.execute(
                "SELECT a.id FROM archiv a WHERE " + bed, werte))

    if not positiv:
        # Nur Ausschluss: ein Archiv faellt heraus, wenn das Wort irgendwo in ihm vorkommt.
        weg = ohne_archive | ohne_datei_archive
        return {i: _Fund() for i in kandidaten if i not in weg}

    funde: Dict[int, _Fund] = {}

    def fund(archiv_id) -> Optional[_Fund]:
        if archiv_id not in kandidaten or archiv_id in ohne_archive:
            return None
        return funde.setdefault(archiv_id, _Fund())

    if "name" in bereiche or nur_muster:
        for z in _dateien_mit_namen(con, a.woerter + a.muster, " AND "):
            f = None if z["id"] in ohne_dateien else fund(z["archiv_id"])
            if f:
                f.gruende.add("name")
                f.datei(z, _namensklasse(z, a.woerter) if a.woerter else 2, 0.0, "name")

    if "text" in bereiche and a.woerter:
        ausdruecke = [_fts_begriff(b) for b in a.woerter]
        if all(ausdruecke):
            treffer = _inhalte_mit_text(con, " AND ".join(ausdruecke))
            werte: list = []
            zusatz = "".join(" AND " + _name_bedingung(b, werte) for b in a.muster)
            for z in _dateien_mit_inhalt(con, treffer, zusatz, werte) if treffer else []:
                f = None if z["id"] in ohne_dateien else fund(z["archiv_id"])
                if f:
                    f.gruende.add("text")
                    f.datei(z, 4, treffer[z["inhalt_id"]], "text")

    if "angaben" in bereiche and a.woerter:
        werte = []
        bedingungen = [_angaben_bedingung(con, b, werte) for b in a.woerter]
        if a.muster:
            teile = [_name_bedingung(b, werte) for b in a.muster]
            bedingungen.append("a.id IN (SELECT d.archiv_id FROM datei d WHERE "
                               + " AND ".join(teile) + ")")
        ids = [r[0] for r in con.execute(
            "SELECT a.id FROM archiv a WHERE " + " AND ".join(bedingungen), werte)]
        ausdruecke = [x for x in map(_fts_begriff, a.woerter) if x]
        bm = {}
        if ausdruecke:
            bm = {r[0]: r[1] for r in con.execute(
                "SELECT rowid, bm25(fts_archiv) FROM fts_archiv WHERE fts_archiv MATCH ?",
                (" OR ".join(ausdruecke),))}
        for i in ids:
            f = fund(i)
            if f:
                f.gruende.add("angaben")
                f.bm25 = min(f.bm25, bm.get(i, 0.0))
    return funde


# --------------------------------------------------------------------------- Filter, Seiten

def _filter_sql(filt, werte: list) -> str:
    if not filt:
        return ""
    if not isinstance(filt, dict):
        raise _ungueltig("filter muss eine Tabelle sein")
    unbekannt = set(filt) - set(FILTER_LISTEN) - {"von", "bis"}
    if unbekannt:
        raise _ungueltig("unbekannter Filter: " + ", ".join(sorted(map(str, unbekannt))))
    sql = ""
    for name in FILTER_LISTEN:
        liste = filt.get(name) or []
        if isinstance(liste, str):
            liste = [liste]
        liste = [str(x) for x in liste if str(x)]
        if not liste:
            continue
        frage = "(SELECT value FROM json_each(?))"
        werte.append(json.dumps(liste))
        if name in ("rechner", "schlagwort"):
            sql += f" AND a.id IN (SELECT archiv_id FROM archiv_{name} WHERE {name} IN {frage})"
        else:
            spalte = {"fs": "dateisystem", "format": "format", "typ": "fs_typ"}[name]
            sql += f" AND a.{spalte} IN {frage}"
    for name, vergleich in (("von", ">="), ("bis", "<=")):
        wert = filt.get(name)
        if not wert:
            continue
        if not isinstance(wert, str) or not re.fullmatch(r"\d{4}(-\d\d(-\d\d)?)?", wert):
            raise _ungueltig(f"{name}: Datum als JJJJ-MM-TT erwartet")
        sql += f" AND a.erstellt<>'' AND substr(a.erstellt,1,{len(wert)}) {vergleich} ?"
        werte.append(wert)
    return sql


def _pruefe_seite(seite, je_seite):
    for wert in (seite, je_seite):
        if not isinstance(wert, int) or isinstance(wert, bool) or wert < 1:
            raise _ungueltig("seite und je_seite muessen ganze Zahlen ab 1 sein")
    return seite, min(je_seite, JE_SEITE_MAX)


def _pruefe_sort(sort):
    if not isinstance(sort, str):
        raise _ungueltig("sort muss ein Text sein")
    ab = sort.startswith("-")
    name = sort[1:] if ab else sort
    if name not in SORTEN:
        raise _ungueltig(f"unbekannte Sortierung: {sort}")
    return name, ab


def _sortiere(zeilen: list, name: str, ab: bool, funde: Optional[dict] = None) -> list:
    """Zuletzt immer nach id, damit die Seiten stabil sind."""
    zeilen = sorted(zeilen, key=lambda r: r["id"])
    if name == "relevanz":
        if funde is None:
            name = "anzeige"
        else:
            zeilen.sort(key=lambda r: (funde[r["id"]].rang(), funde[r["id"]].bm25,
                                       r["anzeige"].casefold()), reverse=ab)
            return zeilen
    if name == "anzeige":
        zeilen.sort(key=lambda r: r["anzeige"].casefold(), reverse=ab)
        return zeilen
    # Unbekanntes (NULL, '') steht in beiden Richtungen hinten.
    mit = [r for r in zeilen if r[name] not in (None, "")]
    mit.sort(key=lambda r: r[name], reverse=ab)
    return mit + [r for r in zeilen if r[name] in (None, "")]


def _seite(liste: list, seite: int, je_seite: int) -> list:
    return liste[(seite - 1) * je_seite: seite * je_seite]


def _antwort(treffer, gesamt, seite, je_seite) -> dict:
    return {"treffer": treffer, "gesamt": gesamt, "seite": seite, "je_seite": je_seite}


# --------------------------------------------------------------------------- Formen

def _zuordnung(con, tabelle: str, spalte: str, ids: list) -> Dict[int, list]:
    erg: Dict[int, list] = {}
    for i, wert in con.execute(
            f"SELECT archiv_id, {spalte} FROM {tabelle} WHERE archiv_id IN "
            f"(SELECT value FROM json_each(?)) ORDER BY archiv_id, {spalte}", (json.dumps(ids),)):
        erg.setdefault(i, []).append(wert)
    return erg


def _kurz_liste(con, zeilen: list) -> list:
    ids = [r["id"] for r in zeilen]
    rechner = _zuordnung(con, "archiv_rechner", "rechner", ids)
    schlagworte = _zuordnung(con, "archiv_schlagwort", "schlagwort", ids)
    erg = []
    for r in zeilen:
        d = {k: r[k] for k in (
            "id", "kennung", "anzeige", "titel", "beschriftung", "pfad", "zustand", "fehler",
            "format", "dateisystem", "fs_typ", "betriebssystem", "erstellt", "dateizahl",
            "belegt", "frei", "gesamt")}
        d["format_anzeige"] = _anzeige(r["format"]) if r["format"] else ""
        d["dateisystem_anzeige"] = _anzeige(r["dateisystem"]) if r["dateisystem"] else ""
        d["rechner"] = rechner.get(r["id"], [])
        d["schlagworte"] = schlagworte.get(r["id"], [])
        d["privat"] = bool(r["privat"])
        erg.append(d)
    return erg


def _kurz_nach_id(con, ids) -> Dict[int, dict]:
    zeilen = con.execute(
        f"SELECT {_KURZ_SPALTEN} FROM archiv a WHERE a.id IN (SELECT value FROM json_each(?))",
        (json.dumps(list(ids)),)).fetchall()
    return {d["id"]: d for d in _kurz_liste(con, zeilen)}


def _datei_liste(con, zeilen: list) -> list:
    inhalte = json.dumps(sorted({r["inhalt_id"] for r in zeilen}))
    vorkommen = dict(con.execute(
        "SELECT inhalt_id, count(*) FROM datei WHERE inhalt_id IN "
        "(SELECT value FROM json_each(?)) GROUP BY inhalt_id", (inhalte,)).fetchall())
    erg = []
    for r in zeilen:
        d = {k: r[k] for k in ("id", "archiv_id", "ordner", "name", "disk_name", "pfad",
                               "groesse", "sha256", "typ", "attribute", "datum", "art",
                               "kodierung")}
        d["beschaedigt"] = bool(r["beschaedigt"])
        d["vorkommen"] = vorkommen.get(r["inhalt_id"], 0)
        erg.append(d)
    return erg


def _datei_abfrage(con, bedingung: str, werte, ordnung: str = "") -> list:
    return _datei_liste(con, con.execute(
        f"SELECT {_DATEI_SPALTEN} FROM datei d JOIN inhalt i ON i.id=d.inhalt_id "
        f"WHERE {bedingung} {ordnung}", werte).fetchall())


def _mit_archiv(con, dateien_: list) -> list:
    kurz = _kurz_nach_id(con, {d["archiv_id"] for d in dateien_})
    for d in dateien_:
        d["archiv"] = kurz[d["archiv_id"]]
    return dateien_


# --------------------------------------------------------------------------- Auszug

def _auszug_aus_marken(text: str) -> list:
    teile: list = []
    m = False
    for stueck in re.split(f"([{_AUF}{_ZU}])", text):
        if stueck in (_AUF, _ZU):
            m = stueck == _AUF
            continue
        stueck = "".join(" " if c in "\r\n\t" else c for c in stueck
                         if c in "\r\n\t" or unicodedata.category(c) not in ("Cc", "Cs"))
        if not stueck:
            continue
        if teile and teile[-1]["m"] == m:
            teile[-1]["t"] += stueck
        else:
            teile.append({"t": stueck, "m": m})
    return teile


def _auszug_name(datei: dict, a: _Anfrage) -> list:
    pfad = f"{datei['ordner']}/{datei['name']}" if datei["ordner"] else datei["name"]
    for text in (datei["name"], datei["disk_name"], pfad):
        if not text:
            continue
        marke = [bool(a.muster) and not a.woerter] * len(text)
        klein = "".join(c.lower()[:1] for c in text)          # gleiche Laenge wie text
        for b in a.woerter:
            w = "".join(c.lower()[:1] for c in b.text)
            i = klein.find(w)
            while i >= 0:
                marke[i:i + len(w)] = [True] * len(w)
                i = klein.find(w, i + 1)
        if any(marke):
            break
    else:
        text, marke = datei["name"], [False] * len(datei["name"])
    roh, an = [], False
    for c, m in zip(text, marke):
        if m != an:
            roh.append(_AUF if m else _ZU)
            an = m
        roh.append(c)
    return _auszug_aus_marken("".join(roh))


def _auszuege_text(con, a: _Anfrage, inhalt_ids) -> Dict[int, list]:
    if not inhalt_ids:
        return {}
    ausdruck = " AND ".join(_fts_begriff(b) for b in a.woerter)
    # "+rowid": nur Filter.  Sonst sucht FTS5 je Zeile neu, was bei kurzen Wortanfaengen Sekunden kostet.
    return {i: _auszug_aus_marken(t) for i, t in con.execute(
        "SELECT rowid, snippet(fts_text, -1, ?, ?, '...', 24) FROM fts_text "
        "WHERE fts_text MATCH ? AND +rowid IN (SELECT value FROM json_each(?))",
        (_AUF, _ZU, ausdruck, json.dumps(sorted(set(inhalt_ids)))))}


# --------------------------------------------------------------------------- Oeffentlich

def suche(con: sqlite3.Connection, q: str = "", bereiche=BEREICHE, filter: Optional[dict] = None,
          sort: str = "relevanz", seite: int = 1, je_seite: int = 50) -> dict:
    name, ab = _pruefe_sort(sort)
    seite, je_seite = _pruefe_seite(seite, je_seite)
    if isinstance(bereiche, str):
        bereiche = bereiche.split(",")
    bereiche = tuple(bereiche)
    if not bereiche or set(bereiche) - set(BEREICHE):
        raise _ungueltig("unbekannter Suchbereich")
    anfrage = _zerlegen(q)

    werte: list = [OK]
    sql = f"SELECT {_KURZ_SPALTEN} FROM archiv a WHERE a.zustand=?" + _filter_sql(filter, werte)
    kandidaten = {r["id"]: r for r in con.execute(sql, werte)}
    funde = None
    if not anfrage.leer:
        funde = _finden(con, anfrage, bereiche, kandidaten)
        kandidaten = {i: kandidaten[i] for i in funde}

    geordnet = _sortiere(list(kandidaten.values()), name, ab, funde)
    ausschnitt = _seite(geordnet, seite, je_seite)

    gewaehlt: Dict[int, list] = {}        # archiv.id -> [(datei.id, grund, inhalt_id)]
    for r in ausschnitt:
        f = funde.get(r["id"]) if funde else None
        beste = sorted((f.dateien if f else {}).items(),
                       key=lambda x: (x[1][0], x[1][1], x[1][2].casefold(), x[0]))
        gewaehlt[r["id"]] = [(i, d[3], d[4]) for i, d in beste[:DATEIEN_JE_TREFFER]]
    alle = [x for liste in gewaehlt.values() for x in liste]
    nach_id = {d["id"]: d for d in _datei_abfrage(
        con, "d.id IN (SELECT value FROM json_each(?))", (json.dumps([x[0] for x in alle]),))}
    texte = _auszuege_text(con, anfrage, [x[2] for x in alle if x[1] == "text"])

    treffer = []
    for r, kurz in zip(ausschnitt, _kurz_liste(con, ausschnitt)):
        f = funde.get(r["id"]) if funde else None
        dateien_ = []
        for datei_id, grund, inhalt_id in gewaehlt[r["id"]]:
            d = dict(nach_id[datei_id])
            d["grund"] = grund
            d["auszug"] = texte[inhalt_id] if grund == "text" else _auszug_name(d, anfrage)
            dateien_.append(d)
        treffer.append({"archiv": kurz,
                        "gruende": [b for b in BEREICHE if f and b in f.gruende],
                        "dateien": dateien_,
                        "dateien_gesamt": len(f.dateien) if f else 0})
    erg = _antwort(treffer, len(geordnet), seite, je_seite)
    erg["filter"] = _filterwerte(con, [r["id"] for r in geordnet])
    return erg


def archiv_liste(con: sqlite3.Connection, filter: Optional[dict] = None, sort: str = "anzeige",
                 seite: int = 1, je_seite: int = 50, zustand: Optional[str] = None) -> dict:
    name, ab = _pruefe_sort(sort)
    seite, je_seite = _pruefe_seite(seite, je_seite)
    werte: list = []
    sql = f"SELECT {_KURZ_SPALTEN} FROM archiv a WHERE 1" + _filter_sql(filter, werte)
    if zustand:
        sql += " AND a.zustand=?"
        werte.append(zustand)
    geordnet = _sortiere(con.execute(sql, werte).fetchall(), name, ab)
    return _antwort(_kurz_liste(con, _seite(geordnet, seite, je_seite)), len(geordnet),
                    seite, je_seite)


def archiv(con: sqlite3.Connection, id: int) -> Optional[dict]:
    r = con.execute(
        f"SELECT {_KURZ_SPALTEN}, a.quelle, a.transfer, a.generator, a.indiziert, a.sha256, "
        "a.groesse, a.inhalt_sha256, a.beschreibung, a.ort, a.hat_disk, a.kennung_abgeleitet "
        "FROM archiv a WHERE a.id=?", (id,)).fetchone()
    if r is None:
        return None
    d = _kurz_liste(con, [r])[0]
    for k in ("quelle", "transfer", "generator", "indiziert", "sha256", "groesse",
              "inhalt_sha256", "beschreibung", "ort"):
        d[k] = r[k]
    d["hat_disk"] = bool(r["hat_disk"])
    d["kennung_abgeleitet"] = bool(r["kennung_abgeleitet"])
    d["herkunft"] = {s: json.loads(w) for s, w in con.execute(
        "SELECT schluessel, wert FROM herkunft WHERE archiv_id=? ORDER BY schluessel", (id,))}
    d["abbilder"] = [dict(x) for x in con.execute(
        "SELECT nr, pfad, groesse, sha256 FROM abbild WHERE archiv_id=? ORDER BY nr", (id,))]
    gleiche = [x[0] for x in con.execute(
        "SELECT a.id FROM archiv a WHERE a.id<>:id AND a.zustand='ok' AND ("
        " (:kennung<>'' AND a.kennung=:kennung)"
        " OR (:inhalt<>'' AND a.inhalt_sha256=:inhalt)"
        " OR a.id IN (SELECT archiv_id FROM abbild WHERE sha256 IN"
        "             (SELECT sha256 FROM abbild WHERE archiv_id=:id)))",
        {"id": id, "kennung": r["kennung"], "inhalt": r["inhalt_sha256"]})]
    kurz = _kurz_nach_id(con, gleiche)
    d["gleiche"] = sorted(kurz.values(), key=lambda x: (x["anzeige"].casefold(), x["id"]))
    return d


def dateien(con: sqlite3.Connection, id: int) -> list:
    return _datei_abfrage(con, "d.archiv_id=?", (id,),
                          "ORDER BY d.ordner COLLATE NOCASE, d.name COLLATE NOCASE, d.id")


def datei(con: sqlite3.Connection, id: int) -> Optional[dict]:
    erg = _datei_abfrage(con, "d.id=?", (id,))
    return erg[0] if erg else None


def inhalt(con: sqlite3.Connection, sha256: str) -> Optional[dict]:
    r = con.execute("SELECT id, sha256, groesse, art, kodierung FROM inhalt WHERE sha256=?",
                    (str(sha256).lower(),)).fetchone()
    if r is None:
        return None
    d = {k: r[k] for k in ("sha256", "groesse", "art", "kodierung")}
    d["vorkommen"] = _mit_archiv(con, _datei_abfrage(
        con, "d.inhalt_id=? AND d.archiv_id IN (SELECT id FROM archiv WHERE zustand='ok')",
        (r["id"],), "ORDER BY d.archiv_id, d.ordner, d.name, d.id"))
    return d


def fassungen(con: sqlite3.Connection, name: str) -> list:
    """Alle Dateien dieses Namens (Gross/klein egal) mit ``archiv``, gleiche Inhalte beieinander."""
    return _mit_archiv(con, _datei_abfrage(
        con, "d.name=? COLLATE NOCASE AND d.archiv_id IN (SELECT id FROM archiv "
        "WHERE zustand='ok')", (str(name),), "ORDER BY i.sha256, d.archiv_id, d.id"))


def dubletten(con: sqlite3.Connection, art: str, seite: int = 1, je_seite: int = 50) -> dict:
    seite, je_seite = _pruefe_seite(seite, je_seite)
    if art == "datei":
        sql = ("SELECT i.sha256, min(d.name) AS name, i.groesse, "
               "count(DISTINCT d.archiv_id) AS anzahl FROM datei d "
               "JOIN inhalt i ON i.id=d.inhalt_id JOIN archiv a ON a.id=d.archiv_id "
               "WHERE a.zustand='ok' AND i.groesse>0 GROUP BY i.id HAVING anzahl>1")
        # Einmal gruppieren statt zweimal (Zaehlen und Seite): das ist der teure Teil.
        zeilen = con.execute(sql + " ORDER BY anzahl DESC, i.sha256").fetchall()
        return _antwort([dict(r) for r in _seite(zeilen, seite, je_seite)], len(zeilen),
                        seite, je_seite)
    if art != "diskette":
        raise _ungueltig(f"unbekannte Art: {art}")
    # Reihenfolge = Staerke: dieselbe Archivmenge behaelt den ersten Grund.
    quellen = (
        ("abbild", "SELECT b.sha256, b.archiv_id FROM abbild b JOIN archiv a ON a.id=b.archiv_id "
                   "WHERE a.zustand='ok' AND b.sha256<>''"),
        ("inhalt", "SELECT inhalt_sha256, id FROM archiv WHERE zustand='ok' AND inhalt_sha256<>''"),
        ("kennung", "SELECT kennung, id FROM archiv WHERE zustand='ok' AND kennung<>''"),
    )
    gruppen: dict = {}
    for staerke, (grund, sql) in enumerate(quellen):
        nach_schluessel: dict = {}
        for schluessel, i in con.execute(sql):
            nach_schluessel.setdefault(schluessel, set()).add(i)
        for schluessel in sorted(nach_schluessel):
            menge = frozenset(nach_schluessel[schluessel])
            if len(menge) > 1:
                gruppen.setdefault(menge, (staerke, -len(menge), schluessel, grund))
    geordnet = sorted(gruppen.items(), key=lambda x: (x[1][:3], sorted(x[0])))
    ausschnitt = _seite(geordnet, seite, je_seite)
    kurz = _kurz_nach_id(con, set().union(*(m for m, _ in ausschnitt)) if ausschnitt else [])
    treffer = [{"grund": g[3], "schluessel": g[2],
                "archive": sorted((kurz[i] for i in menge),
                                  key=lambda x: (x["anzeige"].casefold(), x["id"]))}
               for menge, g in ausschnitt]
    return _antwort(treffer, len(geordnet), seite, je_seite)


def _filterwerte(con, ids: Optional[list]) -> dict:
    """Werte der Auswahlfelder ueber die Archive ``ids`` (None = alle guten), Zahl = Archive."""
    if ids is None:
        wo, werte = "a.zustand='ok'", ()
    else:
        wo, werte = "a.id IN (SELECT value FROM json_each(?))", (json.dumps(ids),)

    def liste(sql, anzeige):
        zeilen = sorted(con.execute(sql, werte).fetchall(), key=lambda r: (-r[1], r[0].casefold()))
        return [{"wert": r[0], "anzeige": anzeige(r[0]), "anzahl": r[1]} for r in zeilen]

    def spalte(name):
        return (f"SELECT a.{name}, count(*) FROM archiv a WHERE {wo} AND a.{name}<>'' "
                f"GROUP BY a.{name}")

    def neben(name):
        return (f"SELECT x.{name}, count(*) FROM archiv_{name} x JOIN archiv a ON a.id=x.archiv_id "
                f"WHERE {wo} AND x.{name}<>'' GROUP BY x.{name}")

    return {"fs": liste(spalte("dateisystem"), _anzeige),
            "format": liste(spalte("format"), _anzeige),
            "rechner": liste(neben("rechner"), str),
            "schlagwort": liste(neben("schlagwort"), str),
            "typ": liste(spalte("fs_typ"), lambda w: _FS_TYPEN.get(w, w))}


def filterwerte(con: sqlite3.Connection) -> dict:
    return _filterwerte(con, None)


def pflege(con: sqlite3.Connection, art: str, seite: int = 1, je_seite: int = 50) -> dict:
    seite, je_seite = _pruefe_seite(seite, je_seite)
    bedingung = {"unbeschriftet": "a.zustand='ok' AND a.titel='' AND a.beschriftung=''",
                 "fehler": "a.zustand='fehler'",
                 # Ohne Abbild (nur Dateien) gibt es nichts neu auszulesen.
                 "veraltet": "a.zustand='ok' AND a.hat_disk=0 AND EXISTS "
                             "(SELECT 1 FROM abbild b WHERE b.archiv_id=a.id)"}.get(art)
    if bedingung is None:
        raise _ungueltig(f"unbekannte Art: {art}")
    geordnet = _sortiere(con.execute(
        f"SELECT {_KURZ_SPALTEN} FROM archiv a WHERE {bedingung}").fetchall(), "anzeige", False)
    return _antwort(_kurz_liste(con, _seite(geordnet, seite, je_seite)), len(geordnet),
                    seite, je_seite)


def zaehler(con: sqlite3.Connection) -> dict:
    z = dict(con.execute("SELECT zustand, count(*) FROM archiv GROUP BY zustand").fetchall())
    return {"archive": z.get(OK, 0),
            "dateien": con.execute("SELECT count(*) FROM datei").fetchone()[0],
            "inhalte": con.execute("SELECT count(*) FROM inhalt").fetchone()[0],
            "fehler": z.get("fehler", 0),
            "kein_archiv": z.get("kein_archiv", 0)}
