"""Textschicht im PDF des Druckers (Entwurf 49 §16): der gedruckte Text liegt unsichtbar ueber dem Bild, markier- und
kopierbar, das PDF ist getaggt (Vorleseprogramme).  Der Text kommt aus dem Kern (``printer_text``: Zugriffe der Firmware auf
den Zeichengenerator), nicht aus einer Erkennung im Raster.

Gelesen wird mit QtPdf (``QPdfDocument.getAllText``) - dieselbe Bibliothek, die auch die Oberflaeche hat, kein pdftotext noetig.
"""

import os
import sys
from pathlib import Path

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
QtPdf = pytest.importorskip("PySide6.QtPdf")
from PySide6.QtWidgets import QApplication  # noqa: E402

from conftest import requires_core  # noqa: E402

WURZEL = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(WURZEL))
from app.printertool import ausgabe, pdf_raster, typen  # noqa: E402


@pytest.fixture(scope="module")
def app():
    return QApplication.instance() or QApplication([])


def pdf_text(pfad) -> list:
    doc = QtPdf.QPdfDocument()
    assert doc.load(str(pfad)) == QtPdf.QPdfDocument.Error.None_
    return [doc.getAllText(i).text() for i in range(doc.pageCount())]


def test_textschicht_mit_umlauten_und_kyrillisch_ist_lesbar_und_getaggt(app, tmp_path):
    seite = pdf_raster.Seite(595, 842, texte=[(36, 36, 300, 9, "Grüße aus §1: ÄÖÜ äöü ß"),
                                              (36, 60, 200, 9, "ЮАБЦ Привет"),
                                              (36, 84, 100, 9, "  (eingerückt)")])
    pfad = tmp_path / "t.pdf"
    pdf_raster.schreiben(str(pfad), [seite], "Probe")
    text = pdf_text(pfad)[0]
    assert "Grüße aus §1: ÄÖÜ äöü ß" in text
    assert "ЮАБЦ" in text
    assert "(eingerückt)" in text
    roh = pfad.read_bytes()
    for merkmal in (b"/StructTreeRoot", b"/MarkInfo << /Marked true >>", b"/ToUnicode", b"/Lang (de-DE)", b"/S /P",
                    b"/StructParents 0"):
        assert merkmal in roh, merkmal
    assert b"/Artifact" not in roh                   # ohne Bild und Leselinien kein Artefakt


def test_bild_und_leselinien_sind_artefakte_der_text_liegt_darueber(app, tmp_path):
    seite = pdf_raster.Seite(100, 100, 8, 8, bytes([0xFF] * 8), [(0, 10, 100, 12)], texte=[(5, 5, 50, 9, "OBEN")])
    pfad = tmp_path / "a.pdf"
    pdf_raster.schreiben(str(pfad), [seite])
    import re
    import zlib
    inhalt = b""
    for m in re.finditer(rb"stream\n(.*?)\nendstream", pfad.read_bytes(), re.S):
        try:
            inhalt += zlib.decompress(m.group(1))
        except zlib.error:
            pass
    assert inhalt.count(b"/Artifact BMC") == 2           # Leselinien und Bild: kein Inhalt fuers Vorlesen
    assert inhalt.index(b"/Im0 Do") < inhalt.index(b"/MCID 0")   # Text ueber dem Bild
    assert pdf_text(pfad)[0].strip() == "OBEN"


def _kopie(text, luecken=False):
    k = ausgabe.BlattKopie(4000, 400, bytes(500 * 400), 200, 144, 2, 1, 2)
    k.text, k.text_luecken = text, luecken
    return k


def test_textzeilen_ordnet_nach_hoehe_und_x_und_laesst_ueberdrucktes_weg():
    k = _kopie([(100, 10, 200, 28, "Zeile"), (300, 10, 400, 28, " zwei"),      # zwei Stuecke einer Zeile
                (100, 50, 200, 68, "Fett"), (101, 50, 201, 68, "Fett"),          # Fettdruck: zweimal dieselbe Stelle
                (100, 90, 120, 108, "B"), (80, 90, 100, 108, "A")])              # rueckwaerts gelesen: nach x ordnen
    z = ausgabe.textzeilen(k, 0, 400)
    assert [t for *_, t in z] == ["Zeile zwei", "Fett", "AB"]
    assert z[0][:4] == (100, 10, 400, 28)


def test_textzeilen_ergaenzt_beim_sd1157_ein_nicht_gelesenes_leerzeichen():
    stuecke = [(1340, 10, 1354, 28, "X"), (1360, 10, 1374, 28, "Y"), (1380, 10, 1394, 28, "Z"),
               (1420, 10, 1434, 28, "0"), (1440, 10, 1454, 28, "1")]
    assert ausgabe.textzeilen(_kopie(stuecke, True), 0, 400)[0][4] == "XYZ 01"
    assert ausgabe.textzeilen(_kopie(stuecke, False), 0, 400)[0][4] == "XYZ01"   # andere Abzuege: Lage zu ungenau dafuer


