"""Alle Aktionen des Druckerfensters an EINER Stelle (Muster ``app/kermittool/ui/actions.py``).

Menue, Symbolleiste und Bedienfeld-Menue zeigen dieselbe ``QAction``.  ``erzeuge_aktionen(fenster)``
haengt sie als ``fenster.act_<name>`` an und verdrahtet jede mit der gleichnamigen Methode.

**Kuerzel nur mit ``Strg+Umschalt``** (Ausnahme ``F11``): wie bei Emulator, DiskTool und Kermit; die
Kuerzeltabelle des Handbuchs ist ein Vertrag, den Waechter in beiden Richtungen pruefen.
"""

from __future__ import annotations

from typing import List, Tuple

from PySide6.QtGui import QAction, QKeySequence

from app.ui_icons import icon

#: (Name, Beschriftung, Symbol, Kuerzel, Statustext, Methode des Fensters, rastend)
_SPEC: List[Tuple] = [
    # ── Datei ───────────────────────────────────────────────────────────────
    ("pdf", "Blatt als &PDF speichern…", "pdf", "Ctrl+Shift+D",
     "Das Blatt als PDF-Datei speichern (eine Seite je Formular, Punkte als Kreise)", "_pdf_speichern", False),
    ("drucken", "Blatt &drucken…", "print", "Ctrl+Shift+P",
     "Das Blatt über die Druckfunktion des Betriebssystems ausdrucken", "_drucken", False),
    # Kein Kuerzel: Strg+Umschalt+C ist im Emulator nicht vergeben, die Kuerzeltabelle des Handbuchs bleibt klein.
    ("text_kopieren", "&Text kopieren", "copy", None,
     "Den gedruckten Text des Blatts in die Zwischenablage kopieren (auch per Rechtsklick auf das Blatt)",
     "_text_kopieren", False),
    # Kein Kuerzel (wie im Emulator): ein Griff, den man selten und mit Bedacht tut.
    ("standard", "&Standard zurücksetzen", "reset-view", None,
     "Fenster, Kästen, Ansicht, Tempo und Seitenlänge auf die Auslieferung zurücksetzen — überschreibt die "
     "gespeicherte Konfiguration", "_standard_zuruecksetzen", False),
    # Kein Kuerzel (Kuerzeltabelle des Handbuchs).
    ("diskkatalog", "DiskKata&log starten", None, None,
     "DiskKatalog öffnen — die Diskettenarchive verwalten und durchsuchen", "_diskkatalog_starten", False),
    ("beenden", "&Beenden", None, "Ctrl+Shift+Q", "K1520 Printer beenden", "close", False),

    # ── Drucker ─────────────────────────────────────────────────────────────
    ("power", "&Netz ein", "power", "Ctrl+Shift+N",
     "Netzschalter: Aus hält den Drucker an (das Blatt bleibt), Ein startet ihn neu", "_netz_aktion", True),
    ("reset", "Neu&start (Netz aus und ein)", "reset", "Ctrl+Shift+R",
     "Drucker neu starten (/RESET); die Firmware liest ONLINE, 6/8 lpi und Papier dabei neu", "_neustart", False),
    ("selbsttest", "&Selbsttest", None, None,
     "Selbsttest so auslösen wie am Gerät (z. B. Taste beim Einschalten halten) — der Drucker startet dafür neu",
     "_selbsttest_starten", False),
    # Kein Kuerzel: selten umgestellt.
    ("ton", "S&ummer hörbar", None, None,
     "Den Summer des Druckers (BEL, Papierende) über die Tonausgabe des Rechners hören - nur bei Tempo 1x bis 10x, "
     "nicht bei 'unbegrenzt'", "_ton_aktion", True),
    ("blatt_leeren", "Blatt &leeren", "delete", "Ctrl+Shift+L",
     "Das Blatt leeren (Papierlage bleibt); vorher ggf. als PDF speichern", "_blatt_leeren", False),

    # ── Ansicht ─────────────────────────────────────────────────────────────
    ("einpassen", "Blatt &einpassen", "reset-view", "Ctrl+Shift+B",
     "Das Blatt auf die Fensterbreite einpassen", "_einpassen_aktion", True),
    ("zoom_ein", "Z&oom +", "zoom-in", None, "Vergrößern (auch Strg + Mausrad)", "_zoom_plus", False),
    ("zoom_aus", "Zoo&m -", "zoom-out", None, "Verkleinern (auch Strg + Mausrad)", "_zoom_minus", False),
    ("folgen", "Blatt &folgen", "folgen", "Ctrl+Shift+F",
     "Das Papier läuft beim Druck nach oben, der Druckkopf steht unten auf der neuesten Zeile", "_folgen_aktion", True),
    # Kein Kuerzel: Darstellung, selten umgestellt.
    ("endlos", "&Endlospapier", "endlos", None,
     "Endlospapier: Führungslochband links und rechts mit Perforation (nur im Bild, nicht im PDF und Ausdruck)",
     "_endlos_aktion", True),
    ("leselinien", "&Leselinien (Tabellierpapier)", "leselinien", None,
     "Vorgedruckte grüne Streifen im Abstand von 1/6 Zoll - im Bild, im PDF und im Ausdruck", "_leselinien_aktion", True),

    # ── Hilfe ───────────────────────────────────────────────────────────────
    ("hilfe", "&Handbuch…", "help", "Ctrl+Shift+H", "Bedienung, Begriffe und Tastenkürzel", "open_help", False),
    ("ueber", "Ü&ber K1520 Printer…", None, None, "Fassung und Herkunft", "_ueber_dialog", False),
]

#: Beschriftung in der Symbolleiste.
KURZ = {"pdf": "PDF", "drucken": "Drucken", "power": "Netz", "reset": "Neustart",
        "blatt_leeren": "Leeren", "einpassen": "Einpassen", "zoom_ein": "Größer", "zoom_aus": "Kleiner",
        "folgen": "Folgen", "endlos": "Endlos", "leselinien": "Leselinien", "hilfe": "Handbuch"}

#: Inhalt der Symbolleiste ("" = Trennstrich).
#: Neustart steht nicht darin: Netz aus/ein tut dasselbe (Menue *Drucker* hat ihn weiter).
LEISTE = ["pdf", "drucken", "", "power", "", "blatt_leeren", "", "einpassen", "zoom_aus", "zoom_ein", "folgen", "",
          "endlos", "leselinien", "", "hilfe"]


def erzeuge_aktionen(fenster) -> None:
    for name, text, bild, kuerzel, tipp, methode, rastend in _SPEC:
        a = QAction(text, fenster)
        if bild:
            a.setIcon(icon(bild))
        if kuerzel:
            a.setShortcut(QKeySequence(kuerzel))
        a.setStatusTip(tipp)
        a.setToolTip(tipp)
        if name in KURZ:
            a.setIconText(KURZ[name])
        a.setCheckable(rastend)
        ziel = getattr(fenster, methode)
        if rastend:
            a.toggled.connect(ziel)
        else:
            a.triggered.connect(lambda *_, f=ziel: f())
        setattr(fenster, f"act_{name}", a)


def namen() -> List[str]:
    return [s[0] for s in _SPEC]
