"""Ist ein Dateiinhalt Text, in welcher Kodierung, und wie liest er sich (Entwurf 54 §4.3).

Die Disketten tragen CP/M-, UDOS- und WordStar-Texte: Textende ``1AH``, gesetztes Bit 7,
CR als Zeilenende und deutsche Umlaute auf den Klammerzeichen (ISO 646-DE).
"""

from __future__ import annotations

import codecs
import re
from typing import Optional, Tuple

from app.diskkatalog.modelle import InhaltSatz

#: Hoechstens so viel Text (UTF-8-Bytes) je Inhalt.
GRENZE_TEXT = 1 << 20

_DRUCKBAR = bytes(range(0x20, 0x7F)) + b"\t\r\n\f"
_OHNE_BIT7 = bytes(i & 0x7F for i in range(256))
_HOCH = bytes(range(0x80, 0x100))
_STEUER = re.compile("[\x00-\x08\x0b\x0e-\x1f\x7f-\x9f]")

# Latin-1-Zeichen, die in deutschen Texten vorkommen.  Ein WordStar-Text kann dieselben
# Werte tragen ('d' + Bit 7 = a-Umlaut), dann aber am Wortende - daher die Nachbarprobe.
_LATIN1 = frozenset(b"\xc4\xd6\xdc\xe4\xf6\xfc\xdf\xa7\xb0\xb2\xb3\xb5\xe0\xe8\xe9\xab\xbb")
_LATIN1_WORT = frozenset(b"\xc4\xd6\xdc\xe4\xf6\xfc\xdf\xe0\xe8\xe9")

_ISO646 = dict(zip("{|}~[\\]", "\u00e4\u00f6\u00fc\u00df\u00c4\u00d6\u00dc"))
_KLEIN = {"[": "{", "\\": "|", "]": "}"}
# Was auf einen Umlaut am Wortanfang folgen kann (Aenderung, oeffnen, ueber ...).
_ANFANG = {"{": ("nd", "hn", "lt", "u~", "hr", "rg", "rz", "ngst", "quiv", "pf", "ther"),
           "|": ("ff", "fter", "ko", "lf", "lg", "ster", "fen", "rt", "stl"),
           "}": ("b",)}
_WORT = re.compile(r"[A-Za-z{|}~\[\]\\]+")
_WOERTER = re.compile("[A-Za-z\u00c4\u00d6\u00dc\u00e4\u00f6\u00fc\u00df]+")
_DEUTSCH = frozenset((
    "der die das und ist nicht mit ein eine einen einem einer eines des dem den werden wird "
    "wurde sind auf zu zur zum von bei oder auch sie es kann nach aus wenn dann nur noch "
    "durch sich beim kein keine diese dieser dieses wir ich als wie "
    "f\u00fcr \u00fcber k\u00f6nnen m\u00fcssen mu\u00df").split())
_ASM = re.compile(r"(?i)^([A-Z_.?@$][\w.?@$]*:{0,2})?[ \t]+"
                  r"(ld|ldb|ldw|ldl|lda|call|calr|jp|jr|jmp|ret|push|pop|db|dw|ds|defb|defw|defs|"
                  r"equ|org|mov|mvi|lxi|sta|inc|dec|cp|xor|add|sub|djnz|out)\b")
_EQU = re.compile(r"(?i)^[\w.?@$]+:?[ \t]+(equ|macro)\b")
_BASIC = re.compile(r"(?i)^\s*\d+\s+(print|goto|gosub|rem|dim|if|for|next|input|let|return|data|read)\b")
_PASCAL = re.compile(r"(?i)^\s*(begin|end[;.]?|var|const|type|procedure\b.*|function\b.*;|program\b.*;)\s*$")
_C_KOPF = re.compile(r"(?m)^\s*#\s*(include|define|ifdef|ifndef|endif)\b")


