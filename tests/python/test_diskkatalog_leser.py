"""DiskKatalog: Archivleser, Textinhalt, Katalog (Arbeitspaket A2)."""

import os
import time
import uuid
import zipfile
from pathlib import Path

import pytest
import yaml

from diskkatalog_hilfe import baue_archiv, sha

from app.diskkatalog import archivleser, katalog, textinhalt
from app.diskkatalog.archivleser import lies_archiv, lies_eintrag
from app.diskkatalog.modelle import ArchivDefekt, KeinArchiv


def _defekt(pfad, wort=""):
    with pytest.raises(ArchivDefekt) as e:
        lies_archiv(pfad)
    assert e.value.kennung == "archiv_defekt"
    assert wort.lower() in e.value.text.lower(), e.value.text
    return e.value.text


# ─── Katalog ─────────────────────────────────────────────────────────────────

def test_aliase_und_familien():
    assert katalog.dateisystem_aufloesen("tar720") == "tar_ds80_9x512"
    assert katalog.dateisystem_aufloesen("scpx640") == "scpx_ds80_16x256_boot"
    assert katalog.format_aufloesen("cpa800") == "ds80_5x1024"
    # derselbe alte Name meint als Format und als Profil Verschiedenes
    assert katalog.format_aufloesen("udos_ds77") == "ds77_26x128"
    assert katalog.dateisystem_aufloesen("udos_ds77") == "udos_ds77_26x128"
    assert katalog.dateisystem_aufloesen("unbekannt_x") == "unbekannt_x"
    assert katalog.fs_typ("wega720") == "wega"
    assert katalog.fs_typ("tar720") == "tar"
    assert katalog.fs_typ("cpa_auto") == "cpm"
    assert katalog.fs_typ("udos1715") == "udos1715"
    assert katalog.fs_typ("gibtsnicht") == "" and katalog.fs_typ("") == ""


def test_anzeige():
    assert katalog.anzeige("cpa800") == "800K \u00b7 A5120 \u00b7 CP/A Datendiskette"
    assert katalog.anzeige("ds80_5x1024").startswith("800K")
    assert katalog.anzeige("gibtsnicht") == "gibtsnicht"


def test_ohne_katalog_bleiben_die_namen(monkeypatch):
    monkeypatch.setattr(katalog.paths, "formats_file", lambda: None)
    katalog._katalog.cache_clear()
    try:
        assert katalog.dateisystem_aufloesen("tar720") == "tar720"
        assert katalog.anzeige("tar720") == "tar720"
    finally:
        katalog._katalog.cache_clear()


# ─── Textinhalt ──────────────────────────────────────────────────────────────

def _inhalt(roh):
    return textinhalt.analysiere(roh, sha(roh))


def test_text_mit_textende_und_zeilenenden():
    roh = b"eins\r\nzwei\rdrei\n" + b"\x1a" * 100
    i = _inhalt(roh)
    assert (i.art, i.kodierung, i.text, i.text_um) == ("text", "ascii", "eins\nzwei\ndrei\n", "")
    assert i.groesse == len(roh) and i.sha256 == sha(roh)
    # Muell im letzten 128-B-Satz hinter dem Textende
    roh = (b"Hallo\r\n\x1a" + bytes(range(0x80, 0x100))).ljust(128, b"\x00")[:128]
    assert _inhalt(roh).text == "Hallo\n"


def test_wordstar_bit7():
    roh = bytearray(b"This is a WordStar file with soft marks at word ends.\x8d\n")
    for i, b in enumerate(roh):
        if roh[i + 1:i + 2] == b" " and chr(b).isalpha():
            roh[i] = b | 0x80
    i = _inhalt(bytes(roh))
    assert i.art == "text" and i.kodierung == "ascii"
    assert i.text == "This is a WordStar file with soft marks at word ends.\n"


def test_latin1_und_utf8():
    text = "Gr\u00f6\u00dfere \u00dcbung f\u00fcr den Drucker\n"
    for kod in ("latin-1", "utf-8"):
        i = _inhalt(text.encode(kod))
        assert (i.art, i.kodierung, i.text, i.text_um) == ("text", kod, text, "")


