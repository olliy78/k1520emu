"""`k1520disktool --physical` — die Kommandozeile für ein **echtes** Laufwerk.

Warum das hier steht und nicht im C++-Werkzeug: `k1520disktool-cli` ist der
Dateiaustausch mit **Abbildern**, und der Kern kennt Greaseweazle bewusst nicht
(`doc/design/14_physische_diskette.md` §1).  Der Arbeitsfaden, der Aufträge abholt
und Bitzellen zurückgibt, ist Python — also liegt auch die physische Kommandozeile
auf der Python-Seite.  Sie benutzt genau dieselben Stücke wie die Oberfläche:
:class:`app.gw.PhysicalSession` für die Sitzung und
:class:`app.core_binding.k1520disk.DiskTool` für alles Weitere.

Aufruf::

    k1520disktool --physical [Sitzungsschalter] <befehl> [args]
    python3 app/disktool/main.py --physical ls

Der Grundsatz aus §13 gilt hier besonders, weil niemand nachfragt:
**physisch heißt schreibgeschützt, bis jemand widerspricht.**  Ohne ``--write``
lehnt jeder verändernde Befehl ab, bevor der Motor überhaupt anläuft.

Siehe doc/design/14_physische_diskette.md §12.3.
"""

from __future__ import annotations

import argparse
import contextlib
import sys
import tempfile
import threading
import time
from pathlib import Path
from typing import List, Optional

from app.disktool.archive import (ABGEBROCHEN_RC, Abgebrochen, Protokoll, abbrechbar,
                                 protokoll_gewuenscht)
from app.disktool.fileinfo import schreibe_fileinfo

BEFEHLE = ("ls", "info", "check", "get", "put", "rm", "save-as", "archive",
           "rewrite", "write-image")

#: Befehle, die die eingelegte Diskette veraendern — sie brauchen ``--write``.
VERAENDERND = ("put", "rm", "rewrite", "write-image")

#: Befehle mit ``--progress=json``.
MIT_PROTOKOLL = ("archive", "write-image")


# ─── Sitzung ─────────────────────────────────────────────────────────────────

class _Parser(argparse.ArgumentParser):
    """Meldet Eingabefehler bei ``--progress=json`` auch als JSON-Zeile."""

    proto: Optional[Protokoll] = None

    def error(self, message):
        if self.proto:
            self.proto.fehler("angaben_ungueltig", message)
        super().error(message)


