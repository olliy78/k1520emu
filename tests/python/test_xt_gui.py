"""XT-Festplattenadapter in der Oberflaeche (doc/design/55_k1520_karten.md K9).

Zeile unter *Einstellungen ▸ Allgemein*, Kasten im Reiter *Laufwerke*, Leuchte „HD“: nur im
a5120emu.  Dateidialoge werden umgangen.
"""

import dataclasses
from pathlib import Path

import pytest
import yaml

from conftest import requires_core

pytestmark = requires_core


@pytest.fixture
def konfig_ordner(tmp_path, monkeypatch):
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path / "xdg"))
    from app import config_io
    ordner = Path(config_io.default_config_dir())
    ordner.mkdir(parents=True, exist_ok=True)
    return ordner


def _fenster(qapp, maschine="a5120", **profil_anders):
    from app import profil
    from app.ui.main_window import MainWindow
    w = MainWindow(None, profil=dataclasses.replace(profil.profil(maschine), **profil_anders))
    w.show()
    qapp.processEvents()
    return w


def _zu(w, qapp):
    w.close()
    qapp.processEvents()


def _stecken(w, qapp, an=True):
    w.settings_widget.xt_gruppe.karte_box.setChecked(an)
    qapp.processEvents()


def test_konfig_abschnitt():
    from app import xt
    assert xt.normalize(None) == xt.vorgabe()
    assert xt.normalize({"enabled": "ja", "image": 3}) == xt.vorgabe()
    z = xt.normalize({"enabled": True, "image": " a.img ", "schreibschutz": True})
    assert z == {"enabled": True, "image": "a.img", "schreibschutz": True}
    assert xt.fuer_konfig(z) == z and xt.kern_param(z) == {"abbild": "a.img", "schreibschutz": True}
    assert xt.kern_param(xt.vorgabe()) is None


@pytest.mark.parametrize("maschine", ["k8915", "prg710", "pc1715", "p8000", "mc80"])
def test_nur_im_a5120(qapp, konfig_ordner, maschine):
    w = _fenster(qapp, maschine)
    try:
        assert w.xt_platte is None
        assert w.settings_widget.xt_gruppe.isHidden()
        assert "xt" not in w._gather_config()["general"]
    finally:
        _zu(w, qapp)


def test_stecken_platte_und_konfig(qapp, konfig_ordner, tmp_path):
    w = _fenster(qapp)
    pfad = str(tmp_path / "hd.img.gz")
    try:
        assert not w.settings_widget.xt_gruppe.isHidden()
        assert not w.emulator.xt_installed()
        assert not w.xt_platte.isVisibleTo(w.drives_dock.widget())
        _stecken(w, qapp)
        assert w.emulator.xt_installed()
        assert w.xt_platte.isVisibleTo(w.drives_dock.widget())
        assert w.status_widget.xt.isVisibleTo(w.status_widget)
        w.xt_platte.neue_platte(pfad, 306)
        qapp.processEvents()
        assert w.emulator.xt_image_path() == pfad, w.xt_platte.fehler_label.text()
        w.xt_platte.schutz_box.setChecked(True)
        assert w.emulator.xt_status()["schreibschutz"] == 1
        assert w._gather_config()["general"]["xt"] == {"enabled": True, "image": pfad, "schreibschutz": True}
        # Ein anderer Neuaufbau nimmt Karte, Platte und Schutz mit (Sperre wird freigegeben).
        w.settings_widget.ptapeChanged.emit(True)
        qapp.processEvents()
        assert w.emulator.xt_image_path() == pfad and w.emulator.xt_status()["schreibschutz"] == 1
        w._autosave_now()
    finally:
        _zu(w, qapp)
    assert not Path(pfad + ".lock").exists()
    w = _fenster(qapp)
    try:
        assert w.emulator.xt_image_path() == pfad and w.emulator.xt_status()["schreibschutz"] == 1
        w.xt_platte.trennen_knopf.click()
        assert w.emulator.xt_image_path() == ""
        _stecken(w, qapp, False)
        assert not w.emulator.xt_installed() and not w.status_widget.xt.isVisibleTo(w.status_widget)
    finally:
        _zu(w, qapp)


def test_fehlender_abschnitt_und_kaputtes_abbild(qapp, konfig_ordner, tmp_path):
    w = _fenster(qapp)
    try:
        _stecken(w, qapp)
        w._apply_config({"general": {}})
        assert w.emulator.xt_installed()                    # fehlender Abschnitt = nicht anfassen
        w._apply_config({"general": {"xt": {"enabled": True, "image": str(tmp_path / "fehlt.img")}}})
        qapp.processEvents()
        assert w.emulator.xt_installed() and w.emulator.xt_image_path() == ""
        assert "nicht eingelegt" in w.settings_widget.xt_gruppe.fehler_label.text()
    finally:
        _zu(w, qapp)


def test_konflikt_mit_der_aup(qapp, konfig_ordner):
    w = _fenster(qapp, aup_wahl=True)          # die AUP ist in der Oberflaeche noch nicht angeboten
    try:
        w._apply_config({"general": {"aup": True, "xt": {"enabled": True}}})
        qapp.processEvents()
        assert w.emulator.aup_installed
        assert not w.emulator.xt_installed()
        assert "40H" in w.settings_widget.xt_gruppe.fehler_label.text()
        assert not w.settings_widget.xt_gruppe.karte_box.isChecked()
    finally:
        _zu(w, qapp)
