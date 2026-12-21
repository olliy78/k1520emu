"""Druckertypen und ihr Bedienfeld als DATEN (Entwurf 49 §4.5).

Das Bedienfeld (`bedienfeld.py`) wird aus einer :class:`Typbeschreibung` gebaut, nicht
von Hand: ein weiterer Drucker (K6316 mit seinem Drehschalter, den DIL-Schaltern und
den Lampen H1-H5) braucht eine neue Beschreibung hier und keine Aenderung am Fenster.

Das Modul importiert kein Qt und keinen Kern: `--help` und die Tests lesen es vorher.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Optional, Tuple


@dataclass(frozen=True)
class Papierformat:
    """Ein Papierformat, wie es im Drucker liegt (Breite = quer zur Papierlaufrichtung)."""
    schluessel: str
    text: str
    breite_mm: float
    hoehe_mm: float
    norm: str                  #: ISO-Groesse fuer Qt (``A4``, ``A3``, ``B3``, ``A2``)
    quer: bool = False         #: Querformat: die lange Seite liegt quer zum Papierlauf

    @property
    def breite_zoll(self) -> float:
        return self.breite_mm / 25.4

    @property
    def hoehe_zoll(self) -> float:
        return self.hoehe_mm / 25.4


#: Die Formate, die die Drucker aufnehmen (Angaben des Anwenders 2026-12-20).
PAPIERFORMATE = {p.schluessel: p for p in (
    Papierformat("a4", "A4 hoch", 210, 297, "A4"),
    Papierformat("a4q", "A4 quer", 297, 210, "A4", True),
    Papierformat("a3", "A3 hoch", 297, 420, "A3"),
    Papierformat("a3q", "A3 quer", 420, 297, "A3", True),
    Papierformat("b3", "B3 hoch", 353, 500, "B3"),
    Papierformat("a2", "A2 hoch", 420, 594, "A2"),
)}

#: Linker Papierrand vor der ersten Spalte (Zoll): so steht eine volle 80-Spalten-Zeile (8 Zoll) auf A4 (8,27 Zoll) mit etwa
#: gleichem Rand links und rechts.  Wo die Papierkante am Geraet liegt, ist nicht belegt [?].
RAND_LINKS_ZOLL = 0.15


@dataclass(frozen=True)
class Papier:
    """Papier eines Grundgeraets (:attr:`Grundgeraet.papier`): Lage der ersten Spalte auf dem Blatt des Kerns (am Selbsttest
    gemessen) und die Formate, die das Geraet aufnimmt (das erste ist die Vorgabe)."""
    links_zoll: float = 0.4
    formate: Tuple[str, ...] = ("a4",)

    @property
    def vorgabe(self) -> str:
        return self.formate[0]

    def format(self, schluessel) -> Papierformat:
        """Das Format zum Schluessel, wenn das Geraet es aufnimmt; sonst die Vorgabe."""
        return PAPIERFORMATE[schluessel if schluessel in self.formate else self.vorgabe]

    @property
    def x0_zoll(self) -> float:
        """Linke Papierkante auf dem Blatt des Kerns (Zoll)."""
        return self.links_zoll - RAND_LINKS_ZOLL


@dataclass(frozen=True)
class Taste:
    """Eine Taste oder ein Schalter des Bedienfelds.

    ``art``: ``"taster"`` (gedrueckt halten, Taste des Kerns), ``"rastend"`` (Schalter des Kerns).
    ``kern_id``: ``DRUCKER_TASTE_*`` bzw. ``DRUCKER_SW_*`` der Bindung.
    ``hinweis``: Zeile unter dem Bedienfeld, wenn das Gastverhalten etwas Unerwartetes hat.
    """
    name: str
    text: str
    tipp: str
    art: str
    kern_id: int
    hinweis: str = ""


@dataclass(frozen=True)
class Lampe:
    """Eine Lampe: ``kern_id`` = ``DRUCKER_LAMPE_*`` oder ``None`` (= Netzlampe, die Oberflaeche kennt sie)."""
    name: str
    farbe: str
    tipp: str
    kern_id: Optional[int]


@dataclass(frozen=True)
class DilSchalter:
    """Ein einzelner DIL-Schalter im Reiter *DIL-Schalter*: ``6-1 [x] Papierendekontakt  OFF: wirksam, ON: nicht wirksam``.

    ``kern_id``: ``DRUCKER_SW_*`` (DIL-Basis + Index).  ``aus``/``an``: Bedeutung der Stellungen nach Handbuch; leer = nur
    ``funktion``.  ``tipp``: Beleg ([F] Firmware, [?] Annahme) als Tooltip.
    """
    nummer: str
    funktion: str
    aus: str
    an: str
    kern_id: int
    tipp: str = ""


@dataclass(frozen=True)
class DilGruppe:
    """Mehrere DIL-Schalter, die zusammen EINEN Wert waehlen (Zeichensatz, Schriftart, Formatlaenge, Baudrate) -> Auswahlfeld.

    ``schalter``: ((Nummer, kern_id), ...) in der Spaltenfolge der Handbuchtabelle.  ``optionen``: (Text, Stellungen) mit je
    einer Stellung pro Schalter: True = ON, False = OFF, None = beliebig (bleibt beim Waehlen, wie er steht).
    """
    funktion: str
    schalter: Tuple[Tuple[str, int], ...]
    optionen: Tuple[Tuple[str, Tuple[Optional[bool], ...]], ...]
    tipp: str = ""


@dataclass(frozen=True)
class Typbeschreibung:
    geraet: str                # Grundgeraet (Kern/Katalog: sd1157 | k6316 | k6313 | k6314 | k6311), Eintrag general.geraet
    titel: str                 # Anzeige in der Statuszeile (Grundgeraet mit Interface-Kassette)
    tasten: Tuple[Taste, ...]
    lampen: Tuple[Lampe, ...]
    #: Schnittstellen in der Reihenfolge des Kerns (Hub-Index) -> Anzeigename.
    schnittstellen: Tuple[str, ...] = ()
    #: Nenntakt in Hz (Statuszeile, Tempo).
    nenntakt_hz: int = 2_457_600
    #: Drehschalter Betriebsart (K6316): Kern-Schalter und Stellungen (Wert, Text); leer = keiner.
    betriebsart_id: Optional[int] = None
    betriebsarten: Tuple[Tuple[int, str], ...] = ()
    #: DIL-Schalter: Einzelschalter und Gruppen in Handbuchreihenfolge, Reiter *DIL-Schalter* der Einstellungen (dil.py).
    dil_belegung: Tuple[object, ...] = ()
    #: Zeile unter den DIL-Schaltern (z. B. was fuer diese Schnittstellenkassette nicht belegt ist).
    dil_hinweis: str = ""
    #: Interface-Kassette, fuer die diese Beschreibung gilt (``v24`` | ``ifss``); ``None`` = fuer beide gleich (SD 1157:
    #: dort ist das Interface der Schalterblock, das Bedienfeld bleibt dasselbe).
    interface: Optional[str] = None
    #: Kern-Schalter fuer "ONLINE" (SD 1157: rastender Schalter); ``None`` = nur ueber die Taste (K6316 S1).
    hat_online_schalter: bool = True
    #: Vorsteckschacht mit Beleg als eigenem Blatt (K6316, Bahn 1 des Kerns; hardware.md §11).
    hat_vorsteck: bool = False
    #: DIL-Schalter: erster Kern-Schalter, Anzahl, Vorgabemaske (Bit i = i-ter Schalter der Gruppe), Titel der Gruppe.
    dil_basis: int = 16
    dil_anzahl: int = 16
    dil_vorgabe: int = 0
    #: Zeile unter dem Bedienfeld mit dem Stand der Nachbildung (K6313: Hardware aus der Firmware abgelesen).
    stand_hinweis: str = ""
    #: Menue *Drucker ▸ Selbsttest*: wie er am Geraet ausgeloest wird.
    #: ``"offline_neustart"`` (SD 1157: ONLINE aus, Neustart, dann TEST tippen), ``"einschalten"`` (K6313/K6316: die Tasten
    #: ``selbsttest_tasten`` beim Netz-Ein halten, bis der Ausdruck laeuft), ``"offline_taste"`` (K6311: OFF LINE schalten
    #: mit ``selbsttest_tasten[0]``, dann ``selbsttest_tasten[1]`` tippen).
    selbsttest: str = "offline_neustart"
    selbsttest_tasten: Tuple[int, ...] = (3,)


SD1157_264 = Typbeschreibung(
    geraet="sd1157",
    titel="SD 1157/264",
    tasten=(
        Taste("online", "ONLINE", "Online/Offline.  Offline druckt der Drucker nicht und nimmt PV1/PV2/TEST an.",
              "rastend", 0,
              "Die Firmware liest ONLINE für TEST nur beim Einschalten: TEST wirkt, wenn der Drucker "
              "OFFLINE eingeschaltet wurde (ONLINE aus, dann Neustart)."),
        Taste("pv1", "PV1", "Papiervorschub: kurz = eine Zeile, lange gehalten (ab etwa 0,85 s) = "
                            "Formularvorschub.  Nur offline wirksam.", "taster", 1),
        Taste("pv2", "PV2", "Papiervorschub Bahn 2.  Der SD 1157/264 hat nur eine Bahn; die Taste "
                            "ohne Wirkung (die zweite Bahn des Typs /267 wird nicht nachgebildet).", "taster", 2),
        Taste("test", "TEST", "Selbsttest.  Wirkt nur im Offline-Zustand, der beim Einschalten bestand "
                              "(ONLINE aus, dann Neustart) - Gastverhalten der Firmware, kein Emulatorfehler.",
              "taster", 3),
        Taste("kopf", "Kopf an", "Druckkopf dauernd angeschwenkt (sonst nur während des Drucks).",
              "rastend", 1),
        Taste("lpi6", "6 lpi", "Zeilenabstand: an = 6 lpi, aus = 8 lpi.  Die Firmware liest die Taste nur "
                               "beim Einschalten: Änderung wirkt nach dem Neustart.", "rastend", 2),
        Taste("papier", "Papier da", "Papier eingelegt.  Aus = Papierende (/PE).", "rastend", 3),
    ),
    lampen=(
        Lampe("Netz", "#37d34a", "Netz: der Drucker ist eingeschaltet.", None),
        Lampe("ONLINE", "#37d34a", "ONLINE: der Drucker ist bereit und nimmt Daten an.", 0),
        Lampe("FEHLER", "#e53935", "FEHLER: Havarie (Farbband) oder Zeitüberschreitung beim Papiervorschub.", 1),
    ),
    schnittstellen=("IFSS", "V.24"),
)

#: DIL-Schalter S11..S26 des K6316 mit dem, was belegt ist: Handbuch 5.8.2 (S13, S14), V.24-ROM (liest die Zeilen AM2/AM3/AM4
#: der Diodenmatrix, hardware.md §5) und der Adapterplatte (Bestueckungsvarianten).  Alles andere ist als [?] gekennzeichnet.
_DIL_TEXT = {
    11: "S11 (Block S11-S14): wirkt nur, wenn der ganze Block S11-S14 bestueckt ist [?].",
    12: "S12 (Block S11-S14) [?]; am V.24-ROM an der Zeile AM4 gelesen.",
    13: "S13: Zeichengeneratorumschaltung (nur V.24/IFSP, Handbuch 5.8.2).  Aus: Haupt- und Nebenzeichensatz nach Befehlsbeschreibung; "
        "Ein: Codepositionen 20H-5FH aus dem Hauptzeichensatz, 60H-7EH aus dem Nebenzeichensatz.",
    14: "S14 (Handbuch 5.8.2): Ein = Endlospapiertransport in jeder Druckposition (Leitklappen schwenken nicht ab); "
        "Aus = nur wenn der Wagen am linken oder rechten Rand steht.",
    15: "S15 [?], Zeile AM4.", 16: "S16 [?], Zeile AM4.",
    17: "S17 (V.24-ROM 197FH): Ein = XON/XOFF-Protokoll (DC1/DC3), Aus = DTR-Protokoll; ohne S17 sendet das V.24-ROM kein DC1.",
    18: "S18 (Zeile AM3 x TPVV, V.24-ROM 1991H): Ein = Vollduplex.  Aus = Halbduplex: vor jedem DC1/DC3 setzt die Firmware RTS und "
        "wartet auf eine CTS-Aenderung der Gegenstelle - ein Rechner am Nullmodem antwortet nicht, der Drucker bleibt stehen.  "
        "Fuer XON/XOFF (S17) an einem Rechner daher S18 Ein.",
    19: "S19 (V.24-ROM 010CH) [?], Zeile AM3.", 20: "S20 (V.24-ROM 0107H) [?], Zeile AM3.", 21: "S21 (V.24-ROM 00F6H) [?], Zeile AM3.",
    22: "S22 (V.24-ROM 00FEH) [?], Zeile AM2.",
    23: "S23 (V.24-ROM 0120H) [?], Zeile AM2.",
    24: "S24: Bit 2 des Baudcodes (V.24): Zeitkonstante 2^Code; 000 = 9600 Bd ... 110 = 150 Bd, 111 = 200 Bd.",
    25: "S25: Bit 1 des Baudcodes (V.24).", 26: "S26: Bit 0 des Baudcodes (V.24).",
}
# Kern-Schalter 16..31 = S11..S26 (k1520_api.h K1520_PRINTER_SW_DIL_BASIS).  Kurzbezeichnung, OFF/ON nach Handbuch 5.8.2 bzw. V.24-ROM;
# der volle Beleg steht im Tooltip (_DIL_TEXT).
_K6316_DIL_KURZ = {
    11: ("Block S11-S14 [?]", "", ""), 12: ("Block S11-S14 [?]", "", ""),
    13: ("Zeichengeneratorumschaltung (V.24/IFSP)", "nach Befehlsbeschreibung", "20H-5FH Haupt-, 60H-7EH Nebenzeichensatz"),
    14: ("Endlospapiertransport", "nur am linken/rechten Rand", "in jeder Druckposition"),
    15: ("nicht belegt [?]", "", ""), 16: ("nicht belegt [?]", "", ""),
    17: ("Protokoll (V.24)", "DTR", "XON/XOFF"),
    18: ("Duplex (V.24, mit S17)", "Halbduplex (RTS/CTS-Handschlag)", "Vollduplex"),
    19: ("nicht belegt [?]", "", ""), 20: ("nicht belegt [?]", "", ""), 21: ("nicht belegt [?]", "", ""),
    22: ("nicht belegt [?]", "", ""), 23: ("nicht belegt [?]", "", ""),
}
#: Baudcode S24 (Bit 2), S25 (Bit 1), S26 (Bit 0): Zeitkonstante 2^Code, 7 = 200 Bd (V.24-ROM 0093H-00BAH, Waechter K6316V24.*).
_K6316_BAUD = tuple((f"{bd} Baud", (bool(c & 4), bool(c & 2), bool(c & 1)))
                    for c, bd in enumerate((9600, 4800, 2400, 1200, 600, 300, 150, 200)))
_K6316_DIL = tuple(DilSchalter(f"S{n}", *_K6316_DIL_KURZ[n], kern_id=16 + n - 11, tipp=_DIL_TEXT[n]) for n in range(11, 24)) + (
    DilGruppe("Baudrate (V.24)", (("S24", 16 + 13), ("S25", 16 + 14), ("S26", 16 + 15)), _K6316_BAUD, tipp=_DIL_TEXT[24]),)

_K6316_TASTEN = (
    Taste("s1", "S1 ON/OFF-LINE", "Taste 1: schaltet zwischen ON-LINE und OFF-LINE um (Lampe H5).  Nur OFF-LINE sind die anderen "
          "Tasten wirksam.  Beim Netz-Ein gehalten: Lichtschrankentest.", "taster", 11),
    Taste("s2", "S2 LF \u25B2", "Taste 2: Papiervorschub vorwaerts (kurz: 1/6 Zoll, gehalten: Dauervorschub).  "
          "Beim Netz-Ein gehalten: Hexadezimaldarstellung.", "taster", 12),
    Taste("s3", "S3 LF \u25BC", "Taste 3: Papiervorschub rueckwaerts (1/12 Zoll; in der Betriebsart Aufwickeln gesperrt).  "
          "Beim Netz-Ein gehalten: Test der Vorsteckeinrichtung.", "taster", 13),
    Taste("s4", "S4 BA", "Taste 4: Belegauswurf.  Mit S5: Schneidvorgang (nur in der Betriebsart Schneiden).", "taster",
          14),
    Taste("s5", "S5 \u2702", "Taste 5: Schneiden (zusammen mit S4).  Beim Netz-Ein gehalten, bis der Ausdruck beginnt: Selbsttest "
          "mit Druck; mit S4: Selbsttest ohne Druck.", "taster", 15),
    Taste("kopf", "Kopf angeschwenkt", "Einstellhebel Druckkopf.  Abgeschwenkt: die Synchronisation beim Netz-Ein unterbleibt, "
          "H2 blinkt (Bedienfehler).", "rastend", 1),
    Taste("haube", "Haube zu", "Vordere Abdeckhaube geschlossen.  Offen: keine Synchronisation, H2 blinkt.", "rastend",
          4),
    Taste("papier", "Papier da", "Endlospapier eingelegt.  Aus = Papierende (H3).", "rastend", 3),
    Taste("beleg_o", "Beleg oben", "Papier vor der oberen Lichtschranke im Vorsteckschacht (FSO).", "rastend",
          6),
    Taste("beleg_u", "Beleg unten", "Papier vor der unteren Lichtschranke (FSU).", "rastend", 7),
)
_K6316_LAMPEN = (
    Lampe("Netz", "#37d34a", "Netz: der Drucker ist eingeschaltet.", None),
    Lampe("TEST", "#e6c229", "H1 TEST: Test- oder Selbsttestfunktion.", 2),
    Lampe("FEHLER", "#e53935", "H2 FEHLER: dauernd = technischer Fehler (Wagen blockiert, Spannung); blinkend = Bedienfehler "
          "(Haube offen, Kopf abgeschwenkt).", 1),
    Lampe("PAPIER", "#e6c229", "H3 PAPIER: Papierende.", 3),
    Lampe("BEREIT", "#37d34a", "H4 BEREIT: die Betriebsspannungen sind in Ordnung.", 4),
    Lampe("ONLINE", "#37d34a", "H5 ON-LINE: der Drucker ist bereit und nimmt Daten an.", 0),
)
_K6316_BETRIEBSARTEN = ((0, "Aufwickeln"), (1, "Schneiden"), (2, "Endlosverarbeitung"))


def _k6316(titel: str, schnittstelle: str, namen: Tuple[str, ...]) -> Typbeschreibung:
    return Typbeschreibung(
        geraet="k6316", titel=titel, tasten=_K6316_TASTEN, lampen=_K6316_LAMPEN,
        schnittstellen=namen, betriebsart_id=5, betriebsarten=_K6316_BETRIEBSARTEN, dil_belegung=_K6316_DIL,
        selbsttest="einschalten", selbsttest_tasten=(15,),                # S5: Selbsttest mit Druck
        interface=schnittstelle, hat_online_schalter=False, hat_vorsteck=True)


K6316_IFSS = _k6316("K6316 (IFSS)", "ifss", ("IFSS", "V.24"))
K6316_V24 = _k6316("K6316 (V.24)", "v24", ("IFSS", "V.24"))

# ── K6313 (WP8c, Entwurf 49 §11): CCB ohne E/A-Dekoder, V.24-Kassette, 14 DIL-Paare in der Matrix 4 x 8 ──────────────────────────
# Beschriftung: Handbuch/Servicehandbuch (hardware.md §5.1).  Hinter dem Text steht, wie sicher die ZELLE der Matrix ist:
# [F] = aus der Firmware abgelesen (Auswertung im ROM), [?] = aus dem Muster der Matrix geschlossen, nicht belegt.
_K6313_DIL_TEXT = {
    (5, 1): "5-1 Haubenkontakt: muss OFF bleiben (Service).  Liegt parallel zur Taste ON/OFF LINE (Spalte 3 Zeile 3) [F]: ON wirkt wie eine dauernd gedrueckte Taste.",
    (5, 2): "5-2 nicht benutzt.  Die Firmware verlangt beim Einschalten 5-2 = ON, 5-1 = OFF (Zeile 2/3 der Spalte 3, ROM 018CH) [?: Zelle aus dem Muster].",
    (6, 1): "6-1 Papierendekontakt: OFF wirksam, ON nicht wirksam [F].",
    (6, 2): "6-2 Summer: OFF wirksam, ON nicht wirksam.  Zelle [?]; zu hoeren ueber Drucker ▸ Summer hoerbar.",
    (7, 1): "7-1 automatische Zeilenschaltung: ON = LF bei CR.  Zelle [?].",
    (7, 2): "7-2 automatischer Wagenruecklauf: OFF = CR bei LF.  Zelle [?].",
    (8, 1): "8-1 Zeichensatz (Tabelle 1 des Handbuchs) [F].", (8, 2): "8-2 Zeichensatz (Tabelle 1) [F].",
    (9, 1): "9-1 Zeichensatz (Tabelle 1) [F].", (9, 2): "9-2 Zeichensatz (9-2 ON = US ASCII mit Yen) [F].",
    (10, 1): "10-1 Schriftart (Tabelle 2: Pica/Elite/komprimiert/Fett).  Zelle [?].", (10, 2): "10-2 Schriftart (Tabelle 2).  Zelle [?].",
    (11, 1): "11-1 Nulldarstellung: OFF = 0, ON = Ø [F].", (11, 2): "11-2 Zeilenabstand: OFF = 1/6 Zoll, ON = 1/8 Zoll [F].",
    (12, 1): "12-1 Formatlaenge (Tabelle 3: 12/11/6/5,5 Zoll) [F].", (12, 2): "12-2 Formatlaenge (Tabelle 3) [F].",
    (13, 1): "13-1 1 Zoll Papiervorschub ueber die Falzkante: OFF wirksam, ON nicht wirksam [F].",
    (13, 2): "13-2 Steuercodes kompatibel zu EPSON (ON).  Zelle [?].",
    (14, 1): "14-1 nicht benutzt (V.24-Kassette).  Zelle [?].",
    (14, 2): "14-2 Baudrate (mit 15-1, 15-2): 9600 aus aus aus, 4800 aus ein aus, 2400 ein ein aus, 1200 aus aus ein, 600 ein aus ein, 300 aus ein ein, 200 ein aus aus, 150 ein ein ein [F].",
    (15, 1): "15-1 Baudrate (siehe 14-2) [F].", (15, 2): "15-2 Baudrate (siehe 14-2) [F].",
    (16, 1): "16-1 Paritaet: OFF mit, ON ohne [F].", (16, 2): "16-2 Paritaet: OFF ungerade, ON gerade [F].",
    (17, 1): "17-1 Protokoll: OFF DTR, ON XON/XOFF [F].",
    (17, 2): "17-2 DTR: RTS Ein/Aus; XON/XOFF: Duplex/Halbduplex [F].",
    (18, 1): "18-1 Datenbits: OFF 7, ON 8 [F].", (18, 2): "18-2 Stopbits: OFF mindestens 1, ON mindestens 2 [F].",
}
# Kern-Schalter 32..59 = 5-1, 5-2, 6-1 ... 18-2 (k1520_api.h K1520_PRINTER_SW_K6313_DIL_BASIS)
def _k6313_id(paar: int, n: int) -> int:
    return 32 + (paar - 5) * 2 + (n - 1)


def _k6313_einzeln(paar: int, n: int, funktion: str, aus: str = "", an: str = "") -> DilSchalter:
    return DilSchalter(f"{paar}-{n}", funktion, aus, an, _k6313_id(paar, n), _K6313_DIL_TEXT[(paar, n)])


def _k6313_gruppe(funktion: str, schalter, optionen) -> DilGruppe:
    return DilGruppe(funktion, tuple((f"{p}-{n}", _k6313_id(p, n)) for p, n in schalter), optionen,
                     " ".join(_K6313_DIL_TEXT[s] for s in schalter))


_E, _A, _X = True, False, None     # ON, OFF, beliebig
# Handbuch Teil 1 S. 25/26 (Tabellen 1-3) und S. 69 (V.24-Kassette); in Klammern die Variante fuer den PC 1834 (EPSON, 13-2 ON).
_K6313_DIL = (
    _k6313_einzeln(5, 1, "Haubenkontakt", "darf nicht betätigt werden", "darf nicht betätigt werden"),
    _k6313_einzeln(5, 2, "nicht benutzt"),
    _k6313_einzeln(6, 1, "Papierendekontakt", "wirksam", "nicht wirksam"),
    _k6313_einzeln(6, 2, "Summer", "wirksam", "nicht wirksam"),
    _k6313_einzeln(7, 1, "Automatische Zeilenschaltung (LF)", "kein LF bei CR", "automat. LF bei CR"),
    _k6313_einzeln(7, 2, "Automatischer Wagenrücklauf (CR)", "autom. CR bei LF", "kein CR bei LF"),
    _k6313_gruppe("Internationaler Zeichensatz", ((8, 1), (8, 2), (9, 1), (9, 2)), (
        ("US ASCII", (_A, _A, _A, _A)), ("französisch", (_A, _E, _A, _A)), ("deutsch", (_E, _A, _A, _A)),
        ("UK ASCII", (_E, _E, _A, _A)), ("dänisch (PC 1834: polnisch)", (_A, _A, _E, _A)),
        ("schwedisch (PC 1834: frei)", (_A, _E, _E, _A)), ("italienisch (PC 1834: jugoslawisch)", (_E, _A, _E, _A)),
        ("spanisch (PC 1834: frei)", (_E, _E, _E, _A)), ("US ASCII mit japan. Sonderzeichen (Yen)", (_X, _X, _A, _E)))),
    _k6313_gruppe("Schriftart", ((10, 1), (10, 2)), (
        ("PICA 1/10\"", (_A, _A)), ("ELITE 1/12\"", (_E, _A)), ("komprimierte Schrift 1/17\"", (_E, _E)),
        ("Fettschrift 1/10\"", (_A, _E)))),
    _k6313_einzeln(11, 1, "Nulldarstellung", "0", "\u00d8"),
    _k6313_einzeln(11, 2, "Zeilenabstand", "1/6 Zoll", "1/8 Zoll"),
    _k6313_gruppe("Formatlänge", ((12, 1), (12, 2)), (
        ("12 Zoll", (_A, _A)), ("11 Zoll", (_E, _A)), ("6 Zoll", (_A, _E)), ("5,5 Zoll", (_E, _E)))),
    _k6313_einzeln(13, 1, "1 Zoll Papiervorschub über die Falzkante", "wirksam", "nicht wirksam"),
    _k6313_einzeln(13, 2, "Steuercodes kompatibel zu", "-", "EPSON"),
    _k6313_einzeln(14, 1, "NLQ (nur Programmvarianten mit NLQ)", "nicht wirksam", "wirksam"),
    _k6313_gruppe("Baudrate", ((14, 2), (15, 1), (15, 2)), (
        ("9600 Baud", (_A, _A, _A)), ("4800 Baud", (_A, _E, _A)), ("2400 Baud", (_E, _E, _A)), ("1200 Baud", (_A, _A, _E)),
        ("600 Baud", (_E, _A, _E)), ("300 Baud", (_A, _E, _E)), ("200 Baud", (_E, _A, _A)), ("150 Baud", (_E, _E, _E)))),
    _k6313_einzeln(16, 1, "Parität", "mit", "ohne"),
    _k6313_einzeln(16, 2, "Parität", "ungerade", "gerade"),
    _k6313_einzeln(17, 1, "Protokoll", "DTR", "XON/XOFF"),
    _k6313_einzeln(17, 2, "DTR: RTS / XON/XOFF: Duplex", "RTS Ein bzw. Duplex", "RTS Aus bzw. Halbduplex"),
    _k6313_einzeln(18, 1, "Datenbits", "7", "8"),
    _k6313_einzeln(18, 2, "Stopbits", "mindestens 1", "mindestens 2"),
)
#: Vorgabe: 5-2 ON (Normalstellung beim Einschalten [?]) und 13-2 ON (EPSON), Rest OFF.
_K6313_DIL_VORGABE = (1 << 1) | (1 << ((13 - 5) * 2 + 1))

_K6313_BASIS = dict(
    tasten=(
        Taste("t1", "ON/OFF LINE", "Taste ON/OFF LINE: schaltet zwischen ON LINE und OFF LINE um (LED ON LINE), auch nach dem Papierende wieder online.  "
              "Matrix Spalte 3 Zeile 3, parallel zu DIL 5-1 (ROM 018CH/02AFH/0331H) [F].  Nach dem Umschalten etwa 1 s warten.", "taster", 21),
        Taste("t2", "LF \u25B2", "Taste LINE FEED vorwaerts (gehalten: Dauervorschub).  Zeile 2 der Tastenspalte [?].  Beim Netz-Ein gehalten: "
              "Selbsttest mit Kennungszeile (LF vorwaerts beim Netz-Ein gehalten, am ROM belegt).  Zusammen mit FF beim Netz-Ein gehalten: "
              "Hexdump (jedes empfangene Byte als Hexzahl, Handbuch 1.4.5).", "taster", 22),
        Taste("t3", "LF \u25BC", "Taste LINE FEED rueckwaerts (Zeile 1 der Tastenspalte [?]).  Beim Netz-Ein gehalten: Selbsttest ohne Kennungszeile.",
              "taster", 23),
        Taste("t4", "FF", "Taste FORM FEED (Zeile 3 der Tastenspalte [?]).  Beim Netz-Ein zusammen mit LF vorwaerts gehalten: Hexdump.", "taster", 24),
        Taste("papier", "Papier da", "Endlospapier eingelegt.  Aus = Papierende (LED PE; Polaritaet des Papierendekontakts [?]).",
              "rastend", 3),
    ),
    lampen=(
        Lampe("POW", "#37d34a", "POW: der Drucker ist eingeschaltet.", None),
        Lampe("ON LINE", "#e6c229", "ON LINE: der Drucker ist bereit und nimmt Daten an (D104 A6).", 0),
        Lampe("ERR", "#e53935", "ERR: Fehler (D105 A4; Polaritaet [?]).", 1),
        Lampe("PE", "#e6c229", "PE: Papierende.", 3),
    ),
    schnittstellen=("IFSS", "V.24"),
    hat_online_schalter=False,
    dil_belegung=_K6313_DIL, dil_basis=32, dil_anzahl=28, dil_vorgabe=_K6313_DIL_VORGABE,
    selbsttest="einschalten", selbsttest_tasten=(22,),                    # LF vorwaerts: Selbsttest mit Kennungszeile
    stand_hinweis="Hardware aus der Firmware erschlossen (Fassung kurz, V.24-Kassette): die Belegung der Tasten- und DIL-Matrix ist am ROM "
                  "abgelesen, nicht an einem Plan; mit [?] gekennzeichnete Angaben sind Annahmen.  Das Druckbild (Text ueber die Schnittstelle, "
                  "Selbsttest, Fett, Breit, Elite, komprimiert, Unterstreichen) stimmt Punkt fuer Punkt mit dem Zeichengenerator im ROM ueberein; Abzuege mit 16 KiB "
                  "(30835007, 30835207) laufen im Speicherplan lang (RAM bei F000H).  Nicht belegt: Schraeg-, Hoch-/Tiefschrift, Doppeldruck.",
)
#: Vorgabe der V.24-Kassette (Festlegung des Anwenders 2026-12-21): 9600 Baud 8N1 mit DTR-Protokoll - dazu 16-1 ON (ohne Paritaet) und
#: 18-1 ON (8 Datenbits); Baudrate 14-2/15-1/15-2 OFF = 9600, 17-1 OFF = DTR, 18-2 OFF = 1 Stoppbit.
_K6313_DIL_VORGABE_V24 = _K6313_DIL_VORGABE | (1 << ((16 - 5) * 2)) | (1 << ((18 - 5) * 2))
K6313 = Typbeschreibung(geraet="k6313", titel="K6313 (V.24)", interface="v24",
                        **{**_K6313_BASIS, "dil_vorgabe": _K6313_DIL_VORGABE_V24})
#: IFSS-Kassette (WP8g, Merkposten Nr. 36): dieselbe Karte und dieselben Abzuege (Stromschleife-Etikett "CL"), die Daten laufen ueber SIO-Kanal A wie am
#: V.24, aber ohne Steuerleitungen.  Es gibt keinen Plan der Kassette: Wirkungsweise der Stromschleife [?].
K6313_IFSS = Typbeschreibung(geraet="k6313", titel="K6313 (IFSS)", interface="ifss",
                             **{**_K6313_BASIS, "stand_hinweis": _K6313_BASIS["stand_hinweis"].replace(
                                 "V.24-Kassette", "IFSS-Kassette (Stromschleife, ohne Plan [?])"),
                                "dil_hinweis": "14-2 bis 18-2 sind nach der Tabelle der V.24-Kassette beschriftet; fuer die "
                                               "IFSS-Kassette liegt keine Tabelle vor [?]."})

# ── K6314 (WP11): Breitversion des K6313 - dieselbe Steuerplatine, 136 statt 80 Spalten (Pica), Papier bis 410 mm ───────────────────
# Beleg: Manual K6313/K6314 Teil 2 (Datenblatt: 10 Z/Z = 80 bzw. 136, 17 Z/Z = 132 bzw. 233 Zeichen/Zeile), ROM 4.35-3-80/08 ab 1274H (Zeilenbreiten-Tabelle
# 136/163/233 gegen 80/96/132 im K6313, doc/printer/k6313/firmware_diff.md §9).  DIL-Schalter wie K6313.
_K6314_BASIS = {**_K6313_BASIS, "stand_hinweis": _K6313_BASIS["stand_hinweis"].replace(
    "Hardware aus der Firmware erschlossen (Fassung kurz, V.24-Kassette)",
    "Breitversion des K6313 (136 Zeichen je Zeile in Pica, Papier bis 410 mm; Wagenweg und Blattbreite [?] angenommen).  Hardware aus der Firmware "
    "erschlossen (Fassung kurz, V.24-Kassette)")}
K6314 = Typbeschreibung(geraet="k6314", titel="K6314 (V.24)", interface="v24",
                        **{**_K6314_BASIS, "dil_vorgabe": _K6313_DIL_VORGABE_V24})
K6314_IFSS = Typbeschreibung(geraet="k6314", titel="K6314 (IFSS)", interface="ifss",
                             **{**_K6314_BASIS, "stand_hinweis": _K6314_BASIS["stand_hinweis"].replace(
                                 "V.24-Kassette", "IFSS-Kassette (Stromschleife, ohne Plan [?])"),
                                "dil_hinweis": "14-2 bis 18-2 sind nach der Tabelle der V.24-Kassette beschriftet; fuer die "
                                               "IFSS-Kassette liegt keine Tabelle vor [?]."})




# ── K6311 (WP8e/WP8f, Entwurf 49 §11): KEIN Schaltplan - Hardware nur aus dem ROM 12128062 erschlossen [?] ───────────────────────────
# Die Karte ist die des K6313 (E/A 7CH-FBH), die Belegung der Bits aber eine andere (Merkposten drucker.md Nr. 34/35): vier Tasten (ON LINE an D104 A2,
# drei weitere an D105 A4-A6), Lampen ON LINE (D105 A2) und ERR (D105 A3), Papierende-Sensor D104 A6; DIL-Schalter S1/S2 der V.24-Kassette an BCH/BDH
# (Manual K6311/K6312 Abschn. 7.3, WP10).
# Das Druckbild stimmt Punkt fuer Punkt mit dem Zeichengenerator im ROM ueberein; die Zuordnung der Bits ist erschlossen.
#: DIL-Schalter der V.24-Kassette des K6311 (Manual K6311/K6312, Okt. 1984, Abschn. 7.3, Tabellen 1 und 2): Kern-ID 32 + i, i = 0..3 S1.1..S1.4,
#: 4..11 S2.1..S2.8.  Die Firmware liest S1 an BCH und S2 an BDH, EIN = 0 [F: ROM 12128062, 00AFH-00CCH und 00FAH-016BH].
_K6311_DIL_ID = {f"S1.{n}": 31 + n for n in range(1, 5)} | {f"S2.{n}": 35 + n for n in range(1, 9)}
_K6311_BELEG = "Manual K6311/K6312 Abschn. 7.3; ausgewertet im ROM 12128062 bei 00FAH-016BH (BDH) [F]."


def _k6311_einzeln(nr: str, funktion: str, aus: str = "", an: str = "", tipp: str = _K6311_BELEG) -> DilSchalter:
    return DilSchalter(nr, funktion, aus, an, _K6311_DIL_ID[nr], tipp)


_K6311_DIL = (
    _k6311_einzeln("S1.1", "unbelegt", tipp="Manual: unbelegt.  Im ROM nicht ausgewertet."),
    DilGruppe("Baudrate", (("S1.2", 33), ("S1.3", 34), ("S1.4", 35)), (
        ("9600 Baud", (_A, _A, _A)), ("4800 Baud", (_A, _E, _A)), ("2400 Baud", (_E, _E, _A)), ("1200 Baud", (_A, _A, _E)),
        ("600 Baud", (_E, _A, _E)), ("300 Baud", (_A, _E, _E)), ("150 Baud", (_E, _E, _E)), ("extern (Takt 114/115)", (_E, _A, _A))),
              tipp="Manual Tabelle 1; das ROM waehlt daraus den CTC-Teiler (00AFH-00CCH), externer Takt = x1-Takt der SIO (011DH) [F]."),
    _k6311_einzeln("S2.1", "Datenbits", "7", "8"),
    _k6311_einzeln("S2.2", "Parität", "mit Paritätsprüfung", "ohne Paritätsprüfung"),
    _k6311_einzeln("S2.3", "Parität", "ungerade", "gerade"),
    DilGruppe("Stoppbits", (("S2.4", 39), ("S2.5", 40)), (
        ("1 Stoppbit", (_X, _A)), ("1,5 Stoppbits", (_A, _E)), ("2 Stoppbits", (_E, _E))),
              tipp="Manual Tabelle 2 (S2.5 AUS = 1 Stoppbit, gleich wie S2.4 steht) [F: 010FH-0119H]."),
    _k6311_einzeln("S2.6", "Betriebsart", "Duplex", "Halbduplex",
                   "Manual: Duplex = Leitung 105 (RTS) EIN, Halbduplex = Uebertragungsrichtung ueber 105/106.  ROM: S2.6 AUS setzt RTS (WR5 Bit 1, 0161H) [F]."),
    _k6311_einzeln("S2.7", "Protokoll", "Schalter S2.8 wirksam", "DTR-Protokoll",
                   "Manual: ab Werk DTR (S2.7 EIN): Leitung 108 (DTR) EIN = bereit, AUS, wenn nur noch 10 Zeichen in den Puffer passen.  "
                   "Fuer XON/XOFF S2.7 AUS und S2.8 EIN."),
    _k6311_einzeln("S2.8", "Protokoll (bei S2.7 AUS)", "ETX/ACK", "XON/XOFF",
                   "Manual: XON (DC1) nach dem Einschalten und bei leerem Puffer, XOFF (DC3), wenn nur noch 10 Zeichen in den Puffer passen."),
)
#: Werkseinstellung DTR (Manual: "Vom Hersteller wird DTR-Protokoll eingestellt"), dazu 9600 Bd 8N1 (S2.1, S2.2 EIN) wie die Rechner; die Stellung der
#: uebrigen Schalter ab Werk ist im Handbuch nicht lesbar [?].  Gleich der Kernvorgabe BCH = FFH, BDH = 3DH.
_K6311_DIL_VORGABE = (1 << 4) | (1 << 5) | (1 << 10)

_K6311_BASIS = dict(
    tasten=(
        Taste("t1", "ON/OFF LINE", "Taste ON/OFF LINE (D104 A2, aktiv low): schaltet zwischen ON LINE und OFF LINE um (Lampe ON LINE).  "
              "Zuordnung aus dem ROM [?].", "taster", 21),
        Taste("t2", "TEST", "Taste D105 A4: im OFF-LINE-Zustand gedrueckt startet sie den Selbsttest (Kennungszeile und Zeichenumlauf, ROM 0264H); "
              "beim Netz-Ein zusammen mit der Taste PAPIER VOR gehalten: Hexdump-Modus (ROM 00D1H-00DCH).  Beschriftung [?].", "taster", 22),
        Taste("t3", "PAPIER \u25B2", "Taste D105 A5: schiebt das Papier im OFF-LINE-Zustand rueckwaerts, solange sie gehalten wird (ROM 1126H).  Beschriftung [?].",
              "taster", 23),
        Taste("t4", "PAPIER \u25BC", "Taste D105 A6: faehrt den Wagen nach rechts und schiebt das Papier im OFF-LINE-Zustand vorwaerts "
              "(Zeilen zu 1/6 Zoll), solange sie gehalten wird (ROM 120DH).  Beschriftung [?].", "taster", 24),
        Taste("papier", "Papier da", "Endlospapier eingelegt.  Aus = Papierende (D104 A6 = 1): die Firmware tastet den Sensor je vier Papierschritte ab "
              "und geht offline.  Rolle des Sensors erschlossen [?].", "rastend", 3),
    ),
    lampen=(
        Lampe("POW", "#37d34a", "POW: der Drucker ist eingeschaltet.", None),
        Lampe("ON LINE", "#e6c229", "ON LINE (D105 A2): der Drucker ist bereit und nimmt Daten an.  Lampenrolle erschlossen [?].", 0),
        Lampe("ERR", "#e53935", "ERR (D105 A3): Wachhund des Wagens (Stillstand) oder Haltepunkt der Firmware.  Lampenrolle erschlossen [?].", 1),
    ),
    schnittstellen=("IFSS", "V.24"),
    hat_online_schalter=False,
    dil_basis=0, dil_anzahl=0,
    selbsttest="offline_taste", selbsttest_tasten=(21, 22),              # ON/OFF LINE, dann TEST (Handbuch 4.1.2)
    stand_hinweis="<b>Hardware aus dem ROM erschlossen:</b> zum K6311 gibt es keinen Schaltplan; die Belegung von Wagen, Papiermotor, Nadeln, Tasten und "
                  "Lampen ist aus dem ROM abgelesen.  Das Druckbild (Text ueber V.24, Selbsttest) stimmt Punkt fuer Punkt mit dem Zeichengenerator im ROM "
                  "ueberein.  Nicht nachgebildet: Centronics, Summer; Fettdruck/Unterstreichen sind nicht gegen ein Orakel geprueft.",
)
K6311 = Typbeschreibung(geraet="k6311", titel="K6311 (V.24)", interface="v24",
                        **{**_K6311_BASIS, "dil_belegung": _K6311_DIL, "dil_basis": 32, "dil_anzahl": 12,
                           "dil_vorgabe": _K6311_DIL_VORGABE})
#: IFSS (WP8g): nur der Abzug 13325212 (8 KiB, Daten ueber SIO-Kanal B); Selbsttest/Text stimmen mit dem Zeichengenerator im ROM ueberein.
#: KEINE DIL-Schalter (nachgeprueft 2026-12-21): das Manual (Abschn. 7.5) nennt fuer das IFSS-Modul feste Werte - 9600 Bd, 7 Bit, ungerade Paritaet,
#: 1 Stoppbit - und keine Schalter (die gibt es nur am V.24-Modul, Abschn. 7.3); der Abzug liest BCH/BDH nie (weder IN A,(n) noch IN r,(C)) und
#: schreibt WR4 = 45H fest.  Ein DTR-Protokoll gibt es an der Stromschleife nicht: Fluss nur ueber DC1/DC3 bzw. DC4.
K6311_IFSS = Typbeschreibung(geraet="k6311", titel="K6311 (IFSS)", interface="ifss",
                             **{**_K6311_BASIS, "dil_hinweis":
                                "Das IFSS-Modul des K6311 hat keine DIL-Schalter.  Die Schnittstelle ist fest eingestellt "
                                "(Manual Abschn. 7.5):<br><br><b>9600 Baud, 7 Datenbits, ungerade Parität, 1 Stoppbit (7O1)</b><br><br>"
                                "Flusssteuerung nur über DC1/DC3 (nach einem Fehler DC4); Steuerleitungen wie DTR gibt es an der "
                                "Stromschleife nicht."})


@dataclass(frozen=True)
class Grundgeraet:
    """Ein waehlbares Grundgeraet: Schluessel (Kern/Katalog), Anzeigename im Auswahlfeld und die Bedienfeld-Beschreibung je
    Interface-Kassette.  Welche Kassetten es fuer das Geraet GIBT, sagt der ROM-Katalog des Kerns (:func:`interfaces_fuer`)."""
    schluessel: str
    titel: str
    beschreibungen: Tuple[Typbeschreibung, ...]
    #: Papier: erste Spalte auf dem Blatt des Kerns (am Selbsttest gemessen, 2026-12-20) und die Formate, die das Geraet
    #: aufnimmt (Anwender 2026-12-20: K6313/K6311 nur A4 hoch; K6314 A4 hoch/quer, A3 hoch, B3 hoch; SD 1157 dazu A3 quer und
    #: A2 hoch).  K6316: nur A4 hoch angenommen [?].  Vorgabe = erstes Format (die breiten Geraete: eine volle Zeile passt).
    papier: Papier = Papier()

    def beschreibung(self, interface: str) -> Typbeschreibung:
        """Die Beschreibung fuer die Kassette; Geraete mit nur EINER Beschreibung (SD 1157) liefern sie fuer jede."""
        for b in self.beschreibungen:
            if b.interface in (None, interface):
                return b
        return self.beschreibungen[0]


#: Die waehlbaren Grundgeraete (in der Reihenfolge des Auswahlfelds).  K6312 gibt es nicht (kein Abzug).
GERAETE = (
    Grundgeraet("sd1157", "SD 1157/264", (SD1157_264,), Papier(0.81, ("a3q", "a4", "a4q", "a3", "b3", "a2"))),
    Grundgeraet("k6316", "K6316", (K6316_V24, K6316_IFSS), Papier(1.42, ("a4",))),
    Grundgeraet("k6313", "K6313", (K6313, K6313_IFSS), Papier(0.40, ("a4",))),
    Grundgeraet("k6314", "K6314", (K6314, K6314_IFSS), Papier(0.40, ("b3", "a4", "a4q", "a3"))),
    Grundgeraet("k6311", "K6311", (K6311, K6311_IFSS), Papier(0.35, ("a4",))),
)

#: Grundgeraete, die der Entwurf kennt, der Kern aber nicht faehrt: (Schluessel, Anzeige, Begruendung).
GESPERRT = (
    ("sd1157-267", "SD 1157/267", "Nicht vorgesehen (zweite Papierbahn wird nicht nachgebildet)."),
    ("sd1152-257", "SD 1152/257 (Typenrad)", "In Vorbereitung."),
)

VORGABE_GERAET = "sd1157"
VORGABE_INTERFACE = "ifss"

#: Die Interface-Kassetten (Schluessel des Kerns, Anzeige), in der Reihenfolge des Auswahlfelds.
INTERFACES = (("ifss", "IFSS"), ("v24", "V.24"))


def geraet(schluessel: str) -> Grundgeraet:
    """Das Grundgeraet zum Schluessel; ein unbekannter oder gesperrter wird zur Vorgabe."""
    for g in GERAETE:
        if g.schluessel == schluessel:
            return g
    return GERAETE[0]


def beschreibung(geraet_schluessel: str, interface: str) -> Typbeschreibung:
    """Die Bedienfeld-Beschreibung zu Grundgeraet und Interface-Kassette (Unbekanntes -> Vorgabe)."""
    return geraet(geraet_schluessel).beschreibung(interface)


#: Die Wahl von Interface-Kassette und Speicherkassette steht im Katalog data/drucker_roms.yaml, den der KERN liest
#: (k1520_printer_rom_*, WP9/WP12, Entwurf 49 §12/§14); hier nur das Filtern und Aufloesen gegen die vom Kern gelieferte Liste.


def interfaces_fuer(roms, geraet_schluessel: str) -> list:
    """Die Interface-Kassetten, die es fuer das Grundgeraet gibt (Schluessel, Anzeige): die, an denen mindestens ein Katalogeintrag
    laeuft, in der Reihenfolge von :data:`INTERFACES` (``roms`` = ``K.drucker_roms()``)."""
    return [(k, a) for k, a in INTERFACES if any(r.laeuft_an(geraet_schluessel, k) for r in roms)]


def roms_fuer(roms, geraet_schluessel: str, interface: str) -> list:
    """Die Speicherkassetten (Katalogeintraege), die zu Grundgeraet UND Interface passen, in Katalogreihenfolge."""
    return [r for r in roms if r.laeuft_an(geraet_schluessel, interface)]


def rom_aufloesen(roms, wahl, geraet_schluessel: str, interface: str):
    """Schluessel -> Eintrag dieser Kombination; Unbekanntes -> Vorgabe der Kombination (``None`` ohne Katalog)."""
    liste = roms_fuer(roms, geraet_schluessel, interface)
    for r in liste:
        if wahl == r.schluessel:
            return r
    return next((r for r in liste if r.ist_vorgabe(interface)), None)


def konfig_text(beschreibung: Optional[Typbeschreibung] = None, rom: str = "",
                betriebsart: str = "endlos", dil: int = 0) -> str:
    """Konfigurationstext fuer ``k1520_create_printer`` (Unbekanntes -> Vorgabe); Grundgeraet und Interface gehen getrennt.

    Der K6316 kennt ``betriebsart`` und ``dil``, K6313/K6314/K6311 ``dil``.  ``rom`` ist der Schluessel eines Katalogeintrags
    der Kombination (Kern: ``rom=``); leer = Vorgabe.  Ein Komma im Wert trennt die Liste und ist nicht darstellbar (wird weggelassen)."""
    zusatz = f",rom={rom}" if rom and "," not in rom else ""
    g = beschreibung.geraet if beschreibung is not None else "sd1157"
    if g == "k6311" and beschreibung.interface == "ifss":
        return zusatz[1:]   # nur rom=; der IFSS-Abzug 13325212 liest keine Schalter (fest 9600 Bd 7O1)
    if g in ("k6311", "k6313", "k6314"):
        return f"dil={int(dil) & ((1 << beschreibung.dil_anzahl) - 1)}{zusatz}"   # S1/S2 der V.24-Kassette bzw. 28 Schalter
    if beschreibung is not None and beschreibung.betriebsart_id is not None:
        betriebsart = betriebsart if betriebsart in ("aufwickeln", "schneiden", "endlos") else "endlos"
        return f"betriebsart={betriebsart},dil={int(dil) & 0xFFFF}{zusatz}"
    return zusatz[1:]


def protokoll(b: Typbeschreibung, dil: int) -> str:
    """Flusssteuerung nach den DIL-Schaltern (Statuszeile); "" = nicht bekannt.  Bit i von ``dil`` = Kern-Schalter
    ``b.dil_basis + i``.  Wirksam wird eine Aenderung erst beim naechsten Netz-Ein - wie die Baudrate."""
    def an(kern_id: int) -> bool:
        return bool(dil >> (kern_id - b.dil_basis) & 1)
    if b.interface == "ifss":
        return "DC1/DC3" if b.geraet == "k6311" else ""          # K6311-IFSS: fest (Manual 7.5); sonst kein Beleg
    if b.geraet in ("k6313", "k6314"):
        return "XON/XOFF" if an(_k6313_id(17, 1)) else "DTR"
    if b.geraet == "k6311":
        if an(_K6311_DIL_ID["S2.7"]):
            return "DTR"
        return "XON/XOFF" if an(_K6311_DIL_ID["S2.8"]) else "ETX/ACK"
    if b.geraet == "k6316":
        return "XON/XOFF" if an(16 + 17 - 11) else "DTR"
    return ""
