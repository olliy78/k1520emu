"""Testarchive fuer die K1520 Sammlung - ohne native Bibliothek, schnell, frei formbar.

Form wie ``create_archive`` (app/disktool/archive.py).  ECHTE Archive liefert ein Test ueber
``create_archive`` selbst; diese hier sind fuer Leser, Index, Abfrage, Dienst und Export.
"""

import hashlib
import json
import zipfile
from pathlib import Path

import yaml


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def baue_archiv(ziel, dateien=None, *, label="", source="quelle.img", disk="auto",
                collection=None, provenance=None, abbild=b"HXCPICFE-test", beilagen=None,
                files_extra=None, created="2026-10-02T15:11:02+02:00", txt_format="ds80_5x1024",
                txt_fs="cpa_auto", transfer="binary", aendern=None) -> Path:
    """Eine .zip schreiben und ihren Pfad liefern.

    dateien      {"PIP.COM": b"...", "Side0/OS": b"..."}
    disk         "auto" = Abschnitt disk: passend zu txt_format/txt_fs; None = altes Archiv ohne ihn
    files_extra  {"PIP.COM": {"damaged": True, "disk_name": "3:PIP.COM"}}
    aendern      Funktion(dict) - letzte Aenderung an der diskarchive.yaml (Fehlerfaelle)
    """
    ziel = Path(ziel)
    stamm = label or ziel.stem
    dateien = {"PIP.COM": b"\xc3\x00\x01pip"} if dateien is None else dateien
    txt = ("k1520DiskTool \u2014 Inhaltsverzeichnis einer K1520-Diskette\n" + "=" * 70 + "\n\n"
           f"Beschriftung  {label}\nFormat        {txt_format}\nDateisystem   {txt_fs}\n"
           "Archiviert    2026-10-02 15:10\n\n"
           "Datentraeger   468 KB belegt, 308 KB frei  (von 776 KB)\n")
    eintraege = []
    for rel, inhalt in sorted(dateien.items()):
        ordner, _, name = rel.rpartition("/")
        e = {"path": f"dateien/{rel}", "dir": ordner, "name": name,
             "size": len(inhalt), "sha256": sha(inhalt)}
        e.update((files_extra or {}).get(rel, {}))
        eintraege.append(e)
    d = {"diskarchive": 1, "generator": "test", "created": created, "transfer": transfer,
         "label": label, "source": source}
    if abbild is not None:
        d["image"] = {"path": f"{stamm}.hfe", "size": len(abbild), "sha256": sha(abbild)}
    b = txt.encode("utf-8")
    d["catalogue"] = {"path": f"{stamm}.txt", "size": len(b), "sha256": sha(b)}
    if disk == "auto":
        d["disk"] = {"format": txt_format, "filesystem": txt_fs, "fs_type": "cpm",
                     "volumes": [{"dir": "", "label": "", "total": 794624, "used": 479232,
                                  "free": 315392}]}
    elif disk is not None:
        d["disk"] = disk
    d.update(files_root="dateien", files=eintraege,
             attachments=[{"path": p, "size": len(x), "sha256": sha(x)}
                          for p, x in (beilagen or {}).items()])
    if provenance:
        d["provenance"] = provenance
    if collection:
        d["collection"] = collection
    if aendern:
        aendern(d)
    ziel.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(ziel, "w", zipfile.ZIP_DEFLATED) as z:
        if abbild is not None:
            z.writestr(f"{stamm}.hfe", abbild)
        for p, x in (beilagen or {}).items():
            z.writestr(p, x)
        z.writestr(f"{stamm}.txt", txt)
        z.writestr("diskarchive.yaml", yaml.safe_dump(d, sort_keys=False, allow_unicode=True))
        for rel, inhalt in dateien.items():
            z.writestr(f"dateien/{rel}", inhalt)
    return ziel


def als_json(x):
    return json.loads(json.dumps(x))
