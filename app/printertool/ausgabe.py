"""Ausgabe des Blatts: PDF und System-Druck ueber EINE Zeichenroutine (Entwurf 49 §4.5).

``blatt_zeichnen`` malt einen Zeilenbereich des Blatts auf einen ``QPainter``; PDF
(``QPdfWriter``) und Druck (``QPrinter``) rufen dieselbe Funktion, nur der Massstab
(Painter-Einheiten je Zoll) und der Ausschnitt unterscheiden sich.

**Ein Nadelanschlag = EIN runder Punkt.**  Der Kern stempelt je Anschlag ein Rechteck von
``punkt_breite`` Pixeln x ``punkt_hoehe`` Zeilen (``printer_dot``: SD 1157 2 x 1, K6313 4 x 2) in sein
Raster (x: 1/200 bzw. 1/480 Zoll, y: 1/144 bzw. 1/216 Zoll).  ``anschlaege`` findet die Anschlaege
wieder (Erosion mit dem Stempel: ein Pixel ist linke obere Ecke eines Anschlags, wenn das ganze
Rechteck ab ihm gesetzt ist; ueberlappende Anschlaege bleiben so getrennt), und jeder wird als
gefuellter Kreis vom Durchmesser ``Nadelteilung * NADEL_FAKTOR`` gemalt: benachbarte Punkte
ueberlappen leicht, Striche wirken wie Linien.  Frueher wurde jede Pixelfolge in Teilpunkte zerlegt -
beim K6313 wurden aus einem Anschlag vier kleine Kreise, das Bild wirkte grau.  Pixel, die kein
ganzer Stempel deckt (Blattrand), werden einzeln als Punkt gemalt, damit nichts verloren geht.
Durchmesser und Faktor sind **Darstellung** (Mechanikmass des Punktes ``[?]``, Merkposten 3).

**Seitenumbruch** an der Formularlaenge (``formular_zoll``, Vorgabe 12 Zoll wie im Kern); leere
Seiten am Ende entfallen.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Iterator, List, Tuple

from PySide6.QtCore import QMarginsF, QPointF, QRectF, QSizeF, Qt
from PySide6.QtGui import QBrush, QColor, QPageLayout, QPageSize, QPainter, QPdfWriter
from PySide6.QtPrintSupport import QPrinter

#: Durchmesser des gemalten Punkts im Verhaeltnis zur Nadelteilung (Darstellung): etwas ueber 1, damit sich
#: benachbarte Punkte leicht ueberlappen und Striche als Linien erscheinen (SD 1157 und K6313: 1/72" * 1,7 = 0,6 mm;
#: waagerechter Punktabstand im Zeichen SD 1157 0,5 mm).
NADEL_FAKTOR = 1.7
#: Aufloesung der PDF-Seite in Punkten je Zoll.
PDF_DPI = 600


@dataclass
class BlattKopie:
    """Ein Abzug des Blatts: ``daten`` = ``hoehe`` Zeilen zu ``(breite+7)//8`` Byte, Bit 7 links."""
    breite: int
    hoehe: int
    daten: bytes
    xdpi: int = 200
    ydpi: int = 144
    punkt_breite: int = 2        #: Stempel eines Anschlags (``printer_dot``)
    punkt_hoehe: int = 1
    teilung: int = 2             #: Nadelteilung in Zeilen

    def durchmesser_zoll(self) -> float:
        """Durchmesser des gemalten Punkts in Zoll."""
        return self.teilung / float(self.ydpi) * NADEL_FAKTOR

    @property
    def zb(self) -> int:
        return (self.breite + 7) // 8

    def formular_zeilen(self, zoll: float) -> int:
        return max(1, int(round(zoll * self.ydpi)))


def anschlaege(zeile, breite: int, hoehe: int, y0: int, y1: int, fw: int, fh: int) -> Iterator[Tuple[float, float]]:
    """Mitten der Nadelanschlaege, die in den Zeilen ``y0 <= y < y1`` beginnen, als ``(x, y)`` in Blattkoordinaten
    (stetig: Pixel x reicht von x bis x+1).  ``zeile(y)`` liefert Zeile y als ``int`` (Bit ``breite-1`` = Pixel 0).

    Erosion mit dem ``fw`` x ``fh``-Stempel; Pixel ohne ganzen Stempel kommen als eigener Punkt heraus."""
    fw, fh = max(1, fw), max(1, fh)
    hoch = breite - 1
    y0, y1 = max(0, y0), min(y1, hoehe)
    waag: dict = {}
    ero: dict = {}

    def w(y: int) -> int:                       # Zeile waagerecht erodiert
        if y not in waag:
            r = zeile(y) if 0 <= y < hoehe else 0
            h = r
            for k in range(1, fw):
                h &= r << k
            waag[y] = h
        return waag[y]

    def e(y: int) -> int:                       # Anschlaege mit linker oberer Ecke in Zeile y
        if y not in ero:
            v = w(y)
            for dy in range(1, fh):
                if not v:
                    break
                v &= w(y + dy)
            ero[y] = v
        return ero[y]

    mx, my = fw / 2.0, fh / 2.0
    for y in range(y0, y1):
        r = zeile(y)
        if not r:
            continue
        v = e(y)
        deck = 0
        for dy in range(fh):
            u = v if dy == 0 else e(y - dy)
            for k in range(fw):
                deck |= u >> k
        rest = r & ~deck
        while v:
            b = v & -v
            v ^= b
            yield (hoch - (b.bit_length() - 1) + mx, y + my)
        while rest:
            b = rest & -rest
            rest ^= b
            yield (hoch - (b.bit_length() - 1) + 0.5, y + 0.5)


