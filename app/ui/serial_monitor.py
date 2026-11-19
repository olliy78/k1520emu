"""
K1520 Emulator - Monitor einer seriellen Schnittstelle (Fehlersuche)
====================================================================

Zeigt, was an einer Schnittstelle geschah — gesendete und empfangene Zeichen, Leitungswechsel,
Verbindung, Empfangshalt (XOFF/RTS) und das vom Gast programmierte Format —, jeweils mit
Maschinenzeit.  Damit sieht man an Rechner UND Drucker, ob etwas hinausgeht, ob es ankommt und
wer anhält.  Die Daten zeichnet der Kern immer auf (``Wandler::monitor``, Ring zu 8192
Eintraegen); dieses Widget holt sie nur ab, solange es sichtbar ist, und zwar ab der zuletzt
gesehenen Nummer.  Beim ersten Aufklappen kommt damit auch die Vorgeschichte.

Die Aufbereitung (``Aufbereitung``) ist reines Python ohne Qt und wird so auch getestet.
"""

from __future__ import annotations

from typing import List, Optional, Tuple

from PySide6.QtGui import QFontDatabase, QTextCursor
from PySide6.QtWidgets import (
    QCheckBox, QFileDialog, QHBoxLayout, QLabel, QPlainTextEdit, QPushButton, QVBoxLayout,
    QWidget,
)

from app.core_binding import k1520 as K

#: Hoechstzahl der Zeilen im Fenster (aeltere fallen vorn heraus).
MAX_ZEILEN = 5000
#: Datenzeile spaetestens nach so vielen Zeichen umbrechen.
ZEILE_ZEICHEN = 64
#: Eine Pause von mehr als so vielen Mikrosekunden beginnt eine neue Datenzeile (mit neuer Zeit):
#: so sieht man, WO der Strom stockt.
PAUSE_US = 100_000

STEUER = {0x00: "NUL", 0x04: "EOT", 0x07: "BEL", 0x08: "BS", 0x09: "HT", 0x0A: "LF",
          0x0B: "VT", 0x0C: "FF", 0x0D: "CR", 0x0E: "SO", 0x0F: "SI", 0x11: "DC1",
          0x12: "DC2", 0x13: "DC3", 0x14: "DC4", 0x18: "CAN", 0x1A: "SUB", 0x1B: "ESC",
          0x7F: "DEL"}

#: Richtungszeichen der Datenzeilen.
RICHTUNG = {K.MON_GESENDET: "→ hinaus", K.MON_EMPFANGEN: "← herein", K.MON_VERFALLEN: "✗ verfallen"}

LEITUNGEN = (("RTS", K.SER_L_RTS), ("DTR", K.SER_L_DTR), ("CTS", K.SER_L_CTS),
             ("DSR", K.SER_L_DSR), ("DCD", K.SER_L_DCD), ("BRK", K.MON_L_BRK))

PARITAET = "NOE"   # Index = paritaet des Kerns (0 keine, 1 ungerade, 2 gerade)


def zeichen(b: int) -> str:
    """Ein Byte lesbar: druckbar wie es ist, Steuerzeichen als ``<CR>``, sonst ``<9B>``."""
    if 0x20 <= b < 0x7F:
        return chr(b)
    name = STEUER.get(b)
    return f"<{name}>" if name else f"<{b:02X}>"


def zeit_text(mikros: int) -> str:
    return f"{mikros / 1e6:12.3f} s"


def format_text(wert: int, baud: int) -> str:
    daten = 5 + (wert & 3)
    par = PARITAET[(wert >> 2) & 3] if ((wert >> 2) & 3) < 3 else "?"
    stopp = {0: "1", 1: "1½", 2: "2"}.get((wert >> 4) & 3, "?")
    kuerzel = f"{daten}{par}{stopp}"
    if not wert & 0x80:
        return f"Format noch nicht vollständig programmiert ({kuerzel})"
    return f"Format {baud} Bd {kuerzel}"


class Aufbereitung:
    """Macht aus Monitor-Eintraegen Textzeilen.  Datenbytes derselben Richtung werden zu einer
    Zeile zusammengefasst; die letzte Datenzeile bleibt ``offen`` (sie kann noch wachsen)."""

    def __init__(self):
        self.naechste_nr = 0
        self.leitungen: Optional[int] = None
        self.offen: Optional[Tuple[int, int, int, str]] = None   # (art, beginn, letzte, text)

    def _zeile_offen(self) -> str:
        art, beginn, _letzte, text = self.offen
        return f"{zeit_text(beginn)}  {RICHTUNG[art]:<11} {text}"

    def offene_zeile(self) -> Optional[str]:
        return self._zeile_offen() if self.offen else None

    def verarbeite(self, eintraege) -> List[str]:
        """Neue Eintraege ``(nr, mikros, art, wert, zusatz)`` → fertige Zeilen (ohne die offene)."""
        aus: List[str] = []

        def schliessen():
            if self.offen:
                aus.append(self._zeile_offen())
                self.offen = None

        for nr, t, art, wert, zusatz in eintraege:
            if nr > self.naechste_nr:
                schliessen()
                aus.append(f"{'':14}  … {nr - self.naechste_nr} Einträge vom Ring überschrieben")
            self.naechste_nr = nr + 1
            if art in RICHTUNG:
                if self.offen and (self.offen[0] != art or t - self.offen[2] > PAUSE_US
                                   or len(self.offen[3]) >= ZEILE_ZEICHEN):
                    schliessen()
                if not self.offen:
                    self.offen = (art, t, t, "")
                a, beginn, _l, text = self.offen
                self.offen = (a, beginn, t, text + zeichen(wert))
                if wert == 0x0A:
                    schliessen()
                continue
            schliessen()
            if art == K.MON_LEITUNGEN:
                aus.append(f"{zeit_text(t)}  Leitungen   {self._leitungen(wert)}")
                self.leitungen = wert
            elif art == K.MON_VERBINDUNG:
                aus.append(f"{zeit_text(t)}  " + {0: "Verbindung getrennt", 1: "Verbindung hergestellt",
                                                  2: "Rx/Tx-Loop an", 3: "Rx/Tx-Loop aus"}.get(wert, "?"))
            elif art == K.MON_HALT:
                aus.append(f"{zeit_text(t)}  " + {
                    0: "Empfang zum Gerät wieder frei",
                    1: "Empfang angehalten: Gerät hat XOFF (DC3) gesendet",
                    2: "Empfang angehalten: Gerät hat RTS weggenommen"}.get(wert, "?"))
            elif art == K.MON_FORMAT:
                aus.append(f"{zeit_text(t)}  {format_text(wert, zusatz)}")
        return aus

    def _leitungen(self, wert: int) -> str:
        """Erster Stand vollstaendig (``RTS+ DTR-``), danach nur die Wechsel (``DTR↓``)."""
        alt = self.leitungen
        teile = []
        for name, bit in LEITUNGEN:
            an = bool(wert & bit)
            if alt is None:
                if bit != K.MON_L_BRK or an:
                    teile.append(f"{name}{'+' if an else '-'}")
            elif an != bool(alt & bit):
                teile.append(f"{name}{'↑' if an else '↓'}")
        return " ".join(teile) if teile else "—"


