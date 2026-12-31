"""Der Launcher von DiskKatalog (app/diskkatalog/ui) - headless, ohne echten Browser."""

from __future__ import annotations

import copy
import json
import os
import signal
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path

import pytest

pytest.importorskip("PySide6")

from PySide6.QtCore import QEventLoop, QTimer
from PySide6.QtGui import QCloseEvent
from PySide6.QtWidgets import QApplication, QDialog, QFileDialog, QMessageBox

from conftest import PROJECT_ROOT
from diskkatalog_hilfe import baue_archiv

from app import programme
from app.diskkatalog import konfig as konfiguration
from app.diskkatalog import main as haupt
from app.diskkatalog.dienst import Dienst, laufende_instanz
from app.diskkatalog.modelle import SammlungFehler
from app.diskkatalog.ui import fenster as F
from app.diskkatalog.ui.einstellungen import EinstellungenDialog

FRIST = 20.0


@pytest.fixture(scope="module")
def qapp():
    return QApplication.instance() or QApplication([])


@pytest.fixture(autouse=True)
def abgeschottet(tmp_path, monkeypatch):
    """Eigene Benutzerordner, eigene Konfiguration, nie ein echter Browser."""
    monkeypatch.setenv("HOME", str(tmp_path / "heim"))
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path / "config"))
    monkeypatch.setenv("K1520_DATA", str(tmp_path / "daten"))
    monkeypatch.setenv(konfiguration.UMGEBUNG, str(tmp_path / "diskkatalog.yaml"))
    geoeffnet = []
    monkeypatch.setattr(F.QDesktopServices, "openUrl",
                        lambda url: geoeffnet.append(url.toString()) or True)
    monkeypatch.setattr(F.webbrowser, "open", lambda url: pytest.fail("echter Browser"))
    return geoeffnet


def warte(bedingung, frist=FRIST):
    """Die Ereignisschleife drehen, bis die Bedingung gilt."""
    ende = time.monotonic() + frist
    while not bedingung():
        assert time.monotonic() < ende, "Bedingung nie erfuellt"
        schleife = QEventLoop()
        QTimer.singleShot(10, schleife.quit)
        schleife.exec()


def schreibe_konfig(**werte):
    k = konfiguration.laden()
    for name, wert in werte.items():
        setattr(k, name, wert)
    konfiguration.schreiben(k)
    return k


@pytest.fixture
def launcher(qapp, tmp_path):
    offen = []

    def neu(*, start=True, **werte):
        k = schreibe_konfig(**werte)
        f = F.Launcher(k)
        offen.append(f)
        if start:
            f.starten()
            warte(lambda: not f._beschaeftigt)
        return f

    yield neu
    for f in offen:
        f.abschliessen()
        f.deleteLater()
    qapp.processEvents()


@pytest.fixture
def archiv(tmp_path):
    ordner = tmp_path / "archiv"
    baue_archiv(ordner / "eins.zip", label="Eins")
    return str(ordner)


def instanzdatei(konfig):
    return Path(str(konfiguration.datenbank_pfad(konfig)) + ".instanz")


def dienstfaeden():
    return [t.name for t in threading.enumerate()
            if t.name.startswith(("diskkatalog", "auftrag-")) and t.is_alive()]


class OffeneAuftraege:
    """So tun, als warte ein Auftrag."""

    def __init__(self, monkeypatch, f, zahl=2):
        self.zahl = zahl
        monkeypatch.setattr(f, "_offene", lambda: self.zahl)


# ─── Start und Anzeige ────────────────────────────────────────────────────────

def test_erststart_ohne_archivordner_fuehrt_zur_ordnerwahl(launcher):
    f = launcher()
    assert f.laeuft and f.isVisible()
    assert f.hinweis.isVisible() and "Archivordner" in f.hinweis.text()
    assert "kein Archivordner" in f.st_zustand.text()
    assert not f.btn_abgleich.isEnabled()
    assert f.btn_browser.isEnabled()


