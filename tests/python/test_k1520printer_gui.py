"""Die Oberflaeche von K1520 Printer (``app/printertool/``, Entwurf 49 WP5) - headless (offscreen).

Geprueft wird die Verdrahtung UND das Ergebnis: der Selbsttest ueber die Tasten druckt Punkte ins
Blatt-Widget (gleich dem Blatt im Kern), der Kopfmarker bewegt sich, Lampen folgen dem Kern,
die gesperrten Typen sind nicht waehlbar, das PDF enthaelt die Punkte an den richtigen Stellen
(das PDF wird zurueck in ein Bild gerechnet), der Druckdialog laeuft mit Ersatz, ein Telnet-Rechner
druckt Text ueber die serielle Schnittstelle, und die Kuerzeltabelle des Handbuchs stimmt in beiden
Richtungen.
"""

import socket
import time
from pathlib import Path

import pytest

PySide6 = pytest.importorskip("PySide6")

from PySide6.QtCore import Qt                                          # noqa: E402
from PySide6.QtGui import QAction                                      # noqa: E402
from PySide6.QtWidgets import QMessageBox                              # noqa: E402

from app.core_binding import k1520 as K                                # noqa: E402
from app.printertool import aktionen, ausgabe, konfig, typen           # noqa: E402

BLOCK = 20000          # Takte je Rechenschritt der Tests


# ─── Hilfen ──────────────────────────────────────────────────────────────────

@pytest.fixture
def fenster(qapp, tmp_path):
    """Fenster ohne Auslieferungsvorgabe (die startet einen Server auf Port 5000) und ohne Takt:
    der Test faehrt den Kern selbst (``lauf``) und zieht die Oberflaeche nach (``aktualisieren``)."""
    from app.printertool.fenster import PrinterWindow
    f = PrinterWindow(konfig_daten={}, konfig_pfad=str(tmp_path / "k1520printer.yaml"), autostart=False)
    f.resize(1200, 700)
    f.show()
    yield f
    f.takt.beenden()
    f.close()


def lauf(f, bloecke, schritt=BLOCK, aktualisieren_jeden=1, beobachter=None):
    for i in range(bloecke):
        f.emu.run(schritt)
        if beobachter:
            beobachter()
        if i % aktualisieren_jeden == 0:
            f.aktualisieren()
    f.aktualisieren()


def selbsttest(f):
    """ONLINE aus, Neustart, Grundstellung abwarten, TEST halten, Selbsttest drucken lassen."""
    f.bedienfeld.knopf("online").click()
    f.act_reset.trigger()
    f.takt.stop()                                   # der Neustart startet den Takt: der Test fuehrt selbst
    lauf(f, 250, aktualisieren_jeden=25)
    f.bedienfeld.knopf("test").pressed.emit()
    lauf(f, 500, aktualisieren_jeden=5)
    f.bedienfeld.knopf("test").released.emit()


def waehle(f, geraet, interface=None):
    """Grundgeraet und (falls verlangt) Interface-Kassette ueber die Auswahlfelder waehlen (Rueckfrage: der Test stellt Ja ein)."""
    e = f.einst_drucker
    if f._geraet != geraet:
        e.geraet.setCurrentIndex(e.geraet.findData(geraet))
    if interface is not None and f._interface != interface:
        e.interface.setCurrentIndex(e.interface.findData(interface))
    f.takt.stop()


def kern_blatt(emu):
    breite, hoehe = emu.printer_sheet_size()
    return breite, hoehe, emu.printer_sheet_rows(0, hoehe)


# ─── Aufbau ──────────────────────────────────────────────────────────────────

def test_fenster_hat_blatt_bedienfeld_einstellungen_und_schnittstellen(fenster):
    assert fenster.windowTitle() == "Drucker SD 1157/264 (IFSS)"
    assert fenster.centralWidget() is fenster.ansicht
    assert fenster.blatt.blatt_breite() == 3000
    b = fenster.bedienfeld
    assert [t.name for t in b.beschreibung.tasten] == ["online", "pv1", "pv2", "test", "kopf", "lpi6", "papier"]
    assert set(b._lampen) == {"Netz", "ONLINE", "FEHLER"}
    assert [x.info.name for x in fenster.seriell.bloecke()] == ["IFSS"]          # EINE Schnittstelle je Variante
    assert not [a for a in fenster.menuBar().findChildren(QAction) if a.text() in ("&ONLINE", "&TEST (Selbsttest)")]
    assert not hasattr(fenster, "act_online") and not hasattr(fenster, "act_pv1") and not hasattr(fenster, "act_test")
    assert [fenster.reiter.tabText(i) for i in range(3)] == ["Drucker", "DIL-Schalter", "Schnittstellen"]
    assert not fenster.reiter.isTabVisible(1)        # SD 1157: keine DIL-Schalter
    # alle Tasten und Schalter sind Kern-Elemente: die rastenden zeigen den Kernzustand
    assert b.knopf("online").isChecked() and b.knopf("lpi6").isChecked() and b.knopf("papier").isChecked()
    assert not b.knopf("kopf").isChecked()


def test_der_kern_ist_ein_eigener_faden_und_die_oberflaeche_laeuft_ihn_mit(qapp, tmp_path):
    """Mit Takt: Maschine rechnet im eigenen Faden (Tempo unbegrenzt), der Selbsttest druckt ins Widget."""
    from app.printertool.fenster import PrinterWindow
    f = PrinterWindow(konfig_daten={"general": {"speed": 0.0}, "printer": {"online": False}},
                      konfig_pfad=str(tmp_path / "c.yaml"))
    try:
        assert f.takt.isActive()
        # online=False aus der Konfiguration: der Drucker startet offline (Lampe bleibt dunkel)
        t0 = time.monotonic()
        while time.monotonic() - t0 < 1.5:                   # Grundstellung (~9 Mio. Takte)
            qapp.processEvents()
            time.sleep(0.01)
        assert f.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 0
        f.bedienfeld.knopf("test").pressed.emit()
        t0 = time.monotonic()
        while time.monotonic() - t0 < 30 and f.blatt.punkte_zaehlen() < 1000:
            qapp.processEvents()
            time.sleep(0.01)
        f.bedienfeld.knopf("test").released.emit()
        assert f.blatt.punkte_zaehlen() >= 1000
    finally:
        f.close()


# ─── Selbsttest: Blatt, Kopf, Lampen ────────────────────────────────────────

def test_selbsttest_ueber_die_tasten_druckt_ins_blatt_der_kopfmarker_faehrt_und_das_blatt_waechst(fenster):
    xs, hoehen, lampen = set(), [], []

    def beobachte():
        fenster.aktualisieren()
        xs.add(fenster.blatt.kopf()[0])
        hoehen.append(fenster.blatt.blatt_hoehe())
        lampen.append(fenster.bedienfeld.lampe("ONLINE").an())

    fenster.bedienfeld.knopf("online").click()
    fenster.act_reset.trigger()
    fenster.takt.stop()
    lauf(fenster, 250, aktualisieren_jeden=25)
    h0 = fenster.blatt.blatt_hoehe()
    assert fenster.blatt.punkte_zaehlen() == 0
    fenster.bedienfeld.knopf("test").pressed.emit()
    lauf(fenster, 500, beobachter=beobachte)
    fenster.bedienfeld.knopf("test").released.emit()

    # Punkte im Widget: gleich dem Blatt im Kern (die Teil-Abfrage ab Kopfzeile verliert nichts)
    breite, hoehe, kern = kern_blatt(fenster.emu)
    assert hoehe > h0 + 50
    k = fenster.blatt.kopie()
    assert (k.breite, k.hoehe) == (breite, hoehe)
    assert k.daten == kern
    assert fenster.blatt.punkte_zaehlen() == sum(bin(b).count("1") for b in kern) > 5000
    # Blatt waechst monoton, der Kopfmarker faehrt ueber die Breite des Blatts
    assert hoehen == sorted(hoehen) and hoehen[-1] > hoehen[0]
    assert max(xs) - min(xs) > 1000
    # Lampen: offline gestartet -> ONLINE-Lampe aus, FEHLER aus, Netz an
    assert not any(lampen)
    assert fenster.bedienfeld.lampe("Netz").an() and not fenster.bedienfeld.lampe("FEHLER").an()
    assert "offline" in fenster.st_zustand.text.text()


