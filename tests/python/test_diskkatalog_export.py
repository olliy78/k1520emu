"""Export der Sammlung: Austauschformat, Datenschutz, Unteilbarkeit, Einspielprobe (A9)."""

import hashlib
import json
import os
import re
import shutil
import subprocess
import zipfile
from pathlib import Path

import pytest

from app.diskkatalog import export
from app.diskkatalog.datenbank import Datenbank
from app.diskkatalog.modelle import SammlungFehler

AUSTAUSCH = Path(export.__file__).parent / "austausch"
BEISPIEL = AUSTAUSCH / "beispiel"
SCHEMA = json.loads((AUSTAUSCH / "schema.json").read_text(encoding="utf-8"))
SQL = (AUSTAUSCH / "schema_mysql.sql").read_text(encoding="utf-8")
SAMMLER = {"sammler_id": "3f0c6a10-0000-4000-8000-000000000001", "sammler_name": "Beispiel"}
DATEN = ("disketten.jsonl", "dateien.jsonl", "inhalte.jsonl")


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


# ─── Testdaten ───────────────────────────────────────────────────────────────

def lege_an(db, ordner, pfad, *, kennung, dateien=(), abbild=b"HFE-Abbild", herkunft=None,
            schlagworte=(), rechner=(), zip_schreiben=True, **spalten) -> int:
    """Ein Archiv per SQL in den Index und (fuer die Abbilder) als kleine .zip ablegen."""
    werte = dict(pfad=pfad, groesse=1, mtime_ns=1, zustand="ok", indiziert="2026-01-01T00:00:00Z",
                 kennung=kennung, anzeige=spalten.get("titel") or Path(pfad).stem,
                 erstellt="2026-10-02T13:11:02Z", transfer="binary", sha256=sha(pfad.encode()))
    werte.update(spalten)
    if zip_schreiben:
        ziel = Path(ordner) / pfad
        ziel.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(ziel, "w") as z:
            z.writestr("d.hfe", abbild)
    with db.schreiben() as con:
        nr = con.execute(
            f"INSERT INTO archiv ({','.join(werte)}) VALUES ({','.join('?' * len(werte))})",
            list(werte.values())).lastrowid
        con.execute("INSERT INTO abbild VALUES (?,1,'d.hfe',?,?)", (nr, len(abbild), sha(abbild)))
        for p, inhalt in dateien:
            ordn, _, name = p.rpartition("/")
            con.execute("INSERT OR IGNORE INTO inhalt (sha256, groesse, art, kodierung) "
                        "VALUES (?,?,?,?)", (sha(inhalt), len(inhalt), "text", "ascii"))
            iid = con.execute("SELECT id FROM inhalt WHERE sha256=?", (sha(inhalt),)).fetchone()[0]
            con.execute("INSERT INTO datei (archiv_id, inhalt_id, pfad, ordner, name) "
                        "VALUES (?,?,?,?,?)", (nr, iid, f"dateien/{p}", ordn, name))
        for k, v in (herkunft or {}).items():
            con.execute("INSERT INTO herkunft VALUES (?,?,?)", (nr, k, json.dumps(v)))
        for s in schlagworte:
            con.execute("INSERT INTO archiv_schlagwort VALUES (?,?)", (nr, s))
        for r in rechner:
            con.execute("INSERT INTO archiv_rechner VALUES (?,?)", (nr, r))
    return nr


