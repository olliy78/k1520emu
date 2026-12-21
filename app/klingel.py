"""Signalton (Klingel/Summer/Piezo) der emulierten Maschine hoerbar machen.

Der Kern zaehlt jeden Signalton fortlaufend (`k1520_bell_count`): P8000-Originalterminal
(Schreibimpuls auf 8000H -> Piezophon SPK1), K8915 (Summer), MC80 (Tastatursummer).  Die
Oberflaeche fragt den Zaehler im Leuchtentakt ab und spielt bei Zuwachs EINEN kurzen Ton —
mehrere BEL innerhalb eines Takts verschmelzen wie am Geraet zu einem Ton.

Tondauer und Frequenz des echten Piezos sind unbekannt (doc/p8000/terminal_typ2.md: [U]);
gewaehlt sind 2 kHz / 120 ms, typisch fuer ein Piezophon.  Der Ton wird erst beim ersten
Bedarf erzeugt (QtMultimedia oeffnet sonst schon beim Start ein Tongeraet); fehlt
QtMultimedia oder ein Geraet, faellt es auf `QApplication.beep()` zurueck.
"""
from __future__ import annotations

import math
import os
import struct
import tempfile
from pathlib import Path

FREQUENZ_HZ = 2000
DAUER_S = 0.12
RATE = 48000


def wav_daten(frequenz: int = FREQUENZ_HZ, dauer: float = DAUER_S, rate: int = RATE) -> bytes:
    """Mono-16-Bit-WAV eines Sinustons mit 5 ms Ein-/Ausblenden (kein Knacken)."""
    n = int(rate * dauer)
    rampe = max(1, int(rate * 0.005))
    proben = bytearray()
    for i in range(n):
        h = min(1.0, i / rampe, (n - 1 - i) / rampe)
        proben += struct.pack("<h", int(12000 * h * math.sin(2 * math.pi * frequenz * i / rate)))
    kopf = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(proben), b"WAVE", b"fmt ", 16,
                       1, 1, rate, rate * 2, 2, 16, b"data", len(proben))
    return kopf + bytes(proben)


class Klingel:
    """Merkt sich den letzten Zaehlerstand; `pruefen()` piept bei Zuwachs."""

    def __init__(self) -> None:
        self._stand: int | None = None   # None = erster Blick: nur merken, nicht piepen
        self._effekt = None
        self._effekt_versucht = False
        self.stumm = False
        self.toene = 0                   # gespielte Toene (fuer Tests)

    def zuruecksetzen(self) -> None:
        """Nach Neuanlage der Maschine: der Zaehler beginnt wieder bei 0."""
        self._stand = None

    def pruefen(self, zaehler: int) -> bool:
        alt, self._stand = self._stand, zaehler
        if alt is None or zaehler == alt:
            return False
        if zaehler < alt:                # Zaehler neu (Reset/Neuanlage): nur merken
            return False
        if not self.stumm:
            self._spielen()
        return True

    def _spielen(self) -> None:
        self.toene += 1
        # K1520_AUDIO=stumm (Tests, CI; tests/python/conftest.py): gezaehlt wird, gespielt nicht - sonst piept jeder
        # Testlauf, der eine Maschine ein BEL ausgeben laesst, im Terminal bzw. am Lautsprecher.
        if os.environ.get("K1520_AUDIO", "").strip().lower() == "stumm":
            return
        eff = self._effekt_holen()
        if eff is not None:
            eff.play()
            return
        from PySide6.QtWidgets import QApplication
        QApplication.beep()

    def _effekt_holen(self):
        if self._effekt_versucht:
            return self._effekt
        self._effekt_versucht = True
        try:
            from PySide6.QtCore import QUrl
            from PySide6.QtMultimedia import QSoundEffect
            pfad = Path(tempfile.gettempdir()) / "k1520emu_klingel.wav"
            daten = wav_daten()
            if not pfad.exists() or pfad.read_bytes() != daten:
                pfad.write_bytes(daten)
            eff = QSoundEffect()
            eff.setSource(QUrl.fromLocalFile(str(pfad)))
            eff.setVolume(0.5)
            self._effekt = eff
        except Exception:
            self._effekt = None
        return self._effekt
