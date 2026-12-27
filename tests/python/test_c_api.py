"""C-ABI: `core/api/k1520_api.h` ↔ `libk1520core.so` ↔ ctypes-Bindung.

Das ist die einzige Schnittstelle zwischen Kern und GUI und die einzige Stelle,
an der eine Aenderung **still** bricht: der C++-Compiler prueft die Python-Seite
nicht, und ctypes meldet eine falsche Signatur erst beim Aufruf — oft als
Absturz statt als Fehlermeldung.  Diese Tests vergleichen die drei Seiten
mechanisch miteinander.
"""

import ctypes
import re

import pytest

from conftest import PROJECT_ROOT, requires_core

pytestmark = requires_core

HEADER = PROJECT_ROOT / "core" / "api" / "k1520_api.h"


def header_functions() -> set:
    """Alle im Header deklarierten `k1520_*`-Funktionen."""
    text = HEADER.read_text(encoding="utf-8")
    # Kommentare entfernen, damit Erwaehnungen im Fliesstext nicht mitzaehlen.
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    return set(re.findall(r"\b(k1520_[a-z0-9_]+)\s*\(", text))


def test_header_declares_the_expected_api():
    """Grundplausibilitaet: der Header wird gefunden und ist nicht leer."""
    funcs = header_functions()
    assert HEADER.exists(), f"C-API-Header fehlt: {HEADER}"
    assert len(funcs) >= 30, f"nur {len(funcs)} Funktionen im Header gefunden"
    # Kernfunktionen, ohne die die GUI nicht arbeiten kann.
    for essential in ("k1520_create", "k1520_destroy", "k1520_run",
                      "k1520_power_on", "k1520_framebuffer", "k1520_mount_disk"):
        assert essential in funcs


def test_every_header_function_is_exported_by_the_library():
    """Jede deklarierte Funktion ist in der gebauten .so auch vorhanden."""
    from app.core_binding.k1520 import _lib
    missing = [f for f in sorted(header_functions()) if not hasattr(_lib, f)]
    assert not missing, (
        "im Header deklariert, aber nicht in libk1520core.so exportiert: "
        + ", ".join(missing)
    )


def test_every_header_function_has_ctypes_signatures():
    """Jede Funktion ist in der Bindung mit argtypes/restype deklariert.

    Fehlt die Deklaration, konvertiert ctypes stillschweigend nach `int` — auf
    64-Bit-Systemen wird der Handle-Zeiger dabei abgeschnitten und der Aufruf
    stuerzt ab oder liefert Unsinn.  Wer die C-API erweitert, muss die Bindung
    mitziehen; genau das erzwingt dieser Test.
    """
    from app.core_binding import k1520 as binding

    source = (PROJECT_ROOT / "app" / "core_binding" / "k1520.py").read_text("utf-8")
    declared = set(re.findall(r"_lib\.(k1520_[a-z0-9_]+)\.argtypes", source))
    undeclared = sorted(header_functions() - declared)
    assert not undeclared, (
        "C-API-Funktionen ohne ctypes-Deklaration in app/core_binding/k1520.py: "
        + ", ".join(undeclared)
    )


def test_version_beginnt_mit_der_basis_aus_version_datei():
    """``k1520_version()`` ist die Bauversion: Basis aus ``VERSION`` plus Zusatz
    (``+dev`` im Entwicklungsbau, ``+g<hash>`` im Paket, nichts bei einem Tag)."""
    from app.core_binding.k1520 import K1520Emulator
    from app import version as v
    basis = v.lies_basis(PROJECT_ROOT)
    version = K1520Emulator.version()
    assert version.startswith(basis), f"{version!r} beginnt nicht mit {basis!r}"
    assert re.fullmatch(r"\d+\.\d+\.\d+(-(beta|rc)(\.\d+)?)?(\+\S+)?", version), version


def test_create_and_destroy_roundtrip():
    """Handle-Lebenszyklus direkt auf der C-Ebene (ohne Wrapper)."""
    from app.core_binding.k1520 import _lib, K1520Handle

    handle = _lib.k1520_create(0)
    assert handle, f"k1520_create scheiterte: {_lib.k1520_last_init_error()}"
    assert isinstance(handle, int)      # ctypes liefert c_void_p als int
    _lib.k1520_destroy(K1520Handle(handle))


def test_unbuilt_machine_type_is_refused_with_a_reason():
    """Ein Wert ausserhalb der Aufzaehlung gibt NULL zurueck — mit einem Grund in
    `k1520_last_init_error`, nicht still.

    Bis AP-E4b stand hier der K8915 (= 2), bis AP-P1c der PRG710 (= 1); beide sind
    gebaut, uebrig bleibt ein Wert ausserhalb der Aufzaehlung.
    """
    from app.core_binding.k1520 import _lib, K1520Handle

    for typ in (8,):
        assert not _lib.k1520_create(typ), typ
        grund = _lib.k1520_last_init_error().decode()
        assert "nicht implementiert" in grund, grund
        assert not _lib.k1520_create_configured(typ, None, None, None, None), typ
        assert "nicht implementiert" in _lib.k1520_last_init_error().decode()

    # Der Grund darf einen folgenden, erfolgreichen Aufruf nicht ueberdauern.
    handle = _lib.k1520_create(0)
    assert handle
    assert _lib.k1520_last_init_error() == b""
    _lib.k1520_destroy(K1520Handle(handle))