def bestand(db, ordner):
    """Der Bestand hinter ``austausch/beispiel/``."""
    lege_an(db, ordner, "system/k8915.zip", kennung="11111111-1111-4111-8111-111111111111",
            titel="K8915 Grundsoftware", beschriftung="SCPX 5.3", quelle="/home/x/abzuege/k8915.hfe",
            format="ds80_5x1024", dateisystem="cpa_auto", fs_typ="cpm", gesamt=794624,
            belegt=479232, frei=315392, beschreibung="Systemdiskette\nvom Originalgeraet.",
            betriebssystem="SCPX 8915", ort="Kasten 3", schlagworte=("system", "textverarbeitung"),
            rechner=("k8915",), herkunft={"set_name": "Grundsoftware", "disk_index": 1},
            inhalt_sha256=sha(b"inhalt-1"), generator="k1520DiskTool (0.4.0)",
            dateien=[("PIP.COM", b"pip"), ("Liesmich.txt", b"Hallo"), ("liesmich.txt", b"hallo")])
    lege_an(db, ordner, "udos.zip", kennung="22222222-2222-4222-8222-222222222222",
            anzeige="udos", fs_typ="udos", kennung_abgeleitet=0,
            dateien=[("Side0/OS", b"pip"), ("Side1/OS", b"os")])


@pytest.fixture
def db(tmp_path):
    d = Datenbank(tmp_path / "index.sqlite")
    yield d
    d.schliessen()


@pytest.fixture
def ordner(tmp_path):
    p = tmp_path / "archive"
    p.mkdir()
    return p


def exportiere(db, ordner, ziel, **kw):
    return export.exportiere(db.lesen(), ziel, archiv_ordner=ordner, **{**SAMMLER, **kw})


def lies(ziel):
    with zipfile.ZipFile(ziel) as z:
        return {n: z.read(n) for n in z.namelist()}


def zeilen(b: bytes):
    return [json.loads(z) for z in b.decode("utf-8").split("\n") if z]


# ─── Schemapruefung ──────────────────────────────────────────────────────────

_TYPEN = {"object": dict, "array": list, "string": str, "boolean": bool, "null": type(None),
          "integer": int}
_BEKANNT = {"$schema", "$defs", "$ref", "title", "description", "type", "required", "properties",
            "additionalProperties", "items", "enum", "const", "pattern", "minLength", "minimum"}


def pruefe(wert, schema, wo="$"):
    """Kleine Pruefung genau der in schema.json benutzten Schluesselwoerter."""
    assert set(schema) <= _BEKANNT, f"unbekanntes Schluesselwort: {set(schema) - _BEKANNT}"
    if "$ref" in schema:
        pruefe(wert, SCHEMA["$defs"][schema["$ref"].rsplit("/", 1)[1]], wo)
    if "type" in schema:
        namen = schema["type"] if isinstance(schema["type"], list) else [schema["type"]]
        assert any(isinstance(wert, _TYPEN[n]) and not (n == "integer" and isinstance(wert, bool))
                   for n in namen), f"{wo}: {wert!r} ist nicht {namen}"
    if "const" in schema:
        assert wert == schema["const"], f"{wo}: {wert!r}"
    if "enum" in schema:
        assert wert in schema["enum"], f"{wo}: {wert!r}"
    if "pattern" in schema and isinstance(wert, str):
        assert re.search(schema["pattern"], wert), f"{wo}: {wert!r}"
    if "minLength" in schema:
        assert len(wert) >= schema["minLength"], wo
    if "minimum" in schema and wert is not None:
        assert wert >= schema["minimum"], wo
    if isinstance(wert, dict):
        for k in schema.get("required", ()):
            assert k in wert, f"{wo}: {k} fehlt"
        for k, v in wert.items():
            if k in schema.get("properties", {}):
                pruefe(v, schema["properties"][k], f"{wo}.{k}")
            else:
                assert schema.get("additionalProperties", True), f"{wo}: {k} zu viel"
    if isinstance(wert, list) and "items" in schema:
        for i, v in enumerate(wert):
            pruefe(v, schema["items"], f"{wo}[{i}]")


def pruefe_export(dateien):
    paare = [("manifest", json.loads(dateien["manifest.json"]))]
    for art, name in zip(("diskette", "datei", "inhalt"), DATEN):
        paare += [(art, z) for z in zeilen(dateien[name])]
    for art, wert in paare:
        pruefe(wert, SCHEMA["$defs"][art])
    try:
        import jsonschema
    except ImportError:
        return
    jsonschema.Draft202012Validator.check_schema(SCHEMA)
    for art, wert in paare:
        jsonschema.validate(wert, {"$ref": f"#/$defs/{art}", "$defs": SCHEMA["$defs"]})


