#!/usr/bin/env python3
"""CP/A-Bootdiskette fuer MUTOS 8000 (A5120.16, K5601) aus dem Archiv a5120_mutos8000_boot_cpa.zip bauen.

Das Archiv (aus mutos8k, Plan 48: tools/plus/cpa_export.py) traegt `@OS.COM` (4-Floppy-CP/A), `M8KBOOT.COM` und `MUTOSIO.IMG`
samt `bauangaben.yaml` und `herkunft.txt`; der Kernel `MUTOS.SYS` steht NICHT darin: er ist `mutos_1216` (Original) aus dem
UDOS-Ladearchiv `a5120_mutos8000_boot_udos.zip` (`--kernel-quelle`).  Dieses Projekt braucht mutos8k nicht.

Basis ist eine Kopie der CP/A-GIDE-Systemdiskette (`basis_diskette` der Bauangaben, unter disks/): ihre Systemspuren bleiben,
`@OS.COM` wird ersetzt (rm + put; das BIOS liegt im Dateisystem, nicht in den Systemspuren), dazu `M8KBOOT.COM`, `MUTOSIO.IMG`, `MUTOS.SYS`.
Ablauf: Kopie, rm, put, check --full ohne Befund, Gegenprobe (jede Datei byteweise, Systemspuren wie die Basis).
Das DiskTool wird nur ueber tools/dev.sh (oder K1520_DISKTOOL) gerufen.  Ein vorhandenes Ziel nur mit --ueberschreiben.
Start im Emulator: README.md (Abschnitt CP/A-Bootdiskette).
"""
import argparse
import os
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bau_aus_archiv as basis  # noqa: E402
import m8k  # noqa: E402

PFLICHT = ("art", "basis_diskette", "dateien", "kernel_name", "kernel_datei", "kernel_groesse")
KERNEL_ZIEL = "MUTOS.SYS"


def _lesen(p):
    with open(p, "rb") as f:
        return f.read()


def bauen(quelle, ziel, kernel_quelle=None, ueberschreiben=False, ausgabe=print):
    ziel = os.path.abspath(ziel)
    if not ziel.lower().endswith(".hfe"):
        raise SystemExit("Ziel muss .hfe sein")
    if os.path.exists(ziel) and not ueberschreiben:
        raise SystemExit("%s existiert; --ueberschreiben oder anderes Ziel" % ziel)
    tmp = tempfile.mkdtemp(prefix="m8k_cpa_")
    try:
        wurzel = basis.auspacken(quelle, os.path.join(tmp, "q"))
        a = basis.bauangaben_lesen(os.path.join(wurzel, "bauangaben.yaml"), PFLICHT, ("kernel_groesse",))
        if a["art"] != "cpa_bootdiskette":
            raise SystemExit("bauangaben.yaml: art ist %r, erwartet cpa_bootdiskette" % a["art"])
        namen = a["dateien"].split()
        if KERNEL_ZIEL in namen or a["kernel_name"] != KERNEL_ZIEL:
            raise SystemExit("bauangaben.yaml: Kernel muss aus dem Kernelarchiv kommen (kernel_name: %s)" % KERNEL_ZIEL)
        for n in namen + [a["kernel_datei"], a["basis_diskette"]]:
            if n.startswith("/") or ".." in n.split("/") or "\\" in n:
                raise SystemExit("bauangaben.yaml: unzulaessiger Pfad %r" % n)
        basisd = os.path.join(m8k.REPO, "disks", a["basis_diskette"])
        if not os.path.isfile(basisd):
            raise SystemExit("Basisdiskette fehlt: " + basisd)
        kq = basis.auspacken(kernel_quelle or m8k.disk("boot_udos.zip"), os.path.join(tmp, "k"))
        kern = _lesen(os.path.join(kq, a["kernel_datei"]))
        if len(kern) != int(a["kernel_groesse"]):
            raise SystemExit("Kernel %s: %d Byte, erwartet %s" % (a["kernel_datei"], len(kern), a["kernel_groesse"]))
        inhalt = {n: _lesen(os.path.join(wurzel, "dateien", n)) for n in namen}
        inhalt[KERNEL_ZIEL] = kern

        bau = os.path.join(tmp, "bau.hfe")
        shutil.copyfile(basisd, bau)
        put = os.path.join(tmp, "put")
        os.makedirs(put)
        for n, b in inhalt.items():
            with open(os.path.join(put, n.lower()), "wb") as f:      # das DiskTool macht den CP/M-Namen gross
                f.write(b)
        # Das DiskTool ueberschreibt nicht: gleichnamige Dateien zuerst loeschen (fehlende sind kein Fehler).
        vorhanden = {z.strip().upper() for z in basis.disktool("ls", bau).splitlines()}
        for n in inhalt:
            if n in vorhanden:
                basis.disktool("rm", bau, n)
        # Reihenfolge wie in mutos8k (Systemdiskette mit @OS.COM, dann M8KBOOT.COM, MUTOS.SYS, MUTOSIO.IMG): gleiche Blocklage
        for gruppe in (namen[:1], sorted(namen[1:] + [KERNEL_ZIEL])):
            basis.disktool("put", bau, *[os.path.join(put, n.lower()) for n in gruppe])
        pruef = basis.disktool("check", bau, "--full")
        if "ohne Befund" not in pruef:
            raise SystemExit("check --full meldet Befunde, Ziel nicht geschrieben:\n" + pruef)
        ausgabe("check --full: ohne Befund")

        # Gegenprobe: Systemspuren wie die Basis, jede Datei byteweise gleich
        for d, n in ((basisd, "basis"), (bau, "bau")):
            basis.disktool("boot-get", d, os.path.join(tmp, n + ".sys"))
        if _lesen(os.path.join(tmp, "basis.sys")) != _lesen(os.path.join(tmp, "bau.sys")):
            raise SystemExit("Systemspuren weichen von der Basisdiskette ab")
        holen = os.path.join(tmp, "geholt")
        os.makedirs(holen)
        basis.disktool("get", bau, "--to", holen)
        for n, b in inhalt.items():
            p = os.path.join(holen, n)
            # CP/M kennt nur 128-Byte-Saetze: das DiskTool liefert die Datei auf 128 Byte mit 00H aufgefuellt zurueck
            got = _lesen(p) if os.path.isfile(p) else None
            if got is None or got[:len(b)] != b or any(got[len(b):]) or len(got) - len(b) >= 128:
                raise SystemExit("Datei %s weicht ab, Ziel nicht geschrieben" % n)
        ausgabe("%d Dateien gleich Archiv/Kernelarchiv, Systemspuren wie die Basis" % len(inhalt))

        os.makedirs(os.path.dirname(ziel), exist_ok=True)
        shutil.copyfile(bau, ziel)
        ausgabe("gebaut: " + ziel)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return ziel


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("quelle", nargs="?", default=m8k.disk("boot_cpa.zip"), help="Archiv (.zip) oder Ordner (Vorgabe: boot_cpa.zip)")
    ap.add_argument("ziel", nargs="?", default=m8k.fertig("boot_cpa_k5601.hfe"), help="Zieldiskette (.hfe)")
    ap.add_argument("--kernel-quelle", default=None, help="Archiv/Ordner mit dateien/mutos_1216 (Vorgabe: boot_udos.zip)")
    ap.add_argument("--ueberschreiben", action="store_true", help="vorhandenes Ziel ersetzen")
    a = ap.parse_args(argv)
    bauen(a.quelle, a.ziel, a.kernel_quelle, a.ueberschreiben)
    return 0


if __name__ == "__main__":
    sys.exit(main())
