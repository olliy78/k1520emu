"""Abfrage von DiskKatalog (Arbeitspaket A4): Testdaten direkt per SQL."""

import hashlib
import json
import random
import time

import pytest

from app.diskkatalog import abfrage
from app.diskkatalog.datenbank import Datenbank
from app.diskkatalog.modelle import SammlungFehler


def _sha(x) -> str:
    return hashlib.sha256(x if isinstance(x, bytes) else str(x).encode()).hexdigest()


class Bestand:
    """Hilfsfunktion: Archive und Dateien einschliesslich der fts-Tabellen anlegen."""

    def __init__(self, pfad):
        self.db = Datenbank(pfad)
        self.inhalte = {}

    def archiv(self, kurzname, dateien=(), *, angaben="", rechner=(), schlagworte=(),
               abbilder=None, herkunft=None, **felder):
        werte = dict(pfad=f"{kurzname}.zip", groesse=100, mtime_ns=1, sha256=_sha("zip" + kurzname),
                     zustand="ok", indiziert="2026-10-02T00:00:00Z", kennung="k-" + kurzname,
                     anzeige=kurzname, dateizahl=len(dateien), erstellt="2026-10-02T13:11:02Z",
                     hat_disk=1)
        werte.update(felder)
        with self.db.schreiben() as con:
            aid = con.execute(
                f"INSERT INTO archiv ({','.join(werte)}) VALUES ({','.join('?' * len(werte))})",
                list(werte.values())).lastrowid
            con.execute("INSERT INTO fts_archiv (rowid, anzeige, angaben) VALUES (?,?,?)",
                        (aid, werte["anzeige"], angaben))
            con.executemany("INSERT INTO archiv_rechner VALUES (?,?)", [(aid, r) for r in rechner])
            con.executemany("INSERT INTO archiv_schlagwort VALUES (?,?)",
                            [(aid, s) for s in schlagworte])
            con.executemany("INSERT INTO herkunft VALUES (?,?,?)",
                            [(aid, k, json.dumps(v)) for k, v in (herkunft or {}).items()])
            for nr, sha in enumerate(abbilder if abbilder is not None else [_sha("img" + kurzname)],
                                     1):
                con.execute("INSERT INTO abbild VALUES (?,?,?,?,?)",
                            (aid, nr, f"{nr}.hfe", 10, sha))
            for d in dateien:
                self._datei(con, aid, **d)
        return aid

    def _datei(self, con, aid, name, text=None, inhalt=None, ordner="", disk_name="",
               text_um="", **felder):
        roh = inhalt if inhalt is not None else (text or name + str(aid))
        sha = _sha(roh)
        iid = self.inhalte.get(sha)
        if iid is None:
            art = "text" if text is not None else "binaer"
            iid = self.inhalte[sha] = con.execute(
                "INSERT INTO inhalt (sha256, groesse, art, kodierung) VALUES (?,?,?,?)",
                (sha, len(roh), art, "ascii" if text is not None else "")).lastrowid
            if text is not None:
                con.execute("INSERT INTO fts_text (rowid, text, text_um) VALUES (?,?,?)",
                            (iid, text, text_um))
        werte = dict(archiv_id=aid, inhalt_id=iid, pfad=f"dateien/{name}", ordner=ordner,
                     name=name, disk_name=disk_name, **felder)
        did = con.execute(
            f"INSERT INTO datei ({','.join(werte)}) VALUES ({','.join('?' * len(werte))})",
            list(werte.values())).lastrowid
        con.execute("INSERT INTO fts_name (rowid, name, ordner) VALUES (?,?,?)", (did, name, ordner))


ECHTE_ANZEIGE = abfrage._anzeige


@pytest.fixture(autouse=True)
def katalog(monkeypatch):
    monkeypatch.setattr(abfrage, "_anzeige", lambda n: f"Anzeige {n}")


def f(name, text=None, **kw):
    return dict(name=name, text=text, **kw)


