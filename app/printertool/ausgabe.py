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

**Papier.**  PDF und Druck kommen auf das **eingelegte Papierformat** (``typen.Papierformat``, je Geraet waehlbar), in
Originalgroesse: die linke Papierkante liegt ``typen.RAND_LINKS_ZOLL`` vor der ersten Spalte des Geraets, eine Seite ist so
hoch wie das Papier.  Was neben dem Papier gedruckt wuerde, liegt nicht auf dem Papier und entfaellt.  Im PDF ist die Seite
genau das Papier; am Drucker wird das Papier gleichmaessig in den bedruckbaren Bereich eingepasst (die Raender des Druckers
wuerden sonst Punkte abschneiden).  Format und Ausrichtung bekommt der ``QPrinter`` vor dem Dialog (sonst US Letter o. ae.).
**Leselinien** (Tabellierpapier): vorgedruckte gruene Streifen von je ``LESELINIE_ZOLL`` Hoehe, unabhaengig vom Zeilenabstand
des Druckers; sie erscheinen auch im PDF und im Ausdruck.  Das Fuehrungslochband des Endlospapiers ist nur Bildschirm.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Iterator, List, Tuple

from PySide6.QtCore import QMarginsF, QPointF, QRectF, Qt
from PySide6.QtGui import QBrush, QColor, QPageLayout, QPageSize, QPainter, QPdfWriter
from PySide6.QtPrintSupport import QPrinter

from app.printertool.typen import Papier, Papierformat

#: Durchmesser des gemalten Punkts im Verhaeltnis zur Nadelteilung (Darstellung): etwas ueber 1, damit sich
#: benachbarte Punkte leicht ueberlappen und Striche als Linien erscheinen (SD 1157 und K6313: 1/72" * 1,36 = 0,48 mm;
#: waagerechter Punktabstand im Zeichen SD 1157 0,5 mm).  1,7 wirkte verschmiert (Anwender 2026-12-20: 20 % kleiner).
NADEL_FAKTOR = 1.36
#: Aufloesung der PDF-Seite in Punkten je Zoll.
PDF_DPI = 600
#: Hoehe eines Leselinien-Streifens (Zoll) und seine Farbe.
LESELINIE_ZOLL = 1 / 6.0
LESELINIE_FARBE = QColor(214, 236, 214)

#: Qt-Seitengroessen der Formate (``typen.Papierformat.norm``).
QT_GROESSE = {"A4": QPageSize.A4, "A3": QPageSize.A3, "B3": QPageSize.B3, "A2": QPageSize.A2}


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


def leselinien_zeichnen(painter: QPainter, x: float, y: float, breite: float, hoehe: float, je_zoll: float) -> None:
    """Gruene Streifen eines Tabellierpapiers in das Rechteck (Painter-Einheiten, ``je_zoll`` je Zoll Papier), ab der
    Oberkante der Seite: der erste Streifen weiss, der zweite gruen usw."""
    s = LESELINIE_ZOLL * je_zoll
    painter.save()
    painter.setPen(Qt.NoPen)
    painter.setBrush(QBrush(LESELINIE_FARBE))
    k = 1
    while k * s < hoehe:
        painter.drawRect(QRectF(x, y + k * s, breite, min(s, hoehe - k * s)))
        k += 2
    painter.restore()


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


def _seite(painter: QPainter, kopie: BlattKopie, papier: Papier, fmt: Papierformat, y0: int, y1: int, je_zoll: float,
           ox: float, oy: float, leselinien: bool) -> int:
    """Eine Seite: Papier ``fmt`` mit linker oberer Ecke bei (ox, oy), ``je_zoll`` Einheiten je Zoll; Zeilen [y0, y1)."""
    b, h = fmt.breite_zoll * je_zoll, fmt.hoehe_zoll * je_zoll
    if leselinien:
        leselinien_zeichnen(painter, ox, oy, b, h, je_zoll)
    painter.save()
    painter.setClipRect(QRectF(ox, oy, b, h))                 # neben dem Papier gibt es keine Punkte
    n = blatt_zeichnen(painter, kopie, y0, y1, je_zoll, QPointF(ox - papier.x0_zoll * je_zoll, oy))
    painter.restore()
    return n


def seiten_zeilen(kopie: BlattKopie, fmt: Papierformat) -> int:
    """Blattzeilen je Seite = Hoehe des Papiers."""
    return kopie.formular_zeilen(fmt.hoehe_zoll)


def pdf_speichern(pfad: str, kopie: BlattKopie, papier: Papier = Papier(), format_schluessel: str = "",
                  leselinien: bool = False, titel: str = "K1520 Printer") -> int:
    """Das Blatt als PDF, eine Seite je Papierlaenge, die Seite = das Papier in Originalgroesse; Rueckgabe = Zahl der Punkte."""
    fmt = papier.format(format_schluessel)
    w = QPdfWriter(pfad)
    w.setTitle(titel)
    w.setCreator("K1520 Printer")
    w.setPageLayout(QPageLayout(QPageSize(QT_GROESSE[fmt.norm]), QPageLayout.Landscape if fmt.quer else QPageLayout.Portrait,
                                QMarginsF(0, 0, 0, 0)))
    w.setResolution(PDF_DPI)
    painter = QPainter(w)
    gesamt = 0
    for i, (y0, y1) in enumerate(seiten(kopie, seiten_zeilen(kopie, fmt))):
        if i:
            w.newPage()
        gesamt += _seite(painter, kopie, papier, fmt, y0, y1, PDF_DPI, 0.0, 0.0, leselinien)
    painter.end()
    return gesamt


def seite_einrichten(printer, papier: Papier = Papier(), format_schluessel: str = "") -> None:
    """Papierformat und Ausrichtung am ``QPrinter`` voreinstellen (VOR dem Druckdialog; dort noch aenderbar)."""
    fmt = papier.format(format_schluessel)
    printer.setPageSize(QPageSize(QT_GROESSE[fmt.norm]))
    printer.setPageOrientation(QPageLayout.Landscape if fmt.quer else QPageLayout.Portrait)


def drucken(printer, kopie: BlattKopie, papier: Papier = Papier(), format_schluessel: str = "", leselinien: bool = False) -> int:
    """Auf einen ``QPrinter``: je Papierlaenge eine Seite; das Papier wird gleichmaessig in den bedruckbaren Bereich der im
    Dialog gewaehlten Seite eingepasst (mittig)."""
    fmt = papier.format(format_schluessel)
    painter = QPainter(printer)
    if not painter.isActive():
        return 0
    seite = printer.pageRect(QPrinter.DevicePixel)
    res = printer.resolution()
    je_zoll = res * min(seite.width() / (fmt.breite_zoll * res), seite.height() / (fmt.hoehe_zoll * res))
    ox = (seite.width() - fmt.breite_zoll * je_zoll) / 2.0
    oy = (seite.height() - fmt.hoehe_zoll * je_zoll) / 2.0
    gesamt = 0
    for i, (y0, y1) in enumerate(seiten(kopie, seiten_zeilen(kopie, fmt))):
        if i:
            printer.newPage()
        gesamt += _seite(painter, kopie, papier, fmt, y0, y1, je_zoll, ox, oy, leselinien)
    painter.end()
    return gesamt