def _ohne_textende(roh: bytes) -> bytes:
    """Am Textende abschneiden, wenn dahinter nur der Rest eines Satzes/Blocks liegt."""
    ende = roh.find(b"\x1a")
    if ende >= 0:
        rest = roh[ende:]
        if not rest.strip(b"\x1a\x00") or (len(rest) <= 1024 and ende >= 16) or (
                len(rest) < 128 and len(roh) % 128 == 0):
            roh = roh[:ende]
    return roh.rstrip(b"\x00")


def _ist_latin1(roh: bytes, hoch: int) -> bool:
    treffer = [i for i, b in enumerate(roh) if b >= 0x80] if hoch <= len(roh) // 4 else []
    if not treffer or any(roh[i] not in _LATIN1 for i in treffer):
        return False
    umlaute = [i for i in treffer if roh[i] in _LATIN1_WORT]
    im_wort = sum(1 for i in umlaute
                  if roh[i] == 0xDF or roh[i + 1:i + 2].isalpha())
    return not umlaute or 2 * im_wort > len(umlaute)


def _dekodiere(roh: bytes) -> Tuple[Optional[str], str]:
    """(Text, Kodierung) oder (None, '') fuer Binaeres.  Zeilenenden noch unveraendert."""
    roh = _ohne_textende(roh)
    if not roh:
        return None, ""
    hoch = len(roh) - len(roh.translate(None, _HOCH))
    if hoch:
        try:
            text = roh.decode("utf-8")
        except UnicodeDecodeError:
            text = None
        if text is not None:
            fremd = sum(1 for z in text if not (z.isprintable() or z in "\t\r\n\f"))
            if 20 * fremd < len(text):
                return text.lstrip(codecs.BOM_UTF8.decode("utf-8")), "utf-8"
            return None, ""
        if _ist_latin1(roh, hoch):
            fremd = len(roh.translate(None, _DRUCKBAR + bytes(range(0xA0, 0x100))))
            if 20 * fremd < len(roh):
                return roh.decode("latin-1"), "latin-1"
            return None, ""
        # Bit 7 loeschen - aber nicht, wenn die Datei ueberwiegend daraus besteht
        # (Fuellbytes E5, Tabellen).
        if 2 * hoch > len(roh):
            return None, ""
        roh = roh.translate(_OHNE_BIT7)
    if 20 * len(roh.translate(None, _DRUCKBAR)) >= len(roh):
        return None, ""
    return roh.decode("ascii"), "ascii"


def _normalisiert(text: str) -> str:
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    return _STEUER.sub("", text)


def _ist_quelltext(text: str) -> bool:
    """C, Pascal, Assembler oder BASIC: dort sind Klammern keine Umlaute."""
    if _C_KOPF.search(text):
        return True
    zeilen = [z.rstrip() for z in text.split("\n") if z.strip()]
    if not zeilen:
        return False

    def viele(anzahl, anteil):
        return anzahl >= 2 and anzahl > anteil * len(zeilen)

    return (viele(sum(1 for z in zeilen if z.endswith((";", "{", "*/")) or z.strip() == "}"), 0.10)
            or viele(sum(1 for z in zeilen if ":=" in z), 0.05)
            or viele(sum(1 for z in zeilen if _PASCAL.match(z)), 0.05)
            or viele(sum(1 for z in zeilen if _ASM.match(z) or _EQU.match(z)), 0.20)
            or viele(sum(1 for z in zeilen if _BASIC.match(z)), 0.20))


