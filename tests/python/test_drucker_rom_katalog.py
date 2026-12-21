"""Waechter DruckerRomKatalog.* (Python-Seite): ROM-Katalog der Drucker, gelesen vom Kern (Entwurf 49 §12/§14, WP9/WP12, Merkposten drucker.md Nr. 38/45).

Schema, Pruefsummen, Adressen, Laengen und `daten_von` prueft der Leser selbst (gtest ``DruckerRomKatalog.*``);
hier: die C-ABI-Abfrage, `rom=<Schluessel>` am Kern (je Grundgeraet UND Interface), die Filterregel der Oberflaeche
(Grundgeraet -> Interface-Kassetten -> Speicherkassetten), die Fehlermeldung bei fehlendem/manipuliertem Katalog
(Zeile und Eintrag), die ASCII-Kennung im ROM gegen den Namen und die HERKUNFT (jeder Eintrag byteweise gleich seiner
``.bin`` unter doc/EPROMS - nur im Quellbaum, nicht im Paket).  Laeuft ohne Qt und ohne Greaseweazle.
"""

from pathlib import Path

import pytest
import yaml

from conftest import PROJECT_ROOT

from app import paths
from app.core_binding import k1520 as K
from app.printertool import typen

KATALOG = PROJECT_ROOT / "data" / "drucker_roms.yaml"
EPROMS = PROJECT_ROOT / "doc" / "EPROMS"
GERAETE = ("sd1157", "k6316", "k6313", "k6314", "k6311")
INTERFACES = ("v24", "ifss")


def _hex(text: str) -> bytes:
    """Intel-HEX-Block -> Bytes (Pruefsumme, lueckenlose Adressen, Endsatz) - unabhaengig vom C++-Leser."""
    out = bytearray()
    ende = False
    for zeile in text.split("\n"):
        zeile = zeile.strip()
        if not zeile:
            continue
        assert not ende and zeile.startswith(":")
        b = bytes.fromhex(zeile[1:])
        assert sum(b) & 0xFF == 0, zeile
        n, adr, art = b[0], (b[1] << 8) | b[2], b[3]
        assert len(b) == n + 5
        if art == 1:
            ende = True
        else:
            assert art == 0 and adr == len(out), zeile
            out += b[4:4 + n]
    assert ende
    return bytes(out)


@pytest.fixture(scope="module")
def roh():
    return yaml.safe_load(KATALOG.read_text(encoding="utf-8"))


@pytest.fixture(scope="module")
def roms():
    r = K.drucker_roms()
    assert r, K.drucker_roms_fehler()
    return r


def _drucker(geraet, interface, konfig):
    return K._lib, K._lib.k1520_create_printer(geraet.encode(), interface.encode(), konfig.encode())


def _byte(lib, h, adr):
    return lib.k1520_mem_read(h, adr)


# ── C-ABI: Katalog abfragen ─────────────────────────────────────────────────

def test_DruckerRomKatalog_CAbi_liefert_alle_Eintraege_mit_Feldern(roms, roh):
    assert K._lib.k1520_printer_rom_count() == len(roms) == len(roh["eintraege"])
    assert K.drucker_roms_fehler() == ""
    for r, e in zip(roms, roh["eintraege"]):
        assert (r.schluessel, r.grundgeraet, r.titel) == (e["schluessel"], e["grundgeraet"], e["titel"])
        assert r.guete == e["guete"] and r.vorgabe == tuple(e["vorgabe"]) and r.groesse == e["groesse"]
        assert r.interfaces == tuple(e["interfaces"])
        sp = e["speicherkassette"]
        assert (r.speicherkassette, r.platine, r.ram) == (sp["bezeichnung"], sp.get("platine", ""), sp.get("ram", ""))
        assert r.hinweis == e["hinweis"] and r.pgm == e["pgm"] and r.zeichensatz == e["zeichensatz"]
    assert K._lib.k1520_printer_rom_info(0, 99) == b"" and K._lib.k1520_printer_rom_info(9999, 0) == b""