def _parser() -> argparse.ArgumentParser:
    p = _Parser(
        prog="k1520disktool --physical",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        description="Dateiaustausch mit der Diskette in einem echten Laufwerk "
                    "(Greaseweazle).",
        epilog="""Befehle:
  ls [-l]                     Verzeichnis (ohne -l nur die Namen)
  info                        Belegung und Erkennung
  check                       Pruefbericht
  get <muster…> --to <ordner> Dateien herausholen (ohne Muster: alles)
  put <datei|ordner…>         Dateien einfuegen            [--write]
                              … bei UDOS braucht eine NEUE Datei --type (und ggf.
                                --record-len); zu einer herausgeholten liegt ihr
                                .fileinfo daneben und wird von selbst gelesen
  rm  <muster…>               Dateien loeschen             [--write]
  save-as <ziel.hfe>          die ganze Diskette als Abbild sichern
  archive <ziel.zip>          Abbild + Dateien + beide Inhaltsverzeichnisse
                              [--label "Aufkleber"] [--herkunft-datei meta.yaml]
                              [--herkunft schluessel=wert] [--beilage datei[=name]]
                              [--progress=json]  JSON-Zeilen auf stdout
  (save-as und archive ersetzen eine vorhandene Datei nur mit --force)
  rewrite                     Diskette neu beschreiben     [--write]
  write-image <abbild>        ein Abbild auf die Diskette schreiben — ihr bisheriger
                              Inhalt geht verloren         [--write]
                              Zylinder und Koepfe kommen aus dem Abbild
                              [--progress=json]  JSON-Zeilen auf stdout

Ohne --write ist die Diskette schreibgeschuetzt — ein Original ist meist ein
Einzelstueck.  Vor dem ersten Schreibversuch lohnt `save-as`.

Beispiele:
  k1520disktool --physical ls -l
  k1520disktool --physical save-as sicherung.hfe
  k1520disktool --physical archive archiv.zip --label "UDOS 4.3 Nr. 7"
  k1520disktool --physical --write put NEU.TXT
  k1520disktool --physical --write write-image system.hfe
  k1520disktool --physical --drive 0 --cyls 40 --double-step ls
""")
    p.add_argument("--physical", action="store_true", help=argparse.SUPPRESS)

    s = p.add_argument_group("Laufwerk und Diskette")
    s.add_argument("--drive", default="a",
                   help="Laufwerk am Kabel: a|b (PC) oder 0…3 (Shugart); Vorgabe a")
    # Ohne Vorgabewert: `write-image` muss „nicht angegeben" (= wie das Abbild) von
    # einer ausdruecklichen Angabe unterscheiden; sonst gelten 80 und 2.
    s.add_argument("--cyls", type=int,
                   help="Zylinder (Vorgabe 80; write-image: wie das Abbild)")
    s.add_argument("--heads", type=int,
                   help="Koepfe (Vorgabe 2; write-image: wie das Abbild)")
    s.add_argument("--rate", type=int, default=250,
                   help="Rate der DISKETTE in kbit/s: 250 = 5,25″ DD, 500 = 8″ / "
                        "5,25″ HD 1,2M / 3,5″ HD")
    s.add_argument("--rpm", type=int, default=300,
                   help="Drehzahl, mit der die DISKETTE beschrieben wurde "
                        "(Vorgabe 300; 5,25″ HD 1,2M und 8″: 360)")
    s.add_argument("--drive-rpm", type=int, default=0,
                   help="Drehzahl des LAUFWERKS (Vorgabe = --rpm).  Ein fest auf "
                        "300 U/min gestelltes HD-Laufwerk (TEAC FD-55GFR) liest "
                        "eine 1,2M-Diskette: --rate 500 --rpm 360 --drive-rpm 300")
    s.add_argument("--double-step", action="store_true",
                   help="40-Spur-Diskette in einem 80-Spur-Laufwerk")

    z = p.add_argument_group("Zugriff")
    z.add_argument("--write", action="store_true",
                   help="Schreiben erlauben (ohne das: nur lesen)")
    z.add_argument("--no-verify", action="store_true",
                   help="Pruef-Lesen nach dem Schreiben abschalten (nicht empfohlen)")
    z.add_argument("--fs", metavar="NAME", help="Erkennung uebersteuern")
    z.add_argument("--raw", action="store_true",
                   help="roh oeffnen — ohne Dateisystem (nur save-as/rewrite/write-image)")
    z.add_argument("--text", action="store_true", help="Zeilenenden umsetzen")
    z.add_argument("--force", action="store_true", help="vorhandene ersetzen")
    # Bei der UDOS-Familie raet `put` die Kopfsektorangaben nicht mehr, sondern
    # verlangt sie (doc/bug_disktool_Programmdatei.md §2.2).  Neben einer aus dem
    # Auszug stammenden Datei liegt ihr `.fileinfo`; eine NEUE Datei bringt keines
    # mit — dafuer diese beiden Schalter.
    z.add_argument("--type", metavar="T", dest="udos_typ",
                   help="UDOS-Dateityp fuer put (A, B, P, P1…)")
    z.add_argument("--record-len", metavar="N", type=int, dest="udos_satz",
                   help="UDOS-Satzlaenge fuer put (Vielfaches von 128)")
    z.add_argument("--to", metavar="ORDNER", help="Zielordner fuer get")
    z.add_argument("--label", metavar="TEXT",
                   help="Beschriftung der Diskette (der Aufkleber) fuer archive; "
                        "ohne sie gilt der Datentraegername")
    from app.disktool import archiv_meta
    archiv_meta.add_argumente(p.add_argument_group("archive: Herkunft und Beschreibung"))
    z.add_argument("-l", "--long", action="store_true", help="ausfuehrliches ls")
    z.add_argument("-q", "--quiet", action="store_true",
                   help="keine Fortschrittsanzeige")
    z.add_argument("--progress", choices=("json",),
                   help="nur bei archive und write-image: Fortschritt und Ergebnis als "
                        "JSON-Zeilen auf stdout")

    p.add_argument("befehl", nargs="?", help=argparse.SUPPRESS)
    p.add_argument("rest", nargs="*", help=argparse.SUPPRESS)
    return p


