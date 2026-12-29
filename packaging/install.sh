#!/bin/sh
# ─────────────────────────────────────────────────────────────────────────────
# K1520-Emulator — Installation (Linux/macOS, ohne Administratorrechte)
# ─────────────────────────────────────────────────────────────────────────────
#
# Installiert die mitgelieferte Payload (Kernbibliothek + GUI + Daten) in ein
# benutzereigenes Verzeichnis und richtet dort eine eigene Laufzeitumgebung ein:
# uv holt einen Python und legt ein venv mit PySide6 an.  Nichts davon beruehrt
# das System — kein sudo, kein Systempython, keine Systempakete.
#
# Aufruf (aus dem entpackten Paket heraus):
#
#     ./install.sh                    # fragt nach dem Zielverzeichnis
#     ./install.sh --prefix DIR       # ohne Rueckfrage dorthin
#     ./install.sh -y                 # ohne Rueckfrage in den Vorschlag
#     ./install.sh --uninstall        # entfernen (Benutzerdaten bleiben)
#     ./install.sh --uninstall --purge   # samt Disketten und Konfiguration
#
# Entwurf: doc/design/13_distribution.md
set -eu

SELF_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
. "$SELF_DIR/lib/common.sh"

# ─── Vorgaben ────────────────────────────────────────────────────────────────

# Vorgeschlagenes Ziel: **sichtbar im Heimatverzeichnis**.  Ein Pfad unter
# ~/.local ist zwar der uebliche Ort fuer benutzereigene Software, aber dort
# findet ihn niemand wieder — gefragt wird ohnehin (siehe unten), das hier ist
# nur der Vorschlag.  Die Benutzerdaten liegen davon getrennt im
# Dokumentenordner (~/Dokumente/K1520emu): Arbeitsdisketten werden
# zurueckgeschrieben und sollen ein Update ueberleben (app/paths.py).
PREFIX="$HOME/K1520emu"

# Datenordner des Anwenders (Arbeitsdisketten, Zustaende, logs/).  LEER heisst
# „Vorgabe" — dann loest app/paths.py den Dokumentenordner zur Laufzeit auf und
# folgt einem spaeteren Umbenennen.  Nur eine ABWEICHENDE Wahl wird in den
# Starter eingetragen (K1520_DATA).
DATEN=
DATEN_SET=no
# BINDIR/APPDIR/ICONDIR/DATADIR/CONFDIR und INVENTAR stehen in lib/common.sh —
# Installieren und Deinstallieren (uninstall.sh) brauchen dieselben Orte.

# Maschinen dieser Familie, fuer die Starter und Startmenue-Eintraege entstehen.
# Das Projekt heisst nach dem Bus, nicht nach einem Rechner: der A5120 ist die
# erste Maschine, weitere K1520-Rechner bekommen ein eigenes Programm in
# derselben Installation.  Eine neue gehoert hier hinein UND braucht eine
# <name>.desktop.in; das Deinstallieren raeumt danach von selbst mit auf.
MASCHINEN="a5120emu k8915emu prg710emu pc1715emu p8000emu mc80emu"

# Werkzeuge der Installation — keine Maschinen, aber ebenfalls mit Starter und
# Startmenue-Eintrag: das k1520DiskTool tauscht Dateien mit Disketten aus
# (doc/design/13_k1520disktool.md).  Wie bei den Maschinen gilt: ein neuer Name
# gehoert hier hinein UND braucht eine <name>.desktop.in.
# `k1520kermit` (AP K9, Entwurf 36) tauscht Dateien mit der WEGA (P8000) aus.
# `k1520printer` (WP7, Entwurf 49) ist der Drucker-Emulator: ein Programm auf dem Kern, ohne eigene
# Bibliothek und ohne Kommandozeile.
WERKZEUGE="k1520disktool k1520kermit k1520printer diskkatalog"

# Werkzeuge OHNE Oberflaeche: sie bekommen einen Verweis in ~/.local/bin, aber
# keinen Startmenue-Eintrag und kein Symbol.  `k1520dbg` ist der Debugger — ein
# Programm, das neben Editor und Assembler in der Konsole steht und nicht per
# Doppelklick startet (doc/design/13_distribution.md §10a.2).  `k1520disktool-cli`
# ist die Kommandozeile des Diskettenwerkzeugs; sie stand bis 2026-08-18 in
# KEINER Liste und blieb beim Deinstallieren als toter Verweis liegen.
# `k1520kermit-cli` ist die Kommandozeile von K1520 Kermit, gleich geschnitten.
KONSOLENWERKZEUGE="k1520dbg k1520disktool-cli k1520kermit-cli"

# Das Deinstallieren (uninstall.sh) arbeitet NACH INHALT — es entfernt jeden Verweis
# und jede .desktop-Datei, die in die Installation zeigt — und braucht deshalb
# keine Namensliste mehr.  Eine neue Maschine gehoert trotzdem in $MASCHINEN (das
# Update findet seine Installation darueber) und braucht eine <name>.desktop.in.

MODE=install
SHORTCUTS=yes
SHORTCUTS_SET=no
KEEP_CACHE=no
PURGE=no
SLIM=yes
PREFIX_SET=no
ASSUME_YES=no
PY_VERSION=$K1520_PY_VERSION

