"""Signalton der Maschine (app/klingel.py): Zuwachs des Kernzaehlers -> genau ein Ton."""
import struct
import wave
import io

from app import klingel


def test_wav_ist_gueltig():
    d = klingel.wav_daten()
    w = wave.open(io.BytesIO(d))
    assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, klingel.RATE)
    assert w.getnframes() == int(klingel.RATE * klingel.DAUER_S)
    # Ein- und Ausblenden: erste und letzte Probe sind still (kein Knacken).
    assert struct.unpack("<h", d[44:46])[0] == 0
    assert struct.unpack("<h", d[-2:])[0] == 0


def _klingel(monkeypatch):
    monkeypatch.delenv("K1520_AUDIO", raising=False)   # die Tests stellen sonst stumm (conftest)
    k = klingel.Klingel()
    monkeypatch.setattr(k, "_effekt_holen", lambda: None)
    gespielt = []
    import PySide6.QtWidgets as qw
    monkeypatch.setattr(qw.QApplication, "beep", staticmethod(lambda: gespielt.append(1)))
    return k, gespielt


def test_erster_blick_und_gleichstand_piepen_nicht(monkeypatch):
    k, gespielt = _klingel(monkeypatch)
    assert not k.pruefen(5)          # Stand beim Start (z. B. Einschaltpiepen schon vorbei)
    assert not k.pruefen(5)
    assert gespielt == []


def test_zuwachs_gibt_genau_einen_ton(monkeypatch):
    k, gespielt = _klingel(monkeypatch)
    k.pruefen(0)
    assert k.pruefen(3)              # drei BEL in einem Takt verschmelzen
    assert gespielt == [1] and k.toene == 1


def test_neuer_zaehler_nach_neuanlage_piept_nicht(monkeypatch):
    k, gespielt = _klingel(monkeypatch)
    k.pruefen(7)
    assert not k.pruefen(0)
    assert k.pruefen(1)
    assert gespielt == [1]


def test_stumm(monkeypatch):
    k, gespielt = _klingel(monkeypatch)
    k.stumm = True
    k.pruefen(0)
    assert k.pruefen(1)
    assert gespielt == []


def test_k1520_audio_stumm_zaehlt_spielt_aber_nicht(monkeypatch):
    """Testlaeufe (conftest setzt K1520_AUDIO=stumm) piepen nicht im Terminal."""
    k, gespielt = _klingel(monkeypatch)
    monkeypatch.setenv("K1520_AUDIO", "stumm")
    k.pruefen(0)
    assert k.pruefen(1)
    assert gespielt == [] and k.toene == 1