def test_p8000_terminal_als_maschine_und_originalterminal_am_p8000(tmp_path):
    """AP P20d: „P8000 Terminal" (Typ 5, `k1520_create_p8000_terminal`) und `terminal=original` am
    P8000 — Terminal-Funktionen mit Pixelbild, Matrix/Scancode, LEDs, Save-State P8TM; falsche
    Konfiguration → NULL mit Grund."""
    import ctypes
    from app.core_binding.k1520 import _lib, K1520Handle

    for konfig in (None, b"", b"firmware=5.0,zeichensatz=dzs-ezs,teiler=7,art=rfc2217,rolle=server,port=0",
                   b"art=telnet,rolle=client,host=127.0.0.1,port=5000,verbinden=0"):
        h = _lib.k1520_create_p8000_terminal(konfig)
        assert h, _lib.k1520_last_init_error()
        assert _lib.k1520_machine_type(h) == 5
        assert _lib.k1520_term_count(h) == 1 and _lib.k1520_term_kind(h, 0) == 1
        assert _lib.k1520_term_tty(h, 0) == -2 and _lib.k1520_term_tty(h, 1) == -1
        assert _lib.k1520_serial_count(h) == 1                       # Leitung XB5 am eigenen Hub
        assert not _lib.k1520_mount_disk(h, 0, b"/tmp/x.hfe", b"", False)
        _lib.k1520_destroy(K1520Handle(h))
    h = _lib.k1520_create(5)
    assert h and _lib.k1520_machine_type(h) == 5
    _lib.k1520_power_on(h)
    for _ in range(40):                                              # Z8-Takte: 40 × 0,1 s
        _lib.k1520_run(h, 368_640)
    text = ctypes.create_string_buffer(96)
    _lib.k1520_term_text(h, 0, 0, text, 96)
    assert text.value.startswith(b"ADM31/9600 baud"), text.value
    assert _lib.k1520_term_mode(h, 0) == 2 and _lib.k1520_term_flags(h, 0) & 32
    b, hh = ctypes.c_int(), ctypes.c_int()
    assert _lib.k1520_term_framebuffer(h, 0, None, 0, ctypes.byref(b), ctypes.byref(hh)) == 0
    assert (b.value, hh.value) == (640, 312)
    buf = ctypes.create_string_buffer(640 * 312)
    assert _lib.k1520_term_framebuffer(h, 0, buf, len(buf), None, None) == 640 * 312
    assert any(buf.raw)
    assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == (640, 312)
    assert _lib.k1520_term_frame_count(h, 0) > 200
    # Tastaturbild: jede Make-Folge gehoert zu einer Matrixposition; RETURN = 1CH
    folgen = {_lib.k1520_term_matrix_scancode(h, 0, z, s) for z in range(8) for s in range(16)}
    assert 0x1C in folgen and 0xE048 in folgen
    assert _lib.k1520_term_scancode_key(h, 0, 0x3A, True)            # CAPS LOCK druecken …
    for _ in range(4):
        _lib.k1520_run(h, 36_864)
    assert _lib.k1520_term_scancode_key(h, 0, 0x3A, False)           # … und loslassen
    for _ in range(4):
        _lib.k1520_run(h, 36_864)
    assert _lib.k1520_term_leds(h, 0) & 2 and _lib.k1520_keyboard_leds(h) & 2
    assert not _lib.k1520_term_scancode_key(h, 0, 0x7777, True)
    assert not _lib.k1520_term_matrix_key(h, 0, 8, 0, True)
    pfad = str(tmp_path / "term.p8tm").encode()
    assert _lib.k1520_state_save(h, pfad)
    h2 = _lib.k1520_create_p8000_terminal(None)
    assert _lib.k1520_state_load(h2, pfad), _lib.k1520_state_error(h2)
    _lib.k1520_term_text(h2, 0, 0, text, 96)
    assert text.value.startswith(b"ADM31/9600 baud")
    h3 = _lib.k1520_create_p8000_terminal(b"teiler=7")
    assert not _lib.k1520_state_load(h3, pfad) and _lib.k1520_state_error(h3)
    for x in (h, h2, h3):
        _lib.k1520_destroy(K1520Handle(x))
    for schlecht in (b"firmware=6.0", b"zeichensatz=x", b"teiler=9", b"art=x", b"rolle=x", b"port=70000",
                     b"verbinden=2", b"quatsch=1"):
        assert not _lib.k1520_create_p8000_terminal(schlecht), schlecht
        assert _lib.k1520_last_init_error().decode().startswith("P8000-Terminal"), schlecht

    # Am P8000: terminal=original — tty1, Art 1, Pixelbild; Kern-Terminal: Art 0, kein Pixelbild
    h = _lib.k1520_create_p8000(b"terminal=original,teiler=8,zeichensatz=ezs-dzs,vorlauf=500")
    assert h, _lib.k1520_last_init_error()
    assert _lib.k1520_term_tty(h, 0) == 1 and _lib.k1520_term_kind(h, 0) == 1
    _lib.k1520_destroy(K1520Handle(h))
    h = _lib.k1520_create_p8000(None)
    assert _lib.k1520_term_kind(h, 0) == 0 and _lib.k1520_term_leds(h, 0) == -1
    assert _lib.k1520_term_framebuffer(h, 0, None, 0, None, None) == 0
    assert not _lib.k1520_term_matrix_key(h, 0, 0, 0, True)
    _lib.k1520_destroy(K1520Handle(h))
    for schlecht in (b"terminal=x", b"vorlauf=abc", b"firmware=6.0"):
        assert not _lib.k1520_create_p8000(schlecht), schlecht


def test_p8000_can_be_created_configured_and_refused():
    """`k1520_create_p8000` (AP P7b): Typ 4, Terminal-Funktionen, Konfigurationstext;
    unbekannte/noch nicht gebaute Schluessel und unzulaessige Bestueckung → NULL mit Grund
    (16-Bit-Teil seit AP P11)."""
    import ctypes
    from app.core_binding.k1520 import _lib, K1520Handle

    for konfig in (None, b"", b"index8=1,mon8=3.1,lw0=K5601,lw1=none,terminals=1,karte16=0",
                   b"karte16=1,index16=4,mon16=3.1,dram=1M@0",
                   b"index8=1,index16=1,karte16=1,mon16=3.0,dram=256K@0+256K@1",
                   b"karte16=1,dram=4x256K", b"karte16=1,dram=4x1M", b"karte16=1,dram=16M",
                   b"karte16=1,dram=2M@0+1M@2"):
        handle = _lib.k1520_create_p8000(konfig)
        assert handle, _lib.k1520_last_init_error()
        assert _lib.k1520_machine_type(handle) == 4
        assert _lib.k1520_term_count(handle) == 1
        assert _lib.k1520_term_tty(handle, 0) == 1 and _lib.k1520_term_tty(handle, 1) == -1
        assert _lib.k1520_term_mode(handle, 0) == 0          # ADM31 nach dem Einschalten
        col, row = ctypes.c_int(), ctypes.c_int()
        assert _lib.k1520_term_cursor(handle, 0, ctypes.byref(col), ctypes.byref(row))
        assert not _lib.k1520_term_key(handle, 1, ord("a"), False, False)
        assert _lib.k1520_term_char(handle, 0, 80, 0) == 0
        _lib.k1520_power_on(handle)
        assert _lib.k1520_run(handle, 100_000) > 0
        assert not _lib.k1520_raf_install(handle, b"raf512")      # kein K1520-Steckplatz
        _lib.k1520_destroy(K1520Handle(handle))

    # k1520_create(4) = Vorgabekonfiguration
    handle = _lib.k1520_create(4)
    assert handle and _lib.k1520_machine_type(handle) == 4
    _lib.k1520_destroy(K1520Handle(handle))

    for schlecht in (b"quatsch=1", b"index8=2", b"mon8=9", b"index16=2", b"dram=2M@1",
                     b"dram=5x256K", b"dram=32M", b"karte16=1,dram=16M+1M@1", b"karte16=1,dram=8M@0+1M@7",
                     b"dram=1M@16", b"mon16=9", b"karte16=2", b"karte16=1,index8=1",
                     b"karte16=1,dram=1M@0+1M@0", b"wdc=4.2", b"terminals=2", b"lw0", b"lw5=K5601",
                     b"karte16=1,wdc=9", b"plattentyp=XY", b"karte16=1,wdc=4.2,platte=/gibt/es/nicht.img",
                     b"platte=/tmp/x.img", b"karte16=1,wdc=4.2,plattepar=vielleicht",
                     b"karte16=1,wdc=3.4.05,plattentyp=D5126"):
        assert not _lib.k1520_create_p8000(schlecht), schlecht
        assert _lib.k1520_last_init_error().decode().startswith("P8000"), schlecht

    # WDC (AP P13d): Platte anlegen, anschliessen, loesen; ohne WDC bzw. an anderen Maschinen Ruhewerte
    import os
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        pfad = os.path.join(d, "platte.img")
        handle = _lib.k1520_create_p8000(b"karte16=1,wdc=4.2")
        assert handle, _lib.k1520_last_init_error()
        assert _lib.k1520_hd_path(handle, 0) == b""
        assert _lib.k1520_hd_create(handle, 0, pfad.encode(), b"D5126"), _lib.k1520_hd_error(handle)
        assert os.path.getsize(pfad) == 615 * 4 * 18 * 512
        assert _lib.k1520_hd_path(handle, 0) == pfad.encode()
        # Ticket #15: platte0/platte1/platte2 (`platte` = Alias fuer platte0), plattentyp0..2
        zwei = os.path.join(d, "zwei.img")
        assert _lib.k1520_hd_create(handle, 1, zwei.encode(), b"D5126"), _lib.k1520_hd_error(handle)
        for text, erwartet in ((f"karte16=1,wdc=4.2,platte={pfad}", (pfad, "", "")),
                               (f"karte16=1,wdc=4.2,platte0={pfad},platte1={zwei},platte2={pfad}", (pfad, zwei, pfad)),
                               (f"karte16=1,wdc=4.2,platte1={zwei},plattentyp1=D5126", ("", zwei, ""))):
            h3 = _lib.k1520_create_p8000(text.encode())
            assert h3, (text, _lib.k1520_last_init_error())
            for u in range(3):
                assert _lib.k1520_hd_path(h3, u) == erwartet[u].encode(), (text, u)
            _lib.k1520_destroy(K1520Handle(h3))
        for schlecht in (b"karte16=1,wdc=4.2,platte2=/gibt/es/nicht.img", b"platte1=/tmp/x.img",
                         b"karte16=1,wdc=4.2,plattentyp2=XY"):
            assert not _lib.k1520_create_p8000(schlecht), schlecht
        assert not _lib.k1520_hd_mount(handle, 1, pfad.encode(), True)   # kein Schreibschutz
        assert _lib.k1520_hd_error(handle)
        assert not _lib.k1520_hd_create(handle, 0, pfad.encode(), b"quatsch")
        # Suffix ":unformatiert": Laufwerk wie neu, Z0/K0/S1 = E5 (kein Parametersatz)
        roh = os.path.join(d, "roh.img")
        assert _lib.k1520_hd_create(handle, 0, roh.encode(), b"D5126:unformatiert"), _lib.k1520_hd_error(handle)
        with open(roh, "rb") as f:
            assert f.read(512) == b"\xe5" * 512
        assert _lib.k1520_hd_create(handle, 0, pfad.encode(), b"D5126")
        _lib.k1520_power_on(handle)
        assert _lib.k1520_run(handle, 100_000) > 0
        assert not _lib.k1520_hd_led(handle, 0)                          # WDC noch im Reset
        assert _lib.k1520_hd_flush(handle)
        assert _lib.k1520_hd_unmount(handle, 0) and _lib.k1520_hd_path(handle, 0) == b""
        assert not _lib.k1520_hd_unmount(handle, 0)
        _lib.k1520_destroy(K1520Handle(handle))
        handle = _lib.k1520_create_p8000(f"karte16=1,wdc=4.2,platte={pfad}".encode())
        assert handle and _lib.k1520_hd_path(handle, 0) == pfad.encode()
        _lib.k1520_destroy(K1520Handle(handle))
    # P24: das EPROM der Firmware bis 4.0 legt den Typ fest; Kuerzel; plattepar=aus
    assert _lib.k1520_hd_rom_typ(b"3.4.05") == b"K5504.50" and _lib.k1520_hd_rom_typ(b"4.0.05") == b"K5504.50"
    assert _lib.k1520_hd_rom_typ(b"4.2") == b"" and _lib.k1520_hd_rom_typ(None) == b""
    assert _lib.k1520_hd_typ_kuerzel(b"K5504.50") == b"k5504" and _lib.k1520_hd_typ_kuerzel(b"VS") == b"vs"
    assert _lib.k1520_hd_typ_kuerzel(b"quatsch") == b""
    with tempfile.TemporaryDirectory() as d:
        klein = os.path.join(d, "klein.img")
        handle = _lib.k1520_create_p8000(b"karte16=1,wdc=3.4.05,plattepar=aus")
        assert handle, _lib.k1520_last_init_error()
        assert not _lib.k1520_hd_create(handle, 0, klein.encode(), b"D5126")
        assert "Firmware 3.4.05 gehoert zu K5504.50" in _lib.k1520_hd_error(handle).decode()
        assert _lib.k1520_hd_create(handle, 0, klein.encode(), b"")   # leer = Typ des ROMs
        assert os.path.getsize(klein) == 1024 * 5 * 18 * 512
        _lib.k1520_destroy(K1520Handle(handle))
    handle = _lib.k1520_create_p8000(b"karte16=1")
    assert not _lib.k1520_hd_create(handle, 0, b"/tmp/egal.img", None)
    assert _lib.k1520_hd_error(handle) == "kein WDC".encode()
    _lib.k1520_destroy(K1520Handle(handle))

    # Terminal-API an einer anderen Maschine: Ruhewerte
    a5120 = _lib.k1520_create(0)
    assert not _lib.k1520_hd_mount(a5120, 0, b"/tmp/x.img", False) and _lib.k1520_hd_path(a5120, 0) == b""
    assert not _lib.k1520_hd_flush(a5120) and not _lib.k1520_hd_led(a5120, 0)
    assert _lib.k1520_term_count(a5120) == 0 and _lib.k1520_term_tty(a5120, 0) == -1
    assert _lib.k1520_term_mode(a5120, 0) == -1
    _lib.k1520_destroy(K1520Handle(a5120))