# ─── Format ──────────────────────────────────────────────────────────────────

def test_export_ist_gueltig_und_das_manifest_stimmt(db, ordner, tmp_path):
    bestand(db, ordner)
    erg = exportiere(db, ordner, tmp_path / "aus" / "s.zip")
    inhalt = lies(tmp_path / "aus" / "s.zip")
    assert sorted(inhalt) == sorted(("manifest.json",) + DATEN)
    pruefe_export(inhalt)
    m = json.loads(inhalt["manifest.json"])
    for name in DATEN:
        assert m["dateien"][name] == {"sha256": sha(inhalt[name]), "groesse": len(inhalt[name]),
                                      "zeilen": len(zeilen(inhalt[name]))}
    assert m["sammler"] == {"id": SAMMLER["sammler_id"], "name": "Beispiel"}
    assert (m["zaehler"]["disketten"], m["zaehler"]["dateien"], m["zaehler"]["inhalte"]) == (2, 5, 4)
    assert erg["datei"] == "s.zip" and erg["disketten"] == 2


@pytest.mark.parametrize("aendern", [
    lambda d: d.pop("kennung"), lambda d: d.update(ort="Kasten"),
    lambda d: d.update(gesamt="viel"), lambda d: d.update(erstellt="gestern"),
])
def test_die_eigene_schemapruefung_findet_fehler(db, ordner, tmp_path, aendern):
    bestand(db, ordner)
    exportiere(db, ordner, tmp_path / "s.zip")
    zeile = zeilen(lies(tmp_path / "s.zip")["disketten.jsonl"])[0]
    aendern(zeile)
    with pytest.raises(AssertionError):
        pruefe(zeile, SCHEMA["$defs"]["diskette"])


def test_gleicher_bestand_gleiche_datenzeilen(tmp_path, ordner):
    ergebnisse = []
    for i, reihenfolge in enumerate((1, -1)):
        d = Datenbank(tmp_path / f"{i}.sqlite")
        posten = [("a.zip", "bbbb"), ("b.zip", "aaaa"), ("c.zip", "cccc")][::reihenfolge]
        for pfad, kennung in posten:
            lege_an(d, ordner, pfad, kennung=kennung, schlagworte=["z", "a"][::reihenfolge],
                    herkunft={"note": "x", "version": "1"},
                    dateien=[("B", b"b"), ("A", b"a" + kennung.encode())][::reihenfolge])
        exportiere(d, ordner, tmp_path / f"{i}.zip")
        ergebnisse.append(lies(tmp_path / f"{i}.zip"))
        d.schliessen()
    for name in DATEN:
        assert ergebnisse[0][name] == ergebnisse[1][name]
    assert [z["kennung"] for z in zeilen(ergebnisse[0]["disketten.jsonl"])] == ["aaaa", "bbbb", "cccc"]


def test_zeilentrenner_in_texten(db, ordner, tmp_path):
    lege_an(db, ordner, "a.zip", kennung="k", titel="a\u2028b\x85c")
    exportiere(db, ordner, tmp_path / "s.zip")
    text = lies(tmp_path / "s.zip")["disketten.jsonl"].decode("utf-8")
    assert len(text.splitlines()) == 1
    assert json.loads(text)["titel"] == "a\u2028b\x85c"


def test_leere_sammlung(db, ordner, tmp_path):
    exportiere(db, ordner, tmp_path / "s.zip", abbilder=True)
    inhalt = lies(tmp_path / "s.zip")
    pruefe_export(inhalt)
    assert all(inhalt[n] == b"" for n in DATEN)


# ─── Datenschutz und Auswahl ─────────────────────────────────────────────────