class _Fortschritt:
    """Zaehlt mit, waehrend im Hintergrund Spuren geholt werden.

    Am Laufwerk dauert alles: eine Spur 0,5–0,8 s, die ganze Diskette zwei
    Minuten.  Eine Kommandozeile, die dabei nichts sagt, sieht aus wie eine, die
    haengt — deshalb eine Zeile auf **stderr** (stdout bleibt maschinenlesbar).
    """

    #: Anteil des Balkens, den das Einlesen der Spuren fuellt; der Rest ist das Packen.
    LESEANTEIL = 0.9

    def __init__(self, sitzung, aus: bool, proto: Optional[Protokoll] = None):
        self.sitzung = sitzung
        self.proto = proto
        self.aus = aus or proto is not None or not sys.stderr.isatty()
        self._letzte = -1.0

    def tick(self, was: str = "", sofort: bool = False) -> None:
        if self.aus and not self.proto:
            return
        jetzt = time.monotonic()
        if not sofort and jetzt - self._letzte < 0.3:
            return
        self._letzte = jetzt
        st = self.sitzung.stats()
        if st is None:
            return
        if self.proto:
            if st.tracks_total:
                self.proto.fortschritt(
                    self.LESEANTEIL * st.tracks_known / st.tracks_total,
                    f"{was}{st.tracks_known}/{st.tracks_total} Spuren")
            return
        wo = f" c{st.busy_cyl}h{st.busy_head}" if st.busy else ""
        sys.stderr.write(f"\r{was}{st.tracks_known}/{st.tracks_total} Spuren{wo}   ")
        sys.stderr.flush()

    def fertig(self) -> None:
        if not self.aus:
            sys.stderr.write("\r" + " " * 60 + "\r")
            sys.stderr.flush()


def _mit_ticker(sitzung, arbeit, ruhig: bool, text: str = "",
                proto: Optional[Protokoll] = None):
    """@p arbeit in einem Faden laufen lassen und derweil den Fortschritt zeigen."""
    ergebnis: list = []
    fehler: list = []
    ende = threading.Event()

    def lauf():
        try:
            ergebnis.append(arbeit())
        except BaseException as e:                      # noqa: BLE001
            fehler.append(e)
        finally:
            ende.set()

    f = _Fortschritt(sitzung, ruhig, proto)
    t = threading.Thread(target=lauf, daemon=True)
    t.start()
    try:
        # Auf das Ereignis warten, nicht t.join(): ein Signal mitten in join() verwirrt
        # bis Python 3.12 den Zustand des Fadens.
        while not ende.is_set():
            f.tick(text)
            ende.wait(0.2)
    except Abgebrochen:
        # Die wartenden Leser freigeben, damit der Faden endet und seine .part wegraeumt.
        with contextlib.suppress(Exception):
            sitzung.sync.shutdown()
        ende.wait(30)
        raise
    t.join()
    if proto:
        f.tick(text, sofort=True)
    f.fertig()
    if fehler:
        raise fehler[0]
    return ergebnis[0] if ergebnis else None


# ─── Befehle ─────────────────────────────────────────────────────────────────

def _passt(name: str, muster: List[str]) -> bool:
    import fnmatch
    if not muster:
        return True
    kurz = name.split("/")[-1]
    return any(fnmatch.fnmatch(name, m) or fnmatch.fnmatch(kurz, m) for m in muster)


def _cmd_ls(d, o) -> int:
    eintraege = d.list() if o.long else d.list_names()
    if not o.long:
        for e in eintraege:
            print(e.side_prefix + e.name)
        return 0

    print(f"Dateisystem: {d.filesystem} (erkannt) · "
          f"{d.volume_count} {'Seite' if d.volume_count == 1 else 'Seiten'}")
    print(f"{'Name':22s} {'Typ':4s} {'Groesse':>9s} {'Eigensch.':10s} {'Datum':7s}")
    for e in eintraege:
        print(f"{e.side_prefix + e.name:22s} {e.type or '-':4s} {e.size:9d} "
              f"{e.attrs or '-':10s} {e.date:7s}")
    for v in d.volumes():
        print(f"{v.dir or 'Diskette'}: {v.free} Byte frei von {v.total}")
    return 0


def _cmd_info(d, o) -> int:
    print(f"Herkunft:    echtes Laufwerk")
    print(f"Format:      {d.format}")
    print(f"Dateisystem: {d.filesystem or '(nicht erkannt)'}")
    if d.remarks:
        print(f"Befund:      {d.remarks}")
    for v in d.volumes():
        kopf = f"Datentraeger '{v.label}'" if not v.dir else f"{v.dir} '{v.label}'"
        print(f"{kopf}: {v.used} Byte belegt, {v.free} Byte frei")
    return 0


def _cmd_get(d, o) -> int:
    ziel = Path(o.to or ".")
    ziel.mkdir(parents=True, exist_ok=True)
    if not o.rest:
        d.extract_all(ziel, text=o.text)
        n = len(d.list_names())
        print(f"{n} Dateien nach {ziel}")
        return 0
    n = 0
    for e in d.list_names():
        name = e.side_prefix + e.name
        if not _passt(name, o.rest):
            continue
        # Zielname des Kerns (DiskVolume::zielNamen): ohne Pfadanteil, eindeutig.
        ziel_name = e.side_prefix.replace("/", "_") + (e.target_name or e.name.replace("/", "_"))
        d.extract(e.ref, ziel / ziel_name, text=o.text)
        print(f"{name} → {ziel / ziel_name}")
        n += 1
    if n == 0:
        print("Fehler: kein Eintrag passt", file=sys.stderr)
        return 1
    return 0