def test_prg710_variants_can_be_created_and_run():
    """`k1520_create_prg710` (AP-P1c): beide Varianten, Typ 1, laufen nach dem
    Netz-Ein einige Takte; `k1520_create(1)` baut die Variante 0; Variante 2 → NULL."""
    from app.core_binding.k1520 import _lib, K1520Handle

    for variante in (0, 1):
        handle = _lib.k1520_create_prg710(variante, None, None, None, None)
        assert handle, _lib.k1520_last_init_error()
        h = K1520Handle(handle)
        try:
            assert _lib.k1520_machine_type(h) == 1
            assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == (640, 288)
            _lib.k1520_power_on(h)
            assert _lib.k1520_run(h, 50_000) > 0
            assert _lib.k1520_drive_format_count(h, 0) > 0
            assert _lib.k1520_drive_format_count(h, 2) == 0
        finally:
            _lib.k1520_destroy(h)

    handle = _lib.k1520_create(1)
    assert handle, _lib.k1520_last_init_error()
    _lib.k1520_destroy(K1520Handle(handle))

    assert not _lib.k1520_create_prg710(2, None, None, None, None)
    assert "Variante" in _lib.k1520_last_init_error().decode()


def test_pc1715_can_be_created_and_run():
    """`k1520_create_pc1715` (AP-1b): Typ 3, beide Bildschirme (640x300 / 512x255, je mit Statuszeile), laufen
    einige Takte; `k1520_create(3)` baut die Vorgabe; Variante 1 (PC 1715W, seit AP-W3)
    baut 640x288 und lehnt den K7221 ab; unbekannte Werte → NULL mit Grund."""
    from app.core_binding.k1520 import _lib, K1520Handle

    for bild, groesse in ((0, (640, 300)), (1, (512, 255))):
        handle = _lib.k1520_create_pc1715(0, bild, 0, None, None, None, None)
        assert handle, _lib.k1520_last_init_error()
        h = K1520Handle(handle)
        try:
            assert _lib.k1520_machine_type(h) == 3
            assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == groesse
            _lib.k1520_power_on(h)
            assert _lib.k1520_run(h, 50_000) > 0
        finally:
            _lib.k1520_destroy(h)

    handle = _lib.k1520_create(3)
    assert handle, _lib.k1520_last_init_error()
    _lib.k1520_destroy(K1520Handle(handle))

    handle = _lib.k1520_create_pc1715(1, 0, 0, None, None, None, None)
    assert handle, _lib.k1520_last_init_error()
    h = K1520Handle(handle)
    try:
        assert _lib.k1520_machine_type(h) == 3
        assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == (640, 288)
        _lib.k1520_power_on(h)
        assert _lib.k1520_run(h, 50_000) > 0
    finally:
        _lib.k1520_destroy(h)
    assert not _lib.k1520_create_pc1715(1, 1, 0, None, None, None, None)
    assert "1715W" in _lib.k1520_last_init_error().decode()
    assert not _lib.k1520_create_pc1715(2, 0, 0, None, None, None, None)
    assert not _lib.k1520_create_pc1715(0, 2, 0, None, None, None, None)
    assert not _lib.k1520_create_pc1715(0, 0, 2, None, None, None, None)