def test_nichts_privates_kein_ort_keine_lokalen_pfade(db, ordner, tmp_path):
    lege_an(db, ordner, "geheimordner/offen.zip", kennung="offen", ort="ORTGEHEIM",
            quelle="/home/geheimname/abzug.hfe", titel="C:\\Users\\geheimname\\titel.img",
            anzeige="/mnt/geheimnas/Satz 1",
            beschreibung="Zeile 1\nliegt in /home/geheimname/Meine Disketten\nZeile 3",
            herkunft={"note": "siehe /home/geheimname/x", "a": "C:\\geheim\\y",
                      "b": "file:///geheim", "c": ["gut", "~/geheim/z"],
                      "d": {"tief": "\\\\geheimserver\\freigabe\\x"},
                      "source_path": "geheim.img", "local_file": "geheim2.img",
                      "e": "Kopie von D:/geheim", "f": {"ordner": "geheim3"},
                      "source_url": "https://example.org/a/b/disk.hfe",
                      "set_name": "Satz 1/2 und A/B", "disks": 2},
            dateien=[("A", b"a")])
    lege_an(db, ordner, "privat.zip", kennung="priv", privat=1, titel="PRIVATTITEL",
            dateien=[("PRIVAT.TXT", b"PRIVATINHALT")])
    lege_an(db, ordner, "kaputt.zip", kennung="", zustand="fehler", fehler="FEHLERTEXT")
    lege_an(db, ordner, "fremd.zip", kennung="", zustand="kein_archiv")

    erg = exportiere(db, ordner, tmp_path / "s.zip")
    inhalt = lies(tmp_path / "s.zip")
    pruefe_export(inhalt)
    alles = b"".join(inhalt.values()).decode("utf-8")
    for verboten in ("geheim", "ORTGEHEIM", "PRIVAT", "FEHLERTEXT", "offen.zip",
                     str(tmp_path), "/home/", "/mnt/", "file:"):
        assert verboten not in alles, verboten
    d, = zeilen(inhalt["disketten.jsonl"])
    assert d["quelle"] == "abzug.hfe" and d["titel"] == "titel.img" and d["anzeige"] == "Satz 1"
    assert d["beschreibung"] == "Zeile 1\nliegt in [lokaler Pfad entfernt]\nZeile 3"
    assert d["herkunft"] == {"source_url": "https://example.org/a/b/disk.hfe",
                             "set_name": "Satz 1/2 und A/B", "disks": 2}
    assert len(zeilen(inhalt["inhalte.jsonl"])) == 1
    assert (erg["ausgelassene_herkunft"], erg["privat"], erg["fehler"], erg["doppelt"]) == (9, 1, 1, 0)
    assert [(u["anzeige"], u["grund"]) for u in erg["uebergangen"]] == [
        ("PRIVATTITEL", "privat"), ("kaputt", "fehler")]   # die Vorschau ist lokal
    assert json.loads(inhalt["manifest.json"])["uebergangen"] == {
        "privat": 1, "fehler": 1, "doppelt": 0, "ausgelassene_herkunft": 9}


@pytest.mark.parametrize("wert,lokal", [
    ("/home/u/x", True), ("/nas", True), ("C:\\a", True), ("c:/a", True), ("FILE:x", True),
    ("in /srv/daten", True), ("../x", True), ("$HOME/x", True), ("pfad=/a/b", True),
    ("http://example.org/home/x", False), ("A/B", False), ("24 KB/s", False),
    ("CP/M 2.2", False), ("Diskette 1 / 2", False), ("z. B.: C", False),
])
def test_erkennung_lokaler_pfade(wert, lokal):
    assert export._ist_lokal(wert) is lokal