def test_blatt_folgen_haelt_die_kopfzeile_im_bild_und_rollen_beendet_das_folgen(fenster):
    b = fenster.blatt
    b.set_zoom(3.0)                       # so gross, dass der Selbsttest (222 Zeilen) die Ansicht ueberragt
    oys = []
    fenster.bedienfeld.knopf("online").click()
    fenster.act_reset.trigger()
    fenster.takt.stop()
    lauf(fenster, 250, aktualisieren_jeden=25)
    fenster.bedienfeld.knopf("test").pressed.emit()
    lauf(fenster, 500, beobachter=lambda: (fenster.aktualisieren(), oys.append(b.ansicht_ursprung()[1])))
    fenster.bedienfeld.knopf("test").released.emit()
    assert b.folgen() and fenster.act_folgen.isChecked()
    _, sh = b.ansicht_masse()
    ox, oy = b.ansicht_ursprung()
    assert oy <= b.kopf()[1] <= oy + sh                       # Kopfzeile im Bild
    # das Blatt hat sich waehrend des Drucks nach oben geschoben: der Ausschnitt wandert nur nach unten
    assert oy > 0 and oys == sorted(oys) and oys[-1] > oys[0]
    # Von Hand rollen beendet "Blatt folgen"
    fenster.ansicht.vbar.setValue(0)
    assert not fenster.act_folgen.isChecked() and not b.folgen()
    assert b.ansicht_ursprung()[1] == 0
    fenster.act_folgen.setChecked(True)
    assert b.ansicht_ursprung()[1] > 0
    # Folgen = Kopfzeile unten im Bild, die Zeilen darueber sind zu sehen
    _, sh = b.ansicht_masse()
    assert b.kopf()[1] - b.ansicht_ursprung()[1] > 0.7 * sh
    # Bis ans Ende rollen schaltet "Blatt folgen" wieder ein
    fenster.ansicht.vbar.setValue(0)
    assert not b.folgen()
    fenster.ansicht.vbar.setValue(fenster.ansicht.vbar.maximum())
    assert b.folgen() and fenster.act_folgen.isChecked()
    assert abs(b.ansicht_ursprung()[1] - b.ende_oy()) < 1e-6


def test_lampen_folgen_dem_kern_fehlerlampe_und_netz_aus(fenster):
    lauf(fenster, 250, aktualisieren_jeden=50)
    assert fenster.bedienfeld.lampe("ONLINE").an() and fenster.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1
    assert fenster.st_zustand.text.text() == "online"
    fenster.emu.nmi()                                          # Farbbandhavarie
    lauf(fenster, 5)
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_FEHLER) == 1
    assert fenster.bedienfeld.lampe("FEHLER").an() and "FEHLER" in fenster.st_zustand.text.text()
    # Netz aus: Lampen dunkel, Takt steht, Tasten gesperrt, Blatt bleibt
    punkte = fenster.blatt.punkte_zaehlen()
    fenster.act_power.setChecked(False)
    assert not fenster.takt.isActive() and not fenster.bedienfeld.netz_an()
    assert not any(l.an() for l in fenster.bedienfeld._lampen.values())
    assert not fenster.bedienfeld.knopf("test").isEnabled()
    assert fenster.st_zustand.text.text() == "Netz aus" and fenster.blatt.punkte_zaehlen() == punkte
    # Netz ein: Neustart, Lampen kommen wieder
    fenster.act_power.setChecked(True)
    fenster.takt.stop()
    lauf(fenster, 250, aktualisieren_jeden=50)
    assert fenster.bedienfeld.lampe("Netz").an() and fenster.bedienfeld.lampe("ONLINE").an()


def test_online_ohne_neustart_zeigt_den_hinweis_zu_test(fenster):
    lauf(fenster, 250, aktualisieren_jeden=50)
    assert not fenster.bedienfeld.warnung.isVisibleTo(fenster.bedienfeld)
    fenster.bedienfeld.knopf("online").click()               # im Betrieb: Lampe bleibt an (Gastverhalten)
    lauf(fenster, 5)
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_ONLINE) == 0
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1
    assert fenster.bedienfeld.warnung.isVisibleTo(fenster.bedienfeld)
    assert "Neustart" in fenster.bedienfeld.warntext.text()
    # Der dauernde Hinweis zu TEST steht seit 2026-12-21 im Handbuch, nicht mehr unter den Tasten.


def test_blatt_leeren_und_papier_taste(fenster):
    selbsttest(fenster)
    assert fenster.blatt.punkte_zaehlen() > 0
    fenster.act_blatt_leeren.trigger()
    assert fenster.blatt.punkte_zaehlen() == 0
    assert kern_blatt(fenster.emu)[2] == bytes(len(kern_blatt(fenster.emu)[2]))
    fenster.bedienfeld.knopf("papier").click()
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_PAPIER) == 0


# ─── Typauswahl, Neuanlage ───────────────────────────────────────────────────

def test_geraeteauswahl_sperrt_alle_unfertigen_geraete(fenster, monkeypatch):
    e = fenster.einst_drucker
    items = {e.geraet.itemData(i): e.geraet.model().item(i) for i in range(e.geraet.count())}
    for g in ("sd1157", "k6316", "k6313", "k6314", "k6311"):
        assert items[g].isEnabled(), g
    assert "k6312" not in items, "K6312 gibt es nicht (kein Abzug)"
    gesperrt = {"sd1157-267", "sd1152-257"}
    assert gesperrt <= set(items)
    for s in gesperrt:
        assert not items[s].isEnabled() and items[s].toolTip()
    # Die Wahl eines gesperrten Typs aendert nichts und fragt nicht einmal (conftest laesst jede Frage scheitern)
    emu = fenster.emu
    e.geraet.setCurrentIndex(e.geraet.findData("sd1152-257"))
    assert fenster.emu is emu and e.geraet.currentData() == "sd1157"
    assert "In Vorbereitung" in e.sperrgrund("sd1152-257") and "Nicht vorgesehen" in e.sperrgrund("sd1157-267")


def test_rom_und_interfacewechsel_legen_neu_an_nach_rueckfrage(fenster, monkeypatch):
    e = fenster.einst_drucker
    emu0 = fenster.emu

    def rom(emu):
        return K._lib.k1520_mem_read(emu._handle, 0x0D34)

    assert rom(emu0) == 0x0B                                   # repariert (Vorgabe): DEC BC
    antworten = []
    monkeypatch.setattr(QMessageBox, "question",
                        staticmethod(lambda *a, **k: antworten.append(a[1]) or QMessageBox.No))
    e.rom.setCurrentIndex(e.rom.findData("sd1157-original"))
    assert fenster.emu is emu0 and e.rom.currentData() == "sd1157-repariert" and len(antworten) == 1
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    e.rom.setCurrentIndex(e.rom.findData("sd1157-original"))
    assert fenster.emu is not emu0 and rom(fenster.emu) == 0x2B and fenster._rom == "sd1157-original"
    assert fenster.takt.isActive()
    fenster.takt.stop()
    # Interface-Kassette: v24 am Schalterblock -> Neuanlage; der Kern meldet den Aufbau, die Anzeige folgt
    e.interface.setCurrentIndex(e.interface.findData("v24"))
    assert fenster._interface == "v24" and fenster.st_verbindung.text.text().startswith("V.24:")
    assert fenster.emu.serial_count() == 2 and fenster.seriell.emulator is fenster.emu
    assert [b.info.name for b in fenster.seriell.bloecke()] == ["V.24"]     # nur die gewaehlte; Einstellung zieht mit
    fenster.takt.stop()
    g = fenster.konfig_lesen()["general"]
    assert (g["geraet"], g["interface"], g["rom"]) == ("sd1157", "v24", "sd1157-original")


def test_konfiguration_rundlauf(fenster, tmp_path):
    from app.printertool.fenster import PrinterWindow
    fenster.bedienfeld.knopf("online").click()
    fenster.einst_drucker.seite.setCurrentIndex(fenster.einst_drucker.seite.findData(6))
    fenster.einst_drucker.tempo.setCurrentIndex(fenster.einst_drucker.tempo.findData(5.0))
    fenster.einst_drucker.papier.setCurrentIndex(fenster.einst_drucker.papier.findData("b3"))
    fenster.act_endlos.setChecked(False)
    fenster.act_leselinien.setChecked(True)
    d = fenster.konfig_lesen()
    pfad = str(tmp_path / "rund.yaml")
    assert konfig.speichern(d, pfad)
    g = PrinterWindow(konfig_daten=konfig.laden(pfad), konfig_pfad=pfad, autostart=False)
    try:
        assert g.emu.printer_switch_get(K.DRUCKER_SW_ONLINE) == 0
        assert g._formular_zoll == 6 and g._tempo == 5.0 and g.beschreibung.geraet == "sd1157"
        # Seitenhoehe im Bild = Papierhoehe (B3 hoch: 500 mm), nicht die Formularlaenge der Firmware
        assert g.papierformat().schluessel == "b3" and g.blatt._formular_zeilen == round(500 / 25.4 * 144)
        assert not g.blatt.endlos() and g.blatt.leselinien()
        assert g.act_leselinien.isChecked() and not g.act_endlos.isChecked()
    finally:
        g.takt.beenden()
        g.close()
    # Die mitgelieferte Vorgabe ist lesbar und kennt den Drucker
    allg = konfig.standard()["general"]
    assert (allg["geraet"], allg["interface"], allg["rom"]) == ("sd1157", "ifss", "sd1157-repariert")
    assert konfig.zoll_waehlbar(7) == 12 and konfig.tempo_waehlbar("x") == 1.0
    assert typen.geraet("sd1152-257").schluessel == "sd1157"     # gesperrt/unbekannt -> Vorgabe
    assert typen.beschreibung("k6313", "v24").geraet == "k6313"
    assert typen.beschreibung("k6311", "ifss").geraet == "k6311"
    assert typen.beschreibung("k6313", "ifss").interface == "ifss" and typen.beschreibung("k6311", "ifss").interface == "ifss"
    assert typen.beschreibung("k6313", "v24").interface == "v24" and typen.beschreibung("k6311", "v24").interface == "v24"
    assert typen.beschreibung("sd1157", "v24") is typen.beschreibung("sd1157", "ifss")   # dort waehlt der Schalterblock