@pytest.fixture
def best(tmp_path):
    b = Bestand(tmp_path / "s.sqlite")
    b.ids = {
        "grund": b.archiv(
            "Grundsoftware", [f("PIP.COM", inhalt="pipbin"),
                              f("DRUCKER.TXT", "Der Drucker braucht eine Schnittstelle V24"),
                              f("LEER.DAT", inhalt="")],
            angaben="Systemdiskette vom Originalgeraet", rechner=["k8915", "a5120"],
            schlagworte=["system"], format="ds80", dateisystem="cpa_auto", fs_typ="cpm",
            belegt=500, frei=100, gesamt=600, erstellt="2026-03-05T10:00:00Z",
            beschriftung="SYS 1", herkunft={"set_name": "Satz", "n": 3}),
        "texte": b.archiv(
            "Texte", [f("BRIEF.TXT", "Schnittstelle zum Drucker, zweite Fassung"),
                      f("PIP.COM", inhalt="pipbin"),
                      f("M80.COM", inhalt="m80"),
                      f("NOTIZ.DOC", "Gr}~e Menge", text_um="Gr\u00fc\u00dfe Menge", ordner="ALT",
                        disk_name="3:NOTIZ.DOC")],
            rechner=["a5120"], schlagworte=["text"], format="ss40", dateisystem="udos",
            fs_typ="udos", belegt=900, erstellt="2025-01-01T00:00:00Z"),
        "leer": b.archiv("Zz leer", [f("LEER2.DAT", inhalt="")], belegt=None, erstellt="",
                         hat_disk=0, titel="", beschriftung=""),
        "kaputt": b.archiv("Drucker kaputt", zustand="fehler", fehler="abgeschnitten",
                           kennung=""),
        "fremd": b.archiv("fremd", zustand="kein_archiv", kennung=""),
    }
    b.con = b.db.lesen()
    yield b
    b.db.schliessen()


def namen(erg):
    return [t["archiv"]["anzeige"] for t in erg["treffer"]]


def s(best, q="", **kw):
    return abfrage.suche(best.con, q, **kw)


KURZ = {"id", "kennung", "anzeige", "titel", "beschriftung", "pfad", "zustand", "fehler",
        "format", "format_anzeige", "dateisystem", "dateisystem_anzeige", "fs_typ", "rechner",
        "schlagworte", "betriebssystem", "erstellt", "dateizahl", "belegt", "frei", "gesamt",
        "privat"}
DATEI = {"id", "archiv_id", "ordner", "name", "disk_name", "pfad", "groesse", "sha256", "typ",
         "attribute", "datum", "beschaedigt", "art", "kodierung", "vorkommen"}


def test_leeres_q_liefert_alle_guten(best):
    erg = s(best)
    assert namen(erg) == ["Grundsoftware", "Texte", "Zz leer"]
    assert erg["gesamt"] == 3 and erg["seite"] == 1 and erg["je_seite"] == 50
    t = erg["treffer"][0]
    assert set(t) == {"archiv", "gruende", "dateien", "dateien_gesamt"}
    assert t["dateien"] == [] and t["gruende"] == []
    assert set(t["archiv"]) == KURZ
    assert t["archiv"]["rechner"] == ["a5120", "k8915"]
    assert t["archiv"]["format_anzeige"] == "Anzeige ds80"
    assert t["archiv"]["privat"] is False
    assert erg["treffer"][2]["archiv"]["format_anzeige"] == ""
    json.dumps(erg)


def test_name_teilwort_kurz_und_lang(best):
    erg = s(best, "ruck", bereiche=("name",))
    assert namen(erg) == ["Grundsoftware"]
    assert erg["treffer"][0]["gruende"] == ["name"]
    d = erg["treffer"][0]["dateien"][0]
    assert set(d) == DATEI | {"auszug", "grund"}
    assert d["auszug"] == [{"t": "D", "m": False}, {"t": "RUCK", "m": True},
                           {"t": "ER.TXT", "m": False}]
    assert namen(s(best, "m8", bereiche=("name",))) == ["Texte"]
    assert s(best, "pip", bereiche=("name",))["treffer"][0]["dateien"][0]["vorkommen"] == 2
    # Ordner und disk_name
    assert namen(s(best, "alt", bereiche=("name",))) == ["Texte"]
    assert namen(s(best, "al", bereiche=("name",))) == ["Texte"]
    erg = s(best, "3:", bereiche=("name",))
    assert erg["treffer"][0]["dateien"][0]["auszug"][0] == {"t": "3:", "m": True}
    assert namen(s(best, "3:NOT", bereiche=("name",))) == ["Texte"]