@pytest.mark.parametrize("roh", [
    b"", b"\x1a\x00\x00", bytes(range(256)) * 8, b"\xe5" * 1024, b"\x00" * 512,
    b"\xc3\x00\x01\x1a" + bytes(range(256)) * 16,
    b"\xff\xfe" + b"\x00\x01\x02" * 40, b"\xc3\xbc\x01\x02\x03\x04"])
def test_binaeres(roh):
    i = _inhalt(roh)
    assert (i.art, i.kodierung, i.text, i.text_um) == ("binaer", "", "", "")


DEUTSCH = (b"Die Ausgabe auf den Drucker\r\n===========================\r\n\r\n"
           b"Das Programm ist f}r die {ltere Fassung nicht geeignet. ]ber die\r\n"
           b"Tastatur wird der Name eingegeben, und die Gr|~e der Datei wird\r\n"
           b"gepr}ft.  [nderungen sind m|glich; \\ffnen mit dem Befehl.\r\n\x1a")


def test_umlaute_in_deutschem_text():
    i = _inhalt(DEUTSCH)
    assert i.kodierung == "iso646-de"
    assert "f}r" in i.text                       # Rohfassung bleibt
    for wort in ("f\u00fcr", "\u00e4ltere", "\u00dcber", "Gr\u00f6\u00dfe", "gepr\u00fcft",
                 "\u00c4nderungen", "m\u00f6glich", "\u00d6ffnen"):
        assert wort in i.text_um, wort
    assert textinhalt.vorschau_text(DEUTSCH) == (i.text_um, "iso646-de")


def test_klammern_und_pfade_bleiben():
    roh = (b"Das ist f}r die Datei a[i] und C:\\DOS\\SYS sowie {x} und das Ende mit\r\n"
           b"\\n nach dem Text, der nicht umgesetzt wird.\r\n")
    um = _inhalt(roh).text_um
    assert "f\u00fcr" in um
    for rest in ("a[i]", "C:\\DOS\\SYS", "{x}", "\\n "):
        assert rest in um, rest


def test_klammern_der_syntaxbeschreibungen_bleiben():
    roh = (b"Die Syntax ist [mit] und [SAY x] oder [ufn] sowie |name| in der Liste, und das ist\r\n"
           b"f}r die Ausgabe von header} sowie \\fBbold\\fR und $]cp.1 und R[+n] nicht anders.\r\n"
           b"Im Men} gibt es die \\ffnung und den Men}punkt, gro~ und da~ nicht.\r\n")
    um = _inhalt(roh).text_um
    for rest in ("[mit]", "[SAY", "[ufn]", "|name|", "header}", "\\fBbold\\fR", "$]cp.1", "R[+n]"):
        assert rest in um, rest
    for wort in ("f\u00fcr", "Men\u00fc ", "\u00d6ffnung", "Men\u00fcpunkt", "gro\u00df"):
        assert wort in um, wort


def test_tabellen_und_tilden_bleiben():
    roh = (b"Die Felder sind f}r die Ausgabe:\r\n|number|name|salary|\r\n"
           b"mit BROWSE[FIELDS<Liste>] und halt~ oder %u~ nicht.\r\n")
    um = _inhalt(roh).text_um
    for rest in ("|number|name|salary|", "BROWSE[FIELDS", "halt~", "%u~"):
        assert rest in um, rest


C_QUELLE = (b"/* Ausgabe f}r den Drucker und die Datei */\r\n#include <stdio.h>\r\n"
            b"main()\r\n{\r\n    char puf[80];\r\n    printf(\"f}r die Katz\\n\");\r\n}\r\n")
C_OHNE_KOPF = (b"/* das ist f}r die Ausgabe und nicht mehr */\r\nint f(a)\r\n{\r\n"
               b"  if (a) {\r\n    x[a] = 0;\r\n  }\r\n}\r\n")