# ─── Ausgabe: PDF und Druck ──────────────────────────────────────────────────

def _pdf_bild(pfad, seite=0, dpi=200, farbig=False):
    """Seite ``seite`` des PDFs als Graubild mit ``dpi`` Punkten je Zoll (QtPdf); dazu die Seitengroesse in Zoll."""
    QtPdf = pytest.importorskip("PySide6.QtPdf")
    from PySide6.QtCore import QSize
    from PySide6.QtCore import Qt
    from PySide6.QtGui import QImage, QPainter
    doc = QtPdf.QPdfDocument()
    assert doc.load(str(pfad)) == QtPdf.QPdfDocument.Error.None_
    pt = doc.pagePointSize(seite)
    zoll = (pt.width() / 72.0, pt.height() / 72.0)
    roh = doc.render(seite, QSize(round(zoll[0] * dpi), round(zoll[1] * dpi)))
    papier = QImage(roh.size(), QImage.Format_ARGB32)      # die Seite kommt mit durchsichtigem Grund
    papier.fill(Qt.white)
    p = QPainter(papier)
    p.drawImage(0, 0, roh)
    p.end()
    return doc.pageCount(), papier.convertToFormat(QImage.Format_RGB32 if farbig else QImage.Format_Grayscale8), zoll


def test_pdf_enthaelt_alle_punkte_an_ihren_stellen(fenster, tmp_path):
    """Das PDF ist das eingelegte Papier in Originalgroesse (SD 1157: Vorgabe A3 quer); jeder Punkt liegt an seiner Stelle
    (linke Papierkante = ``typen.RAND_LINKS_ZOLL`` vor der ersten Spalte), sonst ist die Seite weiss."""
    selbsttest(fenster)
    k = fenster.blatt.kopie()
    assert (k.punkt_breite, k.punkt_hoehe, k.teilung) == (2, 1, 2)   # SD 1157 (printer_dot)
    erwartet = sum(bin(b).count("1") for b in k.daten) / 2      # ein Punkt je Anschlag = Pixelpaar
    pdf = tmp_path / "blatt.pdf"
    assert fenster._pdf_speichern(str(pdf))
    assert pdf.read_bytes().startswith(b"%PDF")
    assert ausgabe.punkte_zaehlen(k) == erwartet                 # Zerlegung in Anschlaege
    seiten, bild, zoll = _pdf_bild(pdf)
    assert seiten == 1 and zoll == pytest.approx((420 / 25.4, 297 / 25.4), abs=0.02)
    daten = bytes(bild.constBits())[:bild.bytesPerLine() * bild.height()]
    breite = bild.bytesPerLine()
    x0 = fenster.papier.x0_zoll

    def ort(x, y):
        return int((x / k.xdpi - x0) * 200), int(y / k.ydpi * 200)
    dunkel = fehlt = 0
    for x, y in ausgabe.punkte(k, 0, k.hoehe):
        px, py = ort(x, y)
        dunkel += 1
        if daten[py * breite + px] > 110:
            fehlt += 1
    assert dunkel == erwartet and fehlt <= dunkel * 0.01, (fehlt, dunkel)
    # Und nirgends sonst: Pixel weit weg von jedem Punkt sind weiss (Stichprobe auf einem Gitter)
    nah = {(ort(x, y)[0] // 8, ort(x, y)[1] // 8) for x, y in ausgabe.punkte(k, 0, k.hoehe)}
    fremd = 0
    for gy in range(0, bild.height() // 8):
        for gx in range(0, bild.width() // 8):
            if any((gx + dx, gy + dy) in nah for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                continue
            if daten[(gy * 8 + 4) * breite + gx * 8 + 4] < 200:
                fremd += 1
    assert fremd == 0


def test_anschlaege_ein_punkt_je_stempel_auch_ueberlappend_und_am_rand():
    """K6313-Stempel 4 x 2: ein Anschlag = EIN Punkt (frueher vier); ueberlappende Anschlaege bleiben getrennt,
    Pixel ohne ganzen Stempel gehen als eigener Punkt mit."""
    breite = 32
    bild = ["....####....######..............#",
            "....####....######..............."]
    zeilen = [int(z[:breite].replace(".", "0").replace("#", "1"), 2) for z in bild]
    p = sorted(ausgabe.anschlaege(lambda y: zeilen[y], breite, 2, 0, 2, 4, 2))
    assert p == [(6.0, 1.0), (14.0, 1.0), (15.0, 1.0), (16.0, 1.0)]   # 6 breit = jede Stempellage, die passt
    bild[0] = bild[0][:31] + "#"
    zeilen = [int(z[:breite].replace(".", "0").replace("#", "1"), 2) for z in bild]
    p = sorted(ausgabe.anschlaege(lambda y: zeilen[y], breite, 2, 0, 2, 4, 2))
    assert p[-1] == (31.5, 0.5)                                  # Einzelpixel: eigener Punkt


def test_pdf_dialog_startet_im_arbeitsordner_und_merkt_sich_den_letzten_ordner(fenster, tmp_path, monkeypatch):
    from app import paths
    from app.printertool import fenster as fm
    monkeypatch.setenv("K1520_DATA", str(tmp_path / "daten"))
    (tmp_path / "daten").mkdir()
    gefragt = []

    def dialog(_eltern, _titel, vorschlag, _filter):
        gefragt.append(vorschlag)
        return str(tmp_path / "ablage" / "x"), ""
    monkeypatch.setattr(fm.QFileDialog, "getSaveFileName", staticmethod(dialog))
    (tmp_path / "ablage").mkdir()
    assert fenster._pdf_speichern()
    assert Path(gefragt[0]).parent == paths.user_data_dir()           # nie das Programmverzeichnis
    assert (tmp_path / "ablage" / "x.pdf").is_file()
    assert fenster.konfig_lesen()["printer"]["pdf_ordner"] == str((tmp_path / "ablage").resolve())
    fenster._pdf_speichern()
    assert Path(gefragt[1]).parent == (tmp_path / "ablage").resolve()


def test_pdf_bricht_an_der_papierhoehe_um_und_laesst_leere_seiten_weg(fenster, tmp_path):
    selbsttest(fenster)
    k = fenster.blatt.kopie()
    fmt = typen.PAPIERFORMATE["a4"]
    fz = ausgabe.seiten_zeilen(k, fmt)
    assert fz == round(297 / 25.4 * k.ydpi)
    assert ausgabe.seiten(k, fz) == [(0, fz)]                    # Selbsttest: eine Seite Text
    gross = ausgabe.BlattKopie(k.breite, fz * 2 + 10, k.daten[:k.zb * k.hoehe] + bytes(k.zb * (fz * 2 + 10 - k.hoehe)),
                               k.xdpi, k.ydpi)
    # mit Punkt auf der dritten Seite (auf dem Papier): drei Seiten, mit leerer zweiter Seite
    zeilen = bytearray(gross.daten)
    zeilen[(fz * 2 + 3) * gross.zb + 30] = 0x80
    gross = ausgabe.BlattKopie(gross.breite, gross.hoehe, bytes(zeilen), gross.xdpi, gross.ydpi)
    assert [s[0] for s in ausgabe.seiten(gross, fz)] == [0, fz * 2]
    n = ausgabe.pdf_speichern(str(tmp_path / "g.pdf"), gross, fenster.papier, "a4")
    assert n == ausgabe.punkte_zaehlen(gross)


def _zeile_80(k, y=40):
    """Kopie ``k`` mit einer vollen 80-Spalten-Zeile (Pixelband ab der ersten Spalte des Geraets) - wie gedruckt."""
    p = typen.geraet("k6313").papier
    x0 = int(p.links_zoll * k.xdpi)
    x1 = int((p.links_zoll + 8.0) * k.xdpi) - 1                  # 80 Zeichen zu 1/10 Zoll
    zeilen = bytearray(k.daten)
    for yy in range(y, y + 4):
        for x in range(x0, x1 + 1):
            zeilen[yy * k.zb + x // 8] |= 0x80 >> (x % 8)
    return ausgabe.BlattKopie(k.breite, k.hoehe, bytes(zeilen), k.xdpi, k.ydpi, k.punkt_breite, k.punkt_hoehe, k.teilung)


def _dunkle_spalten(bild):
    daten = bytes(bild.constBits())[:bild.bytesPerLine() * bild.height()]
    bpl = bild.bytesPerLine()
    spalten = [x for x in range(bild.width()) if any(daten[y * bpl + x] < 128 for y in range(0, bild.height(), 2))]
    return min(spalten), max(spalten)


def test_pdf_k6313_kommt_auf_a4_hochkant_und_die_80_spalten_zeile_steht_mittig_mit_rand(fenster, tmp_path, monkeypatch):
    """A4-Geraet: Seite A4 hochkant in Originalgroesse (nicht das 14 Zoll breite Blatt des Kerns); eine volle Zeile (8 Zoll)
    fuellt fast die ganze Breite (8,27 Zoll) mit Rand auf beiden Seiten."""
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6313", "v24")
    k = fenster.blatt.kopie()
    k = _zeile_80(ausgabe.BlattKopie(k.breite, 400, bytes(k.zb * 400), k.xdpi, k.ydpi, k.punkt_breite, k.punkt_hoehe, k.teilung))
    pdf = tmp_path / "a4.pdf"
    ausgabe.pdf_speichern(str(pdf), k, typen.geraet("k6313").papier)
    seiten, bild, zoll = _pdf_bild(pdf, dpi=100)
    assert seiten == 1 and zoll == pytest.approx((210 / 25.4, 297 / 25.4), abs=0.02)
    links, rechts = _dunkle_spalten(bild)
    assert (rechts - links) / 100 == pytest.approx(8.0, abs=0.1)   # Originalgroesse
    assert links / 100 > 0.1 and (zoll[0] - rechts / 100) > 0.1    # mit Rand, waagerecht mittig
    assert abs(links / 100 - (zoll[0] - rechts / 100)) < 0.1


def test_papierformate_je_grundgeraet():
    """Angaben des Anwenders: K6313/K6311 nur A4 hoch; K6314 A4 hoch/quer, A3 hoch, B3 hoch; SD 1157 zusaetzlich A3 quer und
    A2 hoch.  Vorgabe der breiten Geraete: ein Format, auf das eine volle Zeile passt (K6314 136 Zeichen, SD 1157 132)."""
    formate = {g.schluessel: set(g.papier.formate) for g in typen.GERAETE}
    assert formate["k6313"] == formate["k6311"] == {"a4"}
    assert formate["k6314"] == {"a4", "a4q", "a3", "b3"}
    assert formate["sd1157"] == {"a4", "a4q", "a3", "b3", "a3q", "a2"}
    for g, zeichen in (("k6314", 136), ("sd1157", 132)):
        p = typen.geraet(g).papier
        fmt = typen.PAPIERFORMATE[p.vorgabe]
        assert typen.RAND_LINKS_ZOLL + zeichen / 10 < fmt.breite_zoll, g
    assert typen.geraet("k6313").papier.format("a2").schluessel == "a4"    # nicht moeglich -> Vorgabe


def test_papierwahl_nur_mit_den_formaten_des_geraets_und_ansicht_folgt(fenster, monkeypatch):
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    e = fenster.einst_drucker
    xdpi, ydpi = fenster.blatt.raster()
    e.papier.setCurrentIndex(e.papier.findData("a2"))
    assert fenster.papierformat().schluessel == "a2"
    x0, b = fenster.blatt.papier()
    assert b == pytest.approx(420 / 25.4 * xdpi) and fenster.blatt._formular_zeilen == round(594 / 25.4 * ydpi)
    assert e.seite.isVisibleTo(e)                                  # Formularlaenge nur am SD 1157
    # Endlospapier: das Lochband kommt links und rechts dazu (je 1/2 Zoll)
    fenster.act_endlos.setChecked(True)
    assert fenster.blatt.bereich_x() == pytest.approx((x0 - 0.5 * xdpi, x0 + b + 0.5 * xdpi))
    fenster.act_endlos.setChecked(False)
    assert fenster.blatt.bereich_x() == pytest.approx((x0, x0 + b))
    # K6313: nur A4 hoch, das Feld ist gesperrt, die Wahl A2 gilt dort nicht
    waehle(fenster, "k6313", "v24")
    assert [e.papier.itemData(i) for i in range(e.papier.count())] == ["a4"] and not e.papier.isEnabled()
    assert fenster.papierformat().schluessel == "a4" and not e.seite.isVisibleTo(e)
    xdpi, ydpi = fenster.blatt.raster()
    assert fenster.blatt.papier()[1] == pytest.approx(210 / 25.4 * xdpi)


def test_leselinien_im_pdf_und_nur_mit_haken(fenster, tmp_path):
    """Gruene Streifen von 1/6 Zoll ab der Oberkante (der erste weiss, der zweite gruen) - im PDF nur mit Leselinien."""
    k = fenster.blatt.kopie()
    for an in (False, True):
        pdf = tmp_path / f"l{int(an)}.pdf"
        ausgabe.pdf_speichern(str(pdf), k, fenster.papier, "a4", leselinien=an)
        bild = _pdf_bild(pdf, dpi=60, farbig=True)[1]
        mitte = bild.width() // 2
        weiss, gruen = bild.pixelColor(mitte, 5), bild.pixelColor(mitte, 15)    # 1/12 und 1/4 Zoll
        assert weiss.green() > 250 and weiss.red() > 250
        if an:
            assert gruen.green() > gruen.red() + 10, gruen.name()
        else:
            assert gruen.red() > 250 and gruen.green() > 250


def test_drucken_schlaegt_dem_drucker_das_papier_vor_und_passt_es_ein(fenster, tmp_path, monkeypatch):
    """Vor dem Dialog das eingelegte Format (K6313: A4 hoch statt der Systemvorgabe, oft US Letter); das Papier wird in den
    bedruckbaren Bereich eingepasst - die volle Zeile kommt fast in Originalgroesse heraus."""
    from PySide6.QtGui import QPageSize
    from PySide6.QtPrintSupport import QPrintDialog, QPrinter
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6313", "v24")
    k = fenster.blatt.kopie()
    voll = _zeile_80(ausgabe.BlattKopie(k.breite, 400, bytes(k.zb * 400), k.xdpi, k.ydpi, k.punkt_breite, k.punkt_hoehe, k.teilung))
    monkeypatch.setattr(fenster.blatt, "kopie", lambda: voll)
    ziel = tmp_path / "a4druck.pdf"
    gesehen = []

    class Ersatzdialog:
        def __init__(self, printer, parent=None):
            gesehen.append(printer.pageLayout().pageSize().id())
            printer.setOutputFormat(QPrinter.PdfFormat)
            printer.setOutputFileName(str(ziel))

        def exec(self):
            return QPrintDialog.Accepted

    fenster._druckdialog = Ersatzdialog
    assert fenster._drucken()
    assert gesehen == [QPageSize.A4]
    seiten, bild, zoll = _pdf_bild(ziel, dpi=100)
    assert zoll == pytest.approx((210 / 25.4, 297 / 25.4), abs=0.02)
    links, rechts = _dunkle_spalten(bild)
    assert 7.4 < (rechts - links) / 100 <= 8.1                    # vorher: auf das 14-Zoll-Blatt eingepasst, ~4,7 Zoll
    daten = ziel.read_bytes()
    assert b"/Subtype /Image" in daten
    assert b"/DCTDecode" not in daten, "Seitenbild verlustfrei, kein JPEG im Druckstrom"


def test_drucken_ueber_den_systemdialog_mit_ersatz(fenster, tmp_path, monkeypatch):
    from PySide6.QtPrintSupport import QPrintDialog, QPrinter
    selbsttest(fenster)
    ziel = tmp_path / "gedruckt.pdf"

    class Ersatzdialog:
        def __init__(self, printer, parent=None):
            printer.setOutputFormat(QPrinter.PdfFormat)
            printer.setOutputFileName(str(ziel))
            self.printer = printer

        def exec(self):
            return QPrintDialog.Accepted

    fenster._druckdialog = Ersatzdialog
    assert fenster._drucken()
    assert ziel.read_bytes().startswith(b"%PDF")
    # Der Drucker hat die Datei freigegeben (Windows: Umbenennen braucht Loeschrecht - Lesen ginge auch bei offener
    # Datei).  Anwenderfall: die eben gedruckte PDF verschieben/loeschen.
    umbenannt = ziel.with_name("frei.pdf")
    ziel.rename(umbenannt)
    umbenannt.rename(ziel)
    QtPdf = pytest.importorskip("PySide6.QtPdf")
    from PySide6.QtCore import QSize
    doc = QtPdf.QPdfDocument()
    assert doc.load(str(ziel)) == QtPdf.QPdfDocument.Error.None_
    assert doc.pageCount() >= 1
    seite = doc.render(0, QSize(1200, 900)).convertToFormat(PySide6.QtGui.QImage.Format_Grayscale8)
    dunkel = sum(1 for b in bytes(seite.constBits())[:seite.bytesPerLine() * seite.height()] if b < 128)
    assert dunkel > 200                                           # die Punkte sind da (eingepasst, aber da)
    doc.close()                                                   # Windows: sonst bleibt die PDF gesperrt (unlink unten)
    import shiboken6
    shiboken6.delete(doc)                                         # die Datei des Dokuments raeumt Qt erst beim Abbau weg
    del doc
    from PySide6.QtWidgets import QApplication
    QApplication.processEvents()                                  # verzoegertes deleteLater der internen Datei

    class Abbruch(Ersatzdialog):
        def exec(self):
            return QPrintDialog.Rejected

    fenster._druckdialog = Abbruch
    ziel.unlink()
    assert not fenster._drucken() and not ziel.exists()


# ─── Serielle Schnittstelle: ein Rechner druckt ueber Telnet ─────────────────

def test_ein_telnet_rechner_druckt_text_ueber_die_ifss(fenster):
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    emu = fenster.emu
    assert emu.serial_configure(0, betriebsart=K.SER_TELNET, rolle=K.SER_SERVER, port=port, loop=False)
    assert emu.serial_start(0)
    gast = socket.create_connection(("127.0.0.1", port), timeout=5)
    gast.setblocking(False)
    empfangen = b""
    gesendet = False
    t0 = time.monotonic()
    try:
        while time.monotonic() - t0 < 60:
            emu.run(50000)
            time.sleep(0.0005)
            try:
                empfangen += gast.recv(100)
            except (BlockingIOError, InterruptedError):
                pass
            if not gesendet and b"\x11" in empfangen:            # DC1: der Drucker nimmt Daten an
                gast.sendall(b"K1520 PRINTER\r\n")
                gesendet = True
            fenster.aktualisieren()
            if gesendet and fenster.blatt.punkte_zaehlen() > 100 and b"\x11" in empfangen[empfangen.index(b"\x11") + 1:]:
                break
        fenster.seriell.aktualisieren()
        assert fenster.st_verbindung.text.text() == "IFSS: verbunden"    # Statuszeile: Schnittstelle + Zustand
        assert str(port) in fenster.st_verbindung.text.toolTip()
    finally:
        gast.close()
    assert gesendet, "kein DC1 vom Drucker"
    assert fenster.blatt.punkte_zaehlen() > 100
    # DC3 bei Druckbeginn, DC1 wieder bei leerem Puffer (Flusssteuerung der Firmware)
    assert b"\x13" in empfangen


# ─── Kuerzel, Handbuch ───────────────────────────────────────────────────────

def test_jede_bedienung_ist_eine_qaction_und_jedes_kuerzel_traegt_strg_umschalt(fenster):
    from app.printertool import aktionen
    for n in aktionen.namen():
        assert isinstance(getattr(fenster, f"act_{n}"), QAction)
    fremd = []
    for a in fenster.findChildren(QAction):
        k = a.shortcut().toString()
        if k and k != "F11" and not k.startswith("Ctrl+Shift+"):
            fremd.append(f"{k} ({a.text()})")
    assert fremd == []
    # Menue und Leiste zeigen dieselben Aktionen
    leiste = [a for a in fenster.leiste.actions() if not a.isSeparator()]
    assert fenster.act_pdf in leiste and fenster.act_power in leiste


_TASTEN = {"Strg": "Ctrl", "Umschalt": "Shift", "Entf": "Del", "Eingabe": "Return"}


def _als_kuerzel(deutsch):
    from PySide6.QtGui import QKeySequence
    return QKeySequence("+".join(_TASTEN.get(t, t) for t in deutsch.split("+"))).toString()


def _handbuch_kuerzel():
    from app.printertool.fenster import HANDBUCH
    from app.ui_help import lade_handbuch
    tabelle = lade_handbuch(HANDBUCH).split("## Tastenkürzel", 1)[1].split("\n## ", 1)[0]
    out = {}
    for zeile in tabelle.splitlines():
        if not zeile.startswith("|") or "---" in zeile:
            continue
        sp = [x.strip() for x in zeile.strip("|").split("|")]
        if len(sp) == 2 and sp[0] != "Kürzel":
            out[sp[0]] = sp[1]
    return out


def test_kuerzeltabelle_des_handbuchs_ist_ein_vertrag_in_beide_richtungen(fenster):
    vorhanden = {a.shortcut().toString() for a in fenster.findChildren(QAction) if not a.shortcut().isEmpty()}
    buch = {_als_kuerzel(k) for k in _handbuch_kuerzel()}
    assert [k for k in _handbuch_kuerzel() if _als_kuerzel(k) not in vorhanden] == []
    assert sorted(vorhanden - buch) == []


def test_handbuch_liegt_im_app_baum_und_nennt_die_gastbesonderheiten(fenster):
    from app.printertool.fenster import HANDBUCH
    from app.ui_help import abschnitte, lade_handbuch
    assert HANDBUCH.is_file() and "app" in HANDBUCH.parts
    text = lade_handbuch(HANDBUCH)
    assert text.startswith("# K1520 Printer") and "{{VERSION}}" not in text
    for stichwort in ("DC1/DC3", "TEST wirkt nur nach einem Neustart", "repariert", "Telnet-Server auf Port 5000"):
        assert stichwort in text
    fenster.open_help().close()
    assert "Tastenkürzel" in abschnitte(text)


def test_programm_zeigt_hilfe_und_pfade_ohne_qt():
    import subprocess
    import sys
    from conftest import PROJECT_ROOT
    for arg, erwartet in (("--help", "k1520printer"), ("--paths", "k1520")):
        r = subprocess.run([sys.executable, str(PROJECT_ROOT / "app" / "printertool" / "main.py"), arg],
                           capture_output=True, text=True, timeout=60, cwd=PROJECT_ROOT)
        assert r.returncode == 0, r.stderr
        assert erwartet in r.stdout


# ─── K6316 (WP2a) ────────────────────────────────────────────────────────────

def test_k6316_geraetewahl_baut_bedienfeld_dil_und_betriebsart(fenster, monkeypatch):
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    emu0 = fenster.emu
    waehle(fenster, "k6316", "ifss")
    assert fenster.emu is not emu0 and (fenster._geraet, fenster._interface) == ("k6316", "ifss")
    assert fenster.beschreibung.geraet == "k6316" and fenster.beschreibung.interface == "ifss"
    assert fenster.st_verbindung.text.text() == "IFSS: nicht verbunden"
    b = fenster.bedienfeld
    assert b.beschreibung is fenster.beschreibung
    # Tasten, Schalter, Lampen H1-H5 im Bedienfeld; DIL-Schalter S11-S23 als Haken, S24-S26 (Baudrate) als Auswahl im Reiter
    for n in ("s1", "s2", "s3", "s4", "s5", "kopf", "haube", "papier", "beleg_o", "beleg_u"):
        assert b.knopf(n) is not None
    d = fenster.einst_dil
    for n in range(11, 24):
        assert d.box(f"S{n}") is not None
    assert fenster.reiter.isTabVisible(fenster.reiter.indexOf(d))
    for l in ("TEST", "FEHLER", "PAPIER", "BEREIT", "ONLINE"):
        assert b.lampe(l) is not None
    # Interface-Kassette = Schnittstellenmodul (beide waehlbar), je Modul ein EPROM-Satz; die drei Felder bleiben sichtbar
    assert [e.interface.itemData(i) for i in range(e.interface.count())] == ["ifss", "v24"]
    assert not e.rom.isHidden() and e.rom.count() == 1 and e.rom.currentData() == "k6316-ifss"
    # DIL-Schalter und Drehschalter erreichen den Kern; Kern ist Quelle der Wahrheit
    d.box("S14").click()
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_DIL_BASIS + 3) == 1 and fenster._dil == 1 << 3
    assert fenster.konfig_lesen()["printer"]["dil"] == 1 << 3
    baud = d.auswahl("Baudrate (V.24)")
    baud.activated.emit(baud.findText("1200 Baud", Qt.MatchStartsWith))      # Code 3 = S25 + S26
    assert fenster._dil == (1 << 3) | (1 << 14) | (1 << 15)
    baud.activated.emit(0)
    assert fenster._dil == 1 << 3
    b.betriebsart.setCurrentIndex(b.betriebsart.findData(1))
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_BETRIEBSART) == 1
    assert fenster.konfig_lesen()["printer"]["betriebsart"] == "schneiden"
    b.knopf("kopf").click()
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_KOPF) == 0
    b.knopf("kopf").click()
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_KOPF) == 1
    # Grundstellung abwarten: DC1 erreicht die Anzeige als H5 (ONLINE)
    lauf(fenster, 3000, schritt=20000, aktualisieren_jeden=100)
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1 and fenster.emu.printer_lamp(K.DRUCKER_LAMPE_H4) == 1
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_FEHLER) == 0


def test_k6311_geraetewahl_zeigt_tasten_und_lampen_und_den_hinweis_erschlossen(fenster, monkeypatch):
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6311", "v24")
    assert (fenster._geraet, fenster._interface) == ("k6311", "v24") and fenster.beschreibung.interface == "v24"
    b = fenster.bedienfeld
    for l in ("POW", "ON LINE", "ERR"):
        assert b.lampe(l) is not None
    assert "PE" not in b._lampen            # das ROM schreibt keine PE-Lampe: nicht angezeigt statt geraten
    for n in ("t1", "t2", "t3", "t4", "papier"):
        assert b.knopf(n) is not None
    # WP10: DIL-Schalter S1/S2 der V.24-Kassette (Manual Abschn. 7.3), Werkseinstellung DTR (S2.7 EIN), 9600 Bd 8N1
    assert fenster.beschreibung.dil_belegung
    assert fenster.reiter.isTabVisible(fenster.reiter.indexOf(fenster.einst_dil))
    assert fenster.emu.printer_switch_get(42) == 1 and fenster.emu.printer_switch_get(43) == 0   # S2.7 EIN, S2.8 AUS
    lauf(fenster, 3000, schritt=20000, aktualisieren_jeden=100)
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_POW) == 1
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1 and fenster.emu.printer_lamp(K.DRUCKER_LAMPE_FEHLER) == 0
    # ROM-Wahl: die zwei K6311-Abzuege stehen im Auswahlfeld, die Vorgabe ist 12128062
    assert fenster.einst_drucker.rom.count() == 2