def test_gleiche_kennung_neuestes_gewinnt(db, ordner, tmp_path):
    lege_an(db, ordner, "a_alt.zip", kennung="k", titel="alt", erstellt="2025-01-01T00:00:00Z",
            dateien=[("ALT", b"alt")])
    lege_an(db, ordner, "z_neu.zip", kennung="k", titel="neu", erstellt="2026-01-01T00:00:00Z",
            dateien=[("NEU", b"neu")])
    lege_an(db, ordner, "b.zip", kennung="g", titel="zweiter")
    lege_an(db, ordner, "a.zip", kennung="g", titel="erster Pfad")
    erg = exportiere(db, ordner, tmp_path / "s.zip")
    inhalt = lies(tmp_path / "s.zip")
    assert [d["titel"] for d in zeilen(inhalt["disketten.jsonl"])] == ["erster Pfad", "neu"]
    assert [d["name"] for d in zeilen(inhalt["dateien.jsonl"])] == ["NEU"]
    assert erg["doppelt"] == 2
    assert sorted(u["anzeige"] for u in erg["uebergangen"]) == ["alt", "zweiter"]
    assert json.loads(inhalt["manifest.json"])["uebergangen"]["doppelt"] == 2


def test_eine_private_kopie_sperrt_die_diskette(db, ordner, tmp_path):
    lege_an(db, ordner, "a.zip", kennung="k", erstellt="2025-01-01T00:00:00Z")
    lege_an(db, ordner, "b.zip", kennung="k", privat=1)
    erg = exportiere(db, ordner, tmp_path / "s.zip")
    assert erg["disketten"] == 0 and erg["privat"] == 2


def test_vorschau_entspricht_dem_export(db, ordner, tmp_path):
    bestand(db, ordner)
    ohne = export.vorschau(db.lesen())
    mit = export.vorschau(db.lesen(), abbilder=True)
    assert set(ohne) == {"disketten", "dateien", "inhalte", "privat", "fehler", "doppelt",
                         "ausgelassene_herkunft", "abbilder", "abbilder_bytes", "uebergangen"}
    assert (ohne["abbilder"], ohne["abbilder_bytes"]) == (0, 0)
    assert (mit["abbilder"], mit["abbilder_bytes"]) == (1, 10)    # zweimal dasselbe Abbild
    erg = exportiere(db, ordner, tmp_path / "s.zip", abbilder=True)
    assert {k: erg[k] for k in mit} == mit
    assert not db.lesen().in_transaction


def test_lesen_aus_einer_transaktion(db, ordner):
    """Was waehrend des Lesens dazukommt, erscheint nicht zur Haelfte."""
    bestand(db, ordner)
    con = db.lesen()
    dazu = []

    def nebenher(sql):
        if "FROM datei" in sql and not dazu:
            dazu.append(True)
            lege_an(db, ordner, "neu.zip", kennung="neu", dateien=[("N", b"n")])

    con.set_trace_callback(nebenher)
    v = export.vorschau(con)
    con.set_trace_callback(None)
    assert dazu and (v["disketten"], v["dateien"]) == (2, 5)
    assert export.vorschau(con)["disketten"] == 3


# ─── Abbilder und Fehlerwege ─────────────────────────────────────────────────

def test_abbilder(db, ordner, tmp_path):
    lege_an(db, ordner, "u/a.zip", kennung="a", abbild=b"eins" * 100000)
    lege_an(db, ordner, "b.zip", kennung="b", abbild=b"zwei")
    erg = exportiere(db, ordner, tmp_path / "s.zip", abbilder=True)
    inhalt = lies(tmp_path / "s.zip")
    pruefe_export(inhalt)
    namen = sorted(n for n in inhalt if n.startswith("abbilder/"))
    assert namen == sorted(f"abbilder/{sha(b)}.hfe" for b in (b"eins" * 100000, b"zwei"))
    assert all(sha(inhalt[n]) == n[9:-4] for n in namen)
    d = zeilen(inhalt["disketten.jsonl"])
    assert [x["abbilder"][0]["datei"] for x in d] == [f"abbilder/{x['abbilder'][0]['sha256']}.hfe" for x in d]
    assert erg["abbilder_bytes"] == 400004