PASCAL = (b"program test;\r\nvar a : array[1..10] of char;\r\nbegin\r\n  { das ist der Anfang }\r\n"
          b"  a[1] := 'x';\r\n  writeln('f}r die Katz')\r\nend.\r\n")
ASSEMBLER = (b"; Ausgabe f}r den Drucker und die Datei\r\nSTART:\tLD\tA,(IX+0)\r\n"
             b"\tCALL\tAUS\r\n\tJR\tSTART\r\nBDOS\tEQU\t5\r\n\tDB\t'[}]',0\r\n")
BASIC = (b"10 REM das ist f}r die Katz\r\n20 DIM A(10)\r\n30 PRINT \"und die M{use\"\r\n"
         b"40 GOTO 10\r\n")
ENGLISCH = b"Use the {braces} and [brackets] in an option | pipe; see the manual.\r\n"


@pytest.mark.parametrize("roh", [C_QUELLE, C_OHNE_KOPF, PASCAL, ASSEMBLER, BASIC, ENGLISCH])
def test_quelltext_wird_nicht_umgesetzt(roh):
    i = _inhalt(roh)
    assert i.art == "text" and i.kodierung == "ascii" and i.text_um == ""


def test_text_ist_begrenzt():
    for roh in (b"Zeile mit Text\r\n" * 100_000, ("M\u00e4dchen und Buben spielen\n").encode("latin-1") * 60_000):
        i = _inhalt(roh)
        assert i.art == "text"
        assert len(i.text.encode("utf-8")) <= textinhalt.GRENZE_TEXT


def test_vorschau_binaeres():
    text, kodierung = textinhalt.vorschau_text(b"\x00\x01AB\r\n\xff")
    assert kodierung == "" and text == "..AB\n\u00ff"
    assert textinhalt.vorschau_text(b"") == ("", "")


# ─── Archivleser ─────────────────────────────────────────────────────────────

def test_neues_archiv(tmp_path):
    z = baue_archiv(tmp_path / "a.zip", {"PIP.COM": b"\xc3\x00\x01pip", "Side0/LIES.TXT": b"Hallo\r\n"},
                    label="Grundsoftware", beilagen={"beschreibung.txt": b"x"},
                    collection={"id": "abc-1", "title": "  Titel ", "tags": ["a", "a", "b"],
                                "machines": ["A5120"], "os": "SCPX", "location": "Kasten 3",
                                "private": True, "description": "Zeile\n"},
                    provenance={"set_name": "Satz", "disk_index": 2, "hinweise": ["h"]})
    s = lies_archiv(z)
    assert (s.kennung, s.kennung_abgeleitet, s.anzeige, s.titel) == ("abc-1", False, "Titel", "Titel")
    assert s.schlagworte == ["a", "b"] and s.rechner == ["A5120"] and s.privat
    assert (s.betriebssystem, s.ort, s.beschreibung) == ("SCPX", "Kasten 3", "Zeile\n")
    assert s.erstellt == "2026-10-02T13:11:02Z"
    assert (s.format, s.dateisystem, s.fs_typ, s.hat_disk) == ("ds80_5x1024", "cpa_auto", "cpm", True)
    assert (s.gesamt, s.belegt, s.frei) == (794624, 479232, 315392)
    assert s.herkunft == {"set_name": "Satz", "disk_index": 2, "hinweise": ["h"]}
    assert s.verzeichnis_pfad == "Grundsoftware.txt" and s.quelle == "quelle.img"
    assert [(a.nr, a.pfad, a.sha256) for a in s.abbilder] == [
        (1, "Grundsoftware.hfe", sha(b"HXCPICFE-test"))]
    assert [(d.ordner, d.name, d.pfad) for d in s.dateien] == [
        ("", "PIP.COM", "dateien/PIP.COM"), ("Side0", "LIES.TXT", "dateien/Side0/LIES.TXT")]
    assert s.inhalte[sha(b"Hallo\r\n")].text == "Hallo\n"
    assert len(s.inhalt_sha256) == 64