def test_k6313_geraetewahl_baut_bedienfeld_und_dil_matrix(fenster, monkeypatch):
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6313", "v24")
    assert (fenster._geraet, fenster._interface) == ("k6313", "v24") and fenster.beschreibung.geraet == "k6313"
    b = fenster.bedienfeld
    for n in ("t1", "t2", "t3", "t4", "papier"):
        assert b.knopf(n) is not None
    d = fenster.einst_dil
    for n in ("5-1", "5-2", "6-1", "6-2", "7-1", "7-2", "11-1", "11-2", "13-1", "13-2", "14-1", "16-1", "16-2", "17-1", "17-2", "18-1", "18-2"):
        assert d.box(n) is not None
    for l in ("POW", "ON LINE", "ERR", "PE"):
        assert b.lampe(l) is not None
    # Vorgabe 5-2 und 13-2 ON; ein DIL-Schalter erreicht den Kern und die Konfiguration
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_K6313_DIL_BASIS + 1) == 1
    fenster.aktualisieren()
    assert d.box("5-2").isChecked() and d.box("13-2").isChecked() and not d.box("6-1").isChecked()
    assert d.auswahl("Internationaler Zeichensatz").currentText().startswith("US ASCII ")
    d.box("6-1").click()
    bit = (6 - 5) * 2
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_K6313_DIL_BASIS + bit) == 1
    assert fenster.konfig_lesen()["printer"]["dil"] >> bit & 1 == 1
    d.box("6-1").click()
    # Gruppen: Auswahl setzt die Schalter der Tabelle; "beliebig" bleibt stehen
    zs = d.auswahl("Internationaler Zeichensatz")
    zs.activated.emit(zs.findText("deutsch", Qt.MatchStartsWith))
    bit81 = (8 - 5) * 2
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_K6313_DIL_BASIS + bit81) == 1
    zs.activated.emit(zs.findText("US ASCII mit", Qt.MatchStartsWith))       # 8-1/8-2 beliebig, 9-1 OFF, 9-2 ON
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_K6313_DIL_BASIS + bit81) == 1
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_K6313_DIL_BASIS + bit81 + 3) == 1
    # 9-1 ON + 9-2 ON steht in keiner Tabelle: eigener, nicht waehlbarer Eintrag
    fenster.emu.printer_switch(K.DRUCKER_SW_K6313_DIL_BASIS + bit81 + 2, True)
    fenster.aktualisieren()
    assert zs.currentText().startswith("nicht in der Tabelle") and zs.count() == 10
    zs.activated.emit(0)
    fenster.aktualisieren()
    assert zs.currentIndex() == 0 and zs.count() == 9
    fl = d.auswahl("Formatlänge")
    fl.activated.emit(fl.findText("6 Zoll", Qt.MatchStartsWith))
    assert fenster.konfig_lesen()["printer"]["dil"] >> ((12 - 5) * 2 + 1) & 1 == 1
    # DIL-Schalter lassen sich auch bei ausgeschaltetem Netz umstellen
    fenster._netz_setzen(False)
    d.box("11-2").click()
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_K6313_DIL_BASIS + (11 - 5) * 2 + 1) == 1
    d.box("11-2").click()
    fenster._netz_setzen(True)
    lauf(fenster, 3000, schritt=20000, aktualisieren_jeden=100)
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1 and fenster.emu.printer_lamp(K.DRUCKER_LAMPE_FEHLER) == 0
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_POW) == 1