def test_name_alle_woerter_in_derselben_datei(best):
    assert namen(s(best, "drucker txt", bereiche=("name",))) == ["Grundsoftware"]
    assert namen(s(best, "drucker pip", bereiche=("name",))) == []


def test_muster(best):
    erg = s(best, "*.com")
    assert namen(erg) == ["Grundsoftware", "Texte"]
    t = erg["treffer"][1]
    assert t["gruende"] == ["name"] and t["dateien_gesamt"] == 2
    assert t["dateien"][0]["auszug"] == [{"t": "M80.COM", "m": True}]
    assert namen(s(best, "?80.COM")) == ["Texte"]
    assert namen(s(best, "PIP")) == ["Grundsoftware", "Texte"]
    assert namen(s(best, "IP.C?M", bereiche=("name",))) == []       # ganzer Name
    # Muster ohne Wort sucht auch dann im Namen, wenn der Bereich fehlt
    assert namen(s(best, "*.TXT", bereiche=("angaben",))) == ["Grundsoftware", "Texte"]
    # Muster und Wort: dieselbe Datei
    assert sorted(namen(s(best, "*.TXT drucker", bereiche=("text",)))) == ["Grundsoftware", "Texte"]
    assert namen(s(best, "*.DOC drucker", bereiche=("text",))) == []
    assert namen(s(best, "*.COM systemdiskette")) == ["Grundsoftware"]


def test_text_woerter_phrase_wortanfang(best):
    erg = s(best, "drucker schnittstelle", bereiche=("text",))
    assert sorted(namen(erg)) == ["Grundsoftware", "Texte"]
    assert namen(s(best, "drucker schnittst", bereiche=("text",))) != []
    assert namen(s(best, "drucker schnittst zweite", bereiche=("text",))) == []  # nur das letzte
    assert namen(s(best, '"zum Drucker"', bereiche=("text",))) == ["Texte"]
    assert namen(s(best, '"Drucker zum"', bereiche=("text",))) == []
    assert namen(s(best, '"zum Druck"', bereiche=("text",))) == []
    assert namen(s(best, "Gr\u00fc\u00dfe", bereiche=("text",))) == ["Texte"]        # text_um


def test_auszug_aus_text_ohne_kontrollzeichen(best):
    best.archiv("Steuer", [f("X.TXT", "vor\x0c <b>Wunderwort</b>\r\nnach\x07\x1a")])
    d = s(best, "wunderwort")["treffer"][0]["dateien"][0]
    assert d["grund"] == "text"
    assert {"t": "Wunderwort", "m": True} in d["auszug"]
    ganz = "".join(x["t"] for x in d["auszug"])
    assert ganz == "vor <b>Wunderwort</b>  nach"
    assert all(set(x) == {"t", "m"} for x in d["auszug"])


def test_name_und_text_in_einer_datei(best):
    d = s(best, "drucker")["treffer"]
    grund = next(t for t in d if t["archiv"]["anzeige"] == "Grundsoftware")
    assert grund["gruende"] == ["name", "text"]
    assert grund["dateien"][0]["grund"] == "text" and grund["dateien_gesamt"] == 1


def test_angaben(best):
    for q in ("originalgeraet", "systemdisk", "SYS 1", "k8915", "system", "cpa_auto",
              '"Anzeige ds80"', "Grundsoftware.zip"):
        erg = s(best, q, bereiche=("angaben",))
        assert namen(erg) == ["Grundsoftware"], q
        assert erg["treffer"][0]["gruende"] == ["angaben"] and erg["treffer"][0]["dateien"] == []
    assert namen(s(best, "system k8915", bereiche=("angaben",))) == ["Grundsoftware"]
    # Woerter eines Bereichs werden nicht ueber Bereiche verteilt
    assert namen(s(best, "originalgeraet schnittstelle")) == []