def test_ordnerwahl_speichert_und_gleicht_ab(launcher, archiv, monkeypatch, tmp_path):
    f = launcher(intervall=0.2)
    eingang = tmp_path / "eingang"
    eingang.mkdir()
    monkeypatch.setattr(QFileDialog, "getExistingDirectory", lambda *a: archiv)
    f.btn_archiv.click()
    warte(lambda: not f._beschaeftigt)
    monkeypatch.setattr(QFileDialog, "getExistingDirectory", lambda *a: str(eingang))
    f.act_eingang.trigger()
    warte(lambda: not f._beschaeftigt)
    gespeichert = konfiguration.laden()
    assert gespeichert.archiv_ordner == archiv
    assert gespeichert.eingang_ordner == str(eingang)
    assert f.feld_archiv.text() == archiv and not f.hinweis.isVisible()

    warte(lambda: (f.status_holen(), f.st_bestand.text().startswith("1 Disketten"))[1])
    assert f.st_zustand.text() == "läuft"
    assert f.st_auftraege.text() == "0"
    assert "neu" in f.st_abgleich.text()


def test_abgebrochene_ordnerwahl_aendert_nichts(launcher, monkeypatch):
    f = launcher()
    monkeypatch.setattr(QFileDialog, "getExistingDirectory", lambda *a: "")
    f.archiv_waehlen()
    assert not f._beschaeftigt and f.konfig.archiv_ordner == ""


def test_fehlender_ordner_wird_gemeldet(launcher, tmp_path):
    f = launcher(archiv_ordner=str(tmp_path / "weg"))
    warte(lambda: f.st_zustand.text() == "Ordner fehlt")
    assert not (tmp_path / "weg").exists()


def test_jetzt_abgleichen_und_fehlende_entfernen(launcher, archiv, monkeypatch):
    f = launcher(archiv_ordner=archiv, intervall=3600.0)
    angestossen = []
    monkeypatch.setattr(f.dienst.ueberwacher, "anstossen", angestossen.append)
    f.btn_abgleich.click()
    warte(lambda: angestossen == [False])
    f.status = {"abgleich": {"letzter": {"rueckfrage": 3}}}
    f._anzeigen()
    assert f.btn_fehlende.isVisible() and "3 fehlende" in f.btn_fehlende.text()
    monkeypatch.setattr(QMessageBox, "question", lambda *a: QMessageBox.No)
    f.btn_fehlende.click()
    monkeypatch.setattr(QMessageBox, "question", lambda *a: QMessageBox.Yes)
    f.btn_fehlende.click()
    warte(lambda: angestossen == [False, True])


def test_ereignisse_kommen_im_gui_faden_an(launcher):
    f = launcher()
    # Ohne echten Abgleich blendete eine noch laufende Statusabfrage den Balken wieder aus.
    f.takt.stop()
    warte(lambda: f.status and not f._status_offen)
    f.dienst.ereignisse.melden("abgleich_fortschritt", {"erledigt": 2, "gesamt": 5})
    warte(lambda: f.balken.isVisible())
    assert (f.balken.value(), f.balken.maximum()) == (2, 5)
    f.dienst.ereignisse.melden("auftrag", {"id": 7, "zustand": "fehler", "meldung": "kaputt"})
    warte(lambda: "kaputt" in f.meldungen.toPlainText())
    assert not f.balken.isVisible() or f.balken.value() == 2


# ─── Einstellungen ───────────────────────────────────────────────────────────

def test_einstellungen_werden_uebernommen_und_gespeichert(launcher, monkeypatch):
    f = launcher(laufwerk={"drive": "a", "cyls": 80, "heads": 2, "fremd": 1})

    def ausfuellen(dialog):
        dialog.sammler.setText(" Test Sammler ")
        dialog.intervall.setValue(30)
        dialog.unterordner.setChecked(False)
        dialog.volltext.setChecked(False)
        dialog.laufwerk.setCurrentText("b")
        dialog.zylinder.setValue(40)
        dialog.koepfe.setValue(1)
        return QDialog.Accepted

    monkeypatch.setattr(EinstellungenDialog, "exec", ausfuellen)
    f.btn_einstellungen.click()
    warte(lambda: not f._beschaeftigt)
    k = konfiguration.laden()
    assert (k.sammler_name, k.intervall, k.unterordner, k.volltext) == ("Test Sammler", 30.0, False, False)
    assert k.laufwerk == {"drive": "b", "cyls": 40, "heads": 1, "fremd": 1}
    assert f.dienst.konfig.intervall == 30.0


def test_neuer_port_startet_den_dienst_neu(launcher):
    f = launcher()
    erst = f.dienst.http.port
    frei = socket.socket()
    frei.bind(("127.0.0.1", 0))
    port = frei.getsockname()[1]
    frei.close()
    neu = copy.deepcopy(f.konfig)
    neu.port = port
    f.uebernehmen(neu)
    warte(lambda: not f._beschaeftigt)
    assert f.laeuft and f.dienst.http.port != erst
    assert konfiguration.laden().port == port