def test_textzeilen_nur_aus_der_seite():
    k = _kopie([(0, 10, 50, 28, "eins"), (0, 210, 50, 228, "zwei")])
    assert [t for *_, t in ausgabe.textzeilen(k, 200, 400)] == ["zwei"]


@requires_core
@pytest.mark.parametrize("geraet, interface", [("sd1157", "ifss"), ("k6313", "v24"), ("k6311", "v24"), ("k6316", "v24")])
def test_gedruckter_text_steht_im_pdf(app, tmp_path, geraet, interface):
    """Ende zu Ende: Text an den Drucker, Blatt als PDF, Text aus dem PDF = gesendeter Text (je Familie)."""
    sys.path.insert(0, str(WURZEL / "tools" / "drucker"))
    import druckprobe
    zeilen = ["Zeile eins: ABC xyz 0123", "Zweite Zeile (rueckwaerts?) - 4567", "Ende."]
    datei = tmp_path / "in.txt"
    datei.write_bytes(("\r\n".join(zeilen) + "\r\n").encode("ascii"))
    gefangen = {}
    alt = druckprobe.blatt_png
    druckprobe.blatt_png = lambda emu, pfad: gefangen.setdefault("emu", emu)
    try:
        druckprobe.main([str(datei), "--geraet", geraet, "--interface", interface, "--transport", "telnet", "-q",
                         "--frist", "200", "--nachlauf", "40", "--png", "x"])   # K6316: druckt kurzen Text erst spaet
    finally:
        druckprobe.blatt_png = alt
    emu = gefangen["emu"]
    b, h = emu.printer_sheet_size()
    xdpi, ydpi, *_ = emu.printer_geometry()
    pw, ph, t = emu.printer_dot()[:3]
    k = ausgabe.BlattKopie(b, h, bytes(emu.printer_sheet_rows(0, h)), xdpi, ydpi, pw, ph, t)
    k.text, k.text_luecken = emu.printer_text(), geraet == "sd1157"
    pfad = tmp_path / "blatt.pdf"
    ausgabe.pdf_speichern(str(pfad), k, typen.geraet(geraet).papier, "", False)
    gelesen = [z.strip() for z in pdf_text(pfad)[0].splitlines() if z.strip()]
    assert gelesen == zeilen


def test_blatt_text_mit_einzug_und_leerzeilen():
    k = _kopie([(100, 10, 200, 28, "Kopf"), (140, 46, 240, 64, "eingerueckt"),     # Zeilenschritt 36 px
                (100, 154, 200, 172, "nach zwei Leerzeilen"), (100, 2000, 200, 2018, "Seite 2")])
    k.text = [(x0, y0, x0 + 20 * (len(t) - 1) + 14, y1, t) for x0, y0, _, y1, t in k.text]   # Schritt 20 px
    assert ausgabe.blatt_text(k) == "Kopf\n  eingerueckt\n\n\nnach zwei Leerzeilen\n\n\nSeite 2\n"
    assert ausgabe.blatt_text(_kopie([])) == ""



def test_jede_zeile_traegt_ihren_text_als_actualtext(app, tmp_path):
    """Mehrere Leerzeichen (Tabellen) und der Einzug ueberleben das Kopieren nur ueber /ActualText; ohne sie setzen
    Betrachter die Woerter aus den Glyphenlagen neu zusammen (Poppler: Spaltenbruch, pdfium: ein Leerzeichen)."""
    import re
    import zlib
    zeile = "  K5601         80       2"
    pdf_raster.schreiben(str(tmp_path / "t.pdf"), [pdf_raster.Seite(595, 842, texte=[(36, 36, 300, 9, zeile)])])
    inhalt = b"".join(zlib.decompress(m.group(1)) for m in
                      re.finditer(rb"stream\n(.*?)\nendstream", (tmp_path / "t.pdf").read_bytes(), re.S)
                      if m.group(1)[:1] == b"x")
    erwartet = b"/ActualText <FEFF" + zeile.encode("utf-16-be").hex().upper().encode() + b">"
    assert erwartet in inhalt


def test_einzug_kommt_vom_ersten_anschlag_nicht_von_gelesenen_leerzeichen():
    """Der K6313 liest fuehrende Leerzeichen mal mit, mal nicht; x0 ist immer der erste Anschlag - der Einzug richtet
    sich nur nach ihm (sonst stehen die Zeilen einer Tabelle verschieden weit eingerueckt)."""
    k = _kopie([(100, 10, 100 + 20 * 4 + 14, 28, "Kopf"),
                (140, 46, 140 + 20 * 2 + 14, 64, "  Typ"),       # Leerzeichen mitgelesen
                (140, 82, 140 + 20 * 4 + 14, 100, "K560")])       # nicht mitgelesen
    assert ausgabe.blatt_text(k) == "Kopf\n  Typ\n  K560\n"