def test_DruckerRomKatalog_Schema_Pflichtfelder_und_eine_Vorgabe_je_Kombination(roms, roh):
    """Katalogschema (Entwurf 49 §14): Grundgeraet + Interfaces + Speicherkassette statt `typ`; genau EINE Vorgabe je
    (Grundgeraet, Interface); Aliase und MD5 gibt es nicht."""
    pflicht = {"schluessel", "grundgeraet", "interfaces", "titel", "pgm", "speicherkassette", "zeichensatz", "guete",
               "vorgabe", "groesse", "hinweis"}
    for e in roh["eintraege"]:
        assert pflicht <= set(e), (e["schluessel"], pflicht - set(e))
        assert not ({"typ", "schnittstellen", "aliases", "md5", "datei"} & set(e)), e["schluessel"]
        assert e["grundgeraet"] in GERAETE and e["interfaces"] and set(e["interfaces"]) <= set(INTERFACES), e["schluessel"]
        assert set(e["vorgabe"]) <= set(e["interfaces"]), e["schluessel"]
        assert e["speicherkassette"]["bezeichnung"], e["schluessel"]
    for g in GERAETE:
        for i in INTERFACES:
            assert len([r for r in typen.roms_fuer(roms, g, i) if r.ist_vorgabe(i)]) == 1, (g, i)
    assert len({r.schluessel for r in roms}) == len(roms)
    assert typen.rom_aufloesen(roms, None, "sd1157", "ifss").schluessel == "sd1157-repariert"      # = bisheriges Verhalten
    assert typen.rom_aufloesen(roms, "sd1157-original", "sd1157", "v24").schluessel == "sd1157-original"
    assert typen.rom_aufloesen(roms, "original", "sd1157", "ifss").schluessel == "sd1157-repariert"   # keine Aliase: Vorgabe
    assert typen.rom_aufloesen(roms, "gibtsnicht", "k6313", "v24").schluessel == "k6313-33538013"
    assert typen.rom_aufloesen(roms, "k6316-v24", "k6316", "ifss").schluessel == "k6316-ifss"   # laeuft dort nicht: Vorgabe
    assert typen.rom_aufloesen([], "x", "sd1157", "ifss") is None


def test_DruckerRomKatalog_Filterregel_Grundgeraet_Interfaces_Speicherkassetten(roms):
    """Die Auswahlfelder der Oberflaeche: Interface-Kassetten nur die, an denen mindestens ein Abzug des Geraets laeuft;
    Speicherkassetten nur die, die zu Geraet UND Interface passen (WP11-Befund: K6311 12128062 nur V.24, 13325212 nur IFSS)."""
    for g in GERAETE:
        assert [k for k, _a in typen.interfaces_fuer(roms, g)] == ["ifss", "v24"], g
    v24 = {r.schluessel for r in typen.roms_fuer(roms, "k6311", "v24")}
    ifss = {r.schluessel for r in typen.roms_fuer(roms, "k6311", "ifss")}
    assert "k6311-12128062" in v24 and "k6311-12128062" not in ifss
    assert ifss == {"k6311-13325212"} and "k6311-13325212" not in v24
    assert {r.schluessel for r in typen.roms_fuer(roms, "k6316", "ifss")} == {"k6316-ifss"}
    assert {r.schluessel for r in typen.roms_fuer(roms, "k6316", "v24")} == {"k6316-v24"}
    assert {"sd1157-repariert", "sd1157-original"} == {r.schluessel for r in typen.roms_fuer(roms, "sd1157", "v24")} \
        == {r.schluessel for r in typen.roms_fuer(roms, "sd1157", "ifss")}
    assert "k6313-53538500" in {r.schluessel for r in typen.roms_fuer(roms, "k6313", "v24")}
    assert "k6313-53538500" not in {r.schluessel for r in typen.roms_fuer(roms, "k6313", "ifss")}
    # ein K6314-Abzug erscheint nie im K6313 und umgekehrt
    assert not ({r.schluessel for r in typen.roms_fuer(roms, "k6313", "v24")}
                & {r.schluessel for r in typen.roms_fuer(roms, "k6314", "v24")})


@pytest.mark.parametrize("geraet", GERAETE)
@pytest.mark.parametrize("interface", INTERFACES)
def test_DruckerRomKatalog_jeder_Eintrag_laeuft_am_angegebenen_Interface(geraet, interface, roms):
    """Jede Kombination (Geraet, Interface, Speicherkassette) des Katalogs legt einen Drucker an, dessen Firmware anlaeuft
    (die Druckbild-Waechter Sd1157*/K6316*/K6313*/K6311*/K6314* belegen die Ergebnisse je Abzug)."""
    liste = typen.roms_fuer(roms, geraet, interface)
    assert liste, (geraet, interface)
    for r in liste:
        lib, h = _drucker(geraet, interface, f"rom={r.schluessel}")
        assert h, (geraet, interface, r.schluessel, lib.k1520_last_init_error())
        try:
            h = K.K1520Handle(h)
            assert lib.k1520_machine_type(h) == 7
            assert lib.k1520_run(h, 300_000) > 0, (geraet, interface, r.schluessel)
        finally:
            lib.k1520_destroy(h)