def test_ausschluss(best):
    assert namen(s(best, "drucker -zweite")) == ["Grundsoftware"]
    assert namen(s(best, "pip -k8915")) == ["Texte"]
    assert namen(s(best, "-drucker")) == ["Zz leer"]
    assert namen(s(best, "-*.COM")) == ["Zz leer"]
    assert namen(s(best, '-"zum Drucker"')) == ["Grundsoftware", "Zz leer"]
    erg = s(best, "*.COM -pip*")
    assert namen(erg) == ["Texte"] and erg["treffer"][0]["dateien"][0]["name"] == "M80.COM"
    assert namen(s(best, "-nirgends")) == ["Grundsoftware", "Texte", "Zz leer"]
    assert namen(s(best, "-%")) == ["Grundsoftware", "Texte", "Zz leer"]


@pytest.mark.parametrize("q", [
    '"', '""', '-"', "*", "?", "-", "--", "(", ")", "NEAR", "NEAR(a b)", "AND", "OR NOT", "%",
    "_", "\\", "a%b", "x_y", "'", "'; DROP TABLE archiv;--", "col:wert", "^a", "{text}:x",
    'a"b', "ab*", '"a*b', "+", ":", "\x00", "a\x00bcd", "\ud800", "\u00e4", "-*", "%%%", "___",
    "text : drucker", "\U0001f4be",
])
def test_sonderzeichen_nie_ein_sql_fehler(best, q):
    for bereiche in (("name",), ("text",), ("angaben",), abfrage.BEREICHE):
        json.dumps(s(best, q, bereiche=bereiche))
    assert abfrage.zaehler(best.con)["archive"] == 3


def test_mit_dem_echten_katalog(best, monkeypatch):
    monkeypatch.setattr(abfrage, "_anzeige", ECHTE_ANZEIGE)
    best.archiv("Echt", format="ds80_5x1024", dateisystem="nirgends")
    erg = s(best, "800K", bereiche=("angaben",))
    a = erg["treffer"][0]["archiv"]
    assert namen(erg) == ["Echt"] and a["format_anzeige"].startswith("800K")
    assert a["dateisystem_anzeige"] == "nirgends"


def test_like_zeichen_werden_woertlich_gesucht(best):
    best.archiv("Prozent", [f("A%B.TXT"), f("C_D.TXT"), f("CXD.TXT")])
    assert namen(s(best, "%", bereiche=("name",))) == ["Prozent"]
    assert s(best, "_", bereiche=("name",))["treffer"][0]["dateien_gesamt"] == 1
    assert s(best, "C_D*", bereiche=("name",))["treffer"][0]["dateien_gesamt"] == 1


def test_zu_viele_woerter(best):
    with pytest.raises(SammlungFehler) as e:
        s(best, " ".join(["a"] * 33))
    assert e.value.kennung == "anfrage_ungueltig"


@pytest.mark.parametrize("filt,erwartet", [
    ({"fs": ["cpa_auto"]}, ["Grundsoftware"]),
    ({"fs": ["cpa_auto", "udos"]}, ["Grundsoftware", "Texte"]),
    ({"format": ["ss40"]}, ["Texte"]),
    ({"rechner": ["a5120"]}, ["Grundsoftware", "Texte"]),
    ({"rechner": ["a5120"], "schlagwort": ["text"]}, ["Texte"]),
    ({"schlagwort": "system"}, ["Grundsoftware"]),
    ({"typ": ["udos"]}, ["Texte"]),
    ({"von": "2026-01-01"}, ["Grundsoftware"]),
    ({"bis": "2025-12-31"}, ["Texte"]),
    ({"von": "2026-03-05", "bis": "2026-03-05"}, ["Grundsoftware"]),
    ({"von": "2025", "bis": "2025"}, ["Texte"]),
    ({"fs": []}, ["Grundsoftware", "Texte", "Zz leer"]),
])
def test_filter(best, filt, erwartet):
    assert namen(s(best, filter=filt)) == erwartet
    liste = abfrage.archiv_liste(best.con, filter=filt, zustand="ok")
    assert [x["anzeige"] for x in liste["treffer"]] == erwartet


