"""K5126 in der Oberflaeche (Entwurf 55 K10): Feld Floppy-Controller, Lade-ROM des BC25 und der
Hinweis, wenn beides nicht zusammenpasst (Hinweis, keine Sperre)."""

from pathlib import Path

import pytest

from conftest import requires_core

pytestmark = requires_core


@pytest.fixture
def konfig_ordner(tmp_path, monkeypatch):
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path / "xdg"))
    from app import config_io
    ordner = Path(config_io.default_config_dir())
    ordner.mkdir(parents=True, exist_ok=True)
    return ordner


def _waehle(w, qapp, schluessel, wert):
    box = w.settings_widget.hardware_combos[schluessel]
    box.setCurrentIndex(box.findData(wert))
    qapp.processEvents()


def test_hinweis_bei_unpassendem_lade_rom(qapp, konfig_ordner):
    from app import profil
    from app.ui.main_window import MainWindow
    w = MainWindow(None, profil=profil.profil("a5120"))
    w.show()
    qapp.processEvents()
    try:
        hinweis = w.settings_widget.afs_hinweis
        assert hinweis.isHidden()
        _waehle(w, qapp, "afs", "k5126")
        assert not hinweis.isHidden() and "BC25" in hinweis.text()
        assert w.emulator.afs == "k5126"          # gewaehlt bleibt gewaehlt
        _waehle(w, qapp, "laderom", "bc25_lr3")
        assert hinweis.isHidden() and w.emulator.laderom == "bc25_lr3"
        _waehle(w, qapp, "afs", "k5122")
        assert not hinweis.isHidden() and "K5126" in hinweis.text()
        assert w.emulator.afs == "k5122"
    finally:
        w.close()
        qapp.processEvents()
