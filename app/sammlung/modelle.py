"""Gemeinsame Datensaetze der K1520 Sammlung - der Vertrag zwischen den Modulen.

Archivleser erzeugt, Index schreibt, Abfrage/Export lesen.  Ohne Qt, ohne native Bibliothek.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, List, Optional

#: Zustaende von ``archiv.zustand``.
OK, FEHLER, KEIN_ARCHIV = "ok", "fehler", "kein_archiv"

#: Angabe des Anwenders (Schnittstelle, Datenbank) -> Schluessel im Abschnitt ``collection:``.
COLLECTION_FELDER = {
    "titel": "title",
    "beschreibung": "description",
    "schlagworte": "tags",
    "rechner": "machines",
    "betriebssystem": "os",
    "ort": "location",
    "privat": "private",
}

#: Alles, was sich an einem Archiv aendern laesst (``beschriftung`` = ``label``,
#: ``herkunft`` = ``provenance``; dort loescht der Wert ``None`` einen Schluessel).
ANGABEN = tuple(COLLECTION_FELDER) + ("beschriftung", "herkunft")


class SammlungFehler(RuntimeError):
    """Fehler mit Kennung (fuer Programme) und Text (fuer den Anwender)."""

    def __init__(self, kennung: str, text: str):
        super().__init__(text)
        self.kennung = kennung
        self.text = text


class KeinArchiv(SammlungFehler):
    """Eine .zip ohne ``diskarchive.yaml``."""

    def __init__(self, text: str = "kein Archiv des DiskTools"):
        super().__init__("kein_archiv", text)


class ArchivDefekt(SammlungFehler):
    """Eine beschaedigte oder unzulaessige .zip; der Text nennt den Grund."""

    def __init__(self, text: str):
        super().__init__("archiv_defekt", text)


@dataclass
class AbbildSatz:
    nr: int                       # 1..n (tar-Satz: Stromreihenfolge)
    pfad: str                     # Eintrag der .zip
    groesse: int
    sha256: str


@dataclass
class DateiSatz:
    pfad: str                     # Eintrag der .zip
    ordner: str
    name: str
    groesse: int
    sha256: str
    disk_name: str = ""           # nur wenn abweichend
    typ: str = ""                 # UDOS-Dateityp bzw. UNIX-Dateiart
    attribute: str = ""           # UDOS-Eigenschaften, CP/M-/FAT-Attribute, UNIX-Modus oktal
    datum: str = ""               # wie auf der Diskette; bei UNIX/FAT ISO 8601 (UTC)
    beschaedigt: bool = False


@dataclass
class InhaltSatz:
    sha256: str
    groesse: int
    art: str = "binaer"           # 'text' | 'binaer'
    kodierung: str = ""           # 'ascii' | 'iso646-de' | 'latin-1' | 'utf-8' | ''
    text: str = ""                # normalisierte Rohfassung, nur bei art == 'text'
    text_um: str = ""             # Fassung mit umgesetzten Umlauten; leer, wenn gleich


@dataclass
class ArchivSatz:
    kennung: str                  # UUID der Diskette
    kennung_abgeleitet: bool
    anzeige: str                  # nie leer: Titel, sonst Beschriftung, Satz, Etikett, Dateiname
    titel: str = ""
    beschriftung: str = ""
    quelle: str = ""
    erstellt: str = ""            # ISO 8601 UTC ('2026-10-02T13:11:02Z')
    transfer: str = "binary"
    generator: str = ""
    format: str = ""              # heutiger Katalogname; '' = nicht erkannt
    dateisystem: str = ""         # heutiger Profilname; '' = nicht erkannt
    fs_typ: str = ""              # cpm | udos | udos1715 | wega | tar | fat | sios | bs600 | ...
    gesamt: Optional[int] = None  # Bytes, Summe ueber die Seiten
    belegt: Optional[int] = None
    frei: Optional[int] = None
    inhalt_sha256: str = ""       # Fingerabdruck; '' = leer oder beschaedigte Dateien
    verzeichnis_pfad: str = ""    # das .txt in der .zip
    beschreibung: str = ""
    betriebssystem: str = ""
    ort: str = ""
    privat: bool = False
    hat_disk: bool = False        # Abschnitt ``disk:`` vorhanden (sonst: veraltet)
    schlagworte: List[str] = field(default_factory=list)
    rechner: List[str] = field(default_factory=list)
    herkunft: Dict[str, object] = field(default_factory=dict)
    abbilder: List[AbbildSatz] = field(default_factory=list)
    dateien: List[DateiSatz] = field(default_factory=list)
    inhalte: Dict[str, InhaltSatz] = field(default_factory=dict)