def test_filter_mit_suche_und_zaehlern(best):
    erg = s(best, "pip", filter={"rechner": ["k8915"]})
    assert namen(erg) == ["Grundsoftware"]
    assert erg["filter"]["fs"] == [{"wert": "cpa_auto", "anzeige": "Anzeige cpa_auto", "anzahl": 1}]
    assert [x["wert"] for x in erg["filter"]["rechner"]] == ["a5120", "k8915"]


@pytest.mark.parametrize("filt", [{"quatsch": ["x"]}, {"von": "gestern"}, {"bis": 2026}, "fs"])
def test_filter_ungueltig(best, filt):
    with pytest.raises(SammlungFehler) as e:
        s(best, filter=filt)
    assert e.value.kennung == "anfrage_ungueltig"


def test_filterwerte(best):
    w = abfrage.filterwerte(best.con)
    assert set(w) == {"fs", "format", "rechner", "schlagwort", "typ"}
    assert w["rechner"] == [{"wert": "a5120", "anzeige": "a5120", "anzahl": 2},
                            {"wert": "k8915", "anzeige": "k8915", "anzahl": 1}]
    assert {x["anzeige"] for x in w["typ"]} == {"CP/M", "UDOS"}
    assert [x["wert"] for x in w["format"]] == ["ds80", "ss40"]


@pytest.mark.parametrize("sort,erwartet", [
    ("anzeige", ["Grundsoftware", "Texte", "Zz leer"]),
    ("-anzeige", ["Zz leer", "Texte", "Grundsoftware"]),
    ("erstellt", ["Texte", "Grundsoftware", "Zz leer"]),
    ("-erstellt", ["Grundsoftware", "Texte", "Zz leer"]),
    ("dateizahl", ["Zz leer", "Grundsoftware", "Texte"]),
    ("-dateizahl", ["Texte", "Grundsoftware", "Zz leer"]),
    ("belegt", ["Grundsoftware", "Texte", "Zz leer"]),
    ("-belegt", ["Texte", "Grundsoftware", "Zz leer"]),
    ("relevanz", ["Grundsoftware", "Texte", "Zz leer"]),
])
def test_sortierung(best, sort, erwartet):
    assert namen(s(best, sort=sort)) == erwartet


def test_relevanz_rangfolge(tmp_path):
    b = Bestand(tmp_path / "r.sqlite")
    b.archiv("a text", [f("X.TXT", "hier steht basic im Text")])
    b.archiv("b angaben", angaben="BASIC Interpreter")
    b.archiv("c teil", [f("MBASIC.COM")])
    b.archiv("d anfang", [f("BASIC80.COM")])
    b.archiv("e genau", [f("BASIC")])
    con = b.db.lesen()
    erwartet = ["e genau", "d anfang", "c teil", "b angaben", "a text"]
    assert namen(abfrage.suche(con, "basic")) == erwartet
    assert namen(abfrage.suche(con, "basic", sort="-relevanz")) == erwartet[::-1]
    b.db.schliessen()


def test_hoechstens_zehn_dateien_und_stabile_seiten(tmp_path):
    b = Bestand(tmp_path / "p.sqlite")
    for _ in range(7):
        n = len(b.inhalte)
        b.archiv(f"gleich{n}", [f(f"T{i:02}.DAT") for i in range(12)], anzeige="gleich")
    con = b.db.lesen()
    for sort in ("relevanz", "anzeige", "-anzeige", "erstellt", "-belegt", "dateizahl"):
        alle = []
        for seite in (1, 2, 3):
            erg = abfrage.suche(con, "dat", sort=sort, seite=seite, je_seite=3)
            assert erg["gesamt"] == 7
            alle += [t["archiv"]["id"] for t in erg["treffer"]]
        assert len(alle) == 7 and len(set(alle)) == 7, sort
    t = abfrage.suche(con, "dat")["treffer"][0]
    assert len(t["dateien"]) == 10 and t["dateien_gesamt"] == 12
    assert abfrage.suche(con, seite=9)["treffer"] == []
    b.db.schliessen()


