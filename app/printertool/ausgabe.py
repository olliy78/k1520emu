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

**Papier und Seitenlage.**  PDF und Druck kommen auf das Papier des Geraets (:class:`Papier`: A4 fuer die
80-Spalten-Drucker K6313/K6311/K6316, A3 fuer K6314 und SD 1157 mit 136 bzw. 132 Spalten); der Drucker bekommt das Format
vor dem Dialog vorgeschlagen (sonst nimmt Qt die Vorgabe des Systems, oft US Letter).  Auf die Seite kommt nicht das
ganze Blatt des Kerns (das ist breiter als das Papier), sondern der **Druckbereich**: von der ersten Spalte (am Selbsttest
gemessen, ``links_zoll``) ueber ``spalten`` Zeichen zu 1/10 Zoll, mit ``RAND_ZOLL`` Rand, erweitert um alles, was
tatsaechlich gedruckt ist (nichts wird abgeschnitten).  Dieser Bereich und eine Formularlaenge werden
**gleichmaessig** auf die Seite eingepasst (vergroessert oder verkleinert, Seitenverhaeltnis bleibt), waagerecht
mittig, oben buendig; die Ausrichtung (hoch/quer) ist die mit dem groesseren Massstab.  :func:`seitenlage` rechnet das
fuer PDF und Drucker gleich.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Iterator, List, Tuple

from PySide6.QtCore import QMarginsF, QPointF, Qt
from PySide6.QtGui import QBrush, QColor, QPageLayout, QPageSize, QPainter, QPdfWriter
from PySide6.QtPrintSupport import QPrinter

from app.printertool.typen import Papier

#: Durchmesser des gemalten Punkts im Verhaeltnis zur Nadelteilung (Darstellung): etwas ueber 1, damit sich
#: benachbarte Punkte leicht ueberlappen und Striche als Linien erscheinen (SD 1157 und K6313: 1/72" * 1,7 = 0,6 mm;
#: waagerechter Punktabstand im Zeichen SD 1157 0,5 mm).
NADEL_FAKTOR = 1.7
#: Aufloesung der PDF-Seite in Punkten je Zoll.
PDF_DPI = 600
#: Rand um den Druckbereich (Zoll, Blattmass vor dem Einpassen).
RAND_ZOLL = 0.25
#: Zeichen je Zoll der Spaltenangabe (Pica, alle Geraete).
ZEICHEN_JE_ZOLL = 10.0

#: Papierformate (Breite x Hoehe in Zoll, hochkant).
FORMATE = {"A4": (QPageSize.A4, 210 / 25.4, 297 / 25.4), "A3": (QPageSize.A3, 297 / 25.4, 420 / 25.4)}


@dataclass(frozen=True)
class Seitenlage:
    """Wohin das Blatt auf einer Seite kommt: ``einheiten_je_zoll`` Painter-Einheiten je Blattzoll, Blatt-x = 0 bei ``ox``,
    die erste Zeile des Formulars bei ``oy`` (Painter-Einheiten)."""
    einheiten_je_zoll: float
    ox: float
    oy: float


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


def belegt_x(kopie: BlattKopie) -> Tuple[int, int]:
    """Kleinste und groesste gesetzte Pixelspalte des ganzen Blatts; ``(-1, -1)`` bei leerem Blatt."""
    zb, daten, bits = kopie.zb, kopie.daten, kopie.zb * 8
    oder = 0
    for y in range(kopie.hoehe):
        oder |= int.from_bytes(daten[y * zb:(y + 1) * zb], "big")
    if not oder:
        return (-1, -1)
    links = bits - oder.bit_length()                      # Bit (bits-1) = Pixel 0
    rechts = bits - 1 - ((oder & -oder).bit_length() - 1)
    return (links, rechts)


def druckbereich(kopie: BlattKopie, papier: Papier) -> Tuple[float, float]:
    """Waagerechter Ausschnitt des Blatts fuer die Seite (Zoll): Druckbereich des Geraets mit Rand, erweitert um alle
    gedruckten Punkte (mit Rand), begrenzt auf das Blatt."""
    x0 = papier.links_zoll - RAND_ZOLL
    x1 = papier.links_zoll + papier.spalten / ZEICHEN_JE_ZOLL + RAND_ZOLL
    l, r = belegt_x(kopie)
    if l >= 0:
        x0 = min(x0, l / kopie.xdpi - RAND_ZOLL)
        x1 = max(x1, (r + 1) / kopie.xdpi + RAND_ZOLL)
    return (max(0.0, x0), min(kopie.breite / float(kopie.xdpi), x1))