def punkte(kopie: BlattKopie, y0: int, y1: int) -> Iterator[Tuple[float, float]]:
    """Alle Nadelanschlaege, die in den Zeilen ``y0 <= y < y1`` beginnen, als Mitte ``(x, y)`` in Blattkoordinaten."""
    zb, daten = kopie.zb, kopie.daten
    return anschlaege(lambda y: int.from_bytes(daten[y * zb:(y + 1) * zb], "big"), zb * 8, kopie.hoehe, y0, y1,
                      kopie.punkt_breite, kopie.punkt_hoehe)


def punkte_zaehlen(kopie: BlattKopie, y0: int = 0, y1: int = 1 << 30) -> int:
    return sum(1 for _ in punkte(kopie, y0, y1))


def seiten(kopie: BlattKopie, formular_zeilen: int) -> List[Tuple[int, int]]:
    """Zeilenbereiche der Seiten; leere Seiten (ausser der ersten) entfallen."""
    out = []
    for y0 in range(0, max(1, kopie.hoehe), formular_zeilen):
        y1 = y0 + formular_zeilen
        if not out or punkte_zaehlen(kopie, y0, y1) > 0:
            out.append((y0, y1))
    return out


def blatt_zeichnen(painter: QPainter, kopie: BlattKopie, y0: int, y1: int,
                   einheiten_je_zoll: float, ursprung: QPointF = QPointF(0, 0)) -> int:
    """Die Anschlaege der Zeilen [y0, y1) als schwarze Kreise malen; Rueckgabe = Zahl der Punkte.

    ``einheiten_je_zoll``: Painter-Einheiten je Zoll (PDF: ``PDF_DPI``; Drucker: Aufloesung mal
    Einpassfaktor).  ``ursprung``: wo die linke obere Ecke des Ausschnitts landet.
    """
    painter.save()
    painter.setPen(Qt.NoPen)
    painter.setBrush(QBrush(QColor(0, 0, 0)))
    painter.setRenderHint(QPainter.Antialiasing, True)
    n = 0
    sx = einheiten_je_zoll / kopie.xdpi
    sy = einheiten_je_zoll / kopie.ydpi
    r = kopie.durchmesser_zoll() * einheiten_je_zoll / 2.0
    for x, y in punkte(kopie, y0, y1):
        painter.drawEllipse(QPointF(ursprung.x() + x * sx, ursprung.y() + (y - y0) * sy), r, r)
        n += 1
    painter.restore()
    return n


def pdf_speichern(pfad: str, kopie: BlattKopie, formular_zoll: float = 12, titel: str = "K1520 Printer") -> int:
    """Das Blatt als PDF (eine Seite je Formular); Rueckgabe = Zahl der gemalten Punkte."""
    w = QPdfWriter(pfad)
    w.setTitle(titel)
    w.setCreator("K1520 Printer")
    breite_zoll = kopie.breite / float(kopie.xdpi)
    w.setPageSize(QPageSize(QSizeF(breite_zoll, float(formular_zoll)), QPageSize.Inch))
    w.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout.Inch)
    w.setResolution(PDF_DPI)
    painter = QPainter(w)
    gesamt = 0
    fz = kopie.formular_zeilen(formular_zoll)
    for i, (y0, y1) in enumerate(seiten(kopie, fz)):
        if i:
            w.newPage()
        gesamt += blatt_zeichnen(painter, kopie, y0, y1, PDF_DPI)
    painter.end()
    return gesamt


def drucken(printer, kopie: BlattKopie, formular_zoll: float = 12) -> int:
    """Auf einen ``QPrinter``: Blattbreite wird auf die Seitenbreite eingepasst (nie vergroessert),
    der Seitenumbruch liegt an der Formularlaenge, hoechstens aber an der Seitenhoehe."""
    painter = QPainter(printer)
    if not painter.isActive():
        return 0
    res = printer.resolution()
    seite = printer.pageRect(QPrinter.DevicePixel)
    nutz_b, nutz_h = seite.width(), seite.height()
    faktor = min(1.0, nutz_b / (kopie.breite / float(kopie.xdpi) * res))
    einheiten = res * faktor                                       # Druckerpunkte je Blattzoll
    max_zeilen = max(1, int(nutz_h / einheiten * kopie.ydpi))
    fz = min(kopie.formular_zeilen(formular_zoll), max_zeilen)
    gesamt = 0
    for i, (y0, y1) in enumerate(seiten(kopie, fz)):
        if i:
            printer.newPage()
        gesamt += blatt_zeichnen(painter, kopie, y0, y1, einheiten)
    painter.end()
    return gesamt