@pytest.mark.parametrize("geraet, abzuege", [("k6313", 5), ("k6311", 1), ("k6314", 10)])
def test_ifss_kassette_laeuft_an_und_hat_ihre_speicherkassetten(fenster, monkeypatch, geraet, abzuege):
    # WP8g/WP12: die IFSS-Kassette; nur Speicherkassetten, die an IFSS laufen (K6313: 5 von 7, K6311: nur 13325212)
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, geraet, "ifss")
    assert (fenster._geraet, fenster._interface) == (geraet, "ifss") and fenster.beschreibung.interface == "ifss"
    assert fenster._schnittstelle_name() == "IFSS"
    assert e.rom.count() == abzuege
    lauf(fenster, 3000, schritt=20000, aktualisieren_jeden=100)
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_POW) == 1
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1 and fenster.emu.printer_lamp(K.DRUCKER_LAMPE_FEHLER) == 0


def test_k6314_geraetewahl_wie_k6313_mit_breitem_blatt(fenster, monkeypatch):
    # WP11/WP12: Breitversion des K6313, eigenes Grundgeraet; gleiche Tasten, Lampen und DIL-Matrix, Vorgabe-ROM 4.35-3-80/09, breiteres Blatt
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6314", "v24")
    assert (fenster._geraet, fenster._interface) == ("k6314", "v24") and fenster.beschreibung.geraet == "k6314"
    assert fenster._schnittstelle_name() == "V.24"
    assert e.rom.count() == 10
    for n in ("t1", "t2", "t3", "t4", "papier"):
        assert fenster.bedienfeld.knopf(n) is not None
    for n in ("5-1", "13-2", "18-2"):
        assert fenster.einst_dil.box(n) is not None
    lauf(fenster, 3000, schritt=20000, aktualisieren_jeden=100)
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_ONLINE) == 1 and fenster.emu.printer_lamp(K.DRUCKER_LAMPE_FEHLER) == 0
    assert "136" in fenster.beschreibung.stand_hinweis