def _cmd_put(d, o) -> int:
    if not o.rest:
        print("Fehler: put braucht Dateien oder einen Ordner", file=sys.stderr)
        return 1
    # `--type`/`--record-len` werden zu einer fluechtigen Angabendatei — dieselbe
    # Zeilenform, die der Kern ohnehin liest.  Sie geht dem `.fileinfo` neben der
    # Quelle vor: ausdrueckliche Angaben des Aufrufers gewinnen immer (§2.2).
    angaben = {}
    if o.udos_typ:
        angaben["typ"] = o.udos_typ
    if o.udos_satz:
        angaben["satz"] = str(o.udos_satz)

    with tempfile.TemporaryDirectory(prefix="k1520_fileinfo_") as tmp:
        for pfad in o.rest:
            q = Path(pfad)
            if q.is_dir():
                d.insert_all(q, text=o.text, overwrite=o.force)
                print(f"eingefuegt aus {q}")
                continue
            info = None
            if angaben:
                info = schreibe_fileinfo(Path(tmp) / f"{q.name}.fileinfo",
                                         dict(angaben), q.name)
            d.insert(q, q.name, text=o.text, overwrite=o.force, info=info)
            print(f"{q} → {q.name}")
    return 0


def _cmd_rm(d, o) -> int:
    if not o.rest:
        print("Fehler: rm braucht ein Muster", file=sys.stderr)
        return 1
    n = 0
    for e in d.list_names():
        name = e.side_prefix + e.name
        if not _passt(name, o.rest):
            continue
        d.erase(e.ref)
        print(f"geloescht: {name}")
        n += 1
    if n == 0:
        print("Fehler: kein Eintrag passt", file=sys.stderr)
        return 1
    return 0


def _cmd_save_as(d, o) -> int:
    ziel, grund = _zieldatei(o)
    if ziel is None:
        print(f"Fehler: {grund}", file=sys.stderr)
        return 1
    # export_image schreibt eine Kopie und laesst die Bindung, wie sie ist — bei
    # einer physischen Diskette gibt es keine Datei, an die man sich neu binden
    # koennte (§12.2).
    d.export_image(ziel)
    print(f"gesichert: {ziel} ({ziel.stat().st_size} Byte)")
    return 0


#: Befehle, die eine DATEI ANLEGEN — Ziel und Beispiel je Befehl, dazu die
#: Endung, auf die bestanden wird (leer = jede; `save-as` schreibt jeden
#: Container, den die Endung nennt).
SCHREIBT_DATEI = {"save-as": ("sicherung.hfe", ""), "archive": ("archiv.zip", ".zip")}


def _zieldatei(o) -> tuple:
    """``(Pfad, Fehlertext)`` für einen Befehl aus :data:`SCHREIBT_DATEI`.

    Die Regel steht nur hier und wird **zweimal** gerufen: als Vorabprüfung, bevor
    das Laufwerk angefasst wird, und im Befehl selbst.  Rechnen statt merken ist
    billiger als ein durchgereichter Zustand — und es hält beide Aufrufwege an
    derselben Regel.

    Zwei Dinge werden geprüft, und beide gehören **vor** den Motor: der vergessene
    Zieldateiname und die schon vorhandene Datei.  Dazwischen läge sonst das
    Einlesen der ganzen Diskette — zwei Minuten, um dann abzubrechen.  Überschrieben
    wird nur mit ``--force``: im Stapelbetrieb ist derselbe Zielname zweimal ein
    Tippfehler, und die Diskette davor liegt dann schon wieder im Schrank.  Ein
    Ausweichname wird **nicht** erfunden — der Zielname ist die Aussage darüber,
    welche Diskette das ist.
    """
    beispiel, endung = SCHREIBT_DATEI[o.befehl]
    if not o.rest:
        return None, f"{o.befehl} braucht einen Zieldateinamen ({beispiel})"
    ziel = Path(o.rest[0])
    if endung and ziel.suffix.lower() != endung:
        ziel = ziel.with_suffix(endung)
    if ziel.exists() and not o.force:
        return None, f"{ziel} gibt es schon — mit --force ersetzen."
    return ziel, ""