def test_neuer_port_wird_bei_offenen_auftraegen_abgelehnt(launcher, monkeypatch):
    f = launcher()
    monkeypatch.setattr(f.dienst.auftraege, "liste", lambda **kw: [{"id": 1, "art": "x"}])
    meldungen = []
    monkeypatch.setattr(QMessageBox, "warning", lambda *a: meldungen.append(a[2]))
    neu = copy.deepcopy(f.konfig)
    neu.port = 40000
    f.uebernehmen(neu)
    warte(lambda: meldungen)
    assert f.konfig.port == 0 and konfiguration.laden().port == 0 and f.laeuft


def test_abgelehnter_ordnerwechsel_behaelt_den_alten_wert(launcher, archiv, monkeypatch,
                                                          tmp_path):
    f = launcher(archiv_ordner=archiv)
    monkeypatch.setattr(f.dienst.auftraege, "liste", lambda **kw: [{"id": 1, "art": "x"}])
    meldungen = []
    monkeypatch.setattr(QMessageBox, "warning", lambda *a: meldungen.append(a[2]))
    monkeypatch.setattr(QFileDialog, "getExistingDirectory", lambda *a: str(tmp_path))
    f.archiv_waehlen()
    warte(lambda: meldungen)
    assert "Aufträge" in meldungen[0]
    assert f.feld_archiv.text() == archiv == f.dienst.konfig.archiv_ordner
    assert konfiguration.laden().archiv_ordner == archiv and f.laeuft


def test_nach_gescheitertem_uebernehmen_laeuft_wieder_das_alte(launcher, monkeypatch):
    f = launcher()
    echt = Dienst.konfig_uebernehmen

    def bricht(dienst, konfig):
        if konfig.port:
            dienst.stop()
            raise SammlungFehler("port", "Kein Port frei")
        echt(dienst, konfig)

    monkeypatch.setattr(Dienst, "konfig_uebernehmen", bricht)
    meldungen = []
    monkeypatch.setattr(QMessageBox, "warning", lambda *a: meldungen.append(a[2]))
    neu = copy.deepcopy(f.konfig)
    neu.port = 1
    f.uebernehmen(neu)
    warte(lambda: meldungen)
    assert "Kein Port frei" in meldungen[0]
    assert f.laeuft and f.dienst.http is not None and f.dienst.konfig.port == 0


# ─── Browser ─────────────────────────────────────────────────────────────────

def test_im_browser_holt_jedes_mal_einen_frischen_startlink(launcher, abgeschottet, caplog):
    caplog.set_level("DEBUG")
    f = launcher()
    f.btn_browser.click()
    warte(lambda: len(abgeschottet) == 1)
    f.btn_browser.click()
    warte(lambda: len(abgeschottet) == 2)
    assert all("?schluessel=" in a for a in abgeschottet)
    assert abgeschottet[0] != abgeschottet[1]
    for adresse in abgeschottet:
        schluessel = adresse.split("=", 1)[1]
        assert schluessel not in caplog.text
        assert schluessel not in f.meldungen.toPlainText()


def test_ohne_browser_wird_die_adresse_angezeigt(launcher, monkeypatch, qapp):
    f = launcher()
    monkeypatch.setattr(F.QDesktopServices, "openUrl", lambda url: False)
    monkeypatch.setattr(F.webbrowser, "open", lambda url: False)
    gezeigt = []

    def ansehen(dialog):
        dialog.btn_kopieren.click()
        gezeigt.append((dialog.feld.text(), QApplication.clipboard().text()))
        return 0

    monkeypatch.setattr(F.AdresseDialog, "exec", ansehen)
    f.btn_browser.click()
    warte(lambda: gezeigt)
    assert "?schluessel=" in gezeigt[0][0] and gezeigt[0][0] == gezeigt[0][1]


def test_browserfehler_ist_kein_absturz(monkeypatch):
    def kaputt(*a):
        raise OSError("nix")

    monkeypatch.setattr(F.QDesktopServices, "openUrl", kaputt)
    monkeypatch.setattr(F.webbrowser, "open", kaputt)
    assert F.browser_oeffnen("http://127.0.0.1:1/") is False


# ─── Dienst beenden, Start-Fehler, zweite Instanz ────────────────────────────