def _weg(p):
    p.unlink()


def _kein_zip(p):
    p.write_bytes(b"Unsinn")


def _anderer_inhalt(p):
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("d.hfe", b"HFE-ABBILD")            # gleiche Laenge


def _andere_laenge(p):
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("d.hfe", b"kurz")


def _eintrag_fehlt(p):
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("x.hfe", b"HFE-Abbild")


@pytest.mark.parametrize("schaden,kennung", [
    (_weg, "abbild_fehlt"), (_eintrag_fehlt, "abbild_fehlt"), (_kein_zip, "abbild_fehlt"),
    (_anderer_inhalt, "abbild_verfaelscht"), (_andere_laenge, "abbild_verfaelscht"),
])
def test_fehlendes_oder_verfaelschtes_abbild(db, ordner, tmp_path, schaden, kennung):
    lege_an(db, ordner, "a.zip", kennung="a")
    ziel = tmp_path / "aus" / "s.zip"
    ziel.parent.mkdir()
    ziel.write_bytes(b"alter Stand")
    schaden(ordner / "a.zip")
    with pytest.raises(SammlungFehler) as e:
        exportiere(db, ordner, ziel, abbilder=True)
    assert e.value.kennung == kennung
    assert ziel.read_bytes() == b"alter Stand"
    assert list(ziel.parent.iterdir()) == [ziel]
    exportiere(db, ordner, ziel)                         # ohne Abbilder geht es


def test_abbruch_beim_ersetzen(db, ordner, tmp_path, monkeypatch):
    bestand(db, ordner)
    ziel = tmp_path / "aus" / "s.zip"
    ziel.parent.mkdir()
    ziel.write_bytes(b"alt")

    def platte_voll(*_):
        raise OSError("kein Platz")

    monkeypatch.setattr(export.os, "replace", platte_voll)
    with pytest.raises(SammlungFehler) as e:
        exportiere(db, ordner, ziel)
    assert e.value.kennung == "export_schreiben"
    assert ziel.read_bytes() == b"alt" and list(ziel.parent.iterdir()) == [ziel]


def test_ziel_ist_ein_archiv_der_sammlung(db, ordner):
    bestand(db, ordner)
    vorher = (ordner / "udos.zip").read_bytes()
    with pytest.raises(SammlungFehler) as e:
        exportiere(db, ordner, ordner / "udos.zip")
    assert e.value.kennung == "ziel_ist_archiv"
    assert (ordner / "udos.zip").read_bytes() == vorher


def test_ohne_sammler_kennung(db, ordner, tmp_path):
    with pytest.raises(SammlungFehler) as e:
        exportiere(db, ordner, tmp_path / "s.zip", sammler_id="")
    assert e.value.kennung == "sammler_fehlt" and not (tmp_path / "s.zip").exists()


# ─── Beispiel und MySQL-Vorschlag ────────────────────────────────────────────

def test_beispiel_ist_gueltig_und_aktuell(db, ordner, tmp_path):
    dateien = {n: (BEISPIEL / n).read_bytes() for n in ("manifest.json",) + DATEN}
    pruefe_export(dateien)
    bestand(db, ordner)
    exportiere(db, ordner, tmp_path / "s.zip")
    frisch = lies(tmp_path / "s.zip")
    for name in DATEN:
        assert dateien[name] == frisch[name], name
    a, b = (json.loads(x["manifest.json"]) for x in (dateien, frisch))
    a.pop("erstellt"), b.pop("erstellt")
    assert a == b


def _tabellen():
    aus = {}
    for name, rumpf in re.findall(r"CREATE TABLE IF NOT EXISTS (\w+) \((.*?)\n\) ENGINE", SQL, re.S):
        aus[name] = set(re.findall(r"^    ([a-z]\w*)\s+[A-Z]", rumpf, re.M))
    return aus