def _cmd_archive(d, o) -> int:
    """Die eingelegte Diskette als Archiv sichern — Abbild, Dateien, Verzeichnisse.

    Der Fall, für den es diesen Befehl gibt: eine **Sammlung** einlesen, Diskette
    für Diskette, ohne Oberfläche.  Deshalb zwei Unterschiede zu `save-as`:

    * Die **Beschriftung** ist hier die einzige Auskunft darüber, welche Diskette
      das war — es gibt keinen Dateinamen, aus dem sich etwas ableiten liesse.
      Ohne ``--label`` gilt der Datenträgername, den die Diskette selbst führt;
      das ist besser als :data:`~app.disktool.archive.NAMENLOS`, aber es ist auch
      nicht der Aufkleber.
    * Ein vorhandenes Archiv wird **nicht** stillschweigend überschrieben.  Im
      Stapelbetrieb ist derselbe Zieldateiname zweimal ein Tippfehler, der sonst
      die erste Diskette vernichtet — und die liegt dann schon wieder im Schrank.
    """
    from app.disktool.archive import NAMENLOS, create_archive, dateiname

    ziel, grund = _zieldatei(o)
    if ziel is None:
        return _fehler(o.proto, "ziel_vorhanden" if o.rest else "angaben_ungueltig", grund, 1)

    melde = None
    if o.proto:
        anteil = _Fortschritt.LESEANTEIL

        def melde(a, text):
            o.proto.fortschritt(anteil + (1.0 - anteil) * a, text)

    bezeichnung = o.label or (d.volumes()[0].label if d.volumes() else "")
    from app.disktool import archiv_meta
    try:
        prov, beil = archiv_meta.aus_optionen(o, stamm=dateiname(bezeichnung) or NAMENLOS)
        ziel = create_archive(d, ziel, text_mode=o.text, bezeichnung=bezeichnung,
                              herkunft=f"Echtes Laufwerk {o.drive.upper()} am Greaseweazle",
                              provenance=prov or None, beilagen=beil or None,
                              fortschritt=melde)
    except archiv_meta.ArchivMetaFehler as e:
        return _fehler(o.proto, "angaben_ungueltig", str(e), 2)
    except (OSError, ValueError) as e:
        return _fehler(o.proto, "schreiben", str(e), 1)
    if o.proto:
        o.fertig = ziel          # gemeldet wird erst, wenn die Sitzung beendet ist
    else:
        print(f"archiviert: {ziel} ({ziel.stat().st_size} Byte)")
    return 0


# ─── Einstieg ────────────────────────────────────────────────────────────────

def _fehler(proto: Optional[Protokoll], kennung: str, text: str, rc: int,
            anzeige: str = "") -> int:
    """Meldung auf stderr und, bei ``--progress=json``, als ``fehler``-Zeile."""
    print(anzeige or f"Fehler: {text}", file=sys.stderr)
    if proto:
        proto.fehler(kennung, text)
    return rc


def main(argv: Optional[List[str]] = None) -> int:
    argv = list(argv if argv is not None else sys.argv[1:])
    proto = Protokoll(sys.stdout) if protokoll_gewuenscht(argv) else None
    parser = _parser()
    parser.proto = proto
    o = parser.parse_args(argv)
    o.proto = proto

    # Bei --progress=json gehoert stdout dem Protokoll; alles andere geht auf stderr.
    umleitung = (contextlib.redirect_stdout(sys.stderr) if proto
                 else contextlib.nullcontext())
    with umleitung, abbrechbar():
        try:
            return _ausfuehren(o)
        except Abgebrochen:
            return _fehler(proto, "abgebrochen", "Abgebrochen.", ABGEBROCHEN_RC,
                           "Abgebrochen.")
        except Exception as e:                           # noqa: BLE001
            if not proto:
                raise
            return _fehler(proto, "intern", f"{type(e).__name__}: {e}", 1)


def _sitzung_oeffnen(o, zylinder: int, koepfe: int, *, read_ahead: bool) -> tuple:
    """``(Sitzung, 0)`` oder ``(None, Exit)`` — der Fehler ist dann schon gemeldet."""
    from app.gw import GreaseweazleFehlt, PhysicalSession

    try:
        return PhysicalSession.start(
            drive=o.drive, cell_rate_kbps=o.rate, num_cyls=zylinder,
            num_heads=koepfe, writable=o.write, rpm=o.rpm,
            drive_rpm=o.drive_rpm,
            read_ahead=read_ahead, verify_writes=not o.no_verify,
            double_step=o.double_step), 0
    except GreaseweazleFehlt:
        # Die ausfuehrliche Fassung nennt DIESEN Interpreter — genau die Auskunft,
        # die fehlt, wenn man im venv eines anderen Projekts steckt.
        from app.gw import verfuegbarkeit
        grund = verfuegbarkeit()[1]
        return None, _fehler(o.proto, "laufwerk_fehlt", grund, 1, grund)
    except Exception as e:                                   # noqa: BLE001
        return None, _fehler(o.proto, "laufwerk", str(e), 1)