def test_k6316_selbsttest_druckt_ueber_die_taste_s5(fenster, monkeypatch):
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6316", "ifss")
    fenster.bedienfeld.knopf("s5").pressed.emit()             # beim Netz-Ein halten
    fenster.act_reset.trigger()
    fenster.takt.stop()
    lauf(fenster, 3000, schritt=20000, aktualisieren_jeden=200)
    fenster.bedienfeld.knopf("s5").released.emit()
    lauf(fenster, 800, schritt=20000, aktualisieren_jeden=20)
    assert fenster.blatt.punkte_zaehlen() > 1000
    assert fenster.emu.printer_lamp(K.DRUCKER_LAMPE_TEST) == 1
    assert fenster.emu.printer_geometry() == (300, 216, 1)


def test_sd1157_formularlaenge_geht_an_den_kern_schalter(fenster):
    fenster.einst_drucker.seite.setCurrentIndex(fenster.einst_drucker.seite.findData(6))
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_FORMULAR1) == 1          # 6" = Code 1 (BCH.5..4)
    fenster.einst_drucker.seite.setCurrentIndex(fenster.einst_drucker.seite.findData(12))
    assert fenster.emu.printer_switch_get(K.DRUCKER_SW_FORMULAR1) == 3


def test_k6316_vorsteckbeleg_kasten_einlegen_entnehmen(fenster, monkeypatch):
    # SD 1157: kein Vorsteckschacht, der Kasten ist verborgen
    assert fenster.dock_beleg.isHidden()
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6316", "ifss")
    assert not fenster.dock_beleg.isHidden()
    k = fenster.beleg
    fenster.aktualisieren()
    assert k.einlegen.isEnabled() and not k.entnehmen.isEnabled() and "leer" in k.zustand.text()
    k.laenge.setValue(120)
    k.breite.setValue(90)
    k.einlegen.click()
    st = fenster.emu.printer_beleg_state()
    assert st["eingelegt"] == 1 and st["breite_px"] > 0
    assert not k.einlegen.isEnabled() and k.entnehmen.isEnabled()
    assert "Lichtschranke" in k.zustand.text() or "Schacht" in k.zustand.text()
    assert not k.ansicht.blatt._kopf_sichtbar           # Beleg liegt nicht unter der Druckzeile
    k.entnehmen.click()
    assert fenster.emu.printer_beleg_state()["eingelegt"] == 0
    assert k.einlegen.isEnabled() and "leer" in k.zustand.text()