def _wort_umsetzen(m: "re.Match") -> str:
    wort = m.group(0)
    if not any(z in _ISO646 for z in wort) or not any(z.isalpha() for z in wort):
        return wort
    davor = m.string[m.start() - 1:m.start()]
    if (davor == "$" or ("[" in wort and "]" in wort[wort.index("["):]) or wort.endswith("]")
            or (wort.startswith("{") and wort.endswith("}"))
            or sum(wort.count(z) for z in "[\\]") > 1
            or ("\\" in wort and davor in (":", ".", "/", "%"))):
        return wort
    anfang = m.string.rfind("\n", 0, m.start()) + 1
    ende = m.string.find("\n", m.end())
    zeile = m.string[anfang:ende if ende >= 0 else len(m.string)]
    # Zwei Pipes in der Zeile sind eine Tabelle, eine schliessende Klammer eine Syntaxangabe.
    tabelle, syntax = zeile.count("|") > 1, "]" in zeile
    grossschrift = not any(z.islower() for z in wort)
    neu = []
    for i, z in enumerate(wort):
        ersatz = _ISO646.get(z)
        if ersatz and (not _ist_umlaut(wort, i, grossschrift) or (z == "|" and tabelle)
                       or (z == "[" and i and syntax) or (z == "~" and davor == "%")):
            ersatz = None
        neu.append(ersatz or z)
    return "".join(neu)


def _ist_umlaut(wort: str, i: int, grossschrift: bool) -> bool:
    """Steht das Zeichen dort, wo ein deutsches Wort einen Umlaut haben kann?"""
    z, vor, nach = wort[i], wort[i - 1:i], wort[i + 1:i + 2]
    if z == "~":
        # Scharfes s folgt nur auf Vokal oder Umlaut ("gross", "Masse", nie "halt~").
        return vor != "" and vor in "aeiouAEIOU{|}"
    if i == 0:
        # Am Wortanfang stehen nur wenige deutsche Staemme; alles andere sind Klammern,
        # Pipes und Satzbefehle.
        return wort[1:].startswith(_ANFANG[z.lower() if z in "{|}" else _KLEIN[z]])
    if z in "[\\]":
        return grossschrift and vor.isalpha() and nach.isalpha() and wort[i + 2:i + 3].isalpha()
    if z == "}" and not nach:
        return wort.lower().endswith("men}")
    return (vor.isalpha() or vor in "{|}") and (nach.islower() or nach == "~")


def _umlaute(text: str) -> str:
    """Die umgesetzte Fassung oder '' - nur bei deutschem Fliesstext."""
    if not any(z in text for z in _ISO646) or _ist_quelltext(text):
        return ""
    neu = _WORT.sub(_wort_umsetzen, text)
    if neu == text:
        return ""
    woerter = _WOERTER.findall(neu)
    treffer = sum(1 for w in woerter if w.lower() in _DEUTSCH)
    if treffer < 2 or treffer < 0.08 * len(woerter):
        return ""
    return neu


def _kuerzen(text: str) -> str:
    if 4 * len(text) <= GRENZE_TEXT:
        return text
    return text[:GRENZE_TEXT].encode("utf-8", "replace")[:GRENZE_TEXT].decode("utf-8", "ignore")


def _lesen(roh: bytes) -> Optional[Tuple[str, str, str]]:
    """(Rohfassung, umgesetzte Fassung, Kodierung) oder None fuer Binaeres."""
    text, kodierung = _dekodiere(roh)
    if text is None:
        return None
    text = _kuerzen(_normalisiert(text))
    um = ""
    if kodierung == "ascii":
        um = _umlaute(text)
        if um:
            kodierung = "iso646-de"
    return text, _kuerzen(um), kodierung


def analysiere(roh: bytes, sha256: str) -> InhaltSatz:
    satz = InhaltSatz(sha256=sha256, groesse=len(roh))
    gelesen = _lesen(roh)
    if gelesen:
        satz.art = "text"
        satz.text, satz.text_um, satz.kodierung = gelesen
    return satz


def vorschau_text(roh: bytes) -> Tuple[str, str]:
    """(Text mit ``\\n``, Kodierung); Binaeres als Latin-1 mit Punkten, Kodierung ''."""
    gelesen = _lesen(roh)
    if gelesen:
        text, um, kodierung = gelesen
        return um or text, kodierung
    text = roh[:GRENZE_TEXT].decode("latin-1").replace("\r\n", "\n").replace("\r", "\n")
    return _STEUER.sub(".", text), ""