class SerialMonitor(QWidget):
    """Das aufklappbare Monitor-Kaestchen eines Schnittstellenblocks."""

    def __init__(self, emulator, index: int, parent=None):
        super().__init__(parent)
        self.emulator = emulator
        self.index = index
        self.auf = Aufbereitung()
        self._offen_gezeigt = False
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.setSpacing(2)

        self.zaehler = QLabel()
        self.zaehler.setToolTip(
            "hinaus: vom Gerät gesendet und weitergegeben · herein: dem Gerät zugestellt · "
            "Puffer: noch nicht zugestellt (herein) bzw. noch nicht abgeholt (hinaus)")
        lay.addWidget(self.zaehler)

        self.text = QPlainTextEdit()
        self.text.setReadOnly(True)
        self.text.setLineWrapMode(QPlainTextEdit.NoWrap)
        self.text.setMaximumBlockCount(MAX_ZEILEN)
        self.text.setFont(QFontDatabase.systemFont(QFontDatabase.FixedFont))
        self.text.setMinimumHeight(160)
        lay.addWidget(self.text)

        knoepfe = QHBoxLayout()
        self.anhalten = QCheckBox("Anhalten")
        self.anhalten.setToolTip("Anzeige einfrieren; der Kern zeichnet weiter auf.")
        self.leeren_knopf = QPushButton("Leeren")
        self.sichern_knopf = QPushButton("Sichern…")
        knoepfe.addWidget(self.anhalten)
        knoepfe.addStretch()
        knoepfe.addWidget(self.leeren_knopf)
        knoepfe.addWidget(self.sichern_knopf)
        lay.addLayout(knoepfe)

        self.leeren_knopf.clicked.connect(self.leeren)
        self.sichern_knopf.clicked.connect(self._sichern_dialog)

    def leeren(self):
        """Anzeige leeren; Neues erscheint ab hier (die Vorgeschichte bleibt im Kern)."""
        self.text.clear()
        self._offen_gezeigt = False
        self.auf.offen = None

    def inhalt(self) -> str:
        return self.text.toPlainText()

    def sichern(self, pfad: str):
        with open(pfad, "w", encoding="utf-8") as f:
            f.write(self.inhalt() + "\n")

    def _sichern_dialog(self):
        pfad, _ = QFileDialog.getSaveFileName(self, "Monitor sichern", "monitor.txt",
                                              "Text (*.txt);;Alle Dateien (*)")
        if pfad:
            self.sichern(pfad)

    def aktualisieren(self, status=None):
        """Zaehler und neue Eintraege nachziehen (aus dem 4-Hz-Takt des Blocks)."""
        if status is not None:
            self.zaehler.setText(
                f"hinaus: {status.bytes_gesendet} B · herein: {status.bytes_empfangen} B · "
                f"Puffer herein: {status.puffer_empfangen} B, hinaus: {status.puffer_senden} B")
        if self.anhalten.isChecked():
            return
        neu = self.emulator.serial_monitor(self.index, self.auf.naechste_nr)
        if not neu:
            return
        zeilen = self.auf.verarbeite(neu)
        self._zeigen(zeilen, self.auf.offene_zeile())

    def _zeigen(self, zeilen: List[str], offen: Optional[str]):
        leiste = self.text.verticalScrollBar()
        unten = leiste.value() >= leiste.maximum() - 2
        if self._offen_gezeigt:
            # Die zuletzt gezeigte offene Zeile ersetzen (sie ist inzwischen gewachsen oder fertig).
            doc = self.text.document()
            if doc.blockCount() <= 1:
                self.text.clear()
            else:
                c = QTextCursor(doc)
                c.movePosition(QTextCursor.End)
                c.select(QTextCursor.BlockUnderCursor)
                c.removeSelectedText()
            self._offen_gezeigt = False
        for z in zeilen:
            self.text.appendPlainText(z)
        if offen:
            self.text.appendPlainText(offen)
            self._offen_gezeigt = True
        if unten:
            leiste.setValue(leiste.maximum())