# ─── Die drei Auswahlfelder: Grundgeraet -> Interface-Kassette -> Speicherkassette (WP12, Entwurf 49 §14) ──

def test_speicherkassette_feld_immer_sichtbar_vorgabe_markiert_und_hinweis(fenster):
    e = fenster.einst_drucker
    assert not e.rom.isHidden() and e.rom.count() == 2                  # SD 1157: repariert + original
    assert e.rom.currentData() == "sd1157-repariert" and "(Vorgabe)" in e.rom.currentText()
    assert e.rom_text.text() == "Hinweise siehe Handbuch"            # Beschreibung der Saetze im Handbuch (2026-12-21)
    # K6316: ein Satz je Modul - das Feld bleibt trotzdem sichtbar (dieselben drei Felder fuer alle Geraete)
    fenster._neu_anlegen(geraet="k6316", interface="v24")
    assert not e.rom.isHidden() and e.rom.count() == 1 and e.rom.currentData() == "k6316-v24"
    fenster.takt.stop()
    fenster._neu_anlegen(geraet="sd1157")
    assert not e.rom.isHidden() and e.rom.count() == 2
    fenster.takt.stop()


def test_filterregel_der_oberflaeche_geraet_interface_speicherkassette(fenster, monkeypatch):
    """Interface-Kassetten nur die des Geraets, Speicherkassetten nur die zu Geraet UND Interface (K6311: 12128062 nur V.24,
    13325212 nur IFSS - WP11-Befund); ein Wechsel des Interfaces setzt die Speicherkassette auf die Vorgabe der Kombination."""
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    for geraet in ("sd1157", "k6316", "k6313", "k6314", "k6311"):
        waehle(fenster, geraet)
        assert [e.interface.itemData(i) for i in range(e.interface.count())] == ["ifss", "v24"], geraet
        assert e.geraet.currentData() == geraet
    waehle(fenster, "k6311", "v24")
    schluessel = [e.rom.itemData(i) for i in range(e.rom.count())]
    assert schluessel == ["k6311-12128062", "k6311-12128062_1"] and e.rom.currentData() == "k6311-12128062"
    waehle(fenster, "k6311", "ifss")
    assert [e.rom.itemData(i) for i in range(e.rom.count())] == ["k6311-13325212"] and fenster._rom == "k6311-13325212"
    # IFSS-Modul ohne Schalter: Reiter DIL-Schalter trotzdem da, nur mit den festen Werten (2026-12-21)
    assert fenster.reiter.isTabVisible(fenster.reiter.indexOf(fenster.einst_dil))
    assert not fenster.einst_dil._boxen and not fenster.einst_dil._gruppen
    assert "7O1" in fenster.beschreibung.dil_hinweis and "DTR" in fenster.beschreibung.dil_hinweis
    waehle(fenster, "k6313", "v24")
    v24 = [e.rom.itemData(i) for i in range(e.rom.count())]
    assert "k6313-53538500" in v24 and e.rom.currentData() == "k6313-33538013"
    e.rom.setCurrentIndex(e.rom.findData("k6313-53538500"))
    fenster.takt.stop()
    assert fenster._rom == "k6313-53538500"
    waehle(fenster, "k6313", "ifss")                                     # 53538500 laeuft nicht an IFSS: Vorgabe der Kombination
    assert "k6313-53538500" not in [e.rom.itemData(i) for i in range(e.rom.count())]
    assert fenster._rom == "k6313-33538013" and e.rom.currentData() == "k6313-33538013"


@pytest.mark.parametrize("geraet", ["sd1157", "k6316", "k6313", "k6314", "k6311"])
@pytest.mark.parametrize("interface", ["v24", "ifss"])
def test_jede_kombination_startet_und_das_bedienfeld_passt(fenster, monkeypatch, geraet, interface):
    """Jede Kombination Grundgeraet x Interface-Kassette legt den Drucker an; Bedienfeld, Statuszeile, Reiter *Schnittstellen*
    und Speicherkassette folgen der Wahl."""
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, geraet, interface)
    assert (fenster._geraet, fenster._interface) == (geraet, interface)
    assert fenster.beschreibung is typen.beschreibung(geraet, interface)
    assert fenster.bedienfeld.beschreibung is fenster.beschreibung and fenster.emu.machine == "printer"
    name = "V.24" if interface == "v24" else "IFSS"
    assert [b.info.name for b in fenster.seriell.bloecke()] == [name]
    assert fenster.st_verbindung.text.text() == f"{name}: nicht verbunden"
    assert e.geraet.currentData() == geraet and e.interface.currentData() == interface and e.rom.currentData() == fenster._rom
    assert fenster._rom and fenster.windowTitle().startswith("Drucker ")
    for n in (t.name for t in fenster.beschreibung.tasten):
        assert fenster.bedienfeld.knopf(n) is not None, n
    lauf(fenster, 200, schritt=20000, aktualisieren_jeden=100)          # die Firmware laeuft an
    assert fenster.emu.gelaufene_takte() > 0


def test_konfiguration_geraet_interface_rom_rundlauf_und_unbekanntes_wird_zur_vorgabe(qapp, tmp_path):
    from app.printertool.fenster import PrinterWindow
    daten = {"general": {"geraet": "k6311", "interface": "ifss", "rom": "k6311-13325212"}}
    f = PrinterWindow(konfig_daten=daten, konfig_pfad=str(tmp_path / "c.yaml"), autostart=False)
    try:
        assert (f._geraet, f._interface, f._rom) == ("k6311", "ifss", "k6311-13325212")
        assert f.konfig_lesen()["general"]["interface"] == "ifss"
    finally:
        f.takt.beenden()
        f.close()
    # Unbekanntes (auch die alten Schluessel `model`/`rom: repariert`): Vorgabe, nie ein Fehler
    for unbekannt in ({"general": {"model": "k6313-ifss"}, "printer": {"rom": {"sd1157": "original"}}},
                      {"general": {"geraet": "k9999", "interface": "x", "rom": "gibtsnicht"}},
                      {"general": {"geraet": "k6311", "interface": "v24", "rom": "k6311-13325212"}}):   # Satz laeuft dort nicht
        f = PrinterWindow(konfig_daten=unbekannt, konfig_pfad=str(tmp_path / "c.yaml"), autostart=False)
        try:
            if unbekannt["general"].get("geraet") == "k6311":
                assert (f._geraet, f._interface, f._rom) == ("k6311", "v24", "k6311-12128062")
            else:
                assert (f._geraet, f._interface, f._rom) == ("sd1157", "ifss", "sd1157-repariert")
        finally:
            f.takt.beenden()
            f.close()


def test_ohne_katalog_startet_der_drucker_nicht_mit_klarer_meldung(qapp, tmp_path, monkeypatch):
    """WP9: kein Rueckfall auf ein eingebettetes Abbild - der Kern meldet den fehlenden Katalog (main.py gibt die Meldung aus)."""
    from app.printertool.fenster import PrinterWindow
    monkeypatch.setenv("K1520_PRINTER_ROMS", str(tmp_path / "gibtsnicht.yaml"))
    with pytest.raises(RuntimeError, match="drucker_roms.yaml nicht gefunden"):
        PrinterWindow(konfig_daten={}, konfig_pfad=str(tmp_path / "c.yaml"), autostart=False)


# ─── Selbsttest-Aktion, Standard zuruecksetzen, Fenstertitel ─────────────────

