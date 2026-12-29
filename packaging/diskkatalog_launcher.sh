#!/bin/sh
# DiskKatalog — Index und Suche der Diskettenarchive.  @ROOT@ setzt der Installer.
#
# Ohne Argumente: das Fenster.  Mit Argumenten die Kommandozeile
# (`diskkatalog dienst|index|suche`, `--konfig DATEI`) — im Verzeichnis des
# Aufrufers, damit relative Pfade stimmen.
set -eu

ROOT="@ROOT@"

[ -x "$ROOT/venv/bin/python3" ] || {
    echo "DiskKatalog: Laufzeitumgebung fehlt in $ROOT/venv" >&2
    echo "Neu einrichten:  ./install.sh --prefix '$ROOT'" >&2
    exit 1
}

K1520_HOME="$ROOT"; export K1520_HOME

# Derselbe Datenordner wie bei den uebrigen Programmen; dort liegt auch der
# Index (diskkatalog/diskkatalog.sqlite).  Leer = Vorgabe von app/paths.py.
K1520_DATA="@DATEN@"
[ -n "$K1520_DATA" ] && export K1520_DATA || unset K1520_DATA

if [ $# -eq 0 ]; then
    DATEN=$("$ROOT/venv/bin/python3" -c \
        'import sys; sys.path.insert(0, sys.argv[1]); from app import paths; print(paths.user_data_dir())' \
        "$ROOT" 2>/dev/null) || DATEN=
    if [ -n "$DATEN" ] && mkdir -p "$DATEN" 2>/dev/null; then
        cd "$DATEN" || true
    fi
fi

exec "$ROOT/venv/bin/python3" "$ROOT/app/diskkatalog/main.py" "$@"