def test_pc1715_ex_waehlt_rom_fassungen():
    """`k1520_create_pc1715_ex` (AP-6): ZG-Bestueckung und Tastatur-ROM waehlbar; mit 0/0 gleich der
    alten Funktion; unbekannte Werte → NULL mit Grund; der 1715W nimmt die Tastatur, ignoriert den ZG-Satz."""
    from app.core_binding.k1520 import _lib, K1520Handle

    for variante, zg_satz, zg_db6, tastatur in ((0, 0, 0, 0), (0, 1, 0, 0), (0, 2, 1, 1),
                                                (0, 0, 0, 1), (1, 0, 0, 1)):
        handle = _lib.k1520_create_pc1715_ex(variante, 0, zg_satz, zg_db6, tastatur,
                                             None, None, None, None)
        assert handle, _lib.k1520_last_init_error()
        h = K1520Handle(handle)
        try:
            assert _lib.k1520_machine_type(h) == 3
            _lib.k1520_power_on(h)
            assert _lib.k1520_run(h, 50_000) > 0
        finally:
            _lib.k1520_destroy(h)
    assert not _lib.k1520_create_pc1715_ex(0, 0, 3, 0, 0, None, None, None, None)
    assert "Zeichengenerator" in _lib.k1520_last_init_error().decode()
    assert not _lib.k1520_create_pc1715_ex(0, 0, 0, 0, 2, None, None, None, None)
    assert "Tastatur" in _lib.k1520_last_init_error().decode()
    assert not _lib.k1520_create_pc1715_ex(0, 0, 0, 2, 0, None, None, None, None)


def test_mc80_can_be_created_and_reports_its_type():
    """`k1520_create_mc80` (Entwurf 31, AP M2): MC80.30/.31 liefern eine Maschine vom Typ 6,
    die EGOS ab 0000H ausfuehrt; .33/.21/.22 und unbekannte Schluessel → NULL mit Grund."""
    from app.core_binding.k1520 import _lib, K1520Handle

    for variante, konfig in ((0, None), (0, b"spe=2")):
        handle = _lib.k1520_create_mc80(variante, konfig)
        assert handle, _lib.k1520_last_init_error()
        h = K1520Handle(handle)
        try:
            assert _lib.k1520_machine_type(h) == 6
            assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == (512, 256)
            assert _lib.k1520_mem_read(h, 0x0000) == 0xC3      # JP 0776H (RESET)
            assert _lib.k1520_mem_read(h, 0x2800) == 0xFF      # leere SPE-2-Fassung
            assert _lib.k1520_run(h, 100_000) > 0
        finally:
            _lib.k1520_destroy(h)

    handle = _lib.k1520_create(6)                               # Vorgabe = MC80.30
    assert handle, _lib.k1520_last_init_error()
    h = K1520Handle(handle)
    try:
        assert _lib.k1520_machine_type(h) == 6
    finally:
        _lib.k1520_destroy(h)

    for variante, konfig, grund in ((2, None, b"Variante"), (9, None, b"Variante"),
                                    (0, b"spe=3", b"spe"), (0, b"vis=1", b"vis"),
                                    (3, b"spe=1", b"MC80.2x")):
        assert not _lib.k1520_create_mc80(variante, konfig)
        assert grund in _lib.k1520_last_init_error()