def test_dienst_beenden_und_wieder_starten(launcher):
    f = launcher()
    f.btn_dienst.click()
    warte(lambda: not f.laeuft and not f._beschaeftigt)
    assert f.st_zustand.text() == "gestoppt" and f.dienst.http is None
    assert not f.btn_browser.isEnabled() and f.btn_dienst.text() == "Dienst starten"
    assert not instanzdatei(f.konfig).exists()
    f.btn_dienst.click()
    warte(lambda: f.laeuft and not f._beschaeftigt)
    assert f.btn_browser.isEnabled()


def test_fehler_beim_start(launcher, monkeypatch):
    def bricht(self):
        raise SammlungFehler("port", "Kein Port frei: belegt")

    monkeypatch.setattr(Dienst, "start", bricht)
    meldungen = []
    monkeypatch.setattr(QMessageBox, "warning", lambda *a: meldungen.append(a[2]))
    f = launcher(start=False)
    f.starten()
    warte(lambda: meldungen)
    assert f.isVisible() and not f.laeuft
    assert f.st_zustand.text() == "gestoppt" and "Kein Port frei" in meldungen[0]
    assert f.btn_dienst.isEnabled() and not f.btn_browser.isEnabled()


def test_zweite_instanz_oeffnet_nur_den_browser(qapp, abgeschottet, monkeypatch):
    erster = Dienst(schreibe_konfig())
    erster.start()
    try:
        monkeypatch.setattr(F, "Launcher",
                            lambda *a, **kw: pytest.fail("kein zweites Fenster"))
        assert F.main() == 0
        assert len(abgeschottet) == 1
        assert abgeschottet[0].startswith(erster.adresse)
    finally:
        erster.stop()


def test_rennen_zweier_starts_zeigt_kein_zweites_fenster(launcher, abgeschottet, monkeypatch):
    erster = Dienst(schreibe_konfig())
    erster.start()
    try:
        # Der Sieger hat seine Instanzdatei erst beim zweiten Nachsehen geschrieben.
        antworten = [None, None]
        monkeypatch.setattr(F, "laufende_instanz",
                            lambda k: antworten.pop() if antworten else laufende_instanz(k))
        fertig = []
        f = launcher(start=False)
        f.nach_ende = lambda: fertig.append(True)
        f.starten()
        warte(lambda: fertig)
        assert not f.isVisible() and not f._gezeigt
        assert len(abgeschottet) == 1 and abgeschottet[0].startswith(erster.adresse)
        assert instanzdatei(erster.konfig).exists(), "die Datei des Siegers bleibt"
    finally:
        erster.stop()


def test_gesperrt_ohne_auffindbare_instanz_bleibt_bedienbar(launcher, monkeypatch):
    erster = Dienst(schreibe_konfig())
    erster.start()
    try:
        monkeypatch.setattr(F, "laufende_instanz", lambda k: None)
        monkeypatch.setattr(F, "INSTANZ_WARTEN", 0.2)
        meldungen = []
        monkeypatch.setattr(QMessageBox, "warning", lambda *a: meldungen.append(a[2]))
        f = launcher(start=False)
        f.starten()
        warte(lambda: meldungen)
        assert f.isVisible() and not f.laeuft and "läuft schon" in meldungen[0]
    finally:
        erster.stop()


# ─── Beenden ─────────────────────────────────────────────────────────────────

def test_schliessen_ohne_auftrag_hinterlaesst_nichts(launcher, archiv):
    f = launcher(archiv_ordner=archiv)
    datei = instanzdatei(f.konfig)
    assert datei.exists()
    f.resize(900, 700)                        # ueber der Mindestbreite auch breiter Schriften
    ereignis = QCloseEvent()
    f.closeEvent(ereignis)
    assert not ereignis.isAccepted(), "erst muss der Dienst stehen"
    warte(lambda: f.fertig)
    assert not f.isVisible() and not datei.exists() and not dienstfaeden()
    assert konfiguration.laden().fenster == {"breite": 900, "hoehe": 700}


def test_schliessen_mit_auftrag_fragt_nach(launcher, monkeypatch):
    f = launcher()
    OffeneAuftraege(monkeypatch, f)
    fragen = []

    def nein(*a):
        fragen.append(a[2])
        return QMessageBox.No

    monkeypatch.setattr(QMessageBox, "question", nein)
    f.close()
    warte(lambda: fragen and not f._fragt)
    assert "2 Aufträge" in fragen[0]
    assert f.isVisible() and f.laeuft and f.dienst.http is not None

    monkeypatch.setattr(QMessageBox, "question", lambda *a: QMessageBox.Yes)
    f.close()
    warte(lambda: f.fertig)
    assert not dienstfaeden()