@pytest.mark.parametrize("kw", [
    {"sort": "groesse"}, {"sort": "--anzeige"}, {"sort": None}, {"seite": 0}, {"je_seite": 0},
    {"seite": "1"}, {"bereiche": ()}, {"bereiche": ("inhalt",)}, {"q": None},
])
def test_ungueltige_anfrage(best, kw):
    with pytest.raises(SammlungFehler) as e:
        abfrage.suche(best.con, **kw)
    assert e.value.kennung == "anfrage_ungueltig"


def test_archiv_liste_zustand(best):
    assert abfrage.archiv_liste(best.con)["gesamt"] == 5
    erg = abfrage.archiv_liste(best.con, zustand="fehler")
    assert [x["fehler"] for x in erg["treffer"]] == ["abgeschnitten"]
    assert abfrage.archiv_liste(best.con, je_seite=10_000)["je_seite"] == abfrage.JE_SEITE_MAX
    with pytest.raises(SammlungFehler):
        abfrage.archiv_liste(best.con, sort="x")


def test_archiv_und_dateien(best):
    a = abfrage.archiv(best.con, best.ids["grund"])
    assert set(a) == KURZ | {"quelle", "transfer", "generator", "indiziert", "sha256", "groesse",
                             "inhalt_sha256", "beschreibung", "ort", "hat_disk",
                             "kennung_abgeleitet", "herkunft", "abbilder", "gleiche"}
    assert a["herkunft"] == {"set_name": "Satz", "n": 3}
    assert a["abbilder"] == [{"nr": 1, "pfad": "1.hfe", "groesse": 10,
                              "sha256": _sha("imgGrundsoftware")}]
    assert a["gleiche"] == [] and a["hat_disk"] is True
    assert abfrage.archiv(best.con, 999) is None

    ds = abfrage.dateien(best.con, best.ids["grund"])
    assert [d["name"] for d in ds] == ["DRUCKER.TXT", "LEER.DAT", "PIP.COM"]
    assert set(ds[0]) == DATEI and ds[0]["art"] == "text" and ds[0]["beschaedigt"] is False
    assert abfrage.datei(best.con, ds[2]["id"]) == ds[2]
    assert abfrage.datei(best.con, 999) is None and abfrage.dateien(best.con, 999) == []


def test_gleiche(best):
    k = best.archiv("Kopie", kennung="k-Texte")
    assert [x["id"] for x in abfrage.archiv(best.con, k)["gleiche"]] == [best.ids["texte"]]


def test_inhalt_und_fassungen(best):
    i = abfrage.inhalt(best.con, _sha("pipbin").upper())
    assert set(i) == {"sha256", "groesse", "art", "kodierung", "vorkommen"}
    assert [v["archiv"]["anzeige"] for v in i["vorkommen"]] == ["Grundsoftware", "Texte"]
    assert set(i["vorkommen"][0]) == DATEI | {"archiv"}
    assert abfrage.inhalt(best.con, "0" * 64) is None

    best.archiv("Neu", [f("pip.com", inhalt="andere")])
    fs = abfrage.fassungen(best.con, "PIP.COM")
    assert len(fs) == 3 and len({x["sha256"] for x in fs}) == 2
    assert [x["sha256"] for x in fs] == sorted(x["sha256"] for x in fs)
    assert abfrage.fassungen(best.con, "%") == []