def massstab(nutz_b: float, nutz_h: float, bereich_b: float, bereich_h: float) -> float:
    """Gleichmaessiger Massstab, der den Bereich (Zoll) in die Nutzflaeche (gleiche Einheit) einpasst."""
    return min(nutz_b / bereich_b, nutz_h / bereich_h)


def quer_besser(papier: Papier, bereich_b: float, formular_zoll: float) -> bool:
    """Querformat, wenn Druckbereich und Formular darin groesser herauskommen als hochkant."""
    _, b, h = FORMATE.get(papier.format, FORMATE["A4"])
    return massstab(h, b, bereich_b, formular_zoll) > massstab(b, h, bereich_b, formular_zoll)


def seitenlage(nutz_b: float, nutz_h: float, je_zoll: float, bereich: Tuple[float, float],
               formular_zoll: float) -> Seitenlage:
    """Lage auf einer Nutzflaeche von ``nutz_b`` x ``nutz_h`` Painter-Einheiten (``je_zoll`` Einheiten je Zoll des
    Papiers): Bereich x Formularlaenge gleichmaessig eingepasst, waagerecht mittig, oben buendig."""
    x0, x1 = bereich
    s = massstab(nutz_b, nutz_h, (x1 - x0) * je_zoll, formular_zoll * je_zoll)
    e = je_zoll * s
    return Seitenlage(e, (nutz_b - (x1 - x0) * e) / 2.0 - x0 * e, 0.0)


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


def pdf_speichern(pfad: str, kopie: BlattKopie, formular_zoll: float = 12, titel: str = "K1520 Printer",
                  papier: Papier = Papier()) -> int:
    """Das Blatt als PDF auf dem Papier des Geraets (eine Seite je Formular); Rueckgabe = Zahl der gemalten Punkte."""
    w = QPdfWriter(pfad)
    w.setTitle(titel)
    w.setCreator("K1520 Printer")
    bereich = druckbereich(kopie, papier)
    quer = quer_besser(papier, bereich[1] - bereich[0], formular_zoll)
    w.setPageLayout(QPageLayout(QPageSize(FORMATE.get(papier.format, FORMATE["A4"])[0]),
                                QPageLayout.Landscape if quer else QPageLayout.Portrait, QMarginsF(0, 0, 0, 0)))
    w.setResolution(PDF_DPI)
    painter = QPainter(w)
    lage = seitenlage(w.width(), w.height(), PDF_DPI, bereich, formular_zoll)
    gesamt = 0
    fz = kopie.formular_zeilen(formular_zoll)
    for i, (y0, y1) in enumerate(seiten(kopie, fz)):
        if i:
            w.newPage()
        gesamt += blatt_zeichnen(painter, kopie, y0, y1, lage.einheiten_je_zoll, QPointF(lage.ox, lage.oy))
    painter.end()
    return gesamt


def seite_einrichten(printer, kopie: BlattKopie, formular_zoll: float = 12, papier: Papier = Papier()) -> None:
    """Papierformat und Ausrichtung des Geraets am ``QPrinter`` voreinstellen (VOR dem Druckdialog; der Anwender kann
    sie dort noch aendern)."""
    bereich = druckbereich(kopie, papier)
    printer.setPageSize(QPageSize(FORMATE.get(papier.format, FORMATE["A4"])[0]))
    printer.setPageOrientation(QPageLayout.Landscape if quer_besser(papier, bereich[1] - bereich[0], formular_zoll)
                               else QPageLayout.Portrait)


def drucken(printer, kopie: BlattKopie, formular_zoll: float = 12, papier: Papier = Papier()) -> int:
    """Auf einen ``QPrinter``: Druckbereich und Formularlaenge gleichmaessig auf den bedruckbaren Bereich der im Dialog
    gewaehlten Seite eingepasst (:func:`seitenlage`), eine Seite je Formular."""
    painter = QPainter(printer)
    if not painter.isActive():
        return 0
    seite = printer.pageRect(QPrinter.DevicePixel)
    lage = seitenlage(seite.width(), seite.height(), printer.resolution(), druckbereich(kopie, papier), formular_zoll)
    gesamt = 0
    for i, (y0, y1) in enumerate(seiten(kopie, kopie.formular_zeilen(formular_zoll))):
        if i:
            printer.newPage()
        gesamt += blatt_zeichnen(painter, kopie, y0, y1, lage.einheiten_je_zoll, QPointF(lage.ox, lage.oy))
    painter.end()
    return gesamt