def test_DruckerRomKatalog_ein_Abzug_erscheint_einmal_und_Datei_ist_eine(roh):
    """Kein `daten_von`-Duplikat je Interface mehr: die Daten stehen einmal, `interfaces` nennt die Kassetten."""
    gesehen = {}
    for e in roh["eintraege"]:
        if "daten_von" in e:
            continue
        assert e["herkunft"] and "daten" in e
        quelle = tuple(e["herkunft"] if isinstance(e["herkunft"], list) else [e["herkunft"]])
        assert quelle not in gesehen, f"{e['schluessel']} und {gesehen[quelle]} tragen denselben Abzug"
        gesehen[quelle] = e["schluessel"]
    assert not any("md5" in e or "datei" in e for e in roh["eintraege"]), "weder MD5 noch Dateipfad im Katalog"


# ── Herkunft: jeder Eintrag byteweise gleich seiner .bin (nur Quellbaum) ─────────

def test_DruckerRomKatalog_Herkunft_jeder_Eintrag_byteweise_gleich_den_Abzuegen(roh):
    n = 0
    for e in roh["eintraege"]:
        if "daten_von" in e:
            continue
        quellen = e["herkunft"] if isinstance(e["herkunft"], list) else [e["herkunft"]]
        soll = b"".join((EPROMS / q).read_bytes() for q in quellen)
        assert _hex(e["daten"]) == soll, e["schluessel"]
        assert len(soll) == e["groesse"]
        n += 1
    assert n == len(roh["eintraege"])


@pytest.mark.parametrize("geraet", ["k6313", "k6311", "k6314"])
def test_DruckerRomKatalog_Kennung_im_ROM_stimmt_mit_dem_Namen(roh, geraet):
    # Dateiname x nn F ZS PS; die Firmware traegt F ZS x nn PS als ASCII am Ende des 10-/16-KiB-Abzugs (27F8H/3FF8H, 13325212: 1FF8H)
    liste = [e for e in roh["eintraege"] if e["grundgeraet"] == geraet]
    assert liste
    for e in liste:
        n = Path(e["herkunft"][0]).stem.split("_")[0]
        daten = _hex(e["daten"])
        assert daten[len(daten) - 8:].decode("ascii").lower() == n[3] + n[4:6] + n[0] + n[1:3] + n[6:8], e["schluessel"]   # Hex-Ziffern gross im ROM, klein im Dateinamen
        assert e["guete"] == "ok" and len(daten) in (8192, 10240, 16384)
        if geraet == "k6314":
            assert n[0] in "46", "K6314: Programmnummer 4.xx (alte) bzw. 6.xx (neue Platine)"


# ── Kern: rom=<Schluessel> ───────────────────────────────────────────────────

def test_DruckerRomKatalog_rom_liefert_die_Bytes_des_Eintrags(roh):
    for e in roh["eintraege"]:
        daten = _hex(e["daten"])
        for interface in e["interfaces"]:
            lib, h = _drucker(e["grundgeraet"], interface, f"rom={e['schluessel']}")
            assert h, (e["schluessel"], interface, K.drucker_roms_fehler(), lib.k1520_last_init_error())
            try:
                for adr in (0x0000, 0x0801, 0x0D34, 0x1234, 0x1FF8, min(len(daten) - 1, 0x27FF)):
                    if adr < len(daten):
                        assert _byte(lib, h, adr) == daten[adr], (e["schluessel"], hex(adr))
                if len(daten) == 8192:                       # K6311-IFSS: fuenfter Sockel FFH
                    assert all(_byte(lib, h, a) == 0xFF for a in (0x2000, 0x2400, 0x27FF))
                if len(daten) == 16384:                      # Plan "lang"
                    assert _byte(lib, h, 0x3FF8) == daten[0x3FF8] and _byte(lib, h, 0x4000) == 0xFF
            finally:
                lib.k1520_destroy(h)


def test_DruckerRomKatalog_ohne_rom_gilt_die_Vorgabe_der_Kombination():
    lib, h = _drucker("sd1157", "ifss", "")
    assert h and _byte(lib, h, 0x0D34) == 0x0B                  # sd1157-repariert (Vorgabe)
    lib.k1520_destroy(h)
    lib, h = _drucker("sd1157", "v24", "rom=sd1157-original")
    assert h and _byte(lib, h, 0x0D34) == 0x2B
    lib.k1520_destroy(h)
    # K6311 IFSS ohne rom=: Vorgabe 13325212 (8 KiB, Kennung bei 1FF8H)
    lib, h = _drucker("k6311", "ifss", "")
    assert h and bytes(_byte(lib, h, 0x1FF8 + i) for i in range(8)) == b"25213312"
    lib.k1520_destroy(h)


