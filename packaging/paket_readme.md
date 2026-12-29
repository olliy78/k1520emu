# K1520-Emulator

Emulator für Rechner am **K1520-Bus**.  Enthalten ist der Bürocomputer
**robotron A5120** mit seinen Steckkarten (ZRE/K2526, OPS/K3526, ABS/K7024,
ASS/K8025, AFS/K5122); er bootet die Originalsysteme CP/A, SCPX 1526 und UDOS
von echten Diskettenabbildern.  Als zweite Maschine ist der **robotron K8915**
(Version 3, 5¼″) dabei — ein eigenes Programm (`k8915emu`, Startmenü
„K8915 Emulator") mit eigener Konfiguration in derselben Installation.  Eine
K8915-Systemdiskette liegt nicht bei; eine eigene (SCPX 8915) wird wie beim
A5120 eingelegt und mit RETURN an der Coldstart-Meldung geladen.
Dritter im Bunde ist das Programmiergerät **PRG 710 / 710-1** (`prg710emu`,
Startmenü „PRG710 Emulator"; die Variante wählt man in den Einstellungen unter
„Modell"), ebenfalls mit eigener Konfiguration.  Je Modell liegen eine UDOS- und eine
SCPX-Systemdiskette bei (`prg710_*` bzw. `prg710-1_*` im Diskettenordner); der
Emulator startet ohne eingelegte Diskette, man wählt eine im Laufwerkskasten.
Vierter ist der Personalcomputer **PC 1715** (`pc1715emu`, Startmenü „PC1715 Emulator";
die Bildschirmvariante K7222/K7221 oder den **PC 1715W** wählt man unter „Modell").
Beigelegt sind SCP 1715 (V0006 und V0007), CP/A 1715, UDOS1715 und SCP 3.0 für den
1715W (`pc1715_*`, `pc1715w_*`, `udos1715_*` im Diskettenordner).
Fünfter ist der Arbeitsplatzcomputer **P8000** (`p8000emu`, Startmenü „P8000 Emulator";
unter „Einstellungen ▸ Allgemein" wählen Sie die Rechnerausstattung — Vollgerät mit 16-Bit-Teil
und Winchester, ohne Winchester oder nur der 8-Bit-Teil — und die Betriebsart: „Computer mit
Terminal" oder „nur Terminal"). „Nur Terminal" ist der Arbeitsplatz ohne Rechner, der sich über
die serielle Leitung („Maschine ▸ Verbindung zum Rechner…") mit einem laufenden `p8000emu`
verbindet (Mehrplatzbetrieb; weitere Plätze mit `p8000emu --mode terminal --instance NAME`).
Im Beispielordner liegen **WEGA 3.0 und WEGA 3.1** (`p8000_wega30/`, `p8000_wega31/`): je eine
fertig installierte Platte (`*.img.gz` — im Plattenkasten über „Anschließen…" einbinden), die
UDOS-Startdiskette und für WEGA 3.0 der ganze Installationssatz; die `README.md` im Ordner sagt,
wie man davon startet. Eine leere Platte legen Sie über „Neue Platte…" an.
Sechster ist der Mikrorechner **MC80** des VEB Elektronik Gera (`mc80emu`, Startmenü
„MC80 Emulator"; Modell MC80.30, MC80.21 oder MC80.22 unter „Einstellungen ▸ Allgemein"). Er hat keine
Diskettenlaufwerke: EGOS (MC80.30) bzw. BSYS (MC80.21/.22) meldet sich nach dem Einschalten,
Programme kommen über die fest eingebaute Kassette oder bei der MC80.30 über „Maschine ▸
Speicherabzug laden…" (nach `INIT`) in den Arbeitsspeicher.

Im `a5120emu` wählen Sie unter „Einstellungen ▸ Allgemein" das **Modell** A5120, A5130 oder K8924 —
es setzt nur Vorgaben für die Einzeloptionen (Speicher, Bildschirmkarte, Tastatur, Lade-ROM,
Kassette, Erweiterungsmodul), die sich auch einzeln ändern lassen.

### K8915: eine eigene Bootdiskette

1. `k8915emu` starten, im Kasten „Laufwerke" bei A: **Mount** (oder *Datei ▸
   Diskette einlegen ▸ Laufwerk A:*) und die `.hfe`/`.dmk`/`.img` Ihrer
   SCPX-8915-Systemdiskette wählen — am besten eine **Kopie** im
   Diskettenordner, denn der Emulator schreibt Änderungen in die eingelegte Datei
   zurück.
2. *Maschine ▸ Rückstellen*; an der Meldung `* Coldstart * Disk on A: ready ? -->
   <ENTER>` mit RETURN laden, bis `A>`.
3. **Neue Bootdiskette selbst machen:** Knopf *Leere Diskette* für B:, unter SCPX
   `format` (Verfahren 24, Laufwerk B), dann `disgen` (Systemspuren von A: lesen,
   auf B: schreiben). Die Schritt-für-Schritt-Anleitung steht im Handbuch
   (*Hilfe*, Abschnitt „Bootdiskette mit DISGEN erstellen"). Mit dem
   k1520DiskTool geht es ebenso von außen: `k1520disktool-cli create neu.hfe
   --fs scpx8915_ds80_5x1024_boot --boot boot.bin` (das Bootabbild `boot.bin` sichert man vorher mit `boot-get`
   aus einer vorhandenen Systemdiskette; Näheres: Handbuch des DiskTool).

## Installieren

```sh
./install.sh
```

> **Windows:** dieses Archiv ist nur der Rohstoff des Installationsprogramms.
> Zum Installieren nehmen Sie `K1520emu-<Fassung>-win-x64-setup.exe` vom
> Release — der Assistent fragt nach Ziel und Diskettenordner und richtet alles
> selbst ein.

Der Installer **fragt, wohin** (Vorschlag: `~/K1520emu`), richtet dort eine
**eigene** Python-Laufzeitumgebung mit Qt ein und trägt den Emulator ins
Startmenü ein.  Es muss ein **eigener, neuer Ordner** sein: das Entfernen löscht
ihn später vollständig, und deshalb lehnt der Installer ein bereits belegtes
Verzeichnis (und erst recht das Heimatverzeichnis) ab.

* **Keine Administratorrechte nötig** — es wird ausschließlich ins
  Benutzerverzeichnis geschrieben, das System bleibt unberührt.
* **Internet nur bei der Installation**: einmalig werden ~120 MB geladen
  (Python und Qt sind bewusst nicht im Paket, das hielte es klein).  Danach
  läuft der Emulator ohne Netz.
* Platzbedarf nach der Installation: **~160 MB**.  Der Installer wirft dafür
  alles weg, was der Emulator nie lädt (QML/Quick, Qt-Entwicklungswerkzeuge,
  CPythons Testsuite …) und prüft anschließend nach, dass die Oberfläche noch
  aufbaut.  `--no-slim` behält alles (~400 MB).

Weitere Möglichkeiten:

```sh
./install.sh --prefix ~/programme/K1520emu   # ohne Rückfrage dorthin
./install.sh -y                              # ohne Rückfrage in den Vorschlag
./install.sh --shortcut                      # Startmenü-Einträge ohne Rückfrage anlegen
./install.sh --no-shortcut                   # ohne Startmenü-Einträge
./install.sh --help                          # alle Optionen
```

**Startmenü-Einträge.** Der Installer fragt, ob zusätzlich zu den Programmen `.desktop`-Dateien
(in `~/.local/share/applications`) und Starter in `~/.local/bin` angelegt werden, damit die Programme
wie unter Windows im Anwendungsmenü auftauchen.  Bereits vorhandene Einträge einer früheren Fassung
werden ersetzt.  Ohne Terminal und mit `-y` gilt „ja".

**Update.** Derselbe Aufruf über eine vorhandene Installation: die alte Fassung wird beiseite gelegt
(`*.alt`) und erst nach dem bestandenen Rauchtest gelöscht.  Scheitert die Installation oder brechen Sie
ab, wird die vorherige Fassung wiederhergestellt; Startmenü-Einträge entstehen erst nach dem Rauchtest.

**Entfernen.** `<Ziel>/uninstall.sh` (auch im Startmenü als „K1520emu deinstallieren") löscht die
Startmenü-Einträge und Starter dieser Installation und fragt, ob der Programmordner gelöscht werden soll.
`-y` fragt nicht, `--keep-folder` behält den Ordner, `--purge` löscht zusätzlich Disketten und Konfiguration.
`./install.sh --uninstall` ruft dasselbe Skript.

## Starten

Über das Startmenü („A5120 Emulator", „K8915 Emulator", „PRG710 Emulator", „PC1715 Emulator", „P8000 Emulator" bzw. „P8000 Terminal", „MC80 Emulator") oder auf der
Kommandozeile:

```sh
a5120emu
k8915emu
prg710emu
pc1715emu
p8000emu
mc80emu
```

Das Paket enthält ein zweites Programm, das **k1520DiskTool**: es tauscht Dateien
zwischen Ihrem Rechner und K1520-Disketten aus (CP/A, SCPX und UDOS; `.hfe`,
`.dmk`, `.img`). Startmenü-Eintrag „k1520DiskTool" oder:

```sh
k1520disktool                 # Oberfläche
k1520disktool-cli ls disk.hfe # Kommandozeile
```

Beim Öffnen ist eine Diskette **schreibgeschützt** — Ändern verlangt, den Haken
„Nur lesen" zu entfernen. So kann beim bloßen Ansehen nichts kaputtgehen.

Ein drittes Programm ist **K1520 Kermit**: es tauscht Dateien zwischen Ihrem Rechner
und der WEGA des P8000 (oder einem anderen Kermit) über Telnet oder RFC 2217 aus,
als Client und als Server. Startmenü-Eintrag „K1520 Kermit" oder:

```sh
k1520kermit                   # Oberfläche
k1520kermit-cli --help        # Kommandozeile
```

Die mitgelieferte WEGA-3.1-Platte (`p8000_wega31/`, im Beispielordner) trägt den
Benutzer `kermit` samt C-Kermit; Einrichtung und Bedienung stehen im Handbuch
des Programms (F1) und in `share/doc/k1520kermit.md`.

Ein viertes Programm ist **K1520 Printer**, ein Druckeremulator mit Original-Firmware
(SD 1157, K6316, K6313, K6311). Ein Rechner-Emulator schickt seine Druckerausgabe über
Telnet oder RFC 2217 (Vorgabe: IFSS auf `127.0.0.1:5000`); das Blatt lässt sich als PDF
speichern oder drucken. Startmenü-Eintrag „K1520 Printer" oder `k1520printer`. Die
EPROM-Sätze stehen im Katalog `share/k1520emu/drucker_roms.yaml` und werden im Programm
je Typ gewählt; Bedienung im Handbuch des Programms (F1).

Ein fünftes Programm ist **DiskKatalog**: es verzeichnet die Diskettenarchive (`.zip`) des
k1520DiskTool, macht sie durchsuchbar und wird im Browser bedient (nur von diesem Rechner aus).
Startmenü-Eintrag „DiskKatalog" oder:

```sh
diskkatalog                   # Fenster, von dort in den Browser
diskkatalog suche WORT        # Kommandozeile (auch dienst, index)
```

Bedienung im Handbuch des Programms (Schaltfläche *Handbuch*).  Ihre Archive und die Datenbank
entfernt die Deinstallation nicht.

### Echte Disketten am Greaseweazle

Beide Programme können statt einer Datei ein **echtes Laufwerk** benutzen, wenn ein
[Greaseweazle](https://github.com/keirf/greaseweazle)-Adapter angeschlossen ist:
im Emulator der Knopf „Physisch…" am Laufwerkskasten, im Diskettenwerkzeug
*Datei ▸ Physisches Laufwerk…* (oder `k1520disktool-cli --physical ls`). Gelesen und
geschrieben wird **spurweise nach Bedarf** — der Umweg über ein Abbild entfällt.

Die dafür nötigen Bausteine richtet der Installer mit ein; ohne Adapter stören sie
nicht, der Menüpunkt bleibt dann gesperrt und nennt den Grund. Vor dem ersten
Schreibversuch die Diskette sichern.

### Der Debugger `k1520dbg`

Außerdem im Paket, und als einziges ohne Oberfläche: es untersucht fremde
Programme Schritt für Schritt — Haltepunkte, Register, Speicher, Rückwärtslaufen,
Disassemblat mit dem eigenen Quelltext daneben.

```sh
k1520dbg meine_diskette.hfe        # Sitzung öffnen, `help` zeigt die Befehle
```

| | |
|---|---|
| Handbuch | `<Installation>/share/doc/handbuch_k1520dbg.md` |
| Dazu | `<Installation>/share/tools/z80_disasm2.py` — statisches Vollisting einer `.COM` |
| Lizenzen der Fremdsoftware | `<Installation>/share/doc/lizenzen/` |
| Lizenz des Emulators (MIT, deutsch + englisch) und Hinweis zu den beigelegten Disketten und ROM-Abzügen | `<Installation>/LIZENZ.txt` |

Einen Startmenü-Eintrag hat er bewusst nicht — er wird in einen vorhandenen
Arbeitsablauf aus Editor, Assembler und Konsole eingebunden. Unter **Windows** öffnet
der Eintrag *„K1520-Werkzeuge (Eingabeaufforderung)"* eine Konsole, in der `k1520dbg`
`k1520disktool-cli` und `k1520kermit-cli` ohne Pfadangabe laufen; die Datei `bin\k1520dbg.cmd` dahinter
ist ausdrücklich **zum Kopieren und Anpassen** gedacht (Arbeitsordner und eigener
Assembler stehen als Beispielzeilen darin).

## Wo liegt was

| | |
|---|---|
| Programm | wohin bei der Installation gewählt (Vorschlag `~/K1520emu`) |
| Arbeitsdisketten | `~/Dokumente/K1520emu/Disketten` |
| Konfiguration | `~/.config/k1520emu/a5120emu.yaml`, `k8915emu.yaml`, `prg710emu.yaml`, `pc1715emu.yaml`, `p8000emu.yaml`, `mc80emu.yaml` (je Programm) |

Die Beispieldisketten werden beim ersten Start einer Fassung in einen eigenen
Unterordner des Diskettenordners ausgepackt (`Beispieldisketten_v04`, bei einer
Vorabversion `Beispieldisketten_v04-beta.1`), gegliedert nach `<maschine>_<system>/`.  Der Emulator schreibt Änderungen an einer eingelegten Diskette
dorthin zurück — die Originale im Programmverzeichnis bleiben unangetastet und
ein Update überschreibt nichts davon.

Der Dokumentenordner heißt auf jedem System anders (`Dokumente`, `Documents`,
…); maßgeblich ist der, den Ihr Dateimanager anzeigt.  Wo er gelandet ist, sagt
`a5120emu --paths`.

## Aktualisieren

Neues Paket entpacken und `./install.sh` erneut aufrufen.  Der Installer
**findet die vorhandene Installation von selbst** und schlägt sie vor — Enter
genügt.  Die Programmdateien werden ersetzt und die Laufzeitumgebung neu
eingerichtet (Qt wird dabei erneut geladen); **Disketten und Konfiguration
bleiben unberührt**, sie liegen außerhalb der Installation.

## Entfernen

```sh
./install.sh --uninstall            # Programm
./install.sh --uninstall --purge    # samt Disketten und Konfiguration
```

Entfernt wird **nur, was der Installer angelegt hat**.  Haben Sie eigene
Dateien in den Ordner gelegt, bleiben sie dort — dann bleibt auch der Ordner
stehen, und der Installer sagt Ihnen, was noch darin liegt.

## Wenn etwas nicht startet

```sh
<installationsverzeichnis>/bin/a5120emu --paths
```

zeigt, welche Pfade der Emulator auflöst (Bibliothek, Formatkatalog,
Disketten).  Jede dieser Auflösungen lässt sich mit einer Umgebungsvariablen
überschreiben: `K1520_HOME`, `K1520_LIB`, `K1520_FORMATS`, `K1520_DISKS`.
`K1520_DEBUG=1` macht das Laden der Kernbibliothek gesprächig.