def test_mysql_vorschlag_deckt_die_felder():
    t, defs = _tabellen(), SCHEMA["$defs"]
    getrennt = {"schlagworte", "rechner", "abbilder"}
    assert set(defs["diskette"]["properties"]) - getrennt == t["diskette"] - {"sammler_id"}
    assert set(defs["datei"]["properties"]) - {"diskette"} == t["datei"] - {"sammler_id", "kennung"}
    assert set(defs["inhalt"]["properties"]) == t["inhalt"]
    assert set(defs["abbild"]["properties"]) == t["abbild"] - {"sammler_id", "kennung"}
    assert SQL.count("COLLATE=utf8mb4_bin") == len(t) == 7
    assert "FULLTEXT" in SQL and SQL.count("FOREIGN KEY") >= 6


def _s(wert):
    if wert is None:
        return "NULL"
    if isinstance(wert, (bool, int)):
        return str(int(wert))
    return f"CONVERT(X'{str(wert).encode('utf-8').hex()}' USING utf8mb4)" if wert else "''"


def _einfuegen(tabelle, zeile, anhang=""):
    return (f"INSERT INTO {tabelle} ({','.join(zeile)}) "
            f"VALUES ({','.join(_s(v) for v in zeile.values())}){anhang};")


def einspiel_sql(dateien) -> str:
    """Die Einspielregeln der README als SQL."""
    m = json.loads(dateien["manifest.json"])
    sid = m["sammler"]["id"]

    def zeit(t):
        return t.rstrip("Z").replace("T", " ") or None

    aus = ["SET NAMES utf8mb4; START TRANSACTION;",
           _einfuegen("sammler", {"sammler_id": sid, "name": m["sammler"]["name"],
                                  "stand": zeit(m["erstellt"])},
                      " ON DUPLICATE KEY UPDATE name=VALUES(name), stand=VALUES(stand)"),
           f"DELETE FROM diskette WHERE sammler_id={_s(sid)};"]
    for i in zeilen(dateien["inhalte.jsonl"]):
        aus.append(_einfuegen("inhalt", i, " ON DUPLICATE KEY UPDATE sha256=sha256"))
    for d in zeilen(dateien["disketten.jsonl"]):
        listen = {k: d.pop(k) for k in ("schlagworte", "rechner", "abbilder")}
        d["erstellt"] = zeit(d["erstellt"])
        d["herkunft"] = json.dumps(d["herkunft"], ensure_ascii=False)
        schluessel = {"sammler_id": sid, "kennung": d["kennung"]}
        aus.append(_einfuegen("diskette", {"sammler_id": sid, **d}))
        aus += [_einfuegen("diskette_schlagwort", {**schluessel, "schlagwort": w})
                for w in listen["schlagworte"]]
        aus += [_einfuegen("diskette_rechner", {**schluessel, "rechner": w})
                for w in listen["rechner"]]
        aus += [_einfuegen("abbild", {**schluessel, **a}) for a in listen["abbilder"]]
    for f in zeilen(dateien["dateien.jsonl"]):
        kennung = f.pop("diskette")
        aus.append(_einfuegen("datei", {"sammler_id": sid, "kennung": kennung, **f}))
    aus.append("COMMIT;")
    return "\n".join(aus)