def test_dubletten_diskette(tmp_path):
    b = Bestand(tmp_path / "d.sqlite")
    x, y = _sha("x"), _sha("y")
    a1 = b.archiv("a1", abbilder=[x, y], inhalt_sha256="i1", kennung="K")
    a2 = b.archiv("a2", abbilder=[x, y], inhalt_sha256="i1", kennung="K")    # alle drei Gruende
    a3 = b.archiv("a3", inhalt_sha256="i2")
    a4 = b.archiv("a4", inhalt_sha256="i2", kennung="L")
    a5 = b.archiv("a5", kennung="L")
    b.archiv("a6", zustand="fehler", abbilder=[x], inhalt_sha256="i2", kennung="L")
    b.archiv("a7", inhalt_sha256="", kennung="")
    b.archiv("a8", inhalt_sha256="", kennung="")
    con = b.db.lesen()
    erg = abfrage.dubletten(con, "diskette")
    assert [(g["grund"], [a["id"] for a in g["archive"]]) for g in erg["treffer"]] == [
        ("abbild", [a1, a2]), ("inhalt", [a3, a4]), ("kennung", [a4, a5])]
    assert erg["gesamt"] == 3
    assert erg["treffer"][0]["schluessel"] in (x, y)
    assert abfrage.dubletten(con, "diskette", seite=2, je_seite=2)["treffer"][0]["grund"] == "kennung"
    assert abfrage.dubletten(con, "diskette", seite=5)["treffer"] == []
    with pytest.raises(SammlungFehler):
        abfrage.dubletten(con, "x")
    b.db.schliessen()


def test_dubletten_datei(best):
    erg = abfrage.dubletten(best.con, "datei")
    # die leeren Dateien auf zwei Archiven zaehlen nicht
    assert erg["treffer"] == [{"sha256": _sha("pipbin"), "name": "PIP.COM", "groesse": 6,
                               "anzahl": 2}]
    assert erg["gesamt"] == 1


def test_pflege_und_zaehler(best):
    assert [x["anzeige"] for x in abfrage.pflege(best.con, "unbeschriftet")["treffer"]] == [
        "Texte", "Zz leer"]
    assert [x["anzeige"] for x in abfrage.pflege(best.con, "fehler")["treffer"]] == [
        "Drucker kaputt"]
    assert [x["anzeige"] for x in abfrage.pflege(best.con, "veraltet")["treffer"]] == ["Zz leer"]
    with best.db.schreiben() as con:       # nur Dateien archiviert: nichts neu auszulesen
        con.execute("DELETE FROM abbild WHERE archiv_id=?", (best.ids["leer"],))
    assert abfrage.pflege(best.con, "veraltet")["treffer"] == []
    with pytest.raises(SammlungFehler):
        abfrage.pflege(best.con, "x")
    assert abfrage.zaehler(best.con) == {"archive": 3, "dateien": 8, "inhalte": 6, "fehler": 1,
                                         "kein_archiv": 1}


def test_nur_lesend(best):
    s(best, "drucker")
    with pytest.raises(Exception):
        best.con.execute("DELETE FROM archiv")


# --------------------------------------------------------------------------- Menge

WORTE = ("drucker schnittstelle system programm datei diskette laufwerk speicher bild tastatur "
         "fehler anzeige lesen schreiben format sektor spur kopf rechner basic pascal editor "
         "assembler monitor lader treiber puffer zeile spalte wert").split()


