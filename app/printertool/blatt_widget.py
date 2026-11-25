"""BlattWidget: das Papierblatt des Druckers (Entwurf 49 §4.5) - weisses Blatt, schwarze Punkte.

Kein ``ScreenWidget`` und kein OpenGL: ein einfaches ``QWidget``, das ein Bitbild zeichnet.

**Datenhaltung.**  Das Widget haelt eine eigene Kopie des Blatts (1 Bit je Punkt, Zeilen auf
4 Byte aufgefuellt, damit ``QImage.Format_Mono`` sie unmittelbar nimmt).  Der Kern kennt nur
einen Versionszaehler, keine Aenderungsliste: holt wird deshalb nicht jedes Mal das ganze
Blatt, sondern die Zeilen ab ``min(Kopfzeile vorher, Kopfzeile jetzt) - ZEILEN_VORLAUF``.  Punkte
entstehen nur in der Naehe der Nadeln, und die Nadeln stehen zwischen zwei Abfragen nicht
ausserhalb dieses Bereichs (Papier und Kopf bewegen sich in beschraenkten Schritten); die ganze
Kopie wird nur beim ersten Lesen, nach "Blatt leeren" und bei Breitenaenderung neu geholt.

**Ansicht.**  ``zoom`` = Bildschirmpixel je Blattpixel.  Im Modus "Einpassen" folgt der Zoom der
Fensterbreite.  "Blatt folgen" (Vorgabe) zeigt den Drucker wie er dasteht: der Druckkopf sitzt
UNTEN auf der Zeile, die gerade entsteht, und verdeckt sie auf ``KOPF_ZEICHEN`` Zeichen Breite; die
fertigen Zeilen darueber sind lesbar und wandern mit dem Papier nach oben.  Das Endlospapier reicht
dabei vom Blattanfang bis unter den Kopf; ueber der Oberkante liegt die Tischplatte (beim Start
schaut nur der obere Rand des Blatts heraus).  Wer hochrollt, beendet
das Folgen; dann zeigt nur noch das Dreieck auf der Schiene, wo der Kopf steht.  Wer bis ans Ende
rollt (der Ausschnitt, den "Folgen" zeigen wuerde), schaltet es wieder ein.

**Masse kommen aus dem Kern** (``printer_geometry``/``printer_sheet_size``): kein Rasterwert ist
hier fest verdrahtet.
"""

from __future__ import annotations

from typing import Optional

from PySide6.QtCore import QPointF, QRect, QRectF, Qt, Signal
from PySide6.QtGui import QBrush, QColor, QImage, QPainter, QPen, QPolygonF
from PySide6.QtWidgets import QWidget

#: So viele Zeilen oberhalb der Kopfzeile werden bei jeder Abfrage erneut gelesen.
ZEILEN_VORLAUF = 48
#: Breite des Druckkopfs in Zeichen (10 je Zoll): das gedruckte Zeichen und je drei links und rechts.
KOPF_ZEICHEN = 7
#: Ueberstand des Kopfgehaeuses ueber die oberste Nadel und Papier unter der untersten Nadel (Zoll).
KOPF_UEBER_ZOLL = 0.03
KOPF_UNTER_ZOLL = 0.10
#: Hoehe der Schiene (Kopfbahn) am unteren Rand in Bildschirmpixeln.
SCHIENE = 16
#: Nadelband des Kopfes: 9 Nadeln im Abstand von 2 Zeilen (Darstellung, keine Mechanikangabe).
NADELBAND_ZEILEN = 18
ZOOM_MIN, ZOOM_MAX = 0.05, 8.0
#: Darstellung der Punkte (``_tinte_zeichnen``): Verbreiterung in Blattpixeln/-zeilen und Schichten beim Verkleinern.
#: Durchmesser des Nadelabdrucks in Zoll (Darstellung, wie ausgabe.PUNKT_BREITE_PX * PUNKT_FAKTOR / 200 = 0,32 mm).
#: Daraus die Verbreiterung im jeweiligen Raster: SD 1157 (200 x 144) 2 x 1, K6316 (300 x 216) 3 x 2, K6313 (480 x 216) 5 x 2.
NADEL_ZOLL = 0.0125
TINTE_SCHICHTEN = 3