def test_DruckerRomKatalog_rom_unbekannt_und_romdatei_entfallen_klare_Meldung(tmp_path):
    assert not K._lib.k1520_create_printer(b"sd1157", b"ifss", b"rom=gibtsnicht")
    m = K._lib.k1520_last_init_error().decode()
    assert "gibtsnicht" in m and "sd1157-repariert" in m and "sd1157-original" in m
    assert not K._lib.k1520_create_printer(b"k6313", b"v24", b"rom=k6316-v24")          # Schluessel eines anderen Grundgeraets
    assert "unbekannt" in K._lib.k1520_last_init_error().decode()
    assert not K._lib.k1520_create_printer(b"sd1157", b"v24", b"rom=original")           # keine Aliase mehr
    assert not K._lib.k1520_create_printer(b"sd1157", b"ifss", f"romdatei={tmp_path / 'x.rom'}".encode())
    m = K._lib.k1520_last_init_error().decode()
    assert "romdatei" in m and "rom=" in m


# ── fehlender / manipulierter Katalog: klare Meldung, kein Rueckfall ────────────

def _mit_katalog(monkeypatch, pfad):
    monkeypatch.setenv("K1520_PRINTER_ROMS", str(pfad))


def test_DruckerRomKatalog_fehlender_Katalog_meldet_klar_und_laeuft_nicht_mit_eingebettetem_Abbild(tmp_path, monkeypatch):
    _mit_katalog(monkeypatch, tmp_path / "gibtsnicht.yaml")
    assert K._lib.k1520_printer_rom_count() == -1 and K.drucker_roms() == []
    assert "nicht gefunden" in K.drucker_roms_fehler() and "gibtsnicht.yaml" in K.drucker_roms_fehler()
    assert not K._lib.k1520_create_printer(b"sd1157", b"ifss", b"")
    assert "nicht gefunden" in K._lib.k1520_last_init_error().decode()
    assert not K._lib.k1520_create_printer(b"sd1157", b"ifss", b"rom=sd1157-original")
    monkeypatch.delenv("K1520_PRINTER_ROMS")
    assert K._lib.k1520_printer_rom_count() > 0                         # wieder der Quellbaum-Katalog


def test_DruckerRomKatalog_manipulierte_Datei_meldet_Zeile_und_Eintrag(tmp_path, monkeypatch):
    text = KATALOG.read_text(encoding="utf-8").split("\n")
    i = next(n for n, z in enumerate(text) if z.startswith("      :10000000"))
    z = text[i]
    text[i] = z[:-1] + ("0" if z[-1] != "0" else "1")                   # Pruefsumme kaputt
    p = tmp_path / "drucker_roms.yaml"
    p.write_text("\n".join(text), encoding="utf-8")
    _mit_katalog(monkeypatch, p)
    assert K._lib.k1520_printer_rom_count() == -1
    m = K.drucker_roms_fehler()
    assert f"{p}:{i + 1}:" in m and "Eintrag 'sd1157-repariert'" in m and "Pruefsumme" in m, m
    assert not K._lib.k1520_create_printer(b"sd1157", b"ifss", b"")
    assert f":{i + 1}:" in K._lib.k1520_last_init_error().decode()
    # eine geaenderte Datenzeile MIT richtiger Summe wird akzeptiert (Texteditor-Anwendung): letztes Datenbyte der Zeile aendern
    b = bytearray(bytes.fromhex(z.strip()[1:]))
    b[4] ^= 0xFF
    b[-1] = (-sum(b[:-1])) & 0xFF
    text[i] = "      :" + b.hex().upper()
    p.write_text("\n".join(text), encoding="utf-8")
    assert K._lib.k1520_printer_rom_count() > 0
    lib, h = _drucker("sd1157", "ifss", "")
    assert h and _byte(lib, h, 0x0000) == 0xED ^ 0xFF
    lib.k1520_destroy(h)


def test_DruckerRomKatalog_describe_nennt_den_Weg_des_Katalogs():
    text = paths.describe()
    assert "Drucker-ROMs:" in text and "drucker_roms.yaml" in text
    assert not hasattr(paths, "printer_eproms_dir") and not hasattr(paths, "ENV_PRINTER_EPROMS")


def test_DruckerRomKatalog_K6314_ist_ein_eigenes_Grundgeraet_mit_dem_EPSON_Abzug_4_35_80_09_als_Vorgabe(roh):
    liste = [e for e in roh["eintraege"] if e["grundgeraet"] == "k6314"]
    assert len(liste) == 10
    for i in INTERFACES:
        vorgaben = [e for e in liste if i in e["vorgabe"]]
        assert len(vorgaben) == 1 and vorgaben[0]["schluessel"] == "k6314-43538009", i