def test_altes_archiv_ohne_disk(tmp_path):
    z = baue_archiv(tmp_path / "alt.zip", disk=None, txt_format="cpa800", txt_fs="tar720")
    s = lies_archiv(z)
    assert not s.hat_disk
    assert (s.format, s.dateisystem, s.fs_typ) == ("ds80_5x1024", "tar_ds80_9x512", "tar")
    assert (s.belegt, s.frei, s.gesamt) == (468 * 1024, 308 * 1024, 776 * 1024)
    assert s.kennung_abgeleitet and s.anzeige == "alt"


@pytest.mark.parametrize("kopf,fmt", [
    ("Format        k5601_9x512\nDateisystem   \nMedium        Geometrie k5601_9x512 erkannt, "
     "aber kein Dateisystem darauf\n", "ds80_9x512"),
    ("Format        \nDateisystem   \nMedium        kein Katalogeintrag passt\n", "")])
def test_altes_archiv_ohne_dateisystem(tmp_path, kopf, fmt):
    z = baue_archiv(tmp_path / "a.zip", disk=None)
    text = f"Titel\n{'=' * 70}\n\n{kopf}Archiviert    2026-10-17 22:57\n".encode()
    neu = _umschreiben(z, {"a.txt": text},
                       lambda d: d["catalogue"].update(size=len(text), sha256=sha(text)))
    s = lies_archiv(neu)
    assert (s.format, s.dateisystem, s.fs_typ) == (fmt, "", "")
    assert s.belegt is None and s.gesamt is None


def test_kennungen_und_anzeige(tmp_path):
    ns = archivleser.NAMENSRAUM
    s = lies_archiv(baue_archiv(tmp_path / "a.zip", label="Beschr"))
    assert s.kennung == str(uuid.uuid5(ns, "abbild:" + sha(b"HXCPICFE-test")))
    assert s.anzeige == "Beschr"
    ohne = lies_archiv(baue_archiv(tmp_path / "b.zip", abbild=None,
                                   provenance={"web_label": "Etikett\nzwei"}))
    assert ohne.kennung == str(uuid.uuid5(ns, "inhalt:" + ohne.inhalt_sha256))
    assert ohne.anzeige == "Etikett zwei"
    leer_pfad = baue_archiv(tmp_path / "c.zip", {}, abbild=None,
                            provenance={"set_name": "WEGA", "disk_index": 3})
    leer = lies_archiv(leer_pfad)
    assert leer.inhalt_sha256 == "" and leer.anzeige == "WEGA (Diskette 3)"
    assert leer.kennung == str(uuid.uuid5(ns, "zip:" + sha(leer_pfad.read_bytes())))


def test_tar_satz_in_stromreihenfolge(tmp_path):
    teile = {"abbilder/b.hfe": b"zwei", "abbilder/a.hfe": b"eins"}

    def satz(d):
        d["tar_satz"] = {"images": [
            {"index": i, "path": p, "size": len(teile[p]), "sha256": sha(teile[p])}
            for i, p in ((2, "abbilder/b.hfe"), (1, "abbilder/a.hfe"))]}

    z = baue_archiv(tmp_path / "s.zip", abbild=None, beilagen=teile,
                    aendern=lambda d: (satz(d), d.update(attachments=[])))
    s = lies_archiv(z)
    assert [a.pfad for a in s.abbilder] == ["abbilder/a.hfe", "abbilder/b.hfe"]
    assert s.kennung == str(uuid.uuid5(archivleser.NAMENSRAUM,
                                       f"satz:{sha(b'eins')},{sha(b'zwei')}"))


def test_beschaedigte_dateien_ohne_fingerabdruck(tmp_path):
    z = baue_archiv(tmp_path / "a.zip", {"3_X.COM": b"x"},
                    files_extra={"3_X.COM": {"damaged": True, "disk_name": "3:X.COM"}})
    s = lies_archiv(z)
    assert s.inhalt_sha256 == ""
    assert s.dateien[0].beschaedigt and s.dateien[0].disk_name == "3:X.COM"