class BlattWidget(QWidget):
    """Zeichnet das Blatt; ``aktualisieren(emu)`` zieht Blatt und Kopf aus dem Kern nach."""

    #: Ansicht (Ausschnitt, Zoom, Blattgroesse) hat sich geaendert - die Rollbalken ziehen nach.
    ansicht_geaendert = Signal()
    #: Der Anwender hat von Hand gerollt oder gezoomt: "Blatt folgen" ist damit aus.
    folgen_beendet = Signal()
    #: Der Anwender hat bis ans Ende gerollt: "Blatt folgen" ist wieder an.
    folgen_begonnen = Signal()
    #: Kopf bewegt: (x_pixel, y_zeile, lauf) - fuer die Statuszeile.
    kopf_geaendert = Signal(int, int, int)

    def __init__(self, parent=None, bahn: int = 0):
        super().__init__(parent)
        #: Bahn des Kerns: 0 = Endlospapier, 1 = Vorsteckbeleg (K6316).  Auf dem Beleg steht der Kopf nur, solange
        #: der Beleg unter der Druckzeile liegt; seine x-Lage ist die des Kopfes minus der Linkskante des Belegs.
        self._bahn = int(bahn)
        self.setMinimumSize(320, 240 if bahn == 0 else 120)
        self.setFocusPolicy(Qt.NoFocus)
        self.setAutoFillBackground(False)
        self._breite = 0                 # Blattpixel
        self._hoehe = 0                  # gelesene Zeilen
        self._zb = 0                     # Bytes je Zeile (Kern)
        self._stride = 0                 # Bytes je Zeile (hier, auf 4 aufgefuellt)
        self._daten = bytearray()
        self._version = -1
        self._xdpi, self._ydpi = 200, 144
        self._kopf = (0, 0, 0)
        self._kopf_y_vorher = 0
        self._zoom = 0.5
        self._einpassen = True
        self._folgen = True
        self._ox = 0.0                   # Blattkoordinaten der linken oberen Ecke der Ansicht
        self._oy = 0.0
        self._formular_zeilen = 0        # 0 = keine Perforation zeichnen
        self._schnitte = []              # Zeilen der Schnitte (K6316)
        self._kopf_sichtbar = True
        self._farbe_punkt = QColor(0, 0, 0)

    # ── Abfragen ─────────────────────────────────────────────────────────────

    def blatt_breite(self) -> int:
        return self._breite

    def blatt_hoehe(self) -> int:
        return self._hoehe

    def raster(self) -> tuple:
        return (self._xdpi, self._ydpi)

    def kopf(self) -> tuple:
        return self._kopf

    def zoom(self) -> float:
        return self._zoom

    def einpassen(self) -> bool:
        return self._einpassen

    def folgen(self) -> bool:
        return self._folgen

    def ansicht_ursprung(self) -> tuple:
        return (self._ox, self._oy)

    def punkt_gesetzt(self, x: int, y: int) -> bool:
        if not (0 <= x < self._breite and 0 <= y < self._hoehe):
            return False
        return bool(self._daten[y * self._stride + (x >> 3)] & (0x80 >> (x & 7)))

    def punkte_zaehlen(self) -> int:
        return sum(bin(b).count("1") for b in self._daten)

    def kopie(self):
        """Eine Kopie fuer die Ausgabe (PDF/Druck): :class:`app.printertool.ausgabe.BlattKopie`."""
        from app.printertool.ausgabe import BlattKopie
        zeilen = bytearray()
        for y in range(self._hoehe):
            zeilen += self._daten[y * self._stride:y * self._stride + self._zb]
        return BlattKopie(self._breite, self._hoehe, bytes(zeilen), self._xdpi, self._ydpi)

    # ── Einstellung ──────────────────────────────────────────────────────────

    def set_formular_zeilen(self, zeilen: int) -> None:
        zeilen = max(0, int(zeilen))
        if zeilen != self._formular_zeilen:
            self._formular_zeilen = zeilen
            self.update()

    def set_kopf_sichtbar(self, sichtbar: bool) -> None:
        self._kopf_sichtbar = bool(sichtbar)
        self.update()

    def set_folgen(self, an: bool) -> None:
        an = bool(an)
        if an != self._folgen:
            self._folgen = an
        if an:
            self._nachfuehren()
        self.ansicht_geaendert.emit()
        self.update()

    def set_einpassen(self, an: bool) -> None:
        self._einpassen = bool(an)
        self._zoom_einpassen()
        self._nachfuehren()
        self.ansicht_geaendert.emit()
        self.update()

    def set_zoom(self, zoom: float, *, von_hand: bool = False) -> None:
        """Zoom setzen (schaltet "Einpassen" ab)."""
        zoom = min(ZOOM_MAX, max(ZOOM_MIN, float(zoom)))
        self._einpassen = False
        if abs(zoom - self._zoom) > 1e-9:
            self._zoom = zoom
        if von_hand:
            self.folgen_beendet.emit()
        else:
            self._nachfuehren()
        self._begrenzen()
        self.ansicht_geaendert.emit()
        self.update()

    def rollen_nach(self, ox: float, oy: float) -> None:
        """Von Hand gerollt (Rollbalken): am Ende schaltet das Folgen ein, sonst aus."""
        self._ox, self._oy = float(ox), float(oy)
        self._begrenzen()
        self._folgen_von_hand(self._oy >= self.ende_oy() - 0.5)
        self.update()

    def _folgen_von_hand(self, an: bool) -> None:
        if an == self._folgen:
            return
        self._folgen = an
        if an:
            self._nachfuehren()
            self.folgen_begonnen.emit()
        else:
            self.folgen_beendet.emit()
        self.ansicht_geaendert.emit()

    def _nadelband(self) -> float:
        """Hoehe des Nadelbands in Blattzeilen."""
        return NADELBAND_ZEILEN * self._ydpi / 144.0

    def ende_oy(self) -> float:
        """Ansichtsursprung bei "Blatt folgen": die Kopfzeile unten, knapp ueber der Schiene.  Auf dem Endlospapier
        darf das negativ sein (Papier vor dem Blattanfang), auf dem Beleg nicht."""
        sh = self.ansicht_masse()[1]
        if self._bahn == 0 or self._kopf_sichtbar:
            unten = self._kopf[1] + self._nadelband() + KOPF_UNTER_ZOLL * self._ydpi
        else:
            unten = self._hoehe
        e = unten - sh
        return e if self._bahn == 0 else max(0.0, e)

    def roll_bereich(self) -> tuple:
        """(kleinster, groesster) Ansichtsursprung senkrecht; der groesste ist der des Folgens."""
        e = self.ende_oy()
        return (min(0.0, e), e)

    def ansicht_masse(self) -> tuple:
        """(sichtbare Blattbreite, sichtbare Blatthoehe) in Blattpixeln bzw. -zeilen."""
        z = self._zoom if self._zoom > 0 else 1.0
        return (self.width() / z, max(0, self.height() - SCHIENE) / (z * self._seitenverhaeltnis()))

    def _seitenverhaeltnis(self) -> float:
        """Bildschirmpixel je Blattzeile im Verhaeltnis zu je Blattpixel: das Raster ist nicht quadratisch (SD 1157 200 x 144,
        K6313 480 x 216 je Zoll).  Ohne den Ausgleich staucht die Ansicht die Schrift senkrecht (K6313 auf 45 %)."""
        return self._xdpi / float(self._ydpi) if self._xdpi > 0 and self._ydpi > 0 else 1.0

    # ── Abgleich mit dem Kern ────────────────────────────────────────────────

    def leeren(self) -> None:
        """Lokale Kopie verwerfen (Blatt geleert / neue Maschine)."""
        self._breite = self._hoehe = self._zb = self._stride = 0
        self._daten = bytearray()
        self._version = -1
        self._kopf_y_vorher = 0
        self._schnitte = []
        self._oy = 0.0
        self.ansicht_geaendert.emit()
        self.update()

    def aktualisieren(self, emu) -> bool:
        """Blatt und Kopf aus ``emu`` nachziehen; ``True`` bei sichtbarer Aenderung."""
        geaendert = False
        geom = emu.printer_geometry()
        if geom is not None:
            self._xdpi, self._ydpi = geom[0], geom[1]
        kopf = emu.printer_head()
        if self._bahn == 1 and kopf is not None:
            st = emu.printer_beleg_state()
            ueber = bool(st and st["eingelegt"] and st["druck_y"] >= 0)
            if ueber != self._kopf_sichtbar:
                self.set_kopf_sichtbar(ueber)
            kopf = (kopf[0] - st["x_links"], st["druck_y"], kopf[2]) if ueber else self._kopf
        if kopf is not None and kopf != self._kopf:
            self._kopf = kopf
            self.kopf_geaendert.emit(*kopf)
            geaendert = True
        ver = emu.printer_sheet_version(self._bahn)
        if ver != self._version:
            groesse = emu.printer_sheet_size(self._bahn)
            if groesse is not None:
                self._blatt_lesen(emu, groesse, kopf[1] if kopf else 0)
                self._schnitte = emu.printer_sheet_cuts(self._bahn)   # K6316: Schneideinrichtung (sonst leer)
                self._version = ver
                geaendert = True
        if kopf is not None:
            self._kopf_y_vorher = kopf[1]
        if geaendert:
            self._nachfuehren()
            self.ansicht_geaendert.emit()
            self.update()
        return geaendert

    def _blatt_lesen(self, emu, groesse, kopf_y: int) -> None:
        breite, hoehe = groesse
        if breite != self._breite or hoehe < self._hoehe:        # neue Breite / Blatt geleert
            self._breite, self._hoehe = breite, 0
            self._zb = (breite + 7) // 8
            self._stride = (self._zb + 3) & ~3
            self._daten = bytearray()
        ab = min(self._hoehe, max(0, min(self._kopf_y_vorher, kopf_y) - ZEILEN_VORLAUF))
        zeilen = emu.printer_sheet_rows(ab, hoehe - ab, self._bahn)
        n = len(zeilen) // self._zb if self._zb else 0
        if hoehe > self._hoehe:
            self._daten.extend(bytes((hoehe - self._hoehe) * self._stride))
            self._hoehe = hoehe
        zb, stride = self._zb, self._stride
        for i in range(n):
            o = (ab + i) * stride
            self._daten[o:o + zb] = zeilen[i * zb:(i + 1) * zb]

    # ── Ansicht ──────────────────────────────────────────────────────────────

    def _zoom_einpassen(self) -> None:
        if self._einpassen and self._breite > 0:
            self._zoom = min(ZOOM_MAX, max(ZOOM_MIN, self.width() / float(self._breite)))

    def _begrenzen(self) -> None:
        sb, sh = self.ansicht_masse()
        max_ox = max(0.0, self._breite - sb)
        min_oy, max_oy = self.roll_bereich()
        self._ox = min(max(0.0, self._ox), max_ox)
        self._oy = min(max(min_oy, self._oy), max_oy)

    def _nachfuehren(self) -> None:
        """Bei "Blatt folgen" Kopfzeile und -spalte in die Ansicht holen."""
        self._zoom_einpassen()
        if not self._folgen or self._breite <= 0:
            self._begrenzen()
            return
        sb, _ = self.ansicht_masse()
        self._oy = self.ende_oy()
        x = self._kopf[0]
        if sb < self._breite and not (self._ox + 0.05 * sb <= x <= self._ox + 0.95 * sb):
            self._ox = x - sb / 2.0
        elif sb >= self._breite:
            self._ox = 0.0
        self._begrenzen()

    def resizeEvent(self, ev):
        super().resizeEvent(ev)
        self._nachfuehren()
        self.ansicht_geaendert.emit()

    def wheelEvent(self, ev):
        delta = ev.angleDelta().y()
        if ev.modifiers() & Qt.ControlModifier:
            self.set_zoom(self._zoom * (1.15 if delta > 0 else 1 / 1.15), von_hand=True)
        else:
            self._oy -= (delta / 120.0) * 60.0 / max(self._zoom * self._seitenverhaeltnis(), 0.01)
            self._begrenzen()
            self._folgen_von_hand(self._oy >= self.ende_oy() - 0.5)     # hoch = aus, bis ans Ende = wieder an
            self.ansicht_geaendert.emit()
            self.update()
        ev.accept()

    # ── Zeichnen ─────────────────────────────────────────────────────────────

    def paintEvent(self, ev):
        p = QPainter(self)
        p.fillRect(self.rect(), QColor(58, 60, 64))                       # Tischplatte
        z = self._zoom
        if self._breite > 0 and z > 0:
            self._blatt_zeichnen(p, z, z * self._seitenverhaeltnis())
        self._schiene_zeichnen(p, z)
        if self._folgen and self._kopf_sichtbar and self._breite > 0 and z > 0:
            self._kopf_zeichnen(p, z, z * self._seitenverhaeltnis())
        p.end()

    def _tinte(self) -> tuple:
        """Verbreiterung (Pixel, Zeilen) der Punkte: Abdruck der Nadel (``NADEL_ZOLL``) im Raster des Kerns, abzueglich
        des einen Pixels/der einen Zeile, die der Punkt schon belegt."""
        return (max(1, round(NADEL_ZOLL * self._xdpi) - 1), max(1, round(NADEL_ZOLL * self._ydpi) - 1))

    @staticmethod
    def _tinte_zeichnen(p: QPainter, teil: QImage, ziel: QRectF, z: float, tdx: int, tdy: int) -> None:
        """Nadelpunkte wie auf Papier: auf Nadelgroesse verbreitert, beim Verkleinern flaechentreu gemittelt und abgedunkelt.

        Ein Blattpixel ist kleiner als der Abdruck der Nadel (ein Punkt = 2 Pixel x 1 Zeile, die Nadeln stehen 2 Zeilen
        auseinander): als einzelne Pixel verkleinert wird daraus grauer Matsch.  Darum (1) jeder Punkt um ``tdx`` Pixel
        nach rechts und ``tdy`` Zeilen nach unten verbreitert - die Punkte eines Zeichens gehen ineinander ueber wie
        beim echten Abdruck; (2) mit Flaechenmittelung (Qt ``SmoothTransformation``) auf Bildschirmgroesse gebracht - der
        Deckungsgrad wird zur Alpha; (3) ``TINTE_SCHICHTEN``-mal uebereinander gelegt, damit ein teilweise gedecktes
        Bildschirmpixel kraeftig statt blassgrau erscheint (Alpha a -> 1-(1-a)^n).  Nur Darstellung, das Blatt bleibt.
        """
        # getrennt nach Richtungen (tdx+tdy+2 statt (tdx+1)*(tdy+1) Durchgaenge); Ueberlagerung = ODER der Punkte
        zeile = QImage(teil.width(), teil.height(), QImage.Format_ARGB32_Premultiplied)
        zeile.fill(0)
        q = QPainter(zeile)
        for dx in range(tdx + 1):
            q.drawImage(dx, 0, teil)
        q.end()
        breit = QImage(teil.width(), teil.height(), QImage.Format_ARGB32_Premultiplied)
        breit.fill(0)
        q = QPainter(breit)
        for dy in range(tdy + 1):
            q.drawImage(0, dy, zeile)
        q.end()
        if z < 1.0:
            w, h = max(1, int(round(ziel.width()))), max(1, int(round(ziel.height())))
            klein = breit.scaled(w, h, Qt.IgnoreAspectRatio, Qt.SmoothTransformation)
            for _ in range(TINTE_SCHICHTEN):
                p.drawImage(ziel, klein)
        else:
            p.setRenderHint(QPainter.SmoothPixmapTransform, True)
            p.drawImage(ziel, breit)

    def _blatt_zeichnen(self, p: QPainter, z: float, zy: float) -> None:
        """``z`` = Bildschirmpixel je Blattpixel (waagerecht), ``zy`` = je Blattzeile (senkrecht)."""
        sh = self.height() - SCHIENE
        # Blatt (weiss): von Zeile 0 bis zur gelesenen Hoehe, sichtbarer Teil
        links = -self._ox * z
        oben = -self._oy * zy
        if self._bahn == 0:      # Endlospapier: ab der Oberkante (Zeile 0) bis unter den Kopf, darueber die Tischplatte
            blatt = QRectF(links, max(0.0, oben), self._breite * z, max(0.0, sh - max(0.0, oben)))
        else:
            blatt = QRectF(links, oben, self._breite * z, max(self._hoehe, 1) * zy)
        sicht = QRectF(0, 0, self.width(), sh)
        p.save()
        p.setClipRect(sicht)
        p.fillRect(blatt.intersected(sicht), QColor(255, 255, 255))
        # Punkte: nur der sichtbare Ausschnitt, ohne Glaettung beim Vergroessern, mit Glaettung beim Verkleinern
        y0 = max(0, int(self._oy))
        y1 = min(self._hoehe, int(self._oy + sh / zy) + 2)
        x0 = max(0, int(self._ox))
        x1 = min(self._breite, int(self._ox + self.width() / z) + 2)
        if y1 > y0 and x1 > x0:
            # einen Rand fuer die Verbreiterung mitnehmen (Punkte links/oberhalb des Ausschnitts ragen hinein)
            tdx, tdy = self._tinte()
            x0, y0 = max(0, x0 - tdx), max(0, y0 - tdy)
            roh = QImage(self._daten, self._breite, self._hoehe, self._stride, QImage.Format_Mono)
            roh.setColorTable([0x00000000, 0xFF000000])                # Papier durchsichtig, Punkt schwarz
            teil = roh.copy(QRect(x0, y0, x1 - x0, y1 - y0))
            del roh                                                    # gibt den Puffer wieder frei
            ziel = QRectF(links + x0 * z, oben + y0 * zy, (x1 - x0) * z, (y1 - y0) * zy)
            self._tinte_zeichnen(p, teil, ziel, min(z, zy), tdx, tdy)
        # Perforation an den Formulargrenzen
        if self._formular_zeilen > 0:
            p.setPen(QPen(QColor(150, 150, 150), 1, Qt.DashLine))
            k = max(self._formular_zeilen, (int(self._oy) // self._formular_zeilen + 1) * self._formular_zeilen)   # Oberkante ist kein Falz
            while (k - self._oy) * zy < sh:
                if k <= self._hoehe:
                    y = oben + k * zy
                    p.drawLine(QPointF(max(0.0, links), y), QPointF(min(self.width(), links + self._breite * z), y))
                k += self._formular_zeilen
        # Schnittkanten (K6316): durchgezogen rot, das Papier ist dort getrennt
        if self._schnitte:
            p.setPen(QPen(QColor(200, 40, 40), 1, Qt.SolidLine))
            for k in self._schnitte:
                y = oben + k * zy
                if 0 <= y <= self.height():
                    p.drawLine(QPointF(max(0.0, links), y), QPointF(min(self.width(), links + self._breite * z), y))
        p.restore()

    def _kopf_zeichnen(self, p: QPainter, z: float, zy: float) -> None:
        """Der Druckkopf bei "Blatt folgen": undurchsichtiges Gehaeuse, ``KOPF_ZEICHEN`` Zeichen breit, von knapp ueber
        der obersten Nadel bis auf die Schiene; in der Mitte die Nadelreihe (rot, solange der Kopf druckt).  Er verdeckt
        die entstehende Zeile wie am Geraet; die Zeilen darueber bleiben frei."""
        kx, ky, lauf = self._kopf
        halb = KOPF_ZEICHEN / 2.0 * self._xdpi / 10.0                   # Blattpixel
        x0 = (kx - halb - self._ox) * z
        breite = max(2 * halb * z, 14.0)
        y0 = (ky - KOPF_UEBER_ZOLL * self._ydpi - self._oy) * zy
        y1 = self.height() - 2
        if y1 - y0 < 8:
            y0 = y1 - 8
        p.save()
        p.setRenderHint(QPainter.Antialiasing, True)
        p.setPen(QPen(QColor(20, 20, 22), 1))
        p.setBrush(QBrush(QColor(78, 80, 86)))
        p.drawRoundedRect(QRectF(x0, y0, breite, y1 - y0), 3, 3)
        # Nadelreihe: ein Schlitz ueber dem Nadelband an der x-Position des Wagens
        sx = (kx - self._ox) * z
        sw = max(3.0, self._xdpi / 10.0 / 3.0 * z)
        sy0 = (ky - self._oy) * zy
        sy1 = sy0 + max(self._nadelband() * zy, 4.0)
        p.setPen(Qt.NoPen)
        p.setBrush(QBrush(QColor(230, 70, 45) if lauf else QColor(150, 60, 50)))
        p.drawRect(QRectF(sx - sw / 2, sy0, sw, sy1 - sy0))
        p.restore()

    def _schiene_zeichnen(self, p: QPainter, z: float) -> None:
        """Schiene am unteren Rand mit Dreieck an der x-Position des Kopfes."""
        y0 = self.height() - SCHIENE
        p.fillRect(QRectF(0, y0, self.width(), SCHIENE), QColor(34, 36, 40))
        if not self._kopf_sichtbar or self._breite <= 0:
            return
        x = (self._kopf[0] - self._ox) * z
        if -8 <= x <= self.width() + 8:
            p.setPen(Qt.NoPen)
            p.setBrush(QBrush(QColor(255, 120, 90) if self._kopf[2] else QColor(200, 200, 200)))
            p.drawPolygon(QPolygonF([QPointF(x, y0 + 1), QPointF(x - 6, y0 + SCHIENE - 2),
                                     QPointF(x + 6, y0 + SCHIENE - 2)]))