usage() {
    cat <<EOF
K1520-Emulator — Installation

  --prefix DIR     Installationsverzeichnis (ohne Angabe wird gefragt,
                   Vorschlag: $PREFIX)
  --data DIR       Ordner fuer Arbeitsdisketten und Zustaende (ohne Angabe wird
                   gefragt, Vorschlag: <Dokumente>/K1520emu)
  -y, --yes        nicht fragen, Vorschlaege verwenden
  --python X.Y     Python-Fassung der Laufzeitumgebung (Vorgabe: $PY_VERSION)
  --shortcut       Startmenue-Eintraege (.desktop-Dateien) und Starter in ~/.local/bin
                   anlegen, ohne zu fragen
  --no-shortcut    keine Startmenue-Eintraege und keine Starter in ~/.local/bin
                   (ohne beide Angaben wird gefragt)
  --no-slim        Python und Qt vollstaendig lassen (~400 statt ~146 MB)
  --keep-cache     uv und seinen Download-Cache behalten (schnellere
                   Neuinstallation, belegt einige hundert MB mehr)
  --uninstall      Installation entfernen (ruft uninstall.sh; das liegt auch in der
                   Installation und im Startmenue als "K1520emu deinstallieren")
  --purge          zusaetzlich Disketten und Konfiguration loeschen
  -h, --help       diese Hilfe

Erstinstallation laedt einmalig ~120 MB (uv, Python, Qt) und braucht daher
eine Internetverbindung; danach startet der Emulator ohne Netz.
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix)     PREFIX=$2; PREFIX_SET=yes; shift 2 ;;
        --prefix=*)   PREFIX=${1#*=}; PREFIX_SET=yes; shift ;;
        --data)       DATEN=$2; DATEN_SET=yes; shift 2 ;;
        --data=*)     DATEN=${1#*=}; DATEN_SET=yes; shift ;;
        -y|--yes)     ASSUME_YES=yes; shift ;;
        --python)     PY_VERSION=$2; shift 2 ;;
        --python=*)   PY_VERSION=${1#*=}; shift ;;
        --shortcut)   SHORTCUTS=yes; SHORTCUTS_SET=yes; shift ;;
        --no-shortcut) SHORTCUTS=no; SHORTCUTS_SET=yes; shift ;;
        --no-slim)    SLIM=no; shift ;;
        --keep-cache) KEEP_CACHE=yes; shift ;;
        --uninstall)  MODE=uninstall; shift ;;
        --purge)      PURGE=yes; shift ;;
        -h|--help)    usage; exit 0 ;;
        *) die "unbekannte Option: $1  (--help zeigt die Liste)" ;;
    esac
done

# Deinstallieren macht uninstall.sh (dasselbe Skript, das auch in der Installation
# liegt) — hier wird nur weitergereicht.  Ohne --prefix findet es die Installation
# ueber die Verweise in ~/.local/bin selbst.
if [ "$MODE" = uninstall ]; then
    set --
    if [ "$PREFIX_SET" = yes ]; then set -- --prefix "$PREFIX"; fi
    if [ "$ASSUME_YES" = yes ]; then set -- "$@" -y; fi
    if [ "$PURGE" = yes ]; then set -- "$@" --purge; fi
    exec sh "$SELF_DIR/uninstall.sh" "$@"
fi

# vorhandene_installation — Wurzel einer bereits eingerichteten Installation.
#
# Der Starter in ~/.local/bin zeigt darauf; es genuegt irgendeiner der
# Maschinen-Starter, sie zeigen alle in dieselbe Installation.  Zwei Aufgaben
# haengen daran: das Deinstallieren ohne --prefix und — wichtiger — der
# Vorschlag beim Aktualisieren.  Ohne ihn schluege der Installer beim Update den
# Standardort vor; wer damals woanders installiert hat und Enter drueckt, bekaeme
# eine ZWEITE Installation, waehrend die alte verwaist liegen bliebe.
vorhandene_installation() {
    for _m in $MASCHINEN; do
        [ -L "$BINDIR/$_m" ] || continue
        _ziel=$(readlink -f "$BINDIR/$_m" 2>/dev/null || true)
        case "$_ziel" in
            */bin/"$_m") _wurzel=${_ziel%/bin/"$_m"} ;;
            *) continue ;;
        esac
        [ -d "$_wurzel" ] || continue      # toter Verweis einer alten Installation
        echo "$_wurzel"
        return 0
    done
    return 1
}

GEFUNDEN=no
if [ "$PREFIX_SET" = no ] && _vorhanden=$(vorhandene_installation); then
    PREFIX=$_vorhanden
    GEFUNDEN=yes
fi

# ─── Ziel erfragen ───────────────────────────────────────────────────────────
#
# Ohne --prefix wird gefragt, sofern ein Terminal da ist.  Laeuft der Installer
# unbeaufsichtigt (Skript, CI, Pipe), gilt kommentarlos der Vorschlag.

if [ "$MODE" = install ] && [ "$PREFIX_SET" = no ] && [ "$ASSUME_YES" = no ] \
   && [ -r /dev/tty ] && [ -t 1 ]; then
    if [ "$GEFUNDEN" = yes ]; then
        printf "\nEs gibt bereits eine Installation — Enter aktualisiert sie.\n"
    else
        printf "\nWohin soll der K1520-Emulator installiert werden?\n"
        printf "  (Enter uebernimmt den Vorschlag; das Verzeichnis wird angelegt)\n"
    fi
    printf "Ziel [%s]: " "$PREFIX"
    if IFS= read -r _antwort < /dev/tty; then
        [ -n "$_antwort" ] && PREFIX=$_antwort
    fi
    printf "\n"
fi

# Der Starter braucht einen festen Pfad — „~/…" und Relativangaben aufloesen.
PREFIX=$(abs_path "$PREFIX")

# ─── Datenordner erfragen ────────────────────────────────────────────────────
#
# Getrennt vom Installationsziel, und das aus einem inhaltlichen Grund: hier
# liegen die ARBEITSDISKETTEN, in die der Emulator per Autosave zurueckschreibt.
# Sie sollen ein Update ueberleben und in der Datensicherung des Anwenders
# auftauchen — deshalb der Dokumentenordner als Vorschlag und nicht die
# Installation.
#
# Warum ueberhaupt gefragt wird: unter Windows ist „Dokumente" haeufig nach
# OneDrive umgeleitet, und ein Autosave in einen synchronisierten Ordner ist eine
# Entscheidung des Anwenders, keine des Entwurfs.  Unter Linux trifft es den, der
# sein Heimatverzeichnis klein halten will.
_daten_vorgabe=$(dokumente_dir 2>/dev/null)/K1520emu || _daten_vorgabe=