@pytest.fixture
def mariadb(tmp_path):
    """Eigener Wegwerf-Server, nur ueber einen Unix-Socket in tmp_path - nie ein fremder."""
    server = shutil.which("mariadbd") or shutil.which("mariadbd", path="/usr/sbin")
    anlegen, client = shutil.which("mariadb-install-db"), shutil.which("mariadb")
    if not (server and anlegen and client):
        pytest.skip("kein MariaDB-Server installiert - Einspielprobe entfaellt")
    daten = tmp_path / "mariadb"
    subprocess.run([anlegen, "--no-defaults", f"--datadir={daten}", "--skip-test-db",
                    "--auth-root-authentication-method=normal"],
                   check=True, capture_output=True, timeout=60)
    protokoll = tmp_path / "mariadbd.log"
    # Der Socket relativ: der Server wechselt ins Datenverzeichnis, und ein langer
    # tmp_path sprengte sonst die 107 Zeichen eines Socketpfads.
    prozess = subprocess.Popen(
        [server, "--no-defaults", f"--datadir={daten}", "--socket=s.sock", "--skip-networking",
         "--skip-grant-tables", "--pid-file=s.pid", f"--log-error={protokoll}",
         "--innodb-buffer-pool-size=16M"],
        cwd=daten, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def sql(text, db_name="diskkatalog"):
        r = subprocess.run([client, "--no-defaults", "--protocol=socket", "--socket=./s.sock",
                            "-u", "root", "-N", "-B", "--default-character-set=utf8mb4",
                            *([db_name] if db_name else [])],
                           input=text.encode("utf-8"), cwd=daten, capture_output=True, timeout=30)
        if r.returncode:
            raise RuntimeError(r.stderr.decode("utf-8", "replace"))
        return r.stdout.decode("utf-8")

    try:
        for _ in range(300):
            assert prozess.poll() is None, protokoll.read_text(errors="replace")
            try:
                sql("SELECT 1;", "")
                break
            except RuntimeError:
                try:
                    prozess.wait(timeout=0.1)
                except subprocess.TimeoutExpired:
                    pass
        else:
            pytest.fail("mariadbd antwortet nicht")
        sql("CREATE DATABASE diskkatalog CHARACTER SET utf8mb4 COLLATE utf8mb4_bin;", "")
        yield sql
    finally:
        prozess.terminate()
        try:
            prozess.wait(timeout=20)
        except subprocess.TimeoutExpired:
            prozess.kill()
            prozess.wait()


def test_einspielprobe_mariadb(mariadb):
    dateien = {n: (BEISPIEL / n).read_bytes() for n in ("manifest.json",) + DATEN}
    stand = ("SELECT * FROM sammler; SELECT * FROM diskette ORDER BY kennung;"
             "SELECT * FROM datei ORDER BY kennung, pfad; SELECT * FROM inhalt ORDER BY sha256;"
             "SELECT * FROM abbild ORDER BY kennung, nr;"
             "SELECT * FROM diskette_schlagwort ORDER BY kennung, schlagwort;"
             "SELECT * FROM diskette_rechner ORDER BY kennung, rechner;")
    zaehlen = "SELECT COUNT(*) FROM diskette; SELECT COUNT(*) FROM datei;"
    mariadb(SQL)
    mariadb(SQL)                                      # das Schema ist wiederholbar
    mariadb(einspiel_sql(dateien))
    erst = mariadb(stand)
    mariadb(einspiel_sql(dateien))
    assert mariadb(stand) == erst
    assert mariadb(zaehlen).split() == ["2", "5"]
    # Gross und klein sind verschiedene Dateien, die Volltextsuche findet den Titel.
    assert mariadb("SELECT COUNT(*) FROM datei WHERE name='Liesmich.txt';").strip() == "1"
    assert mariadb("SELECT titel FROM diskette WHERE MATCH(anzeige,titel,beschriftung,"
                   "beschreibung) AGAINST('Grundsoftware');").strip() == "K8915 Grundsoftware"
    # Ein zweiter Sammler teilt die Inhalte; sein neuer, leerer Stand laesst den ersten stehen.
    anderer = dict(dateien, **{"manifest.json": dateien["manifest.json"].replace(
        b"000000000001", b"000000000002")})
    mariadb(einspiel_sql(anderer))
    assert mariadb(zaehlen).split() == ["4", "10"]
    assert mariadb("SELECT COUNT(*) FROM inhalt;").strip() == "4"
    mariadb(einspiel_sql(dict(anderer, **{n: b"" for n in DATEN})))
    assert mariadb(zaehlen).split() == ["2", "5"]