def test_dienst_beenden_mit_auftrag_fragt_nach(launcher, monkeypatch):
    f = launcher()
    OffeneAuftraege(monkeypatch, f)
    fragen = []
    monkeypatch.setattr(QMessageBox, "question",
                        lambda *a: fragen.append(1) or QMessageBox.No)
    f.btn_dienst.click()
    warte(lambda: fragen)
    assert f.laeuft and f.dienst.http is not None


def test_abschliessen_baut_auch_ohne_ereignisschleife_ab(launcher):
    f = launcher()
    f.abschliessen()
    assert f.fertig and f.dienst.http is None and not dienstfaeden()


def test_main_endet_beim_schliessen(qapp, monkeypatch):
    erzeugt = []
    echt = F.Launcher

    def merken(*a, **kw):
        erzeugt.append(echt(*a, **kw))
        QTimer.singleShot(300, erzeugt[0].close)
        return erzeugt[0]

    monkeypatch.setattr(F, "Launcher", merken)
    vorher = signal.getsignal(signal.SIGTERM)
    assert F.main() == 0
    assert erzeugt[0].fertig and not dienstfaeden()
    assert signal.getsignal(signal.SIGTERM) == vorher


def test_haupteinstieg_findet_das_fenster(monkeypatch):
    monkeypatch.setattr(F, "main", lambda: 0)
    assert haupt.main([]) == 0


@pytest.mark.skipif(sys.platform.startswith("win"), reason="Signale")
@pytest.mark.parametrize("signalnummer", [signal.SIGTERM, signal.SIGINT])
def test_signal_beendet_den_echten_prozess_ohne_rest(tmp_path, signalnummer):
    konfig = schreibe_konfig(archiv_ordner=str(tmp_path))
    datei = instanzdatei(konfig)
    umgebung = dict(os.environ, QT_QPA_PLATFORM="offscreen", BROWSER="true")
    p = subprocess.Popen([sys.executable, str(PROJECT_ROOT / "app" / "diskkatalog" / "main.py")],
                         env=umgebung, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        ende = time.monotonic() + FRIST
        while not datei.exists():
            assert p.poll() is None and time.monotonic() < ende, "kein Start"
            time.sleep(0.05)
        port = json.loads(datei.read_text(encoding="utf-8"))["port"]
        p.send_signal(signalnummer)
        _, fehler = p.communicate(timeout=FRIST)
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
    assert p.returncode == 0, fehler.decode()
    assert b"Traceback" not in fehler
    assert not datei.exists()
    with pytest.raises(OSError):
        socket.create_connection(("127.0.0.1", port), timeout=2)


# ─── Menue, Handbuch, DiskTool ────────────────────────────────────────────────

def test_menue_ohne_kuerzel_und_disktool_start(launcher, monkeypatch):
    f = launcher(start=False)
    for aktion in f.findChildren(type(f.act_beenden)):
        assert aktion.shortcut().isEmpty(), aktion.text()
    gerufen = []
    monkeypatch.setattr(programme, "programm_starten", lambda k, *a: gerufen.append(k))
    f.act_disktool.trigger()
    assert gerufen == [programme.DISKTOOL]

    def bricht(*a):
        raise RuntimeError("fehlt")

    monkeypatch.setattr(programme, "programm_starten", bricht)
    monkeypatch.setattr(QMessageBox, "warning", lambda *a: gerufen.append(a[2]))
    f.act_disktool.trigger()
    assert gerufen[-1] == "fehlt"


def test_handbuch_oeffnet_auch_ohne_datei(launcher, monkeypatch, tmp_path):
    f = launcher(start=False)
    monkeypatch.setattr(F, "HANDBUCH", tmp_path / "fehlt.md")
    hilfe = f.open_help()
    assert "nicht gefunden" in hilfe.browser.toPlainText()
    assert f.open_help() is hilfe
    hilfe.close()


def test_ueber_nennt_die_fassung(launcher, monkeypatch):
    from app import version

    f = launcher(start=False)
    texte = []
    monkeypatch.setattr(QMessageBox, "about", lambda *a: texte.append(a[2]))
    f.act_ueber.trigger()
    assert version.fassung() in texte[0]