@pytest.mark.parametrize("geraet, interface", [("sd1157", "ifss"), ("k6313", "v24"), ("k6316", "ifss"), ("k6311", "v24")])
def test_selbsttest_aktion_loest_den_selbsttest_jedes_geraets_aus(fenster, monkeypatch, geraet, interface):
    """Drucker ▸ Selbsttest haelt die Tasten des Geraets beim Einschalten (mit der Maus unmoeglich) bzw. tippt sie offline."""
    e = fenster.einst_drucker
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    if geraet != "sd1157":
        waehle(fenster, geraet, interface)
        lauf(fenster, 1500, schritt=20000, aktualisieren_jeden=50)           # angelaufen (K6311: ON LINE)
    assert fenster.act_selbsttest.isEnabled()
    fenster.act_selbsttest.trigger()
    fenster.takt.stop()                                                      # der Neustart startet den Takt: der Test fuehrt selbst
    for _ in range(80):
        lauf(fenster, 100, schritt=20000, aktualisieren_jeden=1)
        if not fenster._selbsttest_schritte and fenster.blatt.punkte_zaehlen() > 1000:
            break
    assert not fenster._selbsttest_schritte, "Ablauf nicht zu Ende"
    assert fenster.blatt.punkte_zaehlen() > 1000


def test_fenstertitel_folgt_geraet_und_interface(fenster, monkeypatch):
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    assert fenster.windowTitle() == "Drucker SD 1157/264 (IFSS)"
    waehle(fenster, "k6313", "v24")
    assert fenster.windowTitle() == "Drucker K6313 (V.24)"
    waehle(fenster, "k6311", "v24")
    assert fenster.windowTitle() == "Drucker K6311 (V.24)"                  # ohne den Zusatz "Hardware erschlossen"
    waehle(fenster, "k6311", "ifss")
    assert fenster.windowTitle() == "Drucker K6311 (IFSS)"


def test_standard_zuruecksetzen_stellt_kaesten_ansicht_und_tempo_her_und_speichert(fenster, monkeypatch, tmp_path):
    from app.printertool import konfig
    from PySide6.QtWidgets import QApplication
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    QApplication.processEvents()
    # Auslieferung: Einstellungen oben, Bedienfeld darunter (unten rechts)
    assert fenster.dock_einstellungen.geometry().top() < fenster.dock_bedienfeld.geometry().top()
    e = fenster.einst_drucker
    e.tempo.setCurrentIndex(e.tempo.findData(5.0))
    fenster.act_einpassen.setChecked(False)
    fenster.act_folgen.setChecked(False)
    fenster.splitDockWidget(fenster.dock_bedienfeld, fenster.dock_einstellungen, Qt.Vertical)   # umgestellt
    fenster.act_standard.trigger()
    QApplication.processEvents()
    assert fenster.dock_einstellungen.geometry().top() < fenster.dock_bedienfeld.geometry().top()
    assert e.tempo.currentData() == 1.0
    assert fenster.blatt.einpassen() and fenster.blatt.folgen()
    gespeichert = konfig.laden(str(tmp_path / "k1520printer.yaml"))
    assert gespeichert["general"]["speed"] == 1.0 and gespeichert["general"]["geraet"] == "sd1157"


def test_oberflaeche_kaesten_auswahlfelder_und_mausrad(fenster, monkeypatch):
    """2026-12-21: Bedienfeld so hoch wie sein Inhalt (nicht so hoch wie die Einstellungen), DIL-Auswahlfelder passen in den
    Kasten (kein waagerechter Rollbalken), Mausrad ueber einem Auswahlfeld rollt den Kasten statt den Wert zu aendern, der
    aufgeklappte Monitor liegt ueber seinen Knoepfen statt darunter, Blattgroesse in der Statuszeile."""
    from PySide6.QtCore import QPoint, QPointF
    from PySide6.QtGui import QWheelEvent
    from PySide6.QtWidgets import QApplication, QScrollArea
    monkeypatch.setattr(QMessageBox, "question", staticmethod(lambda *a, **k: QMessageBox.Yes))
    waehle(fenster, "k6313", "v24")                  # Geraet mit DIL-Gruppen (Auswahlfelder)
    fenster._kaesten_vorgabe()
    fenster.resize(1280, 760)
    fenster.show()
    for _ in range(5):
        QApplication.processEvents()
    assert fenster.dock_bedienfeld.height() < fenster.dock_einstellungen.height()
    assert not fenster.dock_bedienfeld.widget().verticalScrollBar().isVisible(), "Bedienfeld ganz sichtbar"
    fenster.reiter.setCurrentWidget(fenster.einst_dil)
    QApplication.processEvents()
    for sa in fenster.einst_dil.findChildren(QScrollArea) + [fenster.dock_einstellungen.widget()]:
        assert not sa.horizontalScrollBar().isVisible()
    a = fenster.einst_dil._gruppen[0][1]
    vorher = a.currentIndex()
    p = QPointF(a.width() / 2, a.height() / 2)
    QApplication.sendEvent(a, QWheelEvent(p, a.mapToGlobal(p), QPoint(), QPoint(0, -120), Qt.NoButton, Qt.NoModifier,
                                          Qt.NoScrollPhase, False))
    assert a.currentIndex() == vorher
    fenster.reiter.setCurrentWidget(fenster.seriell)
    b = fenster.seriell.bloecke()[0]
    b.monitor_knopf.setChecked(True)
    for _ in range(5):
        QApplication.processEvents()
    m = b.monitor
    unten_text = m.text.mapTo(fenster, QPoint(0, m.text.height())).y()
    assert m.anhalten.mapTo(fenster, QPoint(0, 0)).y() >= unten_text, "Knoepfe unter dem Textfeld, nicht darin"
    fenster.aktualisieren()
    assert fenster.st_blatt.text.text().startswith("Blatt ") and "Zoll" in fenster.st_blatt.text.text()
    assert "reset" not in aktionen.LEISTE and {"zoom_ein", "zoom_aus", "endlos", "leselinien"} <= set(aktionen.LEISTE)


def test_text_kopieren_im_menue_und_per_rechtsklick(fenster):
    """Datei ▸ Text kopieren und das Kontextmenue des Blatts sind dieselbe Aktion; sie legt den gedruckten Text
    (Textschicht, Entwurf 49 §16) in die Zwischenablage."""
    from PySide6.QtCore import Qt
    from PySide6.QtWidgets import QApplication
    datei = next(m for m in fenster.menuBar().findChildren(type(fenster.menuBar().addMenu("x")))
                 if m.title() == "&Datei")
    assert fenster.act_text_kopieren in datei.actions()
    assert fenster.blatt.contextMenuPolicy() == Qt.ActionsContextMenu
    assert fenster.blatt.actions() == [fenster.act_text_kopieren]
    QApplication.clipboard().setText("")
    fenster.act_text_kopieren.trigger()
    assert "keinen Text" in fenster.statusBar().currentMessage()
    selbsttest(fenster)
    fenster.act_text_kopieren.trigger()
    text = QApplication.clipboard().text()
    assert text.count("\n") >= 3 and "ABC" in text.replace(" ", "")
    assert "Zwischenablage" in fenster.statusBar().currentMessage()


def test_v24_vorgabe_9600_8n1_dtr_in_statuszeile_und_beim_zuruecksetzen(qapp, tmp_path):
    """V.24-Kassetten stehen ab Werk auf 9600 Baud 8N1 DTR (Festlegung 2026-12-21); die Statuszeile zeigt die Werte, die die
    Firmware in die SIO geschrieben hat, und das Protokoll; *Standard zuruecksetzen* stellt die DIL-Schalter zurueck."""
    from app.printertool import typen
    from app.printertool.fenster import PrinterWindow
    f = PrinterWindow(konfig_daten={"general": {"geraet": "k6313", "interface": "v24"}},
                      konfig_pfad=str(tmp_path / "k.yaml"), autostart=False)
    try:
        f.takt.stop()
        assert typen.protokoll(f.beschreibung, f._dil) == "DTR"
        lauf(f, 300, aktualisieren_jeden=50)
        for b in f.seriell.bloecke():
            b.aktualisieren()
        f.aktualisieren()
        assert f.st_komm.text.text() == "9600 8N1 DTR"
        f._schalter(typen._k6313_id(17, 1), True)          # XON/XOFF
        f._schalter(typen._k6313_id(18, 1), False)         # 7 Datenbits
        assert f._dil != f.beschreibung.dil_vorgabe
        assert typen.protokoll(f.beschreibung, f._dil) == "XON/XOFF"
        f._standard_zuruecksetzen(fragen=False)
        assert f._dil == f.beschreibung.dil_vorgabe
        assert f.emu.printer_switch_get(typen._k6313_id(18, 1)) == 1
        assert f.act_ton.isChecked() and f.emu.audio_status() == "stumm"   # Summer an, Tests: Stumm-Backend
        f.act_ton.setChecked(False)
        assert f.emu.audio_status() == "aus"
    finally:
        f.takt.beenden()
        f.close()


def test_v24_vorgaben_der_anderen_geraete():
    from app.printertool import typen
    for g in ("k6311", "k6313", "k6314", "k6316"):
        b = typen.beschreibung(g, "v24")
        assert typen.protokoll(b, b.dil_vorgabe) == "DTR", g