def _menge(pfad):
    z = random.Random(1)
    db = Datenbank(pfad)
    with db.schreiben() as con:
        inhalte, fts_text = [], []
        for i in range(1, 20001):
            text = i <= 12000
            inhalte.append((i, _sha(i), 2000, "text" if text else "binaer", ""))
            if text:
                t = " ".join(z.choices(WORTE, k=300)) + f" kennzahl{i}"
                fts_text.append((i, t, ""))
        con.executemany("INSERT INTO inhalt VALUES (?,?,?,?,?)", inhalte)
        con.executemany("INSERT INTO fts_text (rowid, text, text_um) VALUES (?,?,?)", fts_text)
        con.executemany(
            "INSERT INTO archiv (id,pfad,groesse,mtime_ns,sha256,zustand,indiziert,kennung,anzeige,"
            "format,dateisystem,fs_typ,dateizahl,belegt,erstellt,inhalt_sha256) "
            "VALUES (?,?,1,1,?,'ok','',?,?,?,?,'cpm',60,?,'2026-01-01T00:00:00Z',?)",
            [(a, f"o/{a}.zip", _sha(f"z{a}"), f"k{a}", f"Diskette {a:04}", f"fmt{a % 5}",
              f"fs{a % 7}", a, _sha(a % 900)) for a in range(1, 1001)])
        con.executemany("INSERT INTO fts_archiv (rowid, anzeige, angaben) VALUES (?,?,?)",
                        [(a, f"Diskette {a:04}", " ".join(z.choices(WORTE, k=8)))
                         for a in range(1, 1001)])
        con.executemany("INSERT INTO archiv_rechner VALUES (?,?)",
                        [(a, f"r{a % 4}") for a in range(1, 1001)])
        con.executemany("INSERT INTO abbild VALUES (?,1,'a.hfe',1,?)",
                        [(a, _sha(f"b{a % 950}")) for a in range(1, 1001)])
        dateien = []
        for d in range(1, 60001):
            inh = d if d <= 20000 else z.randint(1, 20000)
            name = f"{z.choice(WORTE)[:5].upper()}{d % 100:02}.{z.choice(['COM', 'TXT', 'MAC'])}"
            dateien.append((d, (d - 1) // 60 + 1, inh, name, name))
        con.executemany("INSERT INTO datei (id,archiv_id,inhalt_id,pfad,name) VALUES (?,?,?,?,?)",
                        dateien)
        con.executemany("INSERT INTO fts_name (rowid, name, ordner) VALUES (?,?,'')",
                        [(d[0], d[4]) for d in dateien])
    return db


def test_menge_jede_suchform_unter_einer_sekunde(tmp_path):
    t0 = time.perf_counter()
    db = _menge(tmp_path / "m.sqlite")
    print(f"\nAufbau {time.perf_counter() - t0:.2f} s")
    con = db.lesen()
    faelle = {
        "leer": lambda: abfrage.suche(con),
        "name lang": lambda: abfrage.suche(con, "druck", bereiche=("name",)),
        "name kurz": lambda: abfrage.suche(con, "dr", bereiche=("name",)),
        "muster": lambda: abfrage.suche(con, "*.COM"),
        "stern": lambda: abfrage.suche(con, "*"),
        "text haeufig": lambda: abfrage.suche(con, "drucker", bereiche=("text",)),
        "text zwei": lambda: abfrage.suche(con, "drucker schnittstelle", bereiche=("text",)),
        "phrase": lambda: abfrage.suche(con, '"drucker schnittstelle"', bereiche=("text",)),
        "selten": lambda: abfrage.suche(con, "kennzahl4711"),
        "kurzer anfang": lambda: abfrage.suche(con, "d"),
        "angaben": lambda: abfrage.suche(con, "system", bereiche=("angaben",)),
        "alles": lambda: abfrage.suche(con, "drucker system"),
        "ausschluss": lambda: abfrage.suche(con, "drucker -basic"),
        "nur ausschluss": lambda: abfrage.suche(con, "-basic"),
        "muster+wort": lambda: abfrage.suche(con, "*.TXT drucker"),
        "gefiltert": lambda: abfrage.suche(con, "drucker", filter={"rechner": ["r1"]},
                                           sort="-belegt", seite=2),
        "liste": lambda: abfrage.archiv_liste(con),
        "archiv": lambda: abfrage.archiv(con, 500),
        "dateien": lambda: abfrage.dateien(con, 500),
        "inhalt": lambda: abfrage.inhalt(con, _sha(5)),
        "fassungen": lambda: abfrage.fassungen(con, "DRUCK05.COM"),
        "dubletten diskette": lambda: abfrage.dubletten(con, "diskette"),
        "dubletten datei": lambda: abfrage.dubletten(con, "datei"),
        "filterwerte": lambda: abfrage.filterwerte(con),
        "pflege": lambda: abfrage.pflege(con, "unbeschriftet"),
        "zaehler": lambda: abfrage.zaehler(con),
    }
    zeiten = {}
    for name, ruf in faelle.items():
        # Rechenzeit statt Wanduhr: nebenher laufende Tests sollen das Ergebnis nicht bestimmen.
        t0 = time.process_time()
        erg = ruf()
        zeiten[name] = time.process_time() - t0
        assert erg, name
    for name, dauer in zeiten.items():
        print(f"{name:20} {dauer * 1000:7.1f} ms")
    db.schliessen()
    assert {n: d for n, d in zeiten.items() if d >= 1.0} == {}