def test_gleicher_inhalt_gleicher_fingerabdruck(tmp_path):
    a = lies_archiv(baue_archiv(tmp_path / "a.zip", abbild=b"1"))
    b = lies_archiv(baue_archiv(tmp_path / "b.zip", abbild=b"2"))
    assert a.inhalt_sha256 == b.inhalt_sha256 and a.kennung != b.kennung


def test_bekannt_und_ohne_volltext(tmp_path):
    z = baue_archiv(tmp_path / "a.zip", {"A.TXT": b"Text A\r\n", "B.TXT": b"Text B\r\n"})
    s = lies_archiv(z, bekannt={sha(b"Text A\r\n")})
    assert list(s.inhalte) == [sha(b"Text B\r\n")] and len(s.dateien) == 2
    ohne = lies_archiv(z, mit_text=False).inhalte[sha(b"Text B\r\n")]
    assert (ohne.art, ohne.kodierung, ohne.text, ohne.groesse) == ("text", "ascii", "", 8)


FILEINFO = (b"# Kopf\nfs=udos\nname=A\ntyp=P\neig=WE\nstart=4000\nerst=791019\ngeaend=V_4.3\n")
UDOS_BLATT = (b"# Kopf\nA typ=B eig=- erst=1 geaend=2\nB typ=P1 eig=S erst=890530 geaend=-\n")
CPM_BLATT = b"# Kopf\n3_X.COM name=3:X.COM attr=RS\nY.COM name=Y.COM attr=-\n"


def test_dateiangaben_aus_allen_drei_quellen(tmp_path):
    dateien = {"Side0/A": b"a", "Side0/B": b"b", "3_X.COM": b"x", "Y.COM": b"y",
               "bin/ls": b"l", "OHNE": b"o"}
    z = baue_archiv(tmp_path / "a.zip", dateien,
                    files_extra={"bin/ls": {"unix": {"mode": "0100751", "uid": 0, "gid": 0,
                                                     "mtime": 559390593}}},
                    beilagen={"dateien/Side0/A.fileinfo": FILEINFO,
                              "dateien/Side0/udos-dateiangaben.txt": UDOS_BLATT,
                              "dateien/cpm-dateiangaben.txt": CPM_BLATT})
    s = lies_archiv(z)
    a = {f.name: (f.typ, f.attribute, f.datum) for f in s.dateien}
    assert a["A"] == ("P", "WE", "V 4.3")          # .fileinfo vor Sammelbeiblatt
    assert a["B"] == ("P1", "S", "890530")
    assert a["3_X.COM"] == ("", "RS", "")
    assert a["Y.COM"] == ("", "", "")
    assert a["ls"] == ("-", "0100751", "1987-09-23T10:16:33Z")
    assert a["OHNE"] == ("", "", "")
    assert len(s.dateien) == 6                     # Beiblaetter sind keine Dateien


# ─── Fehlerfaelle ────────────────────────────────────────────────────────────

def _umschreiben(quelle, ersetzen=None, aendern=None, weg=()):
    """Kopie der .zip mit ersetzten/entfernten Eintraegen und geaendertem Verzeichnis."""
    ziel = quelle.with_name("neu_" + quelle.name)
    with zipfile.ZipFile(quelle) as a, zipfile.ZipFile(ziel, "w", zipfile.ZIP_DEFLATED) as b:
        inhalt = {n: a.read(n) for n in a.namelist() if n not in weg}
        inhalt.update(ersetzen or {})
        if aendern:
            d = yaml.safe_load(inhalt["diskarchive.yaml"])
            aendern(d)
            inhalt["diskarchive.yaml"] = yaml.safe_dump(d).encode()
        for n, x in inhalt.items():
            b.writestr(n, x)
    return ziel


def test_kein_archiv(tmp_path):
    z = tmp_path / "x.zip"
    with zipfile.ZipFile(z, "w") as f:
        f.writestr("../boese", b"x")
    with pytest.raises(KeinArchiv) as e:
        lies_archiv(z)
    assert e.value.kennung == "kein_archiv"