def test_printer_sd1157_can_be_created_and_runs_its_rom():
    """`k1520_create_printer` (Entwurf 49, WP1): der SD 1157 liefert eine Maschine vom Typ 7 ohne Bild,
    das Original-ROM laeuft an; K6316 (noch nicht gebaut), unbekannte Typen und Schluessel → NULL mit Grund."""
    from app.core_binding.k1520 import _lib, K1520Handle, K1520Emulator

    for interface in (None, b"ifss", b"v24"):
        handle = _lib.k1520_create_printer(b"sd1157", interface, None)
        assert handle, _lib.k1520_last_init_error()
        h = K1520Handle(handle)
        try:
            assert _lib.k1520_machine_type(h) == 7
            assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == (0, 0)
            assert _lib.k1520_mem_read(h, 0x0000) == 0xED      # IM 2 (sy00)
            assert _lib.k1520_mem_read(h, 0x3400) == 0xFF      # ZG2 nicht bestueckt
            assert _lib.k1520_run(h, 200_000) > 0
            assert _lib.k1520_mem_read(h, 0x2C28 - 2) in range(256)   # RAM erreichbar
        finally:
            _lib.k1520_destroy(h)

    handle = _lib.k1520_create(7)                               # Vorgabe = SD 1157/264
    assert handle, _lib.k1520_last_init_error()
    _lib.k1520_destroy(K1520Handle(handle))

    h3 = _lib.k1520_create_printer(b"k6313", b"v24", b"dil=0x3")               # K6313 (WP8c): 5-1, 5-2 ON
    assert h3, _lib.k1520_last_init_error()
    try:
        h3 = K1520Handle(h3)
        assert _lib.k1520_machine_type(h3) == 7
        assert _lib.k1520_printer_switch_get(h3, 32) == 1 and _lib.k1520_printer_switch_get(h3, 33) == 1
        assert _lib.k1520_printer_switch_get(h3, 34) == 0
        assert _lib.k1520_printer_lamp(h3, 5) == 1               # POW
        assert _lib.k1520_printer_key(h3, 21, 1) == 1 and _lib.k1520_printer_key(h3, 11, 1) == 0
        assert _lib.k1520_run(h3, 200_000) > 0
    finally:
        _lib.k1520_destroy(h3)
    assert not _lib.k1520_create_printer(b"k6313", b"v24", b"betriebsart=endlos")   # K6316-Schluessel gilt nicht am K6313

    h11 = _lib.k1520_create_printer(b"k6311", b"v24", b"schalter_baud=0xBF,schalter_format=0x3F")   # K6311 (WP8e): Hardware nur aus dem ROM erschlossen [?]
    assert h11, _lib.k1520_last_init_error()
    try:
        h11 = K1520Handle(h11)
        assert _lib.k1520_machine_type(h11) == 7
        assert _lib.k1520_printer_lamp(h11, 5) == 1                                   # POW
        assert _lib.k1520_printer_lamp(h11, 3) == -1                                  # PE-Lampe: das ROM schreibt keine
        assert _lib.k1520_printer_key(h11, 21, 1) == 1 and _lib.k1520_printer_key(h11, 24, 1) == 1   # WP8f: Tasten ON LINE ... D105 A6
        assert _lib.k1520_printer_key(h11, 21, 0) == 1 and _lib.k1520_printer_key(h11, 25, 1) == 0
        # WP10: DIL-Schalter S1.1..S1.4 = 32..35, S2.1..S2.8 = 36..43 (Manual K6311/K6312 Abschn. 7.3), 1 = EIN = Bit 0
        assert _lib.k1520_printer_switch_get(h11, 44) == -1 and _lib.k1520_printer_switch(h11, 44, 1) == 0   # hinter S2.8 nichts
        assert _lib.k1520_printer_switch_get(h11, 33) == 0           # schalter_baud BFH: S1.2 (Bit 7) = 1 = AUS
        assert _lib.k1520_printer_switch_get(h11, 34) == 1           # S1.3 (Bit 6) = 0 = EIN -> 4800 Bd
        assert _lib.k1520_printer_switch_get(h11, 42) == 0           # schalter_format 3FH: S2.7 (Bit 1) AUS
        assert _lib.k1520_printer_switch(h11, 42, 1) == 1 and _lib.k1520_printer_switch_get(h11, 42) == 1
        assert _lib.k1520_printer_switch_get(h11, 3) == 1                             # Papier da (D104 A6 = 0)
        assert _lib.k1520_run(h11, 200_000) > 0
        for _ in range(100):                                                          # bis ON LINE (D105 A2): ~20 Mio. Takte
            _lib.k1520_run(h11, 300_000)
            if _lib.k1520_printer_lamp(h11, 0) == 1:
                break
        assert _lib.k1520_printer_lamp(h11, 0) == 1 and _lib.k1520_printer_lamp(h11, 1) == 0   # ON LINE an, ERR aus
    finally:
        _lib.k1520_destroy(h11)
    for if14 in (b"v24", b"ifss"):                              # K6314 (WP11): Breitversion des K6313, dieselben Schluessel wie das K6313
        h14 = _lib.k1520_create_printer(b"k6314", if14, b"dil=0x3,rom=k6314-43538008" if if14 == b"v24" else b"rom=k6314-43538008")
        assert h14, _lib.k1520_last_init_error()
        try:
            h14 = K1520Handle(h14)
            assert _lib.k1520_machine_type(h14) == 7
            assert _lib.k1520_printer_lamp(h14, 5) == 1               # POW
            assert _lib.k1520_printer_key(h14, 21, 1) == 1            # Tasten wie am K6313
            assert _lib.k1520_run(h14, 200_000) > 0
        finally:
            _lib.k1520_destroy(h14)
    assert not _lib.k1520_create_printer(b"k6314", b"v24", b"rom=k6313-33538013")    # ROM eines anderen Grundgeraets
    assert "k6314" in _lib.k1520_last_init_error().decode()
    assert not _lib.k1520_create_printer(b"k6313", b"ifss", b"rom=k6313-53538500")   # Abzug laeuft nur an V.24 (WP12)
    assert "k6313-33538013" in _lib.k1520_last_init_error().decode() and "53538500" in _lib.k1520_last_init_error().decode()
    assert not _lib.k1520_create_printer(b"k6312", b"v24", None)                      # K6312 gibt es nicht (kein Abzug)
    assert b"k6312" in _lib.k1520_last_init_error()

    h = _lib.k1520_create_printer(b"k6311", b"v24", b"dil=0x430")                    # WP10: K6311-Schalter (S2.1, S2.2, S2.7 EIN)
    assert h, _lib.k1520_last_init_error()
    _lib.k1520_destroy(K1520Handle(h))
    assert not _lib.k1520_create_printer(b"k6311", b"v24", b"dil=x")                   # keine Zahl
    assert not _lib.k1520_create_printer(b"k6311", b"v24", b"schalter_baud=300")      # > 255
    assert not _lib.k1520_create_printer(b"k6313", b"v24", b"schalter_baud=1")        # nur am K6311

    for modul in (b"ifss", b"v24"):                             # K6316: Schnittstellenmodul IFSS / V.24 (WP2a)
        h6 = _lib.k1520_create_printer(b"k6316", modul, b"betriebsart=schneiden,dil=0x8")
        assert h6, _lib.k1520_last_init_error()
        try:
            h6 = K1520Handle(h6)
            assert _lib.k1520_machine_type(h6) == 7
            assert _lib.k1520_printer_switch_get(h6, 5) == 1    # SW_BETRIEBSART: Schneiden
            assert _lib.k1520_printer_switch_get(h6, 16 + 3) == 1   # SW_DIL_BASIS + (S14 - S11)
            assert _lib.k1520_printer_switch_get(h6, 16) == 0
            assert _lib.k1520_printer_lamp(h6, 4) == 1          # H4 BEREIT
            assert _lib.k1520_run(h6, 200_000) > 0
            # Vorsteckbeleg (hardware.md §11): Bahn 1 des Blatts gibt es erst nach dem ersten Einlegen
            c = ctypes
            w, hh = c.c_int(), c.c_int()
            assert _lib.k1520_printer_sheet_size(h6, 1, c.byref(w), c.byref(hh)) == 0
            assert _lib.k1520_printer_sheet_version(h6, 1) == 0
            assert _lib.k1520_printer_beleg_insert(h6, 0, 148) == 0          # unsinniges Mass
            assert _lib.k1520_printer_beleg_insert(h6, 210, 148) == 1
            assert _lib.k1520_printer_beleg_insert(h6, 210, 148) == 0        # es liegt schon einer im Schacht
            ein, u, lg, bp, xl, dy = (c.c_int() for _ in range(6))
            assert _lib.k1520_printer_beleg_state(h6, *(c.byref(v) for v in (ein, u, lg, bp, xl, dy))) == 1
            assert (ein.value, lg.value, bp.value) == (1, 893, 1748) and 0 < u.value < 36 and dy.value == -1
            assert _lib.k1520_printer_switch_get(h6, 6) == 1 and _lib.k1520_printer_switch_get(h6, 7) == 0   # FSO an, FSU aus
            assert _lib.k1520_printer_sheet_size(h6, 1, c.byref(w), c.byref(hh)) == 1
            assert (w.value, hh.value) == (1748, 2 * 893)
            v1 = _lib.k1520_printer_sheet_version(h6, 1)
            assert _lib.k1520_printer_beleg_remove(h6) == 1
            assert _lib.k1520_printer_switch_get(h6, 6) == 0
            assert _lib.k1520_printer_beleg_state(h6, c.byref(ein), None, None, None, None, None) == 1 and ein.value == 0
            assert _lib.k1520_printer_sheet_size(h6, 1, c.byref(w), c.byref(hh)) == 1   # das Blatt bleibt
            assert _lib.k1520_printer_beleg_insert(h6, 100, 100) == 1
            assert _lib.k1520_printer_sheet_version(h6, 1) > v1                          # waechst ueber den Wechsel hinweg
        finally:
            _lib.k1520_destroy(h6)

    for geraet, interface, konfig, grund in ((b"k6316", b"ifss", b"rom=original", b"unbekannt"), (b"k9999", b"v24", None, b"geraet"),
                                             (b"sd1157", b"x", None, b"interface"), (b"sd1157", b"v24", b"schnittstelle=x", b"schnittstelle"),
                                             (b"sd1157", b"v24", b"vis=1", b"vis")):
        assert not _lib.k1520_create_printer(geraet, interface, konfig)
        assert grund in _lib.k1520_last_init_error()

    emu = K1520Emulator(machine="printer", geraet="sd1157", interface="ifss")
    try:
        assert emu.machine == "printer"
    finally:
        del emu