if [ "$MODE" = install ] && [ "$DATEN_SET" = no ] && [ "$ASSUME_YES" = no ] \
   && [ -n "$_daten_vorgabe" ] && [ -r /dev/tty ] && [ -t 1 ]; then
    printf "Wo sollen die Arbeitsdisketten liegen?\n"
    printf "  (dort schreibt der Emulator Aenderungen zurueck; ein Update fasst sie nie an)\n"
    printf "Disketten [%s]: " "$_daten_vorgabe"
    if IFS= read -r _antwort < /dev/tty; then
        [ -n "$_antwort" ] && DATEN=$_antwort
    fi
    printf "\n"
fi

# Nur eine ABWEICHENDE Wahl wird festgeschrieben (siehe oben bei DATEN).
if [ -n "$DATEN" ]; then
    DATEN=$(abs_path "$DATEN")
    [ "$DATEN" = "$_daten_vorgabe" ] && DATEN=
fi

# ─── Startmenue-Eintraege erfragen ───────────────────────────────────────────
#
# Die Programme sollen wie unter Windows im Anwendungsmenue auftauchen: je Programm
# eine .desktop-Datei in ~/.local/share/applications und ein Starter in
# ~/.local/bin.  Beides liegt AUSSERHALB der Installation, deshalb wird gefragt —
# und deshalb gibt es uninstall.sh, das genau diese Dateien wieder entfernt.
# Ohne Terminal (Skript, CI) und mit -y gilt "ja".
if [ "$MODE" = install ] && [ "$SHORTCUTS_SET" = no ] && [ "$ASSUME_YES" = no ] \
   && [ -r /dev/tty ] && [ -t 1 ]; then
    printf "Sollen Startmenue-Eintraege (.desktop-Dateien) angelegt werden?\n"
    printf "  (die Programme erscheinen im Anwendungsmenue; Ablage in %s und\n" "$APPDIR"
    printf "   Starter in %s; bereits vorhandene Eintraege werden ersetzt)\n" "$BINDIR"
    if frage_jn "Eintraege anlegen?" j; then SHORTCUTS=yes; else SHORTCUTS=no; fi
    printf "\n"
fi

# ─── Ziel pruefen ─────────────────────────────────────────────────────────────
#
# Das Deinstallieren loescht sein Ziel mit `rm -rf`.  Solange das Ziel fest
# verdrahtet war, war das harmlos; seit danach GEFRAGT wird, ist ein Tippfehler
# („~", „~/Dokumente") eine Katastrophe.  Deshalb zwei Riegel: hier darf nur ein
# leeres oder bereits von uns belegtes Verzeichnis Ziel werden, und beim Loeschen
# muss sich das Verzeichnis ausweisen (ist_installation).

case "$PREFIX" in
    /|"$HOME"|"$HOME"/) die "„$PREFIX\" darf kein Installationsverzeichnis sein — bitte einen eigenen Ordner angeben (z. B. $HOME/K1520emu)" ;;
esac

if [ "$MODE" = install ] && ! ist_leer "$PREFIX" && ! ist_installation "$PREFIX"; then
    die "$PREFIX ist nicht leer und enthaelt keine Installation des Emulators.
     Bitte einen eigenen Ordner angeben — beim Deinstallieren wuerde dieser
     hier samt Inhalt geloescht."
fi

# ─── Vorpruefungen ────────────────────────────────────────────────────────────

[ -d "$SELF_DIR/payload" ] || die "payload/ fehlt neben $0 — ist das Paket vollstaendig entpackt?"
[ -f "$SELF_DIR/requirements.lock" ] || die "requirements.lock fehlt im Paket"

VERSION=$(cat "$SELF_DIR/VERSION" 2>/dev/null || echo unbekannt)
info "K1520-Emulator $VERSION"
printf "     Ziel:   %s\n" "$PREFIX"
printf "     Python: %s (eigene Laufzeitumgebung, kein Systempython)\n" "$PY_VERSION"

mkdir -p "$PREFIX" 2>/dev/null || die "Zielverzeichnis nicht anlegbar: $PREFIX"
[ -w "$PREFIX" ] || die "Zielverzeichnis nicht beschreibbar: $PREFIX"

# Grob 500 MB werden gebraucht (Python + Qt + Payload).
if have df; then
    _free=$(df -Pk "$PREFIX" | awk 'NR==2 {print int($4/1024)}')
    if [ "${_free:-999999}" -lt 500 ]; then
        warn "nur ${_free} MB frei in $PREFIX — gebraucht werden ~500 MB"
    fi
fi

# ─── 1. Payload kopieren ─────────────────────────────────────────────────────

# ── Die alte Fassung beiseite legen — und bei einem Fehlschlag zurueckstellen ──
#
# Eine aeltere Installation wird nicht ueberschrieben, sondern umbenannt (*.alt);
# erst wenn die neue steht UND der Rauchtest bestanden hat, wird sie geloescht.
# Scheitert irgendetwas dazwischen (Netz weg, Rauchtest rot, Strg+C), stellt der
# EXIT-Handler die alte Fassung wieder her — der Anwender hat danach, was er vorher
# hatte, nicht eine halbe Installation.  Beiseite kommen nur die Teile, die der
# Installer ohnehin neu schreibt; `python/` (der geladene Interpreter), `tools/`
# (uv) und die Datenordner bleiben stehen — ein neu zu ladender Python waere eine
# unnoetige Netzlast, und uv ersetzt eine andere Fassung ohnehin nur NEBEN der alten.
SICHERUNG_LISTE="bin app share venv VERSION requirements.lock LICENSE LIZENZ.txt uninstall.sh lib $INSTALL_MARKER"
SICHERUNG=no       # die alte Fassung liegt als *.alt beiseite
ERFOLG=no          # die neue Fassung ist vollstaendig und geprueft
WAR_NEU=no         # es gab vorher keine Installation

alt_vorhanden() {
    for _e in $SICHERUNG_LISTE; do
        [ -e "$PREFIX/$_e.alt" ] && return 0
    done
    return 1
}