def test_kein_zip_abgeschnitten_fehlt(tmp_path):
    z = tmp_path / "x.zip"
    z.write_bytes(b"das ist kein ZIP")
    _defekt(z, "zip")
    gut = baue_archiv(tmp_path / "a.zip")
    z.write_bytes(gut.read_bytes()[:-40])
    _defekt(z)
    _defekt(tmp_path / "gibtsnicht.zip", "nicht lesbar")


def test_falsche_pruefsumme_und_groesse(tmp_path):
    gut = baue_archiv(tmp_path / "a.zip", beilagen={"b.txt": b"1"})
    _defekt(_umschreiben(gut, {"dateien/PIP.COM": b"anders!"}), "Pruefsumme")
    _defekt(_umschreiben(gut, {"a.hfe": b"anders"}), "Pruefsumme")
    _defekt(_umschreiben(gut, {"a.txt": b"anders"}), "Pruefsumme")
    _defekt(_umschreiben(gut, {"b.txt": b"2"}), "Pruefsumme")
    _defekt(_umschreiben(gut, aendern=lambda d: d["image"].update(size=1)), "Groesse")


def test_kaputte_crc(tmp_path):
    gut = baue_archiv(tmp_path / "a.zip")
    with zipfile.ZipFile(gut) as a:
        i = a.getinfo("dateien/PIP.COM")
    roh = bytearray(gut.read_bytes())
    roh[i.header_offset + 30 + len(i.filename)] ^= 0x55
    gut.write_bytes(bytes(roh))
    _defekt(gut)


def test_fehlender_eintrag_und_pfade(tmp_path):
    gut = baue_archiv(tmp_path / "a.zip")
    _defekt(_umschreiben(gut, weg=("dateien/PIP.COM",)), "fehlt")
    for boese in ("../x", "/etc/passwd", "a\\..\\b", "C:/x", "dateien/../../x"):
        _defekt(_umschreiben(gut, {boese: b"x"}), "Pfad")
        _defekt(_umschreiben(gut, aendern=lambda d, p=boese: d["files"][0].update(path=p)))


def test_grenzen(tmp_path, monkeypatch):
    gut = baue_archiv(tmp_path / "a.zip", {"A": b"\0" * 100_000})
    with monkeypatch.context() as m:
        m.setattr(archivleser, "GRENZE_ENTPACKT", 50_000)
        _defekt(gut, "gross")
    with monkeypatch.context() as m:
        m.setattr(archivleser, "GRENZE_EINTRAEGE", 2)
        _defekt(gut, "Eintraege")
    with monkeypatch.context() as m:
        m.setattr(archivleser, "GRENZE_VERZEICHNIS", 10)
        _defekt(gut, "gross")
    lies_archiv(gut)


def test_grenze_gilt_beim_lesen(tmp_path, monkeypatch):
    """Die Groessenangabe im ZIP-Verzeichnis luegt: gezaehlt wird, was herauskommt."""
    gut = baue_archiv(tmp_path / "a.zip", {"A": b"\0" * 100_000})

    class Fluss:
        def __enter__(self):
            return self

        def __exit__(self, *a):
            return False

        def read(self, n):
            return b"\0" * n            # endlos

    monkeypatch.setattr(zipfile.ZipFile, "open", lambda self, i, *a, **k: Fluss())
    monkeypatch.setattr(archivleser, "GRENZE_ENTPACKT", 1 << 20)
    _defekt(gut, "Entpackgrenze")


def test_bzip2_wird_abgelehnt(tmp_path):
    z = tmp_path / "a.zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_BZIP2) as f:
        f.writestr("diskarchive.yaml", "diskarchive: 1\n")
    _defekt(z, "Packverfahren")


