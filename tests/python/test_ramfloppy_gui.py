"""NANOS-RAF und OSS in der Oberflaeche (Entwurf 55 K2/K3): Auswahlfeld, Konfiguration, Stand-by, Konflikt."""

from pathlib import Path

import pytest

from conftest import requires_core

pytestmark = requires_core
pytest.importorskip("PySide6", reason="PySide6 nicht installiert")

NANOS = ["nanos1", "nanos2", "nanos3", "nanos4"]


@pytest.fixture
def konfig_ordner(tmp_path, monkeypatch):
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path / "xdg"))
    from app import config_io
    ordner = Path(config_io.default_config_dir())
    ordner.mkdir(parents=True, exist_ok=True)
    return ordner


def _fenster(qapp, maschine="a5120"):
    from app import profil as profile
    from app.ui.main_window import MainWindow
    w = MainWindow(None, profil=profile.profil(maschine))
    w.show()
    qapp.processEvents()
    return w


def _zu(w, qapp):
    w.close()
    qapp.processEvents()


def _waehle(w, qapp, typ):
    box = w.settings_widget.raf_combo
    idx = box.findData(typ)
    assert idx >= 0, typ
    box.setCurrentIndex(idx)
    qapp.processEvents()


@pytest.mark.parametrize("maschine", ["k8915", "prg710", "pc1715"])
def test_nur_im_a5120_programm(qapp, konfig_ordner, maschine):
    w = _fenster(qapp, maschine)
    try:
        box = w.settings_widget.raf_combo
        assert all(box.findData(t) < 0 for t in NANOS + ["oss", "mkd256", "mkd512"])
        w._apply_config({"machine": {"ramfloppy": "nanos1"}})
        assert w.emulator.ramfloppy_variant == "" and w._raf == "none"
    finally:
        _zu(w, qapp)


def test_auswahl_und_nie_beide(qapp, konfig_ordner):
    w = _fenster(qapp)
    try:
        for typ in NANOS:
            _waehle(w, qapp, typ)
            assert w.emulator.ramfloppy_variant == typ
            assert w.emulator.raf_variant == ""
            assert w.settings_widget.raf_standby_box.isEnabled()
        _waehle(w, qapp, "raf512")
        assert w.emulator.raf_variant == "raf512" and w.emulator.ramfloppy_variant == ""
    finally:
        _zu(w, qapp)


def test_oss_ohne_standby(qapp, konfig_ordner):
    w = _fenster(qapp)
    try:
        sw = w.settings_widget
        _waehle(w, qapp, "nanos1")
        sw.raf_standby_box.setChecked(True)
        _waehle(w, qapp, "oss")
        assert w.emulator.ramfloppy_variant == "oss" and w.emulator.raf_variant == ""
        assert not sw.raf_standby_box.isEnabled()
    finally:
        _zu(w, qapp)
    assert not (konfig_ordner / "oss_a5120emu.bin").exists()
    assert not (konfig_ordner / "raf_a5120emu.bin").exists()
    w = _fenster(qapp)
    try:
        assert w.emulator.ramfloppy_variant == "oss"
        assert not w.settings_widget.raf_standby_box.isEnabled()
        _waehle(w, qapp, "raf512")
        assert w.settings_widget.raf_standby_box.isEnabled()
    finally:
        _zu(w, qapp)
    assert not (konfig_ordner / "oss_a5120emu.bin").exists()


@pytest.mark.parametrize("typ,kb", [("mkd256", 256), ("mkd512", 512)])
def test_mkd_auswahl_standby_und_netz(qapp, konfig_ordner, tmp_path, typ, kb):
    daten = bytes((i * 13 + 7) & 0xFF for i in range(kb * 1024))
    w = _fenster(qapp)
    try:
        _waehle(w, qapp, typ)
        assert w.emulator.ramfloppy_variant == typ and w.emulator.raf_variant == ""
        assert w.settings_widget.raf_standby_box.isEnabled()
        w.settings_widget.raf_standby_box.setChecked(True)
        quelle = tmp_path / "q.bin"
        quelle.write_bytes(daten)
        assert w.emulator.ramfloppy_load(quelle)
        w._on_net_changed({**w._net, "enabled": True, "basis": 0x88})
        qapp.processEvents()
        assert not w.emulator.net_installed()
        assert "88H" in w._net_fehler and "MKD256" in w._net_fehler
    finally:
        _zu(w, qapp)
    assert (konfig_ordner / f"{typ}_a5120emu.bin").read_bytes() == daten


def test_konfiguration(qapp, konfig_ordner):
    w = _fenster(qapp)
    try:
        _waehle(w, qapp, "nanos2")
        assert w._gather_config()["machine"] == {"raf": "none", "raf_standby": False,
                                                 "ramfloppy": "nanos2"}
    finally:
        _zu(w, qapp)
    w = _fenster(qapp)
    try:
        assert w.emulator.ramfloppy_variant == "nanos2"
        assert w.settings_widget.raf_value() == "nanos2"
        # Aeltere Konfiguration ohne den Schluessel: unveraendert.
        w._apply_config({"machine": {"raf": "raf128"}})
        assert w.emulator.raf_variant == "raf128" and w.emulator.ramfloppy_variant == ""
        assert "ramfloppy" not in w._gather_config()["machine"]
    finally:
        _zu(w, qapp)


def test_standby_je_typ_eigene_datei(qapp, konfig_ordner, tmp_path):
    daten = bytes((i * 11 + 5) & 0xFF for i in range(256 * 1024))
    w = _fenster(qapp)
    try:
        _waehle(w, qapp, "nanos1")
        w.settings_widget.raf_standby_box.setChecked(True)
        quelle = tmp_path / "q.bin"
        quelle.write_bytes(daten)
        assert w.emulator.ramfloppy_load(quelle)
    finally:
        _zu(w, qapp)
    ablage = konfig_ordner / "nanos1_a5120emu.bin"
    assert ablage.read_bytes() == daten
    assert not (konfig_ordner / "raf_a5120emu.bin").exists()
    w = _fenster(qapp)
    try:
        assert w.emulator.ramfloppy_peek(4097) == daten[4097]
        _waehle(w, qapp, "nanos2")          # andere Datei: die von nanos1 bleibt
        assert w.emulator.ramfloppy_peek(4097) == 0
    finally:
        _zu(w, qapp)
    assert ablage.read_bytes() == daten


def test_netz_auf_c0_wird_verstaendlich_gemeldet(qapp, konfig_ordner):
    w = _fenster(qapp)
    try:
        _waehle(w, qapp, "nanos1")
        net = {**w._net, "enabled": True, "basis": 0xC0}
        w._on_net_changed(net)
        qapp.processEvents()
        assert w.emulator.ramfloppy_variant == "nanos1"
        assert not w.emulator.net_installed()
        assert "C0H" in w._net_fehler and "NANOS-RAF" in w._net_fehler
    finally:
        _zu(w, qapp)