def _abbild_hindernis(d, o, zylinder: int, koepfe: int) -> str:
    """Warum sich das Abbild so nicht schreiben laesst (leer = es geht)."""
    if d.physisch_schreiben_grund:
        return d.physisch_schreiben_grund
    if zylinder < d.medium_cylinders:
        return (f"Das Abbild hat {d.medium_cylinders} Zylinder, angegeben sind "
                f"--cyls {zylinder}.")
    # Eine HD-Spur ist bei der Vorgabe 250 kbit/s laenger als eine Umdrehung: geschrieben
    # wuerde Datenmuell, und auffallen wuerde es erst beim Pruef-Lesen — nachdem der
    # alte Inhalt fort ist.  10 % Spielraum fuer Aufnahmen mit abweichender Drehzahl.
    platz = o.rate * 1000 / 8 * 60 / o.rpm
    laengste = max((d.track(c, h).bytes for c in range(d.medium_cylinders)
                    for h in range(min(koepfe, d.medium_heads))), default=0)
    if laengste > platz * 1.1:
        return (f"Eine Spur des Abbilds hat {laengste} Byte, bei --rate {o.rate} "
                f"--rpm {o.rpm} passen nur {platz:.0f} auf eine Umdrehung.  Fuer eine "
                f"HD-Diskette: --rate 500, dazu --rpm 360 (5,25″) oder 300 (3,5″).")
    return ""


def _write_image(o) -> int:
    """Ein Abbild auf die eingelegte Diskette schreiben (Entwurf 14 §12.4).

    Das Gegenstueck zu ``save-as`` und derselbe Weg wie „Physische Diskette
    überschreiben…" der Oberflaeche.  Anders als bei ``rewrite`` wird von der
    eingelegten Diskette **nichts gelesen** — sie darf auch unformatiert sein.

    Alles, was am Abbild scheitern kann, wird geprueft, **bevor** das Laufwerk
    angefasst wird: danach ist der alte Inhalt fort.
    """
    from app.core_binding.k1520disk import DiskTool, K1520DiskError

    proto = o.proto
    if len(o.rest) != 1:
        return _fehler(proto, "angaben_ungueltig",
                       "write-image braucht genau ein Abbild (system.hfe)", 1)
    quelle = Path(o.rest[0])
    if not quelle.is_file():
        return _fehler(proto, "abbild_fehler", f"{quelle} gibt es nicht.", 1)
    try:
        # Mit --raw auch ohne erkanntes Dateisystem; sonst ist „nicht erkannt" ein
        # Fehler, denn meist heisst es: das ist die falsche Datei.
        d = (DiskTool.open_raw if o.raw else DiskTool.open)(quelle, o.fs)
    except K1520DiskError as e:
        return _fehler(proto, "abbild_fehler", str(e), 2)

    with d:
        zylinder = o.cyls or d.medium_cylinders
        koepfe = o.heads or d.medium_heads
        hindernis = _abbild_hindernis(d, o, zylinder, koepfe)
        if hindernis:
            return _fehler(proto, "abbild_fehler", hindernis, 1)
        if koepfe < d.medium_heads:
            print(f"Hinweis: das Abbild hat {d.medium_heads} Seiten, geschrieben "
                  f"wird nur Seite 0.", file=sys.stderr)

        sitzung, rc = _sitzung_oeffnen(o, zylinder, koepfe, read_ahead=False)
        if sitzung is None:
            return rc
        rc = 1
        try:
            try:
                n = d.write_to_physical(sitzung)
            except K1520DiskError as e:
                return _fehler(proto, "abbild_fehler", str(e), 1)
            rc = _schreiben_abwarten(sitzung, o, n)
        except (Abgebrochen, KeyboardInterrupt):
            # close() schreibt sonst erst alles Ausstehende zu Ende — Minuten, die
            # derjenige, der abbricht, gerade nicht will.
            sitzung.writable = False
            with contextlib.suppress(Exception):
                sitzung.sync.shutdown()
            raise
        finally:
            if not sitzung.close() and rc == 0:
                rc = _fehler(proto, "schreiben", sitzung.nicht_zurueckgeschrieben, 1)
    if rc == 0:
        if proto:
            proto.fortschritt(1.0, "fertig")
            proto.zeile("fertig", abbild=str(quelle), spuren=n)
        else:
            print(f"geschrieben: {quelle} ({n} Spuren)")
    return rc