@pytest.mark.parametrize("aendern", [
    lambda d: d.update(files="nein"),
    lambda d: d.update(files=[5]),
    lambda d: d.update(label=["x"]),
    lambda d: d.update(diskarchive="1"),
    lambda d: d.pop("diskarchive"),
    lambda d: d.update(collection=[1]),
    lambda d: d.update(collection={"tags": "wort"}),
    lambda d: d.update(collection={"private": "ja"}),
    lambda d: d.update(collection={"title": {"a": 1}}),
    lambda d: d.update(provenance="x"),
    lambda d: d.update(image="x"),
    lambda d: d.update(disk={"volumes": [{"total": "viel"}]}),
    lambda d: d.update(attachments={"a": 1}),
    lambda d: d.update(tar_satz={"images": [{"index": "a"}]}),
    lambda d: d["files"][0].update(sha256=12),
    lambda d: d["files"][0].update(unix=[1]),
    lambda d: d["files"][0].update(damaged="ja"),
])
def test_falsche_typen(tmp_path, aendern):
    _defekt(_umschreiben(baue_archiv(tmp_path / "a.zip"), aendern=aendern))


@pytest.mark.parametrize("yaml_text", [
    b"- eins\n", b"diskarchive: [\n", b"\xff\xfe\x00", b"diskarchive: 1\ncreated: 2026-13-45\n",
    b"a: &a [x, x]\nb: [" + b"*a, " * 40 + b"]\ndiskarchive: 1\n",
    b"a: &a {k: 1}\nb: &b {<<: [" + b"*a, " * 40 + b"*a]}\ndiskarchive: 1\n",
    b"a: &a [*a]\ndiskarchive: 1\n",
    b"diskarchive: 1\nx: " + b"[" * 100_000 + b"]" * 100_000 + b"\n",
    b"diskarchive: 1\nprovenance: {<<: 5}\n", b"? [1, 2]\n: 3\n",
])
def test_boeses_yaml(tmp_path, yaml_text):
    z = tmp_path / "a.zip"
    with zipfile.ZipFile(z, "w") as f:
        f.writestr("diskarchive.yaml", yaml_text)
    t0 = time.monotonic()
    _defekt(z)
    assert time.monotonic() - t0 < 5


def test_neuere_fassung(tmp_path):
    z = _umschreiben(baue_archiv(tmp_path / "a.zip"),
                     aendern=lambda d: d.update(diskarchive=2))
    assert "neueren Fassung 2" in _defekt(z)


def test_ohne_csafeloader(tmp_path, monkeypatch):
    monkeypatch.setattr(archivleser, "_YAML", yaml.SafeLoader)
    assert lies_archiv(baue_archiv(tmp_path / "a.zip")).dateien


def test_lies_eintrag(tmp_path):
    z = baue_archiv(tmp_path / "a.zip", {"A": b"abc" * 100})
    assert lies_eintrag(z, "dateien/A", sha(b"abc" * 100)) == b"abc" * 100
    for args in (("dateien/A", "0" * 64), ("fehlt", None), ("../x", None)):
        with pytest.raises(ArchivDefekt):
            lies_eintrag(z, *args)
    with pytest.raises(ArchivDefekt):
        lies_eintrag(z, "dateien/A", grenze=10)
    with pytest.raises(ArchivDefekt):
        lies_eintrag(tmp_path / "fehlt.zip", "a")


# ─── Echter Bestand (nur lesen) ──────────────────────────────────────────────

@pytest.mark.skipif(not os.environ.get("DISKKATALOG_BESTAND"),
                    reason="DISKKATALOG_BESTAND nicht gesetzt")
def test_echter_bestand():
    ordner = [Path(p) for p in os.environ["DISKKATALOG_BESTAND"].split(os.pathsep) if p]
    pfade = sorted(p for o in ordner for p in o.rglob("*.zip"))
    assert pfade
    fehler = []
    for p in pfade:
        try:
            satz = lies_archiv(p)
        except KeinArchiv:
            continue
        except ArchivDefekt as e:
            fehler.append(f"{p}: {e.text}")
            continue
        assert satz.anzeige and satz.kennung
    assert not fehler, "\n".join(fehler)