# stelle_alte_fassung_wieder_her — nimmt weg, was neu entstand, und holt *.alt zurueck.
stelle_alte_fassung_wieder_her() {
    [ -n "$PREFIX" ] && [ "$PREFIX" != / ] || return 0
    for _e in $SICHERUNG_LISTE; do
        if [ -e "$PREFIX/$_e.alt" ]; then
            rm -rf "${PREFIX:?}/${_e:?}"
            mv "$PREFIX/$_e.alt" "$PREFIX/$_e" || warn "nicht zurueckgestellt: $PREFIX/$_e.alt"
        fi
    done
}

# Wird bei JEDEM Ende des Skripts gerufen (auch nach `die` und nach Strg+C).
beim_ende() {
    _status=$?
    trap - EXIT
    if [ "$SICHERUNG" = yes ] && [ "$ERFOLG" = no ]; then
        cd / 2>/dev/null || true
        if [ "$WAR_NEU" = yes ]; then
            warn "Installation nicht abgeschlossen — das Angelegte wird entfernt"
            for _e in $INVENTAR; do
                case "$_e" in */*|..|.|"") continue ;; esac
                rm -rf "${PREFIX:?}/${_e:?}"
            done
            rm -f "${PREFIX:?}/$INSTALL_MARKER"
            rmdir "$PREFIX" 2>/dev/null || true
        else
            warn "Installation nicht abgeschlossen — die vorherige Fassung wird wiederhergestellt"
            stelle_alte_fassung_wieder_her
        fi
    fi
    exit "$_status"
}
trap beim_ende EXIT
trap 'exit 130' INT TERM HUP

info "Programmdateien kopieren"
if alt_vorhanden; then
    # Rest eines abgebrochenen Laufs (z. B. kill -9): DAS ist die alte Fassung,
    # was jetzt in $PREFIX steht, ist unvollstaendig.  Erst zurueckstellen.
    warn "Rest eines abgebrochenen Laufs gefunden — die vorherige Fassung wird zuerst wiederhergestellt"
    stelle_alte_fassung_wieder_her
fi
if ist_installation "$PREFIX"; then WAR_NEU=no; else WAR_NEU=yes; fi
SICHERUNG=yes
for _e in $SICHERUNG_LISTE; do
    if [ -e "$PREFIX/$_e" ]; then mv "$PREFIX/$_e" "$PREFIX/$_e.alt"; fi
done
if [ "$WAR_NEU" = no ]; then
    printf "     (die vorherige Fassung bleibt bis zum erfolgreichen Rauchtest als *.alt erhalten)\n"
fi

for d in bin app share; do
    cp -R "$SELF_DIR/payload/$d" "$PREFIX/$d"
done
cp "$SELF_DIR/VERSION" "$SELF_DIR/requirements.lock" "$PREFIX/"
for _l in LICENSE LIZENZ.txt; do
    if [ -f "$SELF_DIR/$_l" ]; then cp "$SELF_DIR/$_l" "$PREFIX/"; fi
done
# Das Deinstallationsskript samt seinem Hilfsmodul — es liegt in der Installation,
# damit der Anwender sie auch ohne das Paket wieder entfernen kann.
mkdir -p "$PREFIX/lib"
cp "$SELF_DIR/uninstall.sh" "$PREFIX/uninstall.sh"
cp "$SELF_DIR/lib/common.sh" "$PREFIX/lib/common.sh"
chmod +x "$PREFIX/uninstall.sh"

# Ausweis fuer das Deinstallieren.  Er beantwortet zwei Fragen: ob dieses
# Verzeichnis ueberhaupt uns gehoert (sonst wird nichts geloescht) und WAS darin
# uns gehoert — nur diese Eintraege werden entfernt, alles andere bleibt liegen.
# Die Liste reist mit der Installation, damit eine aeltere Fassung nach ihrem
# eigenen Inventar abgeraeumt wird und nicht nach dem einer neueren.
{
    printf 'k1520emu %s\n' "$VERSION"
    printf '# Vom Installer angelegt — nur das entfernt --uninstall wieder.\n'
    for d in $INVENTAR; do printf 'eintrag %s\n' "$d"; done
} > "$PREFIX/$INSTALL_MARKER"
ok "Kern, GUI und Daten in $PREFIX"

# ─── 2. Laufzeitumgebung ─────────────────────────────────────────────────────

UV=$(ensure_uv "$PREFIX/tools" "$SELF_DIR/uv_pins.txt")

# Alles, was uv anlegt, landet INNERHALB der Installation: der Python unter
# python/, der Cache unter .cache-uv/.  Deinstallieren = Verzeichnis loeschen.
UV_PYTHON_INSTALL_DIR="$PREFIX/python"; export UV_PYTHON_INSTALL_DIR
UV_CACHE_DIR="$PREFIX/.cache-uv";       export UV_CACHE_DIR
UV_NO_MODIFY_PATH=1;                    export UV_NO_MODIFY_PATH

# --no-bin: uv legt sonst ~/.local/bin/python3.x an — ein Symlink im PATH des
# Anwenders, der unser Deinstallieren ueberlebte und dann ins Leere zeigte.
# Der Emulator ruft seinen Python ohnehin ueber den vollen Pfad auf.
info "Python $PY_VERSION bereitstellen"
"$UV" python install --no-bin "$PY_VERSION" >/dev/null 2>&1 \
    || "$UV" python install --no-bin "$PY_VERSION" \
    || die "Python $PY_VERSION konnte nicht installiert werden (kein Netz? Proxy?)"
ok "Python bereit"

# Eine vorhandene Laufzeitumgebung wird ERNEUERT, nicht weiterbenutzt: `uv venv`
# verweigert sonst schlicht den Dienst, und weiterbenutzen waere auch nicht
# richtig — das Schlankmachen einer aelteren Fassung kann etwas entfernt haben,
# das die neue braucht, und nachtraeglich wiederherstellen kann uv das nicht.
# Der heruntergeladene Python unter python/ bleibt dabei liegen.
info "Laufzeitumgebung anlegen"
VENV_CLEAR=
if [ -d "$PREFIX/venv" ]; then
    VENV_CLEAR=--clear
fi
if [ "$WAR_NEU" = no ]; then
    printf "     (bestehende Laufzeitumgebung wird erneuert; die alte liegt als venv.alt daneben)\n"
fi
# shellcheck disable=SC2086  # VENV_CLEAR ist leer oder genau ein Wort
"$UV" venv $VENV_CLEAR --python "$PY_VERSION" --python-preference only-managed \
    "$PREFIX/venv" >/dev/null \
    || die "venv konnte nicht angelegt werden"

info "Qt und Abhaengigkeiten installieren (~70 MB, dauert einen Moment)"
"$UV" pip install --python "$PREFIX/venv" --require-hashes -r "$PREFIX/requirements.lock" \
    || die "Abhaengigkeiten konnten nicht installiert werden (kein Netz? Proxy?)"
ok "Laufzeitumgebung fertig"

# ── Greaseweazle: der Zugriff auf ECHTE Diskettenlaufwerke ───────────────────
#
# Das wheel — das fertige Installationsformat fuer Python-Pakete, Endung
# `.whl` — liegt im Paket (packaging/gw_pins.txt sagt warum: die
# Hosttools liegen nicht auf PyPI, und ihr Quellarchiv wollte beim Anwender
# uebersetzt werden).  Seine vier Abhaengigkeiten kamen gerade mit der Zeile
# darueber — deshalb `--no-deps`: hier soll nichts mehr aus dem Netz kommen.
#
# Scheitert es, ist das KEIN Grund, die Installation hinzuwerfen: der Emulator
# und das Diskettenwerkzeug laufen ohne, es fehlt nur der Menuepunkt fuer das
# echte Laufwerk (app/gw/session.py: `verfuegbarkeit`).
_gw_wheel=$(ls -1 "$SELF_DIR"/wheels/greaseweazle-*.whl 2>/dev/null | head -1)
if [ -n "$_gw_wheel" ]; then
    info "Greaseweazle-Anbindung einspielen (echte Diskettenlaufwerke)"
    if "$UV" pip install --python "$PREFIX/venv" --no-deps "$_gw_wheel" >/dev/null 2>&1; then
        ok "$(basename "$_gw_wheel")"
    else
        warn "Greaseweazle liess sich nicht einspielen — der Emulator laeuft,
     aber der Zugriff auf ein echtes Diskettenlaufwerk fehlt."
    fi
else
    warn "kein Greaseweazle im Paket — kein Zugriff auf echte Diskettenlaufwerke"
fi

if [ "$KEEP_CACHE" = no ]; then
    rm -rf "$PREFIX/.cache-uv"
fi

# ─── 3. Schlankmachen ────────────────────────────────────────────────────────
#
# Python und Qt bringen ~400 MB mit, keine 15 davon gehoeren dem Emulator.  Der
# Rest ist QML/Quick, Qt-Entwicklungswerkzeug, ungenutzte Bindungen, CPythons
# Testsuite und Tcl/Tk.  slim.py schneidet das heraus — welche Qt-Bibliotheken
# bleiben, bestimmt dabei `ldd` und keine Vermutung.  Der Rauchtest gleich
# danach ist die Gegenprobe.

if [ "$SLIM" = yes ]; then
    info "Ueberfluessiges entfernen"
    if [ "$KEEP_CACHE" = yes ]; then
        "$PREFIX/venv/bin/python3" "$SELF_DIR/slim.py" "$PREFIX" --keep-tools \
            || warn "Schlankmachen fehlgeschlagen — die Installation bleibt vollstaendig"
    else
        "$PREFIX/venv/bin/python3" "$SELF_DIR/slim.py" "$PREFIX" \
            || warn "Schlankmachen fehlgeschlagen — die Installation bleibt vollstaendig"
    fi
fi

# ─── 4. Starter ──────────────────────────────────────────────────────────────

# Angelegt wird je Maschine EINZELN und nicht ueber $MASCHINEN in einer Schleife:
# jede braucht ihren eigenen Einstiegspunkt, eine Schleife ueber dieselbe Vorlage
# schriebe lauter gleiche Starter unter verschiedenen Namen.  Kommt der naechste
# K1520-Rechner, entsteht hier ein zweiter Block — und sein Name gehoert zusaetzlich
# in $MASCHINEN, damit das Deinstallieren ihn findet.
info "Starter schreiben"
mkdir -p "$PREFIX/bin"
ersetze_platzhalter "$SELF_DIR/launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/a5120emu"
chmod +x "$PREFIX/bin/a5120emu"

# Der K8915 Emulator: DIESELBE Vorlage — der Starter erkennt an seinem Namen,
# welches Programmprofil er uebergibt (launcher.sh, `--machine k8915`).
ersetze_platzhalter "$SELF_DIR/launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/k8915emu"
chmod +x "$PREFIX/bin/k8915emu"

# Der PRG710 Emulator (710 und 710-1 per Modellwahl): ebenfalls dieselbe Vorlage,
# `prg710emu*` => `--machine prg710`.
ersetze_platzhalter "$SELF_DIR/launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/prg710emu"
chmod +x "$PREFIX/bin/prg710emu"

# Der PC1715 Emulator: ebenso, `pc1715emu*` => `--machine pc1715`.
ersetze_platzhalter "$SELF_DIR/launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/pc1715emu"
chmod +x "$PREFIX/bin/pc1715emu"

# Der P8000 Emulator (auch als Terminal-Arbeitsplatz, Betriebsart "nur Terminal"): ebenso,
# `p8000emu*` => `--machine p8000`.
ersetze_platzhalter "$SELF_DIR/launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/p8000emu"
chmod +x "$PREFIX/bin/p8000emu"

# Der MC80 Emulator (MC80.30/31 per Modellwahl): ebenso, `mc80emu*` => `--machine mc80`.
ersetze_platzhalter "$SELF_DIR/launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/mc80emu"
chmod +x "$PREFIX/bin/mc80emu"

# Das Diskettenwerkzeug ist ein eigenes Programm mit eigenem Starter.  Die
# Kommandozeile liegt bereits als bin/k1520disktool-cli in der Payload; hier
# entsteht der Starter der Oberflaeche.
ersetze_platzhalter "$SELF_DIR/disktool_launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/k1520disktool"
chmod +x "$PREFIX/bin/k1520disktool"
[ -f "$PREFIX/bin/k1520disktool-cli" ] && chmod +x "$PREFIX/bin/k1520disktool-cli"

# K1520 Kermit: ebenso — Kommandozeile bin/k1520kermit-cli aus der Payload, hier der
# Starter der Oberflaeche (eigene Vorlage wie beim DiskTool; der Name der Datei in
# bin/ ist ein Eintrag im Inventar von `bin`, es braucht keine eigene Zeile im Ausweis).
ersetze_platzhalter "$SELF_DIR/kermit_launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/k1520kermit"
chmod +x "$PREFIX/bin/k1520kermit"
[ -f "$PREFIX/bin/k1520kermit-cli" ] && chmod +x "$PREFIX/bin/k1520kermit-cli"

# K1520 Printer: eigene Vorlage (der Name waehlt hier kein Profil), nutzt libk1520core.
ersetze_platzhalter "$SELF_DIR/printer_launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/k1520printer"
chmod +x "$PREFIX/bin/k1520printer"

# DiskKatalog (Entwurf 54): ohne Argumente das Fenster, sonst die Kommandozeile.
ersetze_platzhalter "$SELF_DIR/diskkatalog_launcher.sh" "$PREFIX" "$DATEN" > "$PREFIX/bin/diskkatalog"
chmod +x "$PREFIX/bin/diskkatalog"

# ── Startmenue-Eintraege und Starter in ~/.local/bin ─────────────────────────
#
# Wird ERST NACH dem bestandenen Rauchtest gerufen (siehe unten): ein Eintrag fuer
# eine unbrauchbare Installation waere schlimmer als gar keiner, und bei einem
# Fehlschlag soll die vorherige Fassung samt ihren Eintraegen unveraendert bleiben.
# Bekannte Eintraege einer frueheren Fassung werden dabei ERSETZT: erst werden alle
# entfernt, die in diese Installation zeigen (auch solche, die es heute nicht mehr
# gibt), dann neu geschrieben.
lege_menue_eintraege_an() {
    _alt=$(entferne_menue_eintraege "$PREFIX")
    if [ "$SHORTCUTS" != yes ]; then
        if [ "${_alt:-0}" -gt 0 ]; then
            ok "keine neuen Eintraege angelegt; $_alt vorhandene entfernt"
        fi
        return 0
    fi
    mkdir -p "$BINDIR" "$APPDIR" "$ICONDIR"
    ln -sf "$PREFIX/bin/a5120emu" "$BINDIR/a5120emu"
    cp "$PREFIX/share/icons/a5120emu.svg" "$ICONDIR/a5120emu.svg" 2>/dev/null || true
    ersetze_platzhalter "$SELF_DIR/a5120emu.desktop.in" "$PREFIX" > "$APPDIR/a5120emu.desktop"

    # Gleiches Symbol (Icon=a5120emu), anderer Name: „K8915 Emulator".
    ln -sf "$PREFIX/bin/k8915emu" "$BINDIR/k8915emu"
    ersetze_platzhalter "$SELF_DIR/k8915emu.desktop.in" "$PREFIX" > "$APPDIR/k8915emu.desktop"

    ln -sf "$PREFIX/bin/prg710emu" "$BINDIR/prg710emu"
    ersetze_platzhalter "$SELF_DIR/prg710emu.desktop.in" "$PREFIX" > "$APPDIR/prg710emu.desktop"

    ln -sf "$PREFIX/bin/pc1715emu" "$BINDIR/pc1715emu"
    ersetze_platzhalter "$SELF_DIR/pc1715emu.desktop.in" "$PREFIX" > "$APPDIR/pc1715emu.desktop"

    ln -sf "$PREFIX/bin/p8000emu" "$BINDIR/p8000emu"
    ersetze_platzhalter "$SELF_DIR/p8000emu.desktop.in" "$PREFIX" > "$APPDIR/p8000emu.desktop"

    ln -sf "$PREFIX/bin/mc80emu" "$BINDIR/mc80emu"
    ersetze_platzhalter "$SELF_DIR/mc80emu.desktop.in" "$PREFIX" > "$APPDIR/mc80emu.desktop"

    ln -sf "$PREFIX/bin/k1520disktool" "$BINDIR/k1520disktool"
    ersetze_platzhalter "$SELF_DIR/k1520disktool.desktop.in" "$PREFIX" \
        > "$APPDIR/k1520disktool.desktop"

    ln -sf "$PREFIX/bin/k1520kermit" "$BINDIR/k1520kermit"
    ersetze_platzhalter "$SELF_DIR/k1520kermit.desktop.in" "$PREFIX" \
        > "$APPDIR/k1520kermit.desktop"

    ln -sf "$PREFIX/bin/k1520printer" "$BINDIR/k1520printer"
    ersetze_platzhalter "$SELF_DIR/k1520printer.desktop.in" "$PREFIX" \
        > "$APPDIR/k1520printer.desktop"

    ln -sf "$PREFIX/bin/diskkatalog" "$BINDIR/diskkatalog"
    cp "$PREFIX/app/diskkatalog/web/symbol.svg" "$ICONDIR/diskkatalog.svg" 2>/dev/null || true
    ersetze_platzhalter "$SELF_DIR/diskkatalog.desktop.in" "$PREFIX" \
        > "$APPDIR/diskkatalog.desktop"

    # Die Konsolenwerkzeuge: nur ein Verweis, kein Eintrag im Startmenue.  Ein
    # Debugger, der per Doppelklick startet, oeffnete ein Fenster, das mangels
    # Diskette sofort wieder zuginge (§10a.2 des Entwurfs).
    for _w in $KONSOLENWERKZEUGE; do
        [ -f "$PREFIX/bin/$_w" ] && ln -sf "$PREFIX/bin/$_w" "$BINDIR/$_w"
    done

    if have update-desktop-database; then
        update-desktop-database "$APPDIR" >/dev/null 2>&1 || true
    fi
    ok "Startmenue-Eintraege und $BINDIR/{a5120emu,k8915emu,prg710emu,pc1715emu,p8000emu,mc80emu,k1520disktool,k1520kermit,k1520printer,diskkatalog}"
    case ":$PATH:" in
        *":$BINDIR:"*) ;;
        *) warn "$BINDIR liegt nicht im PATH — der Emulator startet trotzdem ueber das Startmenue" ;;
    esac
    # Deinstallieren aus dem Startmenue: uninstall.sh (laeuft im Terminal, fragt nach).
    ersetze_platzhalter "$SELF_DIR/k1520emu-uninstall.desktop.in" "$PREFIX" \
        > "$APPDIR/k1520emu-uninstall.desktop"
    ln -sf "$PREFIX/uninstall.sh" "$BINDIR/k1520emu-uninstall"
    if have update-desktop-database; then
        update-desktop-database "$APPDIR" >/dev/null 2>&1 || true
    fi
}

# ─── 5. Rauchtest ────────────────────────────────────────────────────────────
#
# Ein kaputter Startmenue-Eintrag ist schlimmer als eine abgebrochene
# Installation: hier wird geladen, was der Emulator beim Start laedt — Kern,
# Formatkatalog, Qt samt Plattform-Plugin und das Hauptfenster.  Letzteres ist
# zugleich die Gegenprobe zum Schlankmachen: fehlte ein Qt-Plugin, kaeme man
# hier nicht durch.

# Das `cd` ist nicht kosmetisch: bei einem Skript aus der Standardeingabe steht
# das ARBEITSVERZEICHNIS vorn in sys.path.  Ohne den Wechsel pruefte ein aus dem
# Quellbaum heraus gestarteter Installer dessen app/ statt der Installation —
# und meldete „laeuft", obwohl er nie angefasst hatte, was er ausliefert.
info "Rauchtest"
cd "$PREFIX"
# K1520_DATA MUSS hier mit: der Rauchtest legt ueber seed_user_disks() die
# Beispieldisketten beim Anwender an.  Ohne die Variable landen sie an der
# VORGABEstelle statt in dem Ordner, den er gerade gewaehlt hat — und er sucht
# sie dann vergeblich, waehrend der Starter laengst woanders hinzeigt.
[ -n "$DATEN" ] && export K1520_DATA="$DATEN"
QT_QPA_PLATFORM=offscreen PYTHONPATH="$PREFIX" "$PREFIX/venv/bin/python3" - "$PREFIX" <<'PYEOF' || die "Rauchtest fehlgeschlagen — die Installation ist unbrauchbar"
import ctypes, sys
from app import paths

lib = ctypes.CDLL(str(paths.core_library()))
lib.k1520_version.restype = ctypes.c_char_p
print("     Kern:      ", lib.k1520_version().decode())
# K1520 Kermit: eigene Bibliothek; geladen und nach ihrer Fassung gefragt.
klib = ctypes.CDLL(str(paths.kermit_library()))
klib.k1520k_version.restype = ctypes.c_char_p
print("     Kermit:    ", klib.k1520k_version().decode())
# Die Bibliothek und die mitgelieferte VERSION-Datei sollen dieselbe Bauversion
# nennen (doc/ci_pipeline.md §7.2) — sonst zeigte das Ueber-Fenster zweierlei.
# Nur eine Warnung: mit `build_payload.sh --skip-build --version X` von Hand
# weichen sie ab, und das ist dann gewollt.  Streng prueft das release.yml.
from app import version
if lib.k1520_version().decode() != version.fassung():
    print("     WARNUNG: Kern", lib.k1520_version().decode(), "!= Paket", version.fassung())

# Beide Maschinen aus der Bibliothek: ROM- und Zeichengeneratordaten sind
# einkompiliert, hier zeigt sich, ob die Bibliothek auch den K8915 traegt
# (K1520_MACHINE_K8915 = 2) und nicht nur den A5120.
lib.k1520_create.argtypes = [ctypes.c_int]
lib.k1520_create.restype = ctypes.c_void_p
lib.k1520_destroy.argtypes = [ctypes.c_void_p]
for _nr, _name in ((0, "A5120"), (1, "PRG710"), (2, "K8915"), (3, "PC1715"), (4, "P8000"), (5, "P8000-Terminal"), (6, "MC80"), (7, "Drucker")):
    _h = lib.k1520_create(_nr)
    if not _h:
        sys.exit(_name + ": k1520_create schlug fehl")
    lib.k1520_destroy(_h)
print("     Maschinen:  A5120, PRG710, K8915, PC1715, P8000, P8000-Terminal, MC80, Drucker")

import PySide6
print("     PySide6:   ", PySide6.__version__)

fmt = paths.formats_file()
if fmt is None:
    sys.exit("formats.yaml nicht gefunden:\n" + paths.describe())
print("     Katalog:   ", fmt)
print("     Disketten: ", paths.seed_user_disks(), "kopiert nach", paths.beispiel_ordner())

# Die Anbindung an echte Laufwerke ist FREIWILLIG — fehlt sie, laeuft alles
# uebrige weiter, nur der Menuepunkt bleibt gesperrt.  Deshalb wird sie
# gemeldet und nicht geprueft.
from app.gw import verfuegbar
print("     Greaseweazle:", "einsatzbereit" if verfuegbar() else "NICHT installiert")

# Das Fenster wirklich bauen (unsichtbar) und sofort wieder abraeumen.
from PySide6.QtWidgets import QApplication
from app.ui.main_window import MainWindow
qt = QApplication([])
fenster = MainWindow()
fenster.close()
# Das zweite Programmprofil (k8915emu) baut dasselbe Fenster mit eigener Maschine.
from app import profil as _profil
fenster = MainWindow(profil=_profil.profil("k8915"))
fenster.close()
fenster = MainWindow(profil=_profil.profil("prg710"))
fenster.close()
fenster = MainWindow(profil=_profil.profil("pc1715"))
fenster.close()
fenster = MainWindow(profil=_profil.profil("p8000"))
fenster.close()
fenster = MainWindow(profil=_profil.profil("mc80"))
fenster.close()
# K1520 Printer: Fenster samt Qt-Druckunterstuetzung; die Konfiguration geht in einen Wegwerfordner.
import os, tempfile
from app.printertool.fenster import PrinterWindow
PrinterWindow(konfig_daten={}, konfig_pfad=os.path.join(tempfile.mkdtemp(), "p.yaml"), autostart=False).close()
print("     Oberflaeche: baut auf (A5120, K8915, PRG710, PC1715, P8000, MC80, Printer)")
PYEOF
# DiskKatalog: Dienst auf einem freien Port starten, Anmeldung und Startseite holen,
# beenden (eigene Wegwerf-Konfiguration und -Datenbank, FTS5/trigram eingeschlossen).
QT_QPA_PLATFORM=offscreen "$PREFIX/venv/bin/python3" "$PREFIX/share/tools/diskkatalog_probe.py" "$PREFIX" --fenster \
    || die "Rauchtest fehlgeschlagen — DiskKatalog startet nicht"
# Der Kern legt beim Erzeugen einer Maschine ein Protokoll unter `logs/` im
# ARBEITSVERZEICHNIS an (k1520_api.cpp) — das ist hier die frische Installation.
# Eine frische Installation soll aber nur enthalten, was hineingehoert.
rm -rf "$PREFIX/logs"
rm -f "$PREFIX"/k1520_*.log
# Der Debugger ist ein eigenes Programm ohne Python und ohne Qt — er wird
# deshalb getrennt angefasst.  Eine Schalterabfrage gibt es nicht (er OEFFNET
# immer eine Sitzung, jedes freie Argument gilt als Diskette); geprueft wird
# deshalb die Sitzung selbst: aufmachen und mit `q` wieder zumachen.  Das laedt
# Kern, Formatkatalog und Zeileneditor, und eine Diskette braucht es dafuer
# nicht.
if [ -x "$PREFIX/bin/k1520dbg" ]; then
    if printf 'q\n' | "$PREFIX/bin/k1520dbg" >/dev/null 2>&1; then
        printf "     Debugger:   %s\n" "$PREFIX/bin/k1520dbg"
    else
        warn "der Debugger startet nicht — $PREFIX/bin/k1520dbg"
    fi
fi
ok "laeuft"

# Erst jetzt, wo die neue Fassung bewiesen hat, dass sie startet: Menue-Eintraege
# schreiben, die Sicherung der alten Fassung wegwerfen, den Erfolg festhalten.
lege_menue_eintraege_an
for _e in $SICHERUNG_LISTE; do
    if [ -e "$PREFIX/$_e.alt" ]; then rm -rf "${PREFIX:?}/${_e:?}.alt"; fi
done
ERFOLG=yes

printf "\n"
info "Fertig."
printf "     Installiert:  %s (%s)\n" "$PREFIX" \
    "$(du -sh "$PREFIX" 2>/dev/null | awk '{print $1}')"
printf "     Starten:      %s  (K8915: %s, PRG710: %s, PC1715: %s, P8000: %s, MC80: %s)\n" "$PREFIX/bin/a5120emu" "$PREFIX/bin/k8915emu" "$PREFIX/bin/prg710emu" "$PREFIX/bin/pc1715emu" "$PREFIX/bin/p8000emu" "$PREFIX/bin/mc80emu"
printf "     Diskettenwerkzeug: %s  (Kommandozeile: %s)\n" \
    "$PREFIX/bin/k1520disktool" "$PREFIX/bin/k1520disktool-cli"
printf "     Kermit (WEGA/P8000): %s  (Kommandozeile: %s)\n" \
    "$PREFIX/bin/k1520kermit" "$PREFIX/bin/k1520kermit-cli"
printf "     Diskettenarchive suchen: %s  (ohne Fenster: dienst, index, suche)\n" \
    "$PREFIX/bin/diskkatalog"
if [ "$SHORTCUTS" = yes ]; then
    printf "     oder einfach: a5120emu / k8915emu / prg710emu / pc1715emu / p8000emu / mc80emu   (bzw. ueber das Startmenue)\n"
fi

# Der Debugger bekommt einen eigenen Absatz — er ist das dritte Programm im
# Paket, hat aber bewusst keinen Startmenue-Eintrag, an dem man ihn faende.
# Wer nicht erfaehrt, dass es ihn gibt und wo sein Handbuch liegt, benutzt ihn
# nie (doc/design/13_distribution.md §10a.2).
if [ -x "$PREFIX/bin/k1520dbg" ]; then
    printf "\n"
    info "Mitgeliefert: der Debugger k1520dbg"
    printf "     Er untersucht fremde Programme Schritt fuer Schritt — Haltepunkte,\n"
    printf "     Register, Speicher, Rueckwaertslaufen.  Kein Fenster, sondern ein\n"
    printf "     Werkzeug fuer die Konsole:\n\n"
    printf "       Programm:  %s\n" "$PREFIX/bin/k1520dbg"
    if [ "$SHORTCUTS" = yes ]; then
        printf "                  (oder einfach: k1520dbg)\n"
    fi
    printf "       Handbuch:  %s\n" "$PREFIX/share/doc/handbuch_k1520dbg.md"
    printf "       Dazu:      %s\n" "$PREFIX/share/tools/z80_disasm2.py"
    printf "       Lizenzen der Fremdsoftware: %s\n" "$PREFIX/share/doc/lizenzen/"
fi
printf "\n"
info "Echte Diskettenlaufwerke"
printf "     Die Greaseweazle-Anbindung ist eingespielt: mit einem\n"
printf "     Greaseweazle-Adapter lesen und beschreiben beide Programme echte\n"
printf "     5,25\"- und 8\"-Disketten (Emulator: „Physisch…\" am Laufwerkskasten,\n"
printf "     Diskettenwerkzeug: Datei ▸ Physisches Laufwerk…).\n"
printf "     Entfernen:    %s  (fragt, ob der Programmordner geloescht wird;\n" "$PREFIX/uninstall.sh"
if [ "$SHORTCUTS" = yes ]; then
    printf "                   auch im Startmenue: \"K1520emu deinstallieren\")\n"
else
    printf "                   entfernt Verweise und Menue-Eintraege, falls vorhanden)\n"
fi