#: So lange darf das Schreiben OHNE Fortschritt stehen, bevor es als Haenger gilt.
#: Eine feste Gesamtfrist taugt nicht: 160 Spuren samt Pruef-Lesen dauern Minuten.
STILLSTAND_S = 60.0


def _schreiben_abwarten(sitzung, o, n: int) -> int:
    """Warten, bis alle @p n Spuren geschrieben und geprueft sind; Exit-Kennung."""
    proto = o.proto
    zeigen = proto is None and not o.quiet and sys.stderr.isatty()
    stand, seit, grund = None, time.monotonic(), ""
    while True:
        fertig = sitzung.sync.flush(500)
        st = sitzung.stats()
        if st is None:
            return _fehler(proto, "schreiben", "Die Sitzung am Laufwerk ist beendet.", 1)
        erledigt = min(n, st.writes_done if o.no_verify else st.verifies_done)
        neu = (st.tracks_dirty, st.writes_done, st.verifies_done)
        if neu != stand:
            stand, seit = neu, time.monotonic()
            text = f"{erledigt}/{n} Spuren geschrieben"
            if proto:
                proto.fortschritt(erledigt / n if n else 1.0, text)
            elif zeigen:
                sys.stderr.write(f"\r{text}   ")
                sys.stderr.flush()
        if fertig or st.tracks_defect:
            break
        if time.monotonic() - seit > STILLSTAND_S:
            grund = sitzung.sync.last_error or f"seit {STILLSTAND_S:.0f} s kein Fortschritt"
            break
    if zeigen:
        sys.stderr.write("\r" + " " * 60 + "\r")

    if st.tracks_defect:
        zuletzt = sitzung.sync.last_error
        return _fehler(proto, "schreiben",
                       f"Schadstelle auf {st.tracks_defect} Spur(en): "
                       f"{sitzung.defect_tracks}"
                       + (f" ({zuletzt})" if zuletzt else "")
                       + ".  Die Diskette ist unvollstaendig beschrieben — eine "
                         "fehlerfreie einlegen und den Befehl wiederholen.", 1)
    if grund:
        return _fehler(proto, "schreiben", f"Das Schreiben kam nicht voran: {grund}", 1)
    return 0