def test_printer_sheet_keys_lamps_and_switches_through_the_c_api():
    """`k1520_printer_*` (Entwurf 49, WP3): der SD 1157 druckt seinen Selbsttest auf ein Blatt im Kern, das die
    GUI zeilenweise liest; Tasten/Schalter/Lampen gehen ueber dieselbe Schnittstelle.  Andere Maschinen: 0 / -1."""
    from app.core_binding.k1520 import _lib, K1520Handle

    c = ctypes
    SW_ONLINE, SW_KOPF, SW_LPI6, SW_PAPIER = 0, 1, 2, 3
    KEY_PV1, KEY_TEST = 1, 3
    LAMP_ONLINE, LAMP_FEHLER = 0, 1

    handle = _lib.k1520_create_printer(b"sd1157", b"ifss", None)
    assert handle, _lib.k1520_last_init_error()
    h = K1520Handle(handle)
    try:
        # Raster und Blattgroesse vor dem Druck
        xz, yz, bahnen = c.c_int(), c.c_int(), c.c_int()
        assert _lib.k1520_printer_geometry(h, c.byref(xz), c.byref(yz), c.byref(bahnen)) == 1
        assert (xz.value, yz.value, bahnen.value) == (200, 144, 1)
        pb, ph, pt = c.c_int(), c.c_int(), c.c_int()
        assert _lib.k1520_printer_dot(h, c.byref(pb), c.byref(ph), c.byref(pt)) == 1
        assert (pb.value, ph.value, pt.value) == (2, 1, 2)          # SD 1157: 2 Pixel x 1 Zeile, Nadeln 1/72"
        breite, hoehe = c.c_int(), c.c_int()
        assert _lib.k1520_printer_sheet_size(h, 0, c.byref(breite), c.byref(hoehe)) == 1
        assert breite.value == 3000
        assert _lib.k1520_printer_sheet_size(h, 1, c.byref(breite), c.byref(hoehe)) == 0     # Einbahndrucker
        assert _lib.k1520_printer_beleg_insert(h, 210, 148) == 0                              # Vorsteckbeleg gibt es nur am K6316
        assert _lib.k1520_printer_beleg_remove(h) == 0
        assert _lib.k1520_printer_beleg_state(h, None, None, None, None, None, None) == 0
        v0 = _lib.k1520_printer_sheet_version(h, 0)

        # Schalter und Lampen
        assert _lib.k1520_printer_switch_get(h, SW_ONLINE) == 1
        assert _lib.k1520_printer_switch_get(h, SW_LPI6) == 1
        assert _lib.k1520_printer_switch_get(h, SW_PAPIER) == 1
        assert _lib.k1520_printer_switch_get(h, SW_KOPF) == 0
        assert _lib.k1520_printer_switch_get(h, 99) == -1
        assert _lib.k1520_printer_lamp(h, 99) == -1
        assert _lib.k1520_printer_switch(h, 99, 1) == 0
        assert _lib.k1520_printer_key(h, 99, 1) == 0

        # offline einschalten, Grundstellung abwarten, TEST druecken
        assert _lib.k1520_printer_switch(h, SW_ONLINE, 0) == 1
        assert _lib.k1520_printer_switch_get(h, SW_ONLINE) == 0
        for _ in range(250):
            _lib.k1520_run(h, 20000)
        assert _lib.k1520_printer_lamp(h, LAMP_ONLINE) == 0          # offline gestartet
        assert _lib.k1520_printer_lamp(h, LAMP_FEHLER) == 0
        assert _lib.k1520_printer_key(h, KEY_TEST, 1) == 1
        for _ in range(500):
            _lib.k1520_run(h, 20000)
        x, y, lauf = c.c_int(), c.c_int(), c.c_int()
        assert _lib.k1520_printer_head(h, c.byref(x), c.byref(y), c.byref(lauf)) == 1
        assert y.value >= 36

        assert _lib.k1520_printer_sheet_version(h, 0) > v0
        assert _lib.k1520_printer_sheet_size(h, 0, c.byref(breite), c.byref(hoehe)) == 1
        assert hoehe.value >= 60 + 17
        zb = (breite.value + 7) // 8
        # Zeile 62 (Nadel 2 der ersten Textzeile bei y0 = 36 + 8 * 3 = 60): das 'S' von SERIENDRUCKER beginnt bei Takt 80
        # = Pixel 160 und hat in Spalte 0 die Nadeln 2, 3 und 6 (Glyphe 26H low-aktiv, hardware.md §3).
        puffer = (c.c_uint8 * (zb * 18))()
        n = _lib.k1520_printer_sheet_rows(h, 0, 60, 18, c.cast(puffer, c.c_void_p), zb * 18)
        assert n == 18
        def punkt(px, zeile):
            return bool(puffer[(zeile - 60) * zb + px // 8] & (0x80 >> (px % 8)))
        assert punkt(160, 62) and punkt(161, 62)                  # Nadel 2
        assert punkt(160, 64) and punkt(160, 70)                  # Nadel 3, Nadel 6
        assert not punkt(160, 60) and not punkt(160, 66)          # Nadel 1 und 4 nicht
        assert not punkt(158, 62) and not punkt(0, 62)
        # Puffer zu klein / Bereich hinter dem Blatt
        assert _lib.k1520_printer_sheet_rows(h, 0, 60, 18, c.cast(puffer, c.c_void_p), zb * 2) == 2
        assert _lib.k1520_printer_sheet_rows(h, 0, hoehe.value + 5, 3, c.cast(puffer, c.c_void_p), zb * 18) == 0

        # Blatt leeren: Version steigt, Hoehe faellt auf den Papierstand zurueck
        v1 = _lib.k1520_printer_sheet_version(h, 0)
        assert _lib.k1520_printer_sheet_clear(h) == 1
        assert _lib.k1520_printer_sheet_version(h, 0) > v1
        assert _lib.k1520_printer_key(h, KEY_TEST, 0) == 1
    finally:
        _lib.k1520_destroy(h)

    # kein Drucker: 0 bzw. -1, kein Absturz
    m = _lib.k1520_create_mc80(0, None)
    assert m, _lib.k1520_last_init_error()
    hm = K1520Handle(m)
    try:
        assert _lib.k1520_printer_geometry(hm, None, None, None) == 0
        assert _lib.k1520_printer_dot(hm, None, None, None) == 0
        assert _lib.k1520_printer_sheet_size(hm, 0, None, None) == 0
        assert _lib.k1520_printer_sheet_version(hm, 0) == 0
        assert _lib.k1520_printer_sheet_clear(hm) == 0
        assert _lib.k1520_printer_beleg_insert(hm, 210, 148) == 0
        assert _lib.k1520_printer_head(hm, None, None, None) == 0
        assert _lib.k1520_printer_key(hm, KEY_PV1, 1) == 0
        assert _lib.k1520_printer_switch(hm, SW_ONLINE, 1) == 0
        assert _lib.k1520_printer_switch_get(hm, SW_ONLINE) == -1
        assert _lib.k1520_printer_lamp(hm, LAMP_ONLINE) == -1
    finally:
        _lib.k1520_destroy(hm)


def test_mc80_2x_through_the_c_abi():
    """AP M11: MC80.21/.22 (`k1520_create_mc80(3|4)`) — Typ 6, Bild 528 × 256 aus der
    Displaylogik, `k1520_screen_char` = Zeichen der DPL (8 × 32), Menue des Betriebssystems;
    Kassette = Laufwerk 0 der eingebauten MBI ohne `k1520_tape_install`."""
    from app.core_binding.k1520 import _lib, K1520Handle

    for variante in (3, 4):
        handle = _lib.k1520_create_mc80(variante, None)
        assert handle, _lib.k1520_last_init_error()
        h = K1520Handle(handle)
        try:
            assert _lib.k1520_machine_type(h) == 6
            assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == (528, 256)
            assert _lib.k1520_mem_read(h, 0x0000) == 0x31          # LD SP,1000H (ROM ver2)
            for _ in range(40):
                _lib.k1520_run(h, 500_000)
            zeile = bytes(_lib.k1520_screen_char(h, c, 2) for c in range(32)).decode().rstrip()
            assert zeile == "0600  BAND"
            assert _lib.k1520_tape_installed(h)
            assert _lib.k1520_tape_new(h, 0)
            assert not _lib.k1520_tape_new(h, 1)                 # nur ein Laufwerk
            assert b"Laufwerk 1" in _lib.k1520_tape_error(h)
        finally:
            _lib.k1520_destroy(h)


def test_mc80_screen_and_keyboard_through_the_c_abi():
    """AP M3: Bitmap-Bild ueber `k1520_framebuffer` (512 × 256, 00H/FFH), Text ueber
    `k1520_screen_char` (Mustervergleich gegen den EGOS-Zeichengenerator), Tasten ueber
    `k1520_key_press` (ASCII/Qt) an die Tastatur an SIO A."""
    import ctypes
    from app.core_binding.k1520 import _lib, K1520Handle

    handle = _lib.k1520_create_mc80(0, None)
    assert handle, _lib.k1520_last_init_error()
    h = K1520Handle(handle)

    def zeile(row):
        return bytes(_lib.k1520_screen_char(h, c, row) for c in range(80)).rstrip(b" ")

    def fahre(takte):
        for _ in range(takte // 50_000):
            _lib.k1520_run(h, 50_000)

    try:
        fahre(4_000_000)                       # EGOS bis zur Kommandoschleife
        assert zeile(24) == b">"
        assert zeile(23) == b"OK"
        fb = ctypes.cast(_lib.k1520_framebuffer(h), ctypes.POINTER(ctypes.c_uint8))
        werte = {fb[i] for i in range(512 * 256)}
        assert werte == {0x00, 0xFF}
        for k in b"init":                      # Tastenkappe ohne Umschalter
            _lib.k1520_key_press(h, k - 0x20, False, False)   # Qt-Code = Grossbuchstabe
            _lib.k1520_key_release(h, k - 0x20)
        fahre(400_000)
        assert zeile(24) == b">INIT"
    finally:
        _lib.k1520_destroy(h)


def test_k8915_can_be_created_and_reports_its_type():
    """`k1520_create(K1520_MACHINE_K8915)` liefert seit AP-E4b eine Maschine;
    `k1520_machine_type` meldet 2, die Anzeigen haben ihren Ruhezustand."""
    from app.core_binding.k1520 import _lib, K1520Handle

    handle = _lib.k1520_create(2)
    assert handle, _lib.k1520_last_init_error()
    h = K1520Handle(handle)
    try:
        assert _lib.k1520_machine_type(h) == 2
        assert (_lib.k1520_fb_width(h), _lib.k1520_fb_height(h)) == (640, 288)
        _lib.k1520_power_on(h)
        assert _lib.k1520_panel_lamps(h) == 0xFF, "Latch 61H nach /RESET: alles dunkel"
        assert _lib.k1520_bell_count(h) == 0
        assert _lib.k1520_run(h, 100_000) > 0
        # Vorgabebestueckung des Geraets: 2 × K5601, Platz 2/3 leer.
        assert _lib.k1520_drive_format_count(h, 0) > 0
        assert _lib.k1520_drive_format_count(h, 2) == 0
    finally:
        _lib.k1520_destroy(h)

    # Bestueckung ueber create_configured, wie beim A5120.
    handle = _lib.k1520_create_configured(2, b"K5601", b"K5600.20", None, None)
    assert handle, _lib.k1520_last_init_error()
    h = K1520Handle(handle)
    try:
        assert _lib.k1520_machine_type(h) == 2
        assert _lib.k1520_drive_format_count(h, 1) > 0
    finally:
        _lib.k1520_destroy(h)


def test_nmi_button_restarts_the_k8915_self_test_and_does_nothing_on_the_a5120():
    """`k1520_nmi` (AP-UI1): am K8915 setzt die NMI-Flanke das ROM auf 0066H —
    `OUT (61H),FFH`, dann Selbsttest von vorn; die Lampen gehen aus.  Am A5120 hat
    die Funktion keine Wirkung (kein NMI-Taster) — der Lauf geht einfach weiter."""
    from app.core_binding.k1520 import _lib, K1520Handle

    handle = _lib.k1520_create(2)
    assert handle, _lib.k1520_last_init_error()
    h = K1520Handle(handle)
    try:
        _lib.k1520_power_on(h)
        _lib.k1520_run(h, 1_000_000)
        # Die volle Wirkung (Selbsttest von vorn, „DIAGNOSTIC") prueft
        # K8915Boot.NmiImRomStartetDenSelbsttestNeu; hier geht es um die ABI.
        _lib.k1520_nmi(h)
        _lib.k1520_run(h, 200)
        assert _lib.k1520_panel_lamps(h) == 0xFF, "0066H: OUT (61H),FFH"
    finally:
        _lib.k1520_destroy(h)

    handle = _lib.k1520_create(0)
    assert handle
    h = K1520Handle(handle)
    try:
        _lib.k1520_power_on(h)
        _lib.k1520_nmi(h)
        assert _lib.k1520_run(h, 50_000) > 0
        assert _lib.k1520_panel_lamps(h) == 0
    finally:
        _lib.k1520_destroy(h)


def test_a5120_answers_the_machine_neutral_indicators(booted):
    """Die angehaengten Anzeigefunktionen aendern am A5120 nichts: Typ 0, kein
    Anzeigefeld, kein Summerzaehler; `k1520_screen_char` liest dasselbe Bild wie
    der bisherige Weg ueber den Bus (F800H) — sobald das Bild steht (vorher kann
    der Bus bei F800H etwas anderes zeigen als die Karte)."""
    from app.core_binding.k1520 import _lib

    emulator = booted
    h = emulator._handle
    assert _lib.k1520_machine_type(h) == 0
    assert _lib.k1520_panel_lamps(h) == 0
    assert _lib.k1520_bell_count(h) == 0
    for r in range(24):
        for c in range(80):
            assert _lib.k1520_screen_char(h, c, r) == emulator.mem_read(0xF800 + r * 80 + c)
    for c, r in ((-1, 0), (80, 0), (0, 24), (0, -1)):
        assert _lib.k1520_screen_char(h, c, r) == 0


def test_framebuffer_geometry_matches_pointer_size(emulator):
    """`k1520_fb_width/height` und der Zeigerinhalt passen zusammen.

    Der Framebuffer des K7024 ist monochrom: EIN Byte Helligkeit je Pixel
    (640x288 = 184320 Byte).  Die GUI verlaesst sich auf genau diese Geometrie
    (`app/ui/screen_widget.FB_WIDTH/FB_HEIGHT`).
    """
    from app.core_binding.k1520 import _lib

    handle = emulator._handle
    width = _lib.k1520_fb_width(handle)
    height = _lib.k1520_fb_height(handle)
    assert (width, height) == (640, 288), f"unerwartete Bildgröße {width}x{height}"

    ptr = _lib.k1520_framebuffer(handle)
    assert ptr, "k1520_framebuffer lieferte einen Nullzeiger"
    # Letztes Byte lesbar → der Puffer ist wirklich width*height gross.
    ctypes.cast(ptr, ctypes.POINTER(ctypes.c_uint8))[width * height - 1]


def test_missing_disk_file_raises_before_reaching_the_core(emulator):
    """Der Wrapper prueft den Pfad selbst — die C-API sieht ihn gar nicht."""
    with pytest.raises(FileNotFoundError):
        emulator.mount_disk(0, "/gibt/es/nicht.img", "cpa780", False)


def test_error_string_is_set_after_a_failed_mount(emulator, temp_disk):
    """Fehlerpfad: `k1520_last_error` liefert nach einem Fehlschlag Text."""
    path = temp_disk("cpa_cpa780_k5601_clock.img")
    assert not emulator.mount_disk(0, path, "kein_echtes_format", False)
    message = emulator.last_error()
    assert message, "nach fehlgeschlagenem Mount ist last_error leer"
    assert len(message) > 5


def test_mem_read_write_roundtrip(emulator):
    """Speicherzugriff ueber die C-API (RAM, nicht ROM-Bereich)."""
    emulator.power_on()
    emulator.mem_write(0x6000, 0xA5)
    assert emulator.mem_read(0x6000) == 0xA5
    emulator.mem_write(0x6000, 0x5A)
    assert emulator.mem_read(0x6000) == 0x5A


def test_mem_load_schreibt_eine_datei_in_den_speicher(emulator, tmp_path):
    """k1520_mem_load: Bytezahl als Ergebnis, negative Fehlercodes."""
    emulator.power_on()
    datei = tmp_path / "abzug.bin"
    datei.write_bytes(bytes([0x11, 0x22, 0x33, 0x44]))
    assert emulator.mem_load(0x6000, datei) == 4
    assert [emulator.mem_read(0x6000 + i) for i in range(4)] == [0x11, 0x22, 0x33, 0x44]
    with pytest.raises(OSError):
        emulator.mem_load(0x6000, tmp_path / "gibt_es_nicht.bin")
    datei.write_bytes(bytes(16))
    with pytest.raises(OSError):
        emulator.mem_load(0xFFF8, datei)       # passt nicht unter 10000H


@pytest.mark.parametrize("drive", [0, 1, 2])
def test_format_catalogue_is_reachable_per_drive(emulator, drive):
    """Der Formatkatalog (data/formats.yaml) kommt ueber die C-API an."""
    formats = emulator.drive_formats(drive)
    assert formats, f"Laufwerk {drive} meldet keine Formate"
    assert emulator.drive_default_format(drive) in formats
    # Jedes gemeldete Format hat eine Beschreibung.
    for name in formats:
        assert emulator.format_description(name)


def test_format_display_fields_and_resolve(emulator):
    """title/capacity/resolve sind erreichbar (Inhalt fuellt Entwurf 47 Schritt 5)."""
    name = emulator.drive_formats(0)[0]
    assert isinstance(emulator.format_title(name), str)
    assert isinstance(emulator.format_capacity(name), str)
    assert emulator.format_resolve(name) == name
    assert emulator.format_resolve("gibt_es_nicht") == ""
    assert emulator.format_title("gibt_es_nicht") == ""


def test_formats_source_points_at_a_real_file(emulator):
    source = emulator.formats_source()
    assert source, "formats_source ist leer — Katalog nicht geladen"
    assert "formats.yaml" in source


# ─── Strukturen und Aufzaehlungen der seriellen Schnittstellen (Entwurf 19 §8) ──

_C_TYP = {
    "uint8_t": ctypes.c_uint8, "uint16_t": ctypes.c_uint16, "uint32_t": ctypes.c_uint32,
    "uint64_t": ctypes.c_uint64, "int": ctypes.c_int, "bool": ctypes.c_bool,
}


def _header_text() -> str:
    text = HEADER.read_text(encoding="utf-8")
    return re.sub(r"/\*.*?\*/", " ", text, flags=re.S)


def _c_feldtyp(typ: str, dims: list):
    t = _C_TYP[typ] if typ != "char" else ctypes.c_char
    for d in reversed(dims):
        t = t * int(d)
    return t


def test_serial_structs_match_the_header_field_by_field():
    """Name, Typ und Feldgroesse jedes Feldes der `K1520Ser*`-Strukturen stimmen mit der
    ctypes-Seite ueberein — gleiche Felderfolge heisst gleiches Layout.  Ein fehlendes
    oder verschobenes Feld braeche sonst still (falsche Werte statt eines Fehlers)."""
    from app.core_binding import k1520 as B
    text = _header_text()
    gefunden = 0
    for m in re.finditer(r"typedef struct \{([^{}]*)\}\s*(K1520Ser(?:Info|Konfig|Status))\s*;", text, flags=re.S):
        koerper, name = m.groups()
        py = getattr(B, name)
        soll = []
        for decl in koerper.split(";"):
            decl = decl.strip()
            if not decl:
                continue
            typ, rest = decl.split(None, 1)
            for feld in rest.split(","):
                fm = re.fullmatch(r"\s*(\w+)((?:\[\d+\])*)\s*", feld)
                assert fm, (name, decl)
                soll.append((fm.group(1), _c_feldtyp(typ, re.findall(r"\[(\d+)\]", fm.group(2)))))
        ist = [(n, t) for n, t in py._fields_]
        assert [n for n, _ in soll] == [n for n, _ in ist], name
        for (n, ts), (_, ti) in zip(soll, ist):
            assert ctypes.sizeof(ts) == ctypes.sizeof(ti), (name, n)
        gefunden += 1
    assert gefunden == 3


def test_serial_enum_values_match_the_binding():
    from app.core_binding import k1520 as B
    text = _header_text()
    werte = {}
    for m in re.finditer(r"typedef enum \{([^{}]*)\}\s*(K1520Ser(?:Betriebsart|Rolle|Zustand)|K1520HostArt)\s*;", text, flags=re.S):
        n = 0
        for eintrag in m.group(1).split(","):
            eintrag = eintrag.strip()
            if not eintrag:
                continue
            k, _, v = eintrag.partition("=")
            n = int(v) if v.strip() else n
            werte[k.strip()] = n
            n += 1
    assert len(werte) == 4 + 2 + 5 + 4   # Betriebsart seit 2026-12-21 mit RAW
    for k, v in werte.items():
        pyname = k.replace("K1520_", "", 1)
        assert getattr(B, pyname) == v, k

# ─── A5120.16: Erweiterungsmodul (S5) ────────────────────────────────────────

def test_em_state_struct_matches_the_c_layout():
    """`K1520EmState` in ctypes hat genau den Aufbau des C-Headers.

    Eine vergessene oder verschobene Komponente fiele sonst erst in der
    Oberflaeche auf — als falsche Registerwerte, nicht als Fehler.
    """
    from app.core_binding.k1520 import _lib, K1520EmState
    assert ctypes.sizeof(K1520EmState) == _lib.k1520_em_state_size()


def test_machine_without_em_reports_nothing(emulator):
    assert emulator.em_variant() == ""
    assert emulator.em_leds() == (False, False)
    assert not emulator.em_mode16()
    assert emulator.em_state() is None


def test_unknown_em_name_is_refused():
    from app.core_binding.k1520 import _lib
    h = _lib.k1520_create_with_em(0, None, None, None, None, b"em999")
    assert not h
    assert b"em999" in _lib.k1520_last_init_error()


@pytest.mark.parametrize("variant,model", [("em256", 1), ("em064", 2), ("em1024", 1)])
def test_machine_with_em_after_power_on(variant, model):
    """Netz-Ein: 8-Bit-Mode (V2 an), RAMEN aus (V1 aus), U8001 im RESET16."""
    from app.core_binding.k1520 import K1520Emulator
    emu = K1520Emulator(em=variant)
    try:
        emu.power_on()
        assert emu.em_variant() == variant
        assert emu.em_leds() == (False, True)
        assert not emu.em_mode16()
        st = emu.em_state()
        assert st is not None
        assert st.model == model
        assert st.mode8 and st.reset16 and st.in_reset
        assert st.a33 == 0 and st.seg_mode == 0
        # Ein kurzer Lauf aendert daran nichts (das Boot-ROM fasst das EM nicht an).
        emu.run(20000)
        assert emu.em_leds()[1]
    finally:
        del emu


def test_em1024_mapper_option():
    """EM1024 mit Mapper (Entwurf 52): Option ueber den EM-Namen, k1520_em_variant bleibt "em1024"."""
    from app.core_binding.k1520 import K1520Emulator
    for name, mapper in (("em1024", False), ("em1024+mapper", True), ("em1024+mapper+4m", True)):
        emu = K1520Emulator(em=name)
        try:
            emu.power_on()
            assert emu.em_variant() == "em1024"
            assert emu.em_mapper() is mapper
        finally:
            del emu


def test_em_zufall_konfiguration():
    """Zufaelliger Einschaltzustand des EM: Zahl im Konfigurationstext, vom Kern angenommen; Unsinn abgelehnt."""
    from app.core_binding.k1520 import K1520Emulator, a5120_konfig_text
    assert a5120_konfig_text({"em": "em1024+mapper", "em_zufall": 7}) == "em=em1024+mapper;em_zufall=7"
    for falsch in ("x", -1, "", 1 << 32):
        with pytest.raises(ValueError):
            a5120_konfig_text({"em_zufall": falsch})
    assert a5120_konfig_text({"em_mhz": 8}) == "em_mhz=8"
    with pytest.raises(ValueError):
        a5120_konfig_text({"em_mhz": 0})
    emu = K1520Emulator(konfig={"em": "em1024+mapper", "em_zufall": 7, "em_mhz": 8})
    try:
        emu.power_on()
        assert emu.em_mapper() is True
        emu.run(20000)
    finally:
        del emu