def _ausfuehren(o) -> int:
    proto = o.proto

    if not o.befehl:
        _parser().print_help()
        return _fehler(proto, "angaben_ungueltig", "Befehl fehlt.", 1) if proto else 1
    if o.befehl not in BEFEHLE:
        return _fehler(proto, "angaben_ungueltig",
                       f"unbekannter Befehl '{o.befehl}' (bekannt: {', '.join(BEFEHLE)})", 1)
    if proto and o.befehl not in MIT_PROTOKOLL:
        return _fehler(proto, "angaben_ungueltig",
                       f"--progress gibt es nur bei {' und '.join(MIT_PROTOKOLL)}.", 1)

    # ERST die Argumente pruefen, DANN das Laufwerk anfassen (Entwurf §12.3): ein
    # Tippfehler soll nicht erst nach zwei Minuten Einlesen auffallen — und er soll
    # auch dann gemeldet werden, wenn die Hosttools gar nicht installiert sind.
    # Frueher stand die Verfuegbarkeitspruefung hier davor; damit haing die Aussage
    # „dafuer braucht es --write" an einer freiwilligen Abhaengigkeit.
    veraendernd = o.befehl in VERAENDERND
    if veraendernd and not o.write:
        return _fehler(proto, "angaben_ungueltig",
                       f"'{o.befehl}' veraendert die eingelegte Diskette — dafuer "
                       f"braucht es --write.\nEine echte Diskette ist meist ein Einzelstueck; "
                       f"vorher lohnt `--physical save-as sicherung.hfe`.", 1)
    if o.befehl in SCHREIBT_DATEI:
        # Das Ziel wird HIER geprueft, nicht erst im Befehl: dazwischen liegt das
        # Einlesen der ganzen Diskette (zwei Minuten).  Eine schon vorhandene Datei
        # oder ein vergessener Dateiname soll die Diskette gar nicht erst anfassen —
        # dieselbe Regel wie bei --write.
        _ziel, _grund = _zieldatei(o)
        if _ziel is None:
            return _fehler(proto, "ziel_vorhanden" if o.rest else "angaben_ungueltig",
                           _grund, 1)
    if o.befehl == "archive":
        # Auch die Herkunftsangaben VOR dem Laufwerk (Beilagen lesen, Namen pruefen).
        from app.disktool import archiv_meta
        try:
            archiv_meta.aus_optionen(o)
        except archiv_meta.ArchivMetaFehler as e:
            return _fehler(proto, "angaben_ungueltig", str(e), 2)
    if o.raw and o.befehl not in ("save-as", "rewrite", "info", "write-image"):
        return _fehler(proto, "angaben_ungueltig",
                       f"--raw gibt es ohne Dateisystem — '{o.befehl}' braucht eines.", 1)

    if o.befehl == "write-image":
        return _write_image(o)

    from app.core_binding.k1520disk import DiskTool, K1520DiskError

    sitzung, rc = _sitzung_oeffnen(o, o.cyls or 80, o.heads or 2, read_ahead=True)
    if sitzung is None:
        return rc

    rc = 1
    try:
        oeffnen = (DiskTool.open_physical_raw if o.raw else DiskTool.open_physical)
        try:
            d = _mit_ticker(sitzung,
                            lambda: oeffnen(sitzung, o.fs, read_only=not o.write),
                            o.quiet, "erkennen: ", proto)
        except K1520DiskError as e:
            return _fehler(proto, "abbild_fehler", str(e), 2)

        with d:
            if not o.quiet:
                print(f"erkannt: {d.format} / {d.filesystem or '(roh)'}",
                      file=sys.stderr)
            try:
                if o.befehl == "rewrite":
                    n = sitzung.rewrite_all()
                    print(f"{n} Spuren zum Neubeschreiben vorgemerkt")
                elif o.befehl == "check":
                    print(_mit_ticker(sitzung, d.check, o.quiet, "pruefen: "))
                else:
                    tabelle = {"ls": _cmd_ls, "info": _cmd_info, "get": _cmd_get,
                               "put": _cmd_put, "rm": _cmd_rm, "save-as": _cmd_save_as,
                               "archive": _cmd_archive}
                    rc = _mit_ticker(sitzung, lambda: tabelle[o.befehl](d, o),
                                     o.quiet, f"{o.befehl}: ", proto)
                    if rc:
                        return rc
                rc = 0
            except K1520DiskError as e:
                return _fehler(proto, "abbild_fehler", str(e), 1)

            # Rueckfuehrung: erst hier steht die Aenderung auf der Scheibe (§7.1).
            # Eine Schadstelle meldet sich hier — und nur hier: bis dahin sah alles
            # nach Erfolg aus, weil das Abbild im Speicher ja stimmt.
            if o.write and veraendernd:
                gelungen = True
                grund = ""
                try:
                    d.flush()
                    gelungen = _mit_ticker(sitzung,
                                           lambda: sitzung.sync.flush(180_000),
                                           o.quiet, "zurueckschreiben: ")
                    if not gelungen:
                        grund = sitzung.sync.last_error
                except K1520DiskError as e:
                    gelungen, grund = False, str(e)

                st = sitzung.stats()
                if st:
                    print(f"{st.writes_done} Spuren geschrieben, "
                          f"{st.verifies_done} geprueft, "
                          f"{st.verify_failed} Vergleiche misslungen", file=sys.stderr)
                if not gelungen:
                    print(f"Fehler beim Zurueckschreiben: {grund}", file=sys.stderr)
                if st and st.tracks_defect:
                    print(f"Schadstelle auf {st.tracks_defect} Spur(en): "
                          f"{sitzung.defect_tracks}\n"
                          f"Das ist die Diskette, nicht das Programm — zweimal "
                          f"geschrieben, zweimal anders zurueckgelesen.  Das Abbild "
                          f"im Speicher ist heil: mit `--physical save-as datei.hfe` "
                          f"retten, oder eine fehlerfreie Diskette einlegen und "
                          f"`--physical --write rewrite` fahren.", file=sys.stderr)
                    return 1
                if not gelungen:
                    return 1
    finally:
        # Lesewiederholungen sind eine Aussage ueber die DISKETTE, nicht ueber den
        # Lauf — sie gehoeren auch unter ein blosses `ls` oder `get`.  Nur melden,
        # wenn es welche gab; sonst waere es Rauschen.
        _st = sitzung.stats()
        if _st and _st.read_retries:
            meldung = (f"{_st.read_retries} Lesewiederholung(en) wegen fehlerhafter "
                       f"Pruefsumme"
                       + (f"; {_st.read_crc_bad} Spur(en) blieben fehlerhaft"
                          if _st.read_crc_bad else " — danach fehlerfrei"))
            print(meldung, file=sys.stderr)
            if proto:
                proto.meldung(meldung)
        if not sitzung.close():
            print(f"FEHLER: {sitzung.nicht_zurueckgeschrieben}", file=sys.stderr)
            rc = rc or 1
    if proto and rc == 0:
        proto.fortschritt(1.0, "fertig")
        proto.fertig(o.fertig)
    return rc


if __name__ == "__main__":       # pragma: no cover
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
    sys.exit(main())
