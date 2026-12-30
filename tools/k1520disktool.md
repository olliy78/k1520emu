# `k1520disktool` — Dateiaustausch mit K1520-Disketten

Holt Dateien von CP/A-, SCPX-, **UDOS**-, **UDOS1715**-, **SCP1700**-, **SIOS-1526**- und **BS600**-Disketten
(CP/M-86 des A7100) und schreibt sie zurück —
auf `.img`, `.hfe`, `.dmk`, `.cqm` (CopyQM), `.td0` (TeleDisk) und `.imd` (ImageDisk).  Dieselbe Bibliothek treibt die Oberfläche
(`run_disktool.sh`); Feinentwurf: `doc/design/13_k1520disktool.md`.

Aufruf im Projekt immer über `tools/dev.sh tool k1520disktool …` — nie direkt aus
`build/`: es gibt zwei Build-Verzeichnisse mit denselben Werkzeugnamen
(CLAUDE.md „Build & test").

## Kommandos

```
k1520disktool ls     <abbild> [-l]                     Verzeichnis anzeigen
k1520disktool get    <abbild> [muster…] --to <ordner>  Dateien herausholen
k1520disktool put    <abbild> <datei|ordner…>          Dateien einfügen
k1520disktool rm     <abbild> <muster…>                Dateien löschen
k1520disktool create <abbild> --fs NAME [--label N]    leere Diskette anlegen
       [--boot abbild.bin] [--prg 700|710|710-1]       … bootfähig (Systemspuren; 700 nur BS600)
       [--inodes N] [--blocks N]                       … WEGA/MUTOS: Mindestzahl Inodes / Dateisystem
                                                         nur N Blöcke groß (s_fsize; Rest bleibt frei,
                                                         z. B. für den Swap-Bereich des Kernels)
k1520disktool attr   <abbild> <datei> [schalter…]      Dateiangaben zeigen/ändern
k1520disktool boot-get <abbild> <datei.bin>            Systemspuren herausschreiben
k1520disktool boot-put <abbild> <datei.bin>            Bootabbild einspielen
       [--prg 710|710-1]                               … muss für dieses PRG-Gerät sein
k1520disktool boot-scpx <SYL17> <CCPBD17> <BIOS> <aus.bin>  SCPX-Systemspuren des PRG bauen
k1520disktool info   <abbild>                          Belegung und Erkennung
k1520disktool check  <abbild> [--full]                 Dateisystem prüfen
k1520disktool fsck   <abbild> [--full] [--repair[=…]]  prüfen UND reparieren
       [--dry-run]                                     … nur sagen, was geschähe
k1520disktool recover <abbild> [--full] [--to ordner] gelöschte Dateien suchen
       [--list] [--restore N[=NAME]]                    … und retten bzw. eintragen
k1520disktool formats                                  bekannte Dateisysteme (+ Kapazität, Rechner, Titel)
```

Schalter: `--fs NAME` (Erkennung übersteuern), `--volume N` (Seite),
`--text`/`--binary`, `--as NAME`, `--force`, `--dry-run`, `--no-backup`.

### Namen beim Auszug (`get`)

Eine Regel für `get` mit und ohne Muster, `recover`, die Oberfläche und das
Archiv (`DiskVolume::zielNamen`): in den Zielnamen kommt kein Pfadanteil.  Bei
CP/M/UDOS-artigen Dateisystemen werden `/`, `\`, `:` und Steuerzeichen zu `_`
(`/Z/HOFFM` → `_Z_HOFFM`, `GW/ZSID.DOC` → `GW_ZSID.DOC`), ein führender Punkt
bekommt ein `_` davor (`..` → `_..`).  Fallen zwei Dateien auf denselben Namen
(`A/B` und `A_B`), behält die unveränderte ihren Namen, die andere heißt `A_B~1`;
auf stderr steht `Hinweis: …`.  Bei WEGA/tar ist `/` ein echter Pfad und bleibt.

## Ausgabe weiterverarbeiten

`ls` gibt **ohne `-l` nur die Namen** aus, einen je Zeile — bei mehreren Seiten mit
ihrem Präfix, sodass sie als Argument wieder brauchbar sind.  Kopf- und Fußzeile
gehen dabei nach **stderr**, die Standardausgabe bleibt also reine Nutzlast:

```sh
$ k1520disktool ls udos.hfe | grep '^Side1/'
Side1/HELP.DAT.00
…
$ k1520disktool ls udos.hfe 2>/dev/null | wc -l
69
```

Mit `-l` kommt die Tabelle mit Typ, Größe, Eigenschaften und Datum — für Menschen.

**`--json`** liefert `ls`, `info`, `check`, `fsck` und `formats` maschinenlesbar:

```sh
$ k1520disktool info udos.hfe --json | jq '.volumes[].free'
108800
167680
```

**Exit-Codes** sind Teil der Schnittstelle:
`0` ok · `1` Fehler · `2` Format/Dateisystem nicht erkannt · `3` passt nicht
(kein Platz) · `4` Ordnerstruktur falsch (fehlendes `SideN/`).


## Dateisystem prüfen (`check`)

Beim Öffnen läuft **automatisch** eine Schnellprüfung — sie sieht nur die
Verwaltungsstrukturen an (bei CP/M das Verzeichnis, bei UDOS Belegungsplan und
Verzeichnisdatei), also genau das, was das Mounten ohnehin gelesen hat.  An einer
physischen Diskette kostet sie deshalb **keinen einzigen zusätzlichen
Spurzugriff**.  `check` zeigt ihr Ergebnis; `check --full` fasst jede Spur an und
nimmt zusätzlich die Medienebene dazu.

```sh
$ k1520disktool check scp1700.hfe --full
scp1700.hfe  scp1700_640 / scp1700_ds80_16x256_boot  Vollpruefung

  [x] Spuren bereitstellen — was gelesen ist, wird angesehen
  [x] Verzeichnissektoren: Adressmarken und Pruefsummen
  [x] Verzeichnis: Plaetze, Namen, Extents und Blockzeiger
  [x] Kreuzbelegung: gehoert ein Block zwei Dateien?
  [x] Vollstaendigkeit der Dateien: fehlt ein Extent?
  [x] Datenbereich: jeder Sektor jeder Spur, mit Zuordnung zur Datei
  [!] Systemspuren: Adressmarken und Pruefsummen (Bootfaehigkeit)  — 2 Befund(e)
  [x] Erkennung gegenproben: passt ein anderes Profil besser?

Warnung Medium     c0h0        Systemspur      cpm.medium.systemspur   Daten-CRC von Sektor 5 …
Warnung Medium     c0h0        Systemspur      cpm.medium.systemspur   Sektor 10 der Systemspur c0h0 fehlt

2 Warnung
```

Zuerst die **Checkliste** — je Arbeitsschritt eine Zeile: `[x]` gelaufen und ohne
Befund, `[!]` gelaufen und fündig, `[-]` übersprungen (mit Grund, etwa „nur bei der
Vollprüfung").  Sie beantwortet das, was „ohne Befund" offenlässt: worauf wurde
gesehen.  Mit `--json` steht sie unter `"steps"`.

Danach eine Zeile je Befund, Spalten `SCHWERE  EBENE  [SEITE]  ORT  OBJEKT  KENNUNG
Text` — greptauglich.  Rückgabewert **0** ohne Befund, **1** mit.

**Vier Schweregrade**, und der oberste ist der, auf den es ankommt:

| | Bedeutung |
|---|---|
| `Hinweis` | bemerkenswert, nicht falsch (z. B. „7 gelöschte Verzeichnisplätze") |
| `Warnung` | in sich widersprüchlich, aber ohne Folgen |
| `Fehler` | etwas ist bereits unerreichbar oder falsch |
| **`Gefahr`** | **der nächste Schreibvorgang zerstört Daten** — Schreibschutz drauflassen, sichern, dann erst anfassen |

**Drei Ebenen**, nach dem, worauf ein Befund beruht: `Medium` (Adressmarken, CRCs,
unformatierte Spuren), `Verwaltung` (Verzeichnis, Belegungsplan) und `Dateien`
(Ketten, Kreuzbelegung).  Nur die Ebene *Verwaltung* läuft automatisch.

Die **Kennung** (`cpm.block.doppelt`) ist ein stabiler Vertrag und für Skripte
gedacht; der Text daneben darf sich ändern.  Mit `--json` kommt beides einzeln:

```sh
$ k1520disktool check disk.img --full --json | jq -r '.findings[] | "\(.severity) \(.id)"'
Gefahr cpm.block.doppelt
```

### UDOS und NDOS: hier lässt sich etwas beweisen

Bei CP/M steht alles im Verzeichnis — es gibt nichts, womit man es vergleichen
könnte.  UDOS dagegen führt **zwei unabhängige Darstellungen derselben Wahrheit**:
den gespeicherten Belegungsplan und die Verkettung, die in den Daten selbst steht
(ZDOS in den vier Bytes hinter jeder Daten-CRC, NDOS in eigenen Zeigersektoren).
Widersprechen sie einander, ist das kein Verdacht, sondern ein Beweis.

Der wichtigste Befund daraus ist `udos.karte.frei_aber_belegt` und er hat die
Schwere **Gefahr**: ein Sektor gehört zu einer Datei, steht aber als frei.  Die
Datei ist heil — und weil der Belegungsplan bei UDOS die einzige Instanz ist, die
den freien Platz kennt, vergibt das System diesen Sektor beim nächsten Schreiben
weiter.  Solange das ansteht: Schreibschutz drauflassen, ein Abbild sichern.

Die Gegenrichtung (`udos.karte.belegt_aber_frei`) ist nur eine Warnung — dort
liegt Platz brach, und womöglich eine gelöschte Datei.

**Nicht geprüft werden die Systemspuren 0–2 und die Bootspur.**  Wie weit sie belegt
sind, ist Sitte des jeweiligen Formatierers und keine Eigenschaft des Dateisystems;
an echten Disketten reicht das von „nur drei Sektoren" bis „völlig frei".

### Wenn gar nichts erkannt wird: `check` sagt, woran es lag

Eine Diskette, auf der kein Dateisystem erkannt wird, bricht `check` nicht mehr mit
einem Satz ab — sie wird **roh geöffnet**, und der Bericht besteht dann aus den
Ablehnungsgründen der Erkennung (Ebene `Erkennung`, Kennung `erkennung.abgelehnt`).
Jede Positivprobe weiß, woran sie sich gestoßen hat; genau diese Zahlen sind bei den
zuletzt gelösten Fremdformaten die Diagnose gewesen:

```sh
$ k1520disktool check fremde.img
fremde.img  cpa_ds80_5x1024_boot / (kein Dateisystem erkannt)  Schnellprüfung

Hinweis Erkennung   cpa_ds80_5x1024_boot    erkennung.abgelehnt   Geometrie cpa_ds80_5x1024_boot: Verzeichnisplatz 0
                                                    trägt Nutzerbereich 0xDC — das
                                                    Verzeichnis ist nicht angelegt

kein Dateisystem erkannt — 2 geprüfte(r) Kandidat(en) oben
$ echo $?
2
```

Der Rückgabewert ist **2** (nicht erkannt), nicht 1 (Befunde).  `fsck` verhält sich
ohne `--repair` genauso; **mit** `--repair` bleibt es beim Abbruch — reparieren lässt
sich nur ein Dateisystem, das es gibt.  Die Handhaben von hier aus sind `--fs NAME`
(Erkennung übersteuern), `measure` und der Diskeditor der Oberfläche.

> **Was `check` NICHT tut: etwas ändern.**  Die Prüfung ist durchgehend lesend.
> Reparieren ist ein eigener, ausdrücklicher Schritt (`fsck --repair`, s. u.);
> gelöschte Dateien wiederherstellen kommt später — Entwurf und Stand:
> `doc/design/15_dateisystempruefung.md`.

## Dateisystem reparieren (`fsck`)

`fsck` prüft wie `check` und zeigt zu jedem Befund, was sich daran tun lässt.  **Ohne
`--repair` ändert es nichts** — es ist dann `check` mit einer anderen Ausgabe:

```sh
$ k1520disktool fsck disk.img --fs cpa_ds80_5x1024_boot
disk.img  cpa_ds80_5x1024_boot / cpa_ds80_5x1024_boot  Schnellpruefung

Fehler  Verwaltung   Platz 1   cpm.block.ausserhalb   CPABCGEN.COM: Blockzeiger 4080
        liegt hinter dem Datenbereich (390 Bloecke) — meist das falsche Profil
   -> cpm.zeiger.streichen  Platz 1 ab dem ersten unbrauchbaren Blockzeiger
      abschneiden und die Satzzahl nachziehen  [Datenverlust]

1 Fehler — 1 Reparatur(en) moeglich, alle mit Datenverlust
          (`--repair=alle` fuehrt sie aus)
```

Die Fußzeile nennt **zwei** Zahlen, und sie bedeuten Verschiedenes: wie viele
Reparaturen es überhaupt gibt und wie viele die jetzige Wahl davon anfasst.  Denn:

| Aufruf | Was ausgeführt wird |
|---|---|
| `--repair` | die **empfohlenen ohne Datenverlust** — die sichere Vorgabe |
| `--repair=alle` | zusätzlich die, die etwas verwerfen (Kette kürzen, Zeiger streichen) |
| `--repair=<kennung>,…` | genau die genannten, z. B. `--repair=udos.karte.zaehler` |
| `--dry-run` | gar nichts; es sagt nur, was geschähe |

Ausgeführt wird alles Gewählte in **einem** Zug und in fester Reihenfolge (Verzeichnis
→ Ketten → Belegungsplan → Zähler); schlägt etwas fehl, bleibt die Diskette
unverändert.  Danach wird sofort neu geprüft, und die Bilanz steht am Ende:

```sh
$ k1520disktool fsck disk.img --fs cpa_ds80_5x1024_boot --repair=alle
…
1 Reparatur(en) ausgefuehrt.

vorher 1 Befunde (0 Gefahr) -> nachher 0 Befunde (0 Gefahr)
```

Der Exit-Code ist `0`, wenn die Diskette **danach** ohne Befund ist, sonst `1`.
Manche Vorschläge sind **gesperrt** (`GESPERRT` in der Zeile) — einen Belegungsplan
baut das Werkzeug nur neu auf, wenn alle Ketten vollständig gelesen und fehlerfrei
sind; aus halbem Wissen entstünde sonst ein Plan, der die ungelesene Hälfte für frei
erklärt.  Die Sicherung `<name>~` legt das Werkzeug beim ersten Schreiben von allein
an (`--no-backup` schaltet sie ab).

## Gelöschte Dateien suchen (`recover`)

**CP/M löscht mit einem einzigen Byte.**  Das Nutzerbyte des Verzeichnisplatzes wird
`0xE5` — Name, Typ, Satzzahl und alle Blockzeiger bleiben stehen, die Daten selbst
sind unberührt.  Eine gelöschte Datei ist damit vollständig beschrieben; sie wird nur
nicht mehr gefunden.

```sh
$ k1520disktool recover disk.img
disk.img  cpa_ds80_5x1024_boot  Verzeichnissuche

  0  sicher         PIP.COM                   7424  Verzeichnisplatz 15

1 sicher
```

`--full` sucht zusätzlich über jeden **freien Bereich** der Diskette und findet damit
die Bruchstücke ohne Verzeichnisplatz (Verzeichnis neu aufgesetzt, Diskette halb neu
beschrieben).  Sie heissen `fragment_c12h0_b40-b47.bin` und tragen eine Einordnung
nach Inhalt (*Text*, *Programm*, *unklar*).

Die **Güte** ist keine Schätzung, sondern eine Aussage mit Belegen — was sie
einschränkt, steht in derselben Zeile:

| Güte | heisst |
|---|---|
| `sicher` | kein Block des Fundes gehört einer lebenden Datei |
| `wahrscheinlich` | vollständig, aber mit Vorbehalt (falsche Prüfsumme, zweiter Anspruch) |
| `Bruchstueck` | ein Teil ist neu vergeben oder die Struktur bricht ab |

Zwei Wege stehen offen, und sie sind absichtlich verschieden schwer zu gehen:

```sh
$ k1520disktool recover disk.img --to gerettet     # herausholen — ändert NICHTS
$ k1520disktool recover disk.img --restore 0=ALT.COM   # auf der Diskette eintragen
```

**`--to` geht immer**, auch an einer schreibgeschützt geöffneten Diskette: das
Werkzeug öffnet ohne `--restore` gar nicht erst schreibend.  Fehlende Bereiche werden
mit Füllbytes aufgefüllt, damit die Offsets der übrigen stimmen; daneben entsteht dann
ein Beiblatt `<datei>.rettung.txt`, das genau das festhält.

**`--restore N[=NAME]`** trägt den Fund wieder ins Verzeichnis ein — **nur bei CP/M**
(bei UDOS/NDOS s. u.).  Es geht nur, wenn
kein Block des Fundes inzwischen einer lebenden Datei gehört und kein gleichnamiger
Eintrag dasteht — sonst entstünde genau die Kreuzbelegung, die `check` als **Gefahr**
meldet; nachgeprüft wird unmittelbar vor dem Schreiben noch einmal.  Der ursprüngliche
**Nutzerbereich** ist nicht zu retten: er stand in ebendem Byte, das beim Löschen
überschrieben wurde — eingetragen wird nach Bereich 0.

Exit-Code `0`, solange der Lauf in Ordnung war — auch ohne Fund: eine Diskette ohne
gelöschte Dateien ist kein Fehler.  `--json` liefert dieselbe Liste maschinenlesbar.

### Bei UDOS/ZDOS und NDOS

Dort löscht das System nicht ein Byte, sondern den **Verzeichniseintrag** — und lässt
alles andere stehen.  Der Kopfsektor überlebt vollständig: Typ, Eigenschaften, ENTRY,
Satzlänge, alle Speichersegmente und beide Datumsvermerke.  **Verloren ist allein der
Name.**  Gesucht wird deshalb nach der Signatur eines Kopfsektors, nicht nach einem
Rest im Verzeichnis:

```sh
$ k1520disktool recover udos.hfe
udos.hfe  udos_ds77_26x128  Verzeichnissuche

  0  sicher         Vol1  GERETTET.001              2048  Kopfsektor Spur 21 Sektor 6

1 sicher
```

`GERETTET.001` ist ein **Vorschlag**, kein überlieferter Name.  Findet sich hinter dem
Ende eines Verzeichnissatzes noch ein Namensrest, wird er stattdessen angeboten — auch
das als Vorschlag, und es steht in der Zeile dabei.

**`--restore` gibt es hier nicht.**  Der Weg zurück führt über drei Schritte, und der
mittlere ist Ihre Entscheidung:

```sh
$ k1520disktool recover udos.hfe --to gerettet     # 1. retten (ändert nichts)
$ mv gerettet/Side1/GERETTET.001 gerettet/Side1/NOTE.TO.SD          # 2. benennen
$ sed -i 's/^GERETTET.001 /NOTE.TO.SD /' gerettet/Side1/udos-dateiangaben.txt
$ k1520disktool put udos.hfe gerettet/Side1/NOTE.TO.SD --volume 1   # 3. einspielen
```

Der zweite `sed`-Aufruf ist kein Beiwerk: `--to` legt neben der geretteten Datei das
Beiblatt **`udos-dateiangaben.txt`** an, und `put` liest es von selbst wieder ein.  Es
trägt genau die Angaben, die eine Linux-Datei nicht mitbringt — ohne sie käme eine
Programmdatei als gewöhnliche Binärdatei mit 128er-Sätzen zurück und startete nicht
mehr.  Zugeordnet wird über den **Dateinamen**; wer umbenennt, benennt die Zeile mit
um.

`--full` sammelt zusätzlich **Rohbereiche** — Läufe von Sektoren mit Inhalt, die zu
keiner Datei und zu keinem Kopfsektor gehören.  Sie heissen
`fragment_c12h0_s6-s26.bin` und enden an der Spurgrenze.

> Anders als bei CP/M sieht auch die billige Suchtiefe in die **Datenspuren**: nach dem
> Löschen steht im Verzeichnis nichts Gesuchtes mehr.  Der Unterschied zu `--full` ist,
> welche Sektoren als Kandidat gelten (nur die als frei geführten ↔ alle) und ob
> Rohbereiche gesammelt werden.  An einer physischen Diskette (`--physical`) kostet das
> **einmal** die ganze Scheibe; danach liegt sie im Speicher, und jeder weitere Lauf ist
> so schnell wie an einer Datei.

### Erst ansehen, dann handeln

Vor jeder Rettung steht dieselbe Frage — *ist das überhaupt, was ich suche?* —, und bei
UDOS gibt es dafür nicht einmal einen Namen.  Deshalb führt jeder Fund seine
**vollständige Sektorliste**; im Suchdialog steht sie als Auswahl neben der Vorschau,
und *Im Diskeditor zeigen* schlägt den gewählten Sektor auf.

Das ist keine Bequemlichkeit: die Sätze einer UDOS-Datei liegen **nicht**
hintereinander.  `NOTE.TO.SD` der Referenzdiskette belegt auf Spur 21 die Sektoren
6, 7, 12, 23, 1, 8, … — verkettet über die Kontrollblöcke, physisch verschränkt.  Wer
nur den ersten Sektor kennt, findet den zweiten nicht.  Bei UDOS steht der
**Kopfsektor** vorn; dort stehen Typ, ENTRY und die Segmente — das, woran sich eine
namenlose Datei erkennen lässt.

In `--json` steht die Liste als `parts` bei jedem Fund:

```json
{"suggestion": "GERETTET.001", "size": 2048, "quality": "sicher",
 "cyl": 21, "head": 1, "sector": 6,
 "parts": [{"cyl":21,"head":1,"sector":6}, {"cyl":21,"head":1,"sector":7},
           {"cyl":21,"head":1,"sector":12}, …]}
```

`cyl`/`head`/`sector` daneben bleiben der **Anfang** (bei UDOS der Kopfsektor).

## Bootfähige Diskette anlegen

Bootfähig wird eine Diskette nicht durch ihr Dateisystem, sondern durch die
**Systemspuren** davor: das Lade-ROM liest Spur 0 blind ein, lange bevor es
irgendein Dateisystem gibt.  Diese Spuren gehören keiner Datei; das Werkzeug
behandelt sie als **ein Byteband** in einer `.bin`.

```sh
# 1. Bootabbild aus einer vorhandenen Bootdiskette holen
k1520disktool boot-get tests/fixtures/disks/cpa_cpa780_k5601_noclock.hfe boot_cpa780.bin

# 2. neue Diskette damit anlegen …
k1520disktool create neu.hfe --fs cpa_ds80_5x1024_boot --boot boot_cpa780.bin

# 3. … und die Systemdateien hineinkopieren (@OS.COM und der Rest)
k1520disktool get tests/fixtures/disks/cpa_cpa780_k5601_noclock.hfe --to auszug
k1520disktool put neu.hfe auszug
```

Fertige Abbilder für CP/A und SCPX liegen unter `disks/boot_*.bin` (`disks/README.md`).
Eine vorhandene Diskette lässt sich nachträglich bootfähig machen: `boot-put`.

Wie gross die Systemspuren sind, hängt am Dateisystem — `info` sagt es:

| Dateisystem | Systemspuren | woraus |
|-------------|--------------|--------|
| `cpa_ds80_5x1024_boot`  | 15104 B | c0h0 + c0h1 + c1h0 (je 26×128) + c1h1 (5×1024) |
| `scpx_ds80_16x256_boot` | 16384 B | 4 × 16×256 |
| `scpx_ds80_5x1024_boot` | 18432 B | 2 × 16×256 + 2 × 5×1024 |
| `udos_*`  | 13312 B | Spuren 0–2 (Urlader + Nukleus) **+ Bootspur 21**, je Seite |
| `cpa_ds80_5x1024_daten`  | — | keine: das Dateisystem beginnt auf Zylinder 0 |
| `scpx8915_ds80_5x1024_boot` | 20480 B | Zylinder 0–1 beidseitig (5×1024) — K8915 |
| `scp1715_ds80_5x1024_boot` | 20480 B | Zylinder 0–1 beidseitig (5×1024) — SCP 1715 und SCP 3.0 (PC 1715W) |
| `cpa1715_ds80_5x1024_boot` | 128 B | **keine Spuren**: die ersten vier Verzeichnisplätze (CP/A 1715) |
| `bcu880_ss40_26x128_syl` | 16640 B | Zylinder 0–4 (26×128): 1 = SYL-Lader, 2–4 = System — **nur Start, keine Dateien** |
| `bcu880_ss40_26x128_kombi` | 16640 B | wie `bcu880_ss40_26x128_syl`, aber **Eigenbau mit Dateisystem ab Zylinder 5** (nur als A:) |
| `bcu880_ss80_26x128_kombi` | 16640 B | wie `bcu880_ss40_26x128_kombi` für **80 Spuren** (K5600.20); Arbeitsdiskette dazu `bcu880_ss80_26x128_arbeit` (`create` verlangt `--boot`) |
| `bcu880_ss40_26x128_arbeit` | 6656 B | Zylinder 0–1 (26×128) — BCU 880 „ohne SYL“ |

### BCU 880 (frühe A5120)

Zwei Aufbauten (`doc/a5120_alt/bcu.md` §11).  Die **Startdiskette „SYL auf Spur 1“** (`bcu880_ss40_26x128_syl`) wird am
SYL-Lader auf Zylinder 1 erkannt; sie ist eine reine Startdiskette — `put`/`rm`/`attr` werden verweigert
(BCU sucht sein Verzeichnis ab Zylinder 2, dort liegt das System), `boot-get`/`boot-put`/`create --boot`
gehen.  Die **Arbeitsdiskette „ohne SYL“** (`bcu880_ss40_26x128_arbeit`, System auf Zylinder 0–1, Dateien ab Zylinder 2) ist
eine gewöhnliche Dateidiskette.  Das Bootabbild wird vor dem Schreiben geprüft (SYL-Lader samt
Selbstprüfung bzw. Kennung „BCU 880“):

```sh
k1520disktool create start.hfe  --fs bcu880_ss40_26x128_syl --boot data/bootsektoren/boot_bcu12_syl_k7023.bin   # K7024: …_k7024.bin
k1520disktool create arbeit.hfe --fs bcu880_ss40_26x128_arbeit     --boot data/bootsektoren/boot_bcu12_ohnesyl.bin
k1520disktool put arbeit.hfe PIP.COM STAT.COM
```

### K8915 (SCPX 8915)

Die Systemspuren des K8915 sind Zylinder 0–1 beidseitig (5×1024, 20480 B) mit dem
**Ladekopf** in den ersten 16 Byte von Sektor 1 (CRC-CCITT, Ergebnis 0).  Der Name
`scpx8915_ds80_5x1024_boot` ist nötig — ohne ihn hält das Werkzeug eine leere 5×1024-Diskette für eine
CP/A-Datendiskette ab Zylinder 0 (keine Systemspuren):

```sh
k1520disktool boot-get disk900.hfe boot.bin                  # oder data/bootsektoren/boot_scpx8915_55k.bin
k1520disktool create neu.hfe --fs scpx8915_ds80_5x1024_boot --boot boot.bin   # .img geht ebenso
k1520disktool put neu.hfe auszug                             # Systemprogramme (DISGEN, FORMAT …)
# eine mit FORMAT.COM formatierte Diskette nachträglich bootfähig machen:
k1520disktool boot-put formatiert.hfe boot.bin --fs scpx8915_ds80_5x1024_boot
```

Ein Abbild ohne gültigen Ladekopf — etwa ein CP/A-Abbild des A5120 — oder kürzer als
der Ladekopf verlangt (12 Sektoren) wird **abgewiesen**, bevor etwas geschrieben wird;
dasselbe gilt für `boot-put` auf eine Diskette, die schon einen K8915-Ladekopf trägt.
Fertige Abbilder: `data/bootsektoren/boot_scpx8915_55k.bin` (BIOS „55 K“), `…_v24.bin` (V24 XON/XOFF).

Ein **kürzeres** Abbild ist erlaubt (der Rest bleibt formatierte Leerspur), ein
**längeres** ist ein Fehler — und zwar bevor irgendetwas angelegt wird:

```
$ k1520disktool create neu.hfe --fs cpa_ds80_5x1024_boot --boot zu_gross.bin
Fehler: Das Bootabbild ist 20000 Byte gross, die Systemspuren von 'cpa_ds80_5x1024_boot'
        fassen aber nur 15104 Byte.
```

### UDOS

Der UDOS-Urlader sucht sein System **über das Verzeichnis** — mit den Systemspuren
allein meldet er `OS NOT FOUND`. Eine vollständige, laufende Diskette entsteht so:

```sh
k1520disktool get    udos_boot_scp.hfe --to auszug     # Dateien + Angaben
k1520disktool create neu.hfe --fs udos_ds77_26x128 --label UDOS.SYS.4.3 --boot boot_udos43.bin
k1520disktool put    neu.hfe auszug
```

Sie fährt den Selbststart (`OS.INIT`: Banner, `DATE`), meldet sich mit `%` und führt
Befehle aus (`CAT`, `STATUS`, `PRINT`) — Wächter
`DiskToolBootdiskette.GebauteUdosDisketteBootetUndFuehrtBefehleAus`. Die kleinste
bootfähige Diskette ist Systemspuren + `OS` + `ZDOS`.

Die **Angaben aus `get` müssen dabei sein** (s. u.) — das `.fileinfo` neben jeder
Datei und das Sammelbeiblatt: ohne die Kopfsektorangaben wird aus einer Systemdatei
eine gewöhnliche Binärdatei, und die Diskette bootet nicht.

### PC 1715 / PC 1715W (`scp1715_ds80_5x1024_boot`, `cpa1715_ds80_5x1024_boot`)

`doc/design/21_pc1715.md` AP-D, Befund `doc/pc1715/disketten.md`.  Der Urlader S502 prüft von
Spur 0 Sektor 1 **nur das Wort `F002H`/`F003H`** (Bytes `02|03 F0`); beide Profile haben
`boot_header: pc1715` — ein A5120-Abbild (SYL-Lader) wird VOR dem Schreiben abgewiesen
(`create` legt dann nichts an), ebenso bei `boot-put` auf eine Diskette, deren Sektor 1 schon
einen 1715-Kopf trägt (auch unter dem abgeleiteten Profil `cpa_auto`).

* **SCP 1715 / SCP 3.0** — vier Systemspuren (20480 B), wie bei den anderen CP/M-Systemen:
  `boot-get` holt sie, `create neu.hfe --fs scp1715_ds80_5x1024_boot --boot band.bin` legt die Diskette an,
  dann die Dateien hinein (`insertAll`/`put`).  SCP 3.0 des 1715W geht denselben Weg
  (Wächter bootet beide Maschinen bis `A>`).  `scp1715_ds80_5x1024_boot` wird nie erkannt (`detect: false`);
  bestehende Disketten liest die CP/A-Regel als `cpa_auto`.  Zweites Format (SCP V0007,
  16×256): `scpx_ds80_16x256_boot` — dort gibt es keinen `boot_header`, geprüft wird erst auf einer
  Diskette, die schon einen 1715-Kopf trägt.
* **CP/A 1715 ohne Systemspuren** (`CPA_MAXI`, `BOOT_CPA_4LW`) — der Bootkopf steht im
  **Verzeichnis**: Platz 0 = Kopf, ein Platz mit Nutzerbyte `F0` (Platz 3) = Parametersätze
  ab Byte 0x64.  `cpa1715_ds80_5x1024_boot` (`dir_boot: true`) erkennt die Diskette (nur mit dem Kopf; ohne
  ihn bleibt es `cpa_ds80_5x1024_daten`), `ls`/`get`/`check` übergehen beide Plätze, `put`/`rm`/`attr`
  fassen sie nie an.  Bootabbild = **128 B** (`boot-get`): beim Einspielen werden nur Platz 0
  und die `F0`-Plätze übernommen; steht dort ein Dateieintrag, wird verweigert.  Bootfähige
  Diskette: `boot-get` → `create --fs cpa1715_ds80_5x1024_boot --boot kopf.bin` → **`@OS.COM` als erste
  Datei** (der Kopf lädt es ab Block 3) → weitere Dateien.
* **CP/M-3-Sonderplätze** (SCP 3.0): Zeitstempel (21H, vierter Platz einer Vierergruppe),
  Etikett (20H), Kennwortsätze (16…31) sind keine Dateien, `put` vergibt sie nie, die
  Erkennung nimmt sie an; die Prüfung nennt sie als **Hinweis** (`cpm.dir.sonderplatz`,
  Schwere Info), nicht als Befund.

Wächter: `DisktoolPc1715.*` (8), `cli_dt_*cpa1715_ds80_5x1024_boot*`, `cli_dt_boot_put_pc1715_a5120_abbild`.

### OS/M (P8000, `osm_ds80_16x256_boot`, `osm_ds80_5x1024_boot`)

Entwurf `doc/design/34_osm.md`.  Beide Profile haben `boot_header: osm`: das Bootabbild muss
den **OS/M-Urlader** tragen (Sektor 1: Code `FD 21 48 0C 31 00 40 3A 7E 0C`, Kennung
`P8000SYS` bei 0x80), sein FDCONF-Typ (Byte 0x7E, Bits 0–3) muss zur Geometrie passen
(640K = Typ 5, 800K = Typ 7) und es muss die 28H Sätze zu 256 B (10 KB) enthalten, die der
Urlader lädt.  Ein UDOS-, SCP- oder CP/A-Abbild wird VOR dem Schreiben abgewiesen, ebenso bei
`boot-put` auf eine Diskette, die den OS/M-Urlader schon trägt (auch unter `--fs scpx_ds80_16x256_boot`).

```
$ k1520disktool boot-get osmspiel.cqm osm800.bin          # 20480 B Systemzylinder 0-1
$ k1520disktool create neu.img --fs osm_ds80_5x1024_boot --boot osm800.bin
$ k1520disktool put neu.img datei.txt                      # landet ab Zylinder 2
```

Wächter: `OsmProfile.*`, `cli_dt_create_boot_osm800`, `cli_dt_create_boot_osm_falscher_typ`.

### PRG 710 / PRG 710-1

Systemdisketten des Robotron PRG 710 und 710-1 (`doc/design/20_prg710.md` §5, AP-P6):
UDOS 4.3 (`udos_ds77_26x128`, 77 Spuren MFM beidseitig) und SCPX 1526 (`scpx_ds80_16x256_boot`, 16×256).
Das Werkzeug unterscheidet **beide Geräte**, denn Tastatur- und MKE-Treiber stehen im
Bootabbild (710: 8279 an C8H/C9H, 710-1: K7672 an der K8025 5CH–5FH) — ein Abbild der
falschen Fassung liest sich fehlerfrei und startet am Gerät nicht.  Erkannt wird am
Ladesektor (`18 03 "SYL"`; der A5120-Lader trägt ihn nicht) und je System an der Fassung:
bei UDOS am IM-2-Vektor des Zweitladers (`LD HL,09FFH` / `0A2FH`), bei SCPX an der
Tastatur im BIOS (8279 → 710, sonst K7672 → 710-1).  `info` zeigt es an:
`Systemspuren: 13 KB, beschrieben, UDOS fuer PRG 710-1`.

**UDOS** geht wie oben: Bootabbild und Dateien aus einer PRG-Diskette holen (`boot-get`,
`get`), `create --fs udos_ds77_26x128 --boot …`, `put`.  Beide Seiten werden angelegt (UDOS liest
beim ersten Zugriff auch Seite 1; eine unformatierte Seite hängt den Resident).  Mindestens
nötig auf Seite 0: `OS`, `ZDOS`, `OS.INIT`, `DO`, `DATE`.

**SCPX** entsteht aus den **Modulen** der Systemdiskette — wie `SYSPRG`, nur ohne Emulator:

```sh
k1520disktool get prg710-1_scpx.hfe SYL17.SYS CCPBD17.SYS B152V24.SYS --to module
# BIOS: B15x (V1.5) und B17x09 = PRG 710, B17x72 = PRG 710-1; das Gerät wird am BIOS erkannt
k1520disktool boot-scpx module/SYL17.SYS module/CCPBD17.SYS module/B152V24.SYS band.bin --prg 710
k1520disktool create neu.hfe --fs scpx_ds80_16x256_boot --boot band.bin --prg 710
k1520disktool put neu.hfe auszug                     # STAT.COM, PIP.COM, …
```

`boot-scpx` setzt `SYL17` (256 B) + 256 × AAH + `CCPBD17` (ab C800H) + BIOS (ab DE00H)
zusammen und prüft vorher Länge und Lader der Module; `--prg` verlangt ein Gerät, ein BIOS
der anderen Fassung wird abgewiesen.

**Abweisung:** `--prg 710|710-1` (bei `create`/`boot-put`/`boot-scpx`) verlangt ein Abbild
dieser Fassung — ohne PRG-Lader, mit anderer Fassung oder zu kurz (SCPX endet vor dem BIOS,
UDOS vor dem Zweitlader) kommt `Fehler:` und nichts wird geschrieben.  Auch ohne `--prg`
weist `boot-put` ein PRG-Abbild ab, wenn die Diskette schon ein System der **anderen**
Fassung trägt (Systeme nicht mischen; neue Diskette anlegen).  A5120-/K8915-Abbilder werden
nicht beurteilt.  Wächter `DisktoolPrg710.*`, `cli_dt_prg_*`.

## UDOS: was eine Datei ausser ihren Bytes hat

Eine Linux-Datei trägt nur Bytes. Ein UDOS-**Kopfsektor** trägt zusätzlich Angaben, die
das Betriebssystem zum *Laden* braucht:

| Angabe | Schalter | Beispiel `ZDOS` |
|--------|----------|-----------------|
| Angabe | Schalter | `ZDOS` | Kopfsektor |
|--------|----------|--------|-----------|
| Typ (`A`/`P`/`P1`/`B`) | `--type` | `P1` | 12 |
| Eigenschaften (W E L S R F) | `--props` | `WS` | 19 |
| Satzlänge (Vielfaches von 128) | `--record-len` | `1024` | 15 |
| zweite Längenangabe | `--block-len` | `1024` | 17 |
| ENTRY — Einsprungadresse | `--entry` | `0x2600` | 20 |
| SEGMENTS — **alle** Segmente `ANFANG+LÄNGE` | `--segment 2600+1591` | | 40…121 |
| Kopfsektor 44…47 (= die vier Bytes hinter Segment 1) | `--extra` | `0` | 44 |
| LOW:HIGH:STACK | `--mem 2600:3FD4:0080` | | 122/124/126 |
| Erstellungsvermerk / Änderungsdatum | `--created` / `--date` | `V 4.2 ` / `900808` | 24 / 32 |

`ls -l` zeigt Typ, Eigenschaften und ENTRY, `ls --json` und `attr` alle Felder. Drei
davon sind keine Formsache:

* die **Satzlänge** bestimmt die Belegung — ein Satz liegt in `Satzlänge/128`
  aufeinanderfolgenden Sektoren EINER Spur;
* die **zweite Längenangabe** ist *nicht* immer deren Kopie (bei 256/512 Byte steht
  dort 0) — mit dem falschen Wert startet ein neu geschriebener Nukleus nicht mehr;
* **LOW/HIGH/STACK** sind das, was der Lader zuteilen lässt (mehr als das Segment).
  Fehlen sie, weist UDOS die Datei mit `MEMORY PROTECT VIOLATION` ab.
  Hintergrund: `doc/udos_diskettenformat.md` §14.

> **`--segment` nimmt eine LISTE.**  Eine Programmdatei kann mehrere Speicher-
> segmente haben — `ZLINK` einer PC-1715-Diskette sechs.  Getrennt wird mit
> Leerzeichen oder Komma, geschrieben `ANFANG+LÄNGE` (hex):
>
> ```sh
> k1520disktool attr pc1715.img ZLINK \
>     --segment '4000+06A7,62A7+0002,71E9+060B,7AF5+01C9,7FBE+0001,843F+4ABE'
> ```
>
> Beim Rundlauf `get` → `put` braucht man das nicht von Hand: das Beiblatt führt
> die Liste als `segs=` mit.  Wer sie wegwirft, bekommt ein Programm zurück, das
> nicht mehr startet (`doc/udos_diskettenformat.md` §6.3).

Anzeigen und ändern lassen sie sich auch an einer Datei, die schon auf der Diskette
liegt — der Inhalt bleibt dabei unangetastet:

```sh
$ k1520disktool attr udos.hfe ZDOS
ZDOS                 Typ P1  Eigenschaften WS      5632 Byte
  ENTRY 2600   Satzlaenge 1024   zweite Laenge 1024
  SEGMENT 2600 + 5521 Byte
  LOW 2600  HIGH 3FD4  STACK 0080   Zusatz 00000000
  erstellt 'V 4.2'   geaendert '900808'

$ k1520disktool attr udos.hfe CAT --props WEL --mem 4000:5FFF:0200
```

**Von Hand angeben muss man das selten.** `get` legt zu **jeder** Datei ein
gleichnamiges `<datei>.fileinfo` daneben, und `put` liest es von selbst wieder —
beim Einfügen eines ganzen Ordners wie bei einer einzelnen Datei daraus (auch aus
der Oberfläche). Zusätzlich entsteht beim Vollexport das Sammelbeiblatt
`udos-dateiangaben.txt`. Gesucht wird in dieser Rangfolge:

1. `<datei>.fileinfo` neben der Datei — sie gehört zu *dieser* Datei und wandert
   mit ihr mit,
2. das Sammelbeiblatt im Ordner der Datei oder eine Ebene darüber,
3. ausdrückliche Schalter (`--type`, `--record-len`, …) — die gehen **immer** vor.

Findet sich nichts davon, bricht `put` bei UDOS **ab**, statt zu raten:

```
$ k1520disktool put udos.hfe NEU.DAT
Fehler: Zu 'NEU.DAT' gibt es keine Angaben (weder NEU.DAT.fileinfo noch
        udos-dateiangaben.txt). udos_ds77_26x128 braucht Typ, Satzlaenge und — bei einem
        Programm — Startadresse und Speicherangaben; ohne sie entstuende eine
        Datei, die nicht laeuft. …
```

Das ist der Kern der Sache: ohne diese Angaben ist der Dateiinhalt zwar korrekt,
die Datei aber **nicht mehr lauffähig** — und man sieht es ihr nicht an, auch die
Dateisystemprüfung nicht. Für eine *neue* Datei genügt meist
`put … --type A --record-len 128`.

Ein `.fileinfo` trägt eine Angabe je Zeile:

```
fs=udos
name=ACTIVATE
typ=P
eig=WS
start=4000
satz=1024
block=1024
rest=1024
segment=4000:1022
mem=4000:43FF:0080
zusatz=0
erst=791019
geaend=900808
```

`fs=` steht dabei nicht zur Zierde: ein `.fileinfo` einer CP/M-Datei wird auf einer
UDOS-Diskette **abgelehnt**, statt stillschweigend als UDOS-Angabe gelesen zu
werden.

> **`.fileinfo` ist Zubehör, keine Nutzdatei.** Beim Einfügen eines Ordners wird es
> ausgewertet und *nicht* mitkopiert; die Zusammenfassung nennt die Zahl
> („eingefuegt aus auszug (24 .fileinfo ausgewertet)"). Gibt man **eine einzelne**
> `.fileinfo` an, wird sie abgelehnt — das ist fast sicher ein Versehen. `--force`
> kopiert sie trotzdem.

Je Datei eine Zeile aus `schluessel=wert`-Paaren (hier umbrochen, in der Datei steht
sie in einer Zeile):

```
STATUS typ=P eig=- start=4000 satz=256 block=0 rest=256 segment=4000:813
       mem=4000:43FF:0080 zusatz=0 erst=860110 geaend=860903
ZLINK  typ=P eig=- start=8492 satz=512 block=0 rest=512 segment=4000:1703
       mem=4000:E700:0080 zusatz=262A7 erst=800630 geaend=860903
       segs=4000+06A7,62A7+0002,71E9+060B,7AF5+01C9,7FBE+0001,843F+4ABE
```

`segs=` steht nur bei Dateien mit **mehr als einem** Speichersegment — dort ist es
aber unverzichtbar: `segment=` und `zusatz=` fassen zusammen nur die ersten beiden.

Die Satzlänge und „Bytes im letzten Satz“ lassen sich **nicht** nachträglich ändern:
beide bestimmen die Sektorlage der Daten, sie zu ändern hieße die Datei neu zu
schreiben. Dafür `get` + `put --record-len …`.

## CP/M: Nutzerbereich und die drei Attributbits

CP/M 2.2 führt viel weniger — aber auch dieses Wenige steht in keiner Linux-Datei:

| Angabe | Schalter | Verzeichnisplatz |
|--------|----------|------------------|
| Nutzerbereich 0…15 | `--user 3` | Byte 0 |
| R/O — nur lesen | `--ro` / `--no-ro` | Hochbit von TYP[0] |
| SYS — Systemdatei (im `DIR` unsichtbar) | `--sys` / `--no-sys` | Hochbit von TYP[1] |
| ARCHIV | `--arc` / `--no-arc` | Hochbit von TYP[2] |

```sh
$ k1520disktool attr cpa.hfe PIP.COM --sys --ro --user 3
3:PIP.COM            Nutzerbereich 3  Attribute RO SYS    7424 Byte
  RO ja   SYS ja   ARC nein
```

Der **Nutzerbereich gehört zur Identität** der Datei, nicht zu ihren Attributen:
`--user` verschiebt sie nach `3:NAME.TYP`, und liegt dort schon eine Datei gleichen
Namens, wird der Umzug abgelehnt statt sie zu verdecken. Geändert werden immer
*alle* Extents der Datei.

Auch hier braucht man die Schalter selten: `get` legt ein Beiblatt
`cpm-dateiangaben.txt` an, `put` liest es wieder. Im Linux-Dateinamen steht für den
Doppelpunkt ein Unterstrich (`3_PIP.COM`) — der echte Name steht im Beiblatt.

```
3_PIP.COM name=3:PIP.COM attr=RS
```

Eine Zeile entsteht nur für Dateien, die *etwas zu sagen* haben; eine gewöhnliche
Datei im Bereich 0 ohne Attribute braucht keine, und ohne solche Dateien entsteht
gar kein Beiblatt.

> **Ein `.fileinfo` je Datei entsteht bei CP/M nur auf Verlangen** (`get --fileinfo`;
> in der Oberfläche der Menüpunkt *Übertragung → Bei CP/M je Datei ein .fileinfo
> anlegen*). Bei UDOS ist es immer an, weil dort ohne die Angaben eine unbrauchbare
> Datei entsteht — bei CP/M sind Nutzerbereich 0 und „keine Attribute" der
> Normalfall, den auch das echte CP/M erzeugt. `put` einer Datei ohne jede Angabe
> gelingt hier **ohne Rückfrage und ohne Warnung**; Nutzerbereich und Attribute
> lassen sich jederzeit mit `attr` nachtragen.

## Beidseitige UDOS-Disketten

Bei UDOS ist **jede Seite ein eigenes Dateisystem** — für den Anwender aber
**eine Diskette**.  Das Werkzeug öffnet beide zusammen und bildet die Trennung im
Dateisystem des Anwenders ab:

```
$ k1520disktool get udos.hfe --to auszug
auszug/
├── Side0/    ← Laufwerk 0
└── Side1/    ← Laufwerk 4

$ k1520disktool put udos.hfe auszug     # verlangt genau diese Unterverzeichnisse
```

Fehlt eines oder liegen lose Dateien daneben, bricht `put` mit Exit 4 ab und
**ändert nichts**.  Einzelne Dateien tragen das Präfix:
`get udos.hfe 'Side1/HELP.*' --to .`

Bei einem Dateisystem (jede CP/M-Diskette, auch beidseitige) ist der Ordner flach.

## SCP1700 — das CP/M-86 des A7100

Disketten des 16-Bit-Rechners **A7100** werden als `scp1700_ds80_16x256_boot` erkannt.  Ihr
Dateisystem ist gewöhnliches CP/M — Verzeichnis, Extents, Attribute, Nutzerbereich
verhalten sich wie bei einer CP/A-Diskette, und `.CMD`-Dateien sind einfach Dateien.

Besonders ist die **Physik**: Spur 0 Kopf 0 ist in FM mit **halber Datenrate**
aufgezeichnet (16 Sektoren à 128 B), alle übrigen 159 Spuren in MFM (16 × 256 B).
Das Werkzeug führt diese Rate je Spur mit, auch beim Zurückschreiben — eine mit
`create --fs scp1700_ds80_16x256_boot` angelegte Diskette bekommt eine echte FM-Bootspur.

```
$ k1520disktool ls     a7100.hfe
$ k1520disktool create neu.hfe --fs scp1700_ds80_16x256_boot
```

Hintergrund und Messwerte: `doc/scp1700_diskettenformat.md`.

## OS/M — das CP/M des P8000 (`osm_ds80_16x256_boot`, `osm_ds80_5x1024_boot`)

OS/M 3.0 (8-Bit-Teil des P8000) ist **CP/M 2.2** auf den SCP-Formaten des PC 1715:
Zylinder 0–1 System, Verzeichnis ab c2h0, 2-KB-Blöcke, 128 Plätze, kein Versatz —
Format 5 (16×256, 640K) und Format 7 (5×1024, 800K).  Gelesen wurden solche Disketten
schon immer richtig (als `scpx_ds80_16x256_boot` bzw. `cpa_auto`); die Profile bringen den Namen, die
Bootabbild-Prüfung und die leere 800K-Diskette.

* **Erkannt wird nur mit Urlader** in c0h0 Sektor 1 (s. o.).  Eine Datendiskette ohne
  Urlader bleibt `scpx_ds80_16x256_boot`/`cpa_auto`/`cpa_ds80_5x1024_daten` — das Medium unterscheidet sie nicht von
  einer SCP-Diskette, „OS/M" wäre geraten.  Der UDOS-Urlader des P8000 trägt dieselbe
  Kennung `P8000SYS`, aber anderen Code; er zählt nicht.
* **Deckungsgleich ist nicht mehrdeutig**: eine 640K-Systemdiskette passt auf `osm_ds80_16x256_boot`
  UND `scpx_ds80_16x256_boot` (gleiche Lage, Blöcke, Plätze).  Es gewinnt das Profil mit positivem
  Nachweis, eindeutig; die Gegenprobe läuft nicht.
* **Die leere 800K-Diskette** (OS/M-`FORMAT` schreibt nur 0xE5) ist Sektor für Sektor eine
  leere `cpa_ds80_5x1024_daten` (Verzeichnis ab c0h0, 192 Plätze).  `info` nennt dann „ebenso gut osm_ds80_5x1024_boot …
  dafür --fs osm_ds80_5x1024_boot".  Wer sie für OS/M füllt, sagt `--fs osm_ds80_5x1024_boot` bzw. legt sie mit
  `create --fs osm_ds80_5x1024_boot` an — sonst landet das erste `put` in den Systemzylindern.  Danach
  (Dateien ab c2h0, Systemzylinder leer) liest die CP/A-Regel sie von selbst richtig
  (`cpa_auto`, Verzeichnis ab c2h0).
* **Prüfung**: `osm.fdconf` (Warnung), wenn der FDCONF-Typ des Urladers (A:) nicht zur
  Geometrie passt — die Diskette sähe heil aus und startete am P8000 falsch.
* **Namen mit `/`** (`GW/ZSID.DOC`, aus WEGA übertragen) sind echte Befunde
  (`cpm.dir.name`); `get` macht daraus `GW_ZSID.DOC`.
* **Format 6 (9×512, 720K)** gibt es noch nicht (`osm720`, AP 5 des Entwurfs).

## SCPX 8915 — Disketten des K8915

Das BIOS des K8915 hat einen **festen** DPB: Verzeichnis ab Zylinder 2 (OFF 2),
128 Plätze, 2-KB-Blöcke — auch auf einer Diskette ohne Systemspuren.  Erkannt wird das
von selbst (`cpa_auto`, 4 Systemspuren, 128 Plätze), sobald die Diskette Systemspuren
trägt oder der K8915 darauf geschrieben hat; B: in 16×256 ohnehin immer.

Die Ausnahme ist eine **leere**, frisch formatierte 5×1024-Diskette: Sektor für Sektor
dieselbe wie eine leere CP/A-Datendiskette.  Das Werkzeug nimmt dann `cpa_ds80_5x1024_daten`
(Verzeichnis ab Zylinder 0, 192 Plätze) und sagt es:

```
$ k1520disktool info leer.hfe
Dateisystem: cpa_ds80_5x1024_daten
Medium:      Verzeichnis leer — ebenso gut scpx8915_ds80_5x1024_boot (…); dafuer --fs scpx8915_ds80_5x1024_boot
```

Soll sie für den K8915 gefüllt werden, **muss** es beim ersten Schreiben gesagt werden —
sonst liegt das Verzeichnis dort, wo der K8915 seine Systemspuren erwartet, und er sieht
keine Datei:

```
$ k1520disktool put leer.hfe BRIEF.TXT --fs scpx8915_ds80_5x1024_boot
$ k1520disktool create neu.hfe --fs scpx8915_ds80_5x1024_boot
```

Danach erkennt das Werkzeug die Diskette ohne `--fs`.  `scpx8915_ds80_5x1024_boot` selbst wird nie
erkannt (`detect: false` im Katalog), eine CP/A-Diskette geht also nie als K8915-Diskette
durch.

## UDOS1715 — dieselbe Familie, anderes Dateisystem

Disketten des **PC 1715** tragen UDOS mit dem Treiber **NDOS**; erkannt werden sie
als `udos1715_ds80_16x256`.  Der Grund für den Unterschied ist der µPD765-Controller des
PC 1715: er kann nichts hinter die Daten-CRC schreiben, also steht die Verkettung
in eigenen *Zeigersektoren* innerhalb der Diskette.  Fürs Werkzeug heißt das:

* **Ein Datenträger, kein `Side0`/`Side1`** — eine „Spur" umfasst beide Seiten
  eines Zylinders (32 Sektoren à 256 B).  Der Auszugsordner ist flach.
* **`.img` ist erlaubt** — es steht nichts außerhalb der Sektoren.
* **Namen müssen mit einem Buchstaben beginnen** (Handbuch §3.1), bis 32 Zeichen.
* Dateityp, Eigenschaften und der übrige Kopfsektor sind dieselben wie bei
  UDOS/ZDOS; `--type`, `--props`, `--entry`, `--record-len`, `--segment`, `--mem`
  und das Beiblatt `udos-dateiangaben.txt` gelten unverändert.

```
$ k1520disktool ls     pc1715.img
$ k1520disktool create neu.img --fs udos1715_ds80_16x256 --label SYSTEM
$ k1520disktool put    neu.img auszug/
```

| Dateisystem | Format | Kapazität |
|-------------|--------|-----------|
| `udos1715_ds80_16x256` | 80 Spuren doppelseitig, 16×256 | 640 KB |
| `udos1715_ss80_16x256` | 80 Spuren einseitig, 16×256 | 320 KB |
| `udos1715_ss40_16x256` | 40 Spuren einseitig, 16×256 | 160 KB |
| `udos_p8000_ds80_16x256` | wie `udos1715_ds80_16x256`, Füllung des **P8000** (UDOS 3.x) | 640 KB |
| `udos50_ds80_16x256` | wie `udos1715_ds80_16x256`, Füllung des **A5120 unter UDOS 5.0** | 640 KB |

Die drei 640-KB-Profile beschreiben dieselbe Diskette.  Unterschieden werden sie an
**einer** Stelle: Spur 17H (23), Sektor 0 — dem ersten Sektor des Belegungsplans —,
Bytes 158H…176H zwischen den 80 Spureinträgen und dem „belegt"-Zähler.  Der PC 1715
füllt sie mit `00`, der P8000 mit `00 00 00 00` + 27 × `77H`, UDOS 5.0 mit `FFH`
(Katalogfeld `ndos_fill`).  `ls`/`info` nennen deshalb den Rechner, und `create` schreibt
die Füllung des gewählten Profils.

Voller Aufbau: `doc/udos1715_diskettenformat.md` — er stammt aus dem Handbuch, das
auf so einer Diskette selbst liegt (`UDOS.TEXT`).

## Ein echtes Laufwerk: `k1520disktool --physical`

Liegt ein Greaseweazle am Rechner, geht dasselbe mit der **eingelegten Diskette**
statt mit einem Abbild:

```sh
k1520disktool --physical ls -l
k1520disktool --physical save-as sicherung.hfe        # VOR jedem Schreibversuch
k1520disktool --physical --write put NEU.TXT
k1520disktool --physical --drive 0 --cyls 40 --double-step ls
k1520disktool --physical --rate 500 --rpm 360 --drive-rpm 300 save-as hd.hfe   # 1,2M im 300-U/min-Laufwerk
k1520disktool --physical archive archiv.zip --label "UDOS 4.3 Nr. 7"
k1520disktool --physical --write write-image system.hfe   # Abbild → Diskette
```

Befehle: `ls`, `info`, `check`, `get`, `put`, `rm`, `save-as`, `archive`, `rewrite`,
`write-image`.
Sitzungsschalter: `--drive a|b|0…3`, `--cyls`, `--heads`, `--rate`, `--rpm`, `--drive-rpm`,
`--double-step`, dazu `--fs`, `--raw`, `--no-verify`, `--label`, `-q`.

* **`archive` ist der Weg für eine Sammlung**: es packt dasselbe Bündel wie die
  Oberfläche — Abbild als `.hfe`, alle Dateien, das lesbare Inhaltsverzeichnis und
  das maschinenlesbare `diskarchive.yaml`. `--label` ist der **Aufkleber** (ohne ihn
  gilt der Datenträgername); er benennt auch die Dateien im Archiv, denn eine
  physische Diskette hat keinen Dateinamen.
* **Herkunft und Beschreibung im Archiv** (`archive`, ebenso `python3 -m app.disktool.archive
  <abbild> <archiv.zip> [--bezeichnung T] [--ohne-abbild] [--text] [--force]`):
  `--herkunft-datei meta.yaml|json` (Schlüssel/Wert -> `provenance:` in `diskarchive.yaml`),
  `--herkunft schluessel=wert` (mehrfach, überschreibt die Datei; Schlüssel nur `a-z0-9_`;
  `hinweise=` hängt eine Zeile an), `--beilage datei.txt[=name]` (mehrfach; Beiblatt an der
  Wurzel der `.zip`, nie unter `dateien/`; Text bis 4 MiB, Latin-1/UTF-8 wird erkannt, sonst
  `--beilage-kodierung`; `--beilage-binaer datei[=name]` legt eine Binärdatei unverändert ab, gleiche Namens- und Größenregeln, bis 4 MiB). Ungültige Angaben (Pfadanteile, `..`, Namenskollision, Binärdatei,
  zu groß, schlechter Schlüssel) enden mit Exit 2, bevor das Laufwerk angefasst wird.
* **`save-as` und `archive` ersetzen keine vorhandene Datei** — dafür `--force`.
  Der Aufruf bricht ab und erfindet keinen Ausweichnamen; geprüft wird, **bevor**
  das Laufwerk anläuft (sonst kämen zwei Minuten Einlesen und danach der Abbruch).
* **Archive werden unteilbar geschrieben** (`<ziel>.part`, geprüft, dann umbenannt):
  ein Abbruch lässt ein vorhandenes Archiv unverändert.
* **`--progress=json`** (bei `python3 -m app.disktool.archive`, `--physical archive` und `--physical write-image`,
  für Programme): stdout trägt ausschliesslich je Zeile ein JSON-Objekt mit `art`
  `fortschritt` (`anteil` 0…1, `text`), `meldung` (`text`), `fertig` (`archiv`,
  `sha256` der `.zip`) oder `fehler` (`kennung`, `text`); die Ausgangswerte bleiben.
  Kennungen: `angaben_ungueltig`, `ziel_vorhanden`, `abbild_fehler`, `schreiben`,
  `laufwerk_fehlt`, `laufwerk`, `abgebrochen` (nach `SIGTERM`, Ausgang 143), `intern`.

* **`write-image <abbild>` schreibt ein Abbild auf die eingelegte Diskette** — das
  Gegenstück zu `save-as` und dasselbe wie *Physische Diskette überschreiben…* in der
  Oberfläche.  **Ihr bisheriger Inhalt geht verloren**; gelesen wird sie vorher nicht,
  sie darf also unformatiert sein.  Zylinder und Köpfe kommen aus dem Abbild
  (`--heads 1` schreibt nur Seite 0); HD-Abbilder brauchen `--rate 500` samt `--rpm`,
  sonst wird abgelehnt.  Das Abbild wird geprüft, **bevor** das Laufwerk anläuft.  Ohne
  erkanntes Dateisystem nur mit `--raw`.  Mit `--progress=json` endet der Lauf mit
  `{"art": "fertig", "abbild": …, "spuren": n}`.
* **Ohne `--write` ist die Diskette schreibgeschützt.** `put`, `rm`, `rewrite` und
  `write-image` lehnen ab, **bevor der Motor anläuft** — ein Original ist meist ein Einzelstück.
* **Alles dauert**: eine Spur 0,5–0,8 s, die ganze Diskette gut zwei Minuten. Der
  Fortschritt geht auf **stderr**, stdout bleibt maschinenlesbar
  (`--physical ls | wc -l`). `-q` schaltet ihn ab.
* Nach jedem Schreiben wird **zurückgelesen und verglichen**; nimmt die Diskette die
  Daten nicht an, endet der Aufruf mit Exit 1 und nennt die Spur.

> Das ist **nicht** `k1520disktool-cli`: das C++-Werkzeug spricht nur Abbilder an.
> Den Adapter bedient die Python-Seite (`app/gw/`) — der Kern kennt ihn nicht.
> Voraussetzung ist das freiwillige Paket:
> `pip install "git+https://github.com/keirf/greaseweazle.git@v1.23"`.

## Was das Werkzeug zusichert

* **Passt es nicht, wird gar nicht erst geschrieben.**  Vor jeder Stapeloperation
  läuft die Platzprüfung; ein Fehlschlag mittendrin wird zurückgerollt.
* **Sicherungskopie** `<name>~` beim ersten Zurückschreiben (`--no-backup` aus).
* **Kein Raten — und wo gerechnet wird, steht es dabei.**  Passt kein Eintrag in
  `data/formats.yaml`, wird die Geometrie vermessen und die Diskette **nur lesend**
  geöffnet (s. u.); geht auch das nicht, bricht das Öffnen ab und nennt die
  **gemessene** Geometrie — die Meldung taugt direkt als Vorlage für den fehlenden
  Katalogeintrag.
* **UDOS auf `.img` wird abgelehnt**: der Sektorkontrollblock steht hinter der
  Daten-CRC, ein rohes Sektorabbild verlöre die gesamte Dateiverkettung.
* **Beim Lesen kann nichts kaputtgehen**: `ls`, `get`, `info`, `check` und
  `save-as` öffnen das Abbild **schreibgeschützt** — der Schutz reicht bis in die
  Container-Schicht, die dann selbst beim Schließen nichts schreibt.  Nur `put`
  und `rm` öffnen schreibend; dort ist der Aufruf schon der bewusste Schritt.
  In der Oberfläche entspricht dem *Diskette ▸ Schreibschutz* (Strg+R), der beim
  Öffnen gesetzt ist; rechts in der Statuszeile steht, woran man ist.

## Wenn kein Profil passt: `cpa_auto`

Für eine CP/A-Diskette **braucht** es keinen `filesystems:`-Eintrag.  Findet die
Erkennung keinen, rechnet das Werkzeug den DPB nach derselben Regel aus, mit der
auch das CP/A-BIOS beim LOGIN arbeitet: Sektorlängencode der Datenspur, Spurzahl,
ein-/beidseitig, Inhalt der Spur 0 → Systemspuren, Blockgröße, Verzeichnisplätze
(`doc/design/13_k1520disktool.md` §6.4, Analyse in `doc/cpa_format_detection.md`).
Das Dateisystem heißt dann `cpa_auto`, und `info` sagt, was herauskam:

```
$ k1520disktool info neu_formatiert.hfe
Format:      k5601_ss80_26x128
Dateisystem: cpa_auto
Medium:      nach der CP/A-Regel abgeleitet — 2 Systemspuren, 2048-B-Bloecke,
             128 Verzeichnisplaetze, Versatz 6
```

Ein **benanntes** Profil geht vor; mit `--fs cpa_auto` lässt sich die Regel
trotzdem erzwingen (z. B. um sie gegen ein Profil zu halten).  **Eine Ausnahme:** hat
das benannte Profil ein ganz LEERES Verzeichnis und findet die Regel an ihrer Stelle
belegte Plätze, gilt die Regel — so macht es das CP/A-BIOS auch (Spur 0 leer ⇒ an der
ersten Datenspur nachsehen).  Der Fall ist eine K8915-Diskette ohne Systemspuren,
auf die der K8915 geschrieben hat (s. „SCPX 8915“).

Zwei Dinge, die dabei auffallen können:

* *„Verzeichnis nicht angelegt (Füllbyte 0xF6)"* — die Diskette ist formatiert, aber
  nie eingerichtet worden.  Sie gilt als leer, was sie auch ist.
* *„die Diskette trägt ein MS-DOS-Dateisystem (FAT)"* — heute nur noch bei einem FAT-Dateisystem, das
  keine Diskette sein kann (**FAT16/FAT32**, BPB ohne Sinn).  Gewöhnliche DOS-Disketten (FAT12) liest und
  schreibt das Werkzeug, s. „MS-DOS / PC-DOS / DCP (FAT12)".

## MS-DOS / PC-DOS / DCP (FAT12) — `dos_ss40_8x512 … dos_ds80_36x512_ed`

Jede Diskette, die ein DOS (PC-DOS, MS-DOS, DCP des A7150/PC 1834, Windows) angelegt hat: 160K, 180K, 320K, 360K (40×2 und
80×1), 640K, 720K, 800K, 1,2M, 1,44M, 2,88M.  Die Lage steht im **BPB** des Bootsektors, nicht im Katalog; BPB-lose Disketten
(DOS 1.x/2.0) erkennt das Werkzeug an Größe und Medienkennung.  Voller Entwurf: `doc/design/44_fat12.md`.

```sh
k1520disktool ls  a7150_dcp33.hfe -l          # Attr (d r h s a), Größe, Datum, Pfad; (8.3-Kurzname) bei langem Namen
k1520disktool get a7150_dcp33.hfe '*' --to x  # Ordner werden Ordner; die Dateizeit wird die der DOS-Datei
k1520disktool put dos.img ordner              # rekursiv, auch leere Ordner; Datum der Linux-Datei wandert mit
k1520disktool put dos.img datei --lfn         # lange Namen erzwingen (--no-lfn: nie; Vorgabe: automatisch)
k1520disktool mkdir dos.img a/b/c ; rm dos.img 'a/*' a   # tiefste Pfade zuerst; ein Ordner nur leer
k1520disktool attr dos.img IO.SYS --ro --hid --sys       # --arc, --mtime SEKUNDEN(UTC) gelten ebenso
```

* **Namen sind Pfade mit `/`**, Gross-/Kleinschreibung ist beim Suchen egal.  Lange Namen (VFAT) werden gelesen und
  geschrieben; ob *automatisch* geschrieben wird, entscheidet die OEM-Kennung (Windows/Linux ja, DCP/MS-DOS 3–6 nein,
  weil ein altes DOS die Einträge als versteckte Systemdateien mitschleppt).  Verboten: `\ / : * ? " < > |`, DOS-Gerätenamen
  (`CON`, `NUL` …), Namen mit Punkt/Leerzeichen am Ende.
* **Datum/Uhrzeit** hat DOS ohne Zeitzone; das Werkzeug rechnet mit der Ortszeit des Rechners (Genauigkeit 2 s).
* **Platz:** die Prüfung vor dem Schreiben rechnet Cluster (Rundung), neue Ordner und Verzeichnisplätze; die Wurzel hat
  eine feste Zahl Einträge (z. B. 112 bei 720K) — ein langer Name braucht mehrere.  Scheitert es, bleibt die Diskette
  unverändert.
* **Hochdichte 1,2M/1,44M (500 kbit/s) gehen in allen Containern** (`.img`, `.hfe`, `.dmk`, `.cqm`, `.td0`, `.imd`); die Datenrate steht
  dabei in der Datei (HFE-Kopf 500, IMD-Modus, TD0-Rate).  **2,88M (ED) nur als `.img`.**  Der Emulator weist HD-Disketten beim
  Einlegen ab (kein Robotron-Laufwerk kann 500 kbit/s); im DiskTool lassen sie sich bearbeiten.
* `check`/`fsck`: BPB, FAT-Kopien, Ketten, Kreuzverweise (Reparatur *kopiert* die gemeinsamen Cluster — ohne Datenverlust),
  verlorene Cluster (`FILEnnnn.CHK`), Größen, `.`/`..` — Kennungen `fat.*` (Entwurf 44 §9).  `recover` kennt FAT noch nicht.

### Bootfähige DOS-Diskette

```sh
# wie DOS `SYS`: Bootsektor + Systemdateien einer Systemdiskette auf eine LEERE Diskette
k1520disktool create neu.img --fs dos_ds80_9x512 --label MEINE
k1520disktool sys    neu.img a7150_dcp33.hfe              # IO.SYS + DCDOS.SYS, Attribute und Zeit bleiben
# oder von Hand: hinterlegter Lader, danach die Systemdateien in der Reihenfolge, die der Lader sucht
k1520disktool create neu.img --fs dos_ds80_9x512 --boot data/bootsektoren/boot_dos_dcp33_a7150.bin
k1520disktool put neu.img IO.SYS DCDOS.SYS ; k1520disktool attr neu.img IO.SYS --ro --hid --sys
k1520disktool boot-get a7150_dcp33.hfe lader.bin             # den Bootsektor einer vorhandenen Diskette sichern
```

Der Bootsektor trägt den **BPB der Diskette**: beim Schreiben (`create --boot`, `boot-put`, `sys`) ersetzt das Werkzeug dessen
Felder durch die der Zieldiskette — ein DCP-Lader von 720K funktioniert so auch für 360K.  Hinterlegt sind die Lader
`DCP 3.3`/`DCP 3.20` (A7150: `IO.SYS` + `DCDOS.SYS`), `DCP 3.2/3.3` (PC 1834/A7150: `BIO.COM` + `DOS.COM`) und `MDISK`
(`data/bootsektoren/boot_dos_*.bin`).  Ohne `--boot` entsteht ein Sektor „Non-System disk or disk error" — eine reine
Datendiskette, die der PC mit dieser Meldung ablehnt.  **`sys` verlangt eine leere Ziel­diskette** (die Lader erwarten die
Systemdateien an den ersten Verzeichnisplätzen und zusammenhängend am Anfang des Datenbereichs).

## CopyQM (`.cqm`) lesen und schreiben

`.cqm` verhaelt sich wie `.img`: `put`/`rm`/`mkdir`/`repair`/`create`/`save-as` gehen, beim
Oeffnen ist die Diskette (wie immer) geschuetzt, `put`/`rm` heben es auf.  Geometrie kommt aus
dem Abbild, nicht aus einem Format; geschrieben wird nur, was sich als gleichmaessiger
MFM-Sektorstrom darstellen laesst (`rawCompatible`, einheitliche Sektorzahl/-groesse, keine
unformatierte Luecke).  Sonst bricht der Befehl mit ausdruecklicher Begruendung ab ("CopyQM unterstuetzt keine gemischten
Formate", "… Sektorkontrollbloecke von UDOS …", "… nur MFM …", "… unformatierte …") und die Datei bleibt
unveraendert.  Kommentar, Bezeichnung, Etikett, Interleave/Skew eines geladenen Abbilds
bleiben erhalten (auch bei `save-as x.cqm y.cqm`); ueber `.hfe` und zurueck gehen sie
verloren (neuer Standardkopf).  Nicht moeglich: UDOS (Gap-Verkettung), CP/A-Disketten mit
128-B-Systemspuren (gemischte Geometrie, z. B. `create … --fs cpa_ds80_5x1024_boot`), FM-Disketten.

```
k1520disktool create neu.cqm --fs scpx_ds80_16x256_boot
k1520disktool put neu.cqm PIP.COM
k1520disktool save-as alt.hfe kopie.cqm      # und zurueck: save-as kopie.cqm neu.hfe
```

## TeleDisk (`.td0`) und ImageDisk (`.imd`) lesen und schreiben

Beide Container sind Sektorlisten je Spur (Entwurf `doc/design/38_td0_imd.md`) und verhalten sich
wie `.cqm`/`.img`: lesen immer, `put`/`rm`/`mkdir`/`repair`/`create`/`save-as` nach demselben
Muster, beim Oeffnen geschuetzt, kein erzwungener Schreibschutz.  Anders als `.img`/`.cqm` tragen sie
gemischte Geometrie (CP/A-Systemspuren mit 128 B plus Datenspuren), FM- und MFM-Spuren, die
Sektorreihenfolge (Interleave), geloeschte Marken und Datenfehler.  `info` zeigt eine Zeile
`TeleDisk: …` bzw. `ImageDisk: …` (Version, Datum, Kommentar, Spuren/Sektoren, Hinweise).
Kommentar, Datum und (TD0) Pseudosektoren eines geladenen Abbilds bleiben bei `save-as x.td0 y.td0`
und beim Zurueckschreiben erhalten.  `.td0` wird immer **unkomprimiert** (`TD`) geschrieben, auch wenn
die Quelle gepackt (`td`) war.  Nicht darstellbar (Befehl bricht mit Begruendung ab, Datei bleibt):
UDOS (Gap-Verkettung), unformatiertes Medium, ID-CRC-Fehler, bei `.imd` gemischte Sektorgroessen
in einer Spur.  Eine leere (unformatierte) Diskette laesst sich in diesen Containern nicht anlegen.

```
k1520disktool info scp07.td0
k1520disktool create neu.imd --fs scpx_ds80_16x256_boot
k1520disktool save-as scp07.td0 scp07.hfe     # und zurueck: save-as scp07.hfe kopie.td0
```

## tar-Disketten und `tar-satz`

84 der 142 P8000-Abbilder (`doc/design/35_cqm.md` §4a) tragen einen rohen `tar`-Strom ab
Sektor 0 statt eines Dateisystems. Profil `tar_ds80_9x512` (auch in einer `.cqm`). **Schreibbar ist ein abgeschlossenes Archiv** (Kopf bei
Sektor 0 UND Endmarke) und die leere tar-Diskette — eine tar-Diskette ist ein **Satz mit einem Abbild**
(Entwurf 37, Vereinheitlichung): `put`/`rm`/`mkdir`/`attr` bauen den Strom aus dem
Archivmodell (`TarArchiv`) jedes Mal NEU (V7-Köpfe, Namen ≤ 100, Verzeichnisse als Typ `5`, `.fileinfo`
`fs=tar` wird gelesen, sonst 0644/0755, uid/gid 0, Zeit jetzt). Folgeteil, abgeschnittenes Archiv und
Archiv ohne Endmarke bleiben nur lesbar (die Meldung nennt den Weg). Die Änderung liegt im Speicher und
geht mit dem Speichern (jedes Kommando, das schreibt, ruft `flush`) in **dasselbe Abbild** zurück
(Container und Format bleiben, `<abbild>~` einmal je Sitzung); passt der neue Strom nicht mehr auf
EINE Diskette, meldet das Speichern den Weg (`tar-satz-save … -o`, nummerierte Abbilder) und schreibt nichts. `create` eines belegten
`tar_ds80_9x512` bleibt unmöglich, Erkennung zuletzt, nach CP/A-Regel und allen echten
Dateisystemen. `ls -l`, `get`, `info`, `check` wie bei WEGA (UNIX-Spalten, `.fileinfo`
mit `fs=tar`). Befunde: `tar.abgeschnitten` (Warnung; Teilstück bleibt lesbar),
`tar.fortsetzung`, `tar.pruefsumme` (Fehler), `tar.doppelt`, `tar.pfad` (Hinweis).

```
k1520disktool tar-satz ariane1.cqm ariane2.cqm            # Namen des ganzen Stroms
k1520disktool tar-satz -l w11data1.cqm … w11data7.cqm      # ls -l
k1520disktool tar-satz ariane1.cqm ariane2.cqm --to aus/   # vollstaendig entpacken
```
Die Datenstroeme werden in der angegebenen Reihenfolge verkettet; die Reihenfolge
bestimmt der Aufrufer (Satznamen). Exit 1 nur bei einem Befund `Fehler`.

### `tar-satz-save` und `tar-satz-neu` — einen Satz bearbeiten (Entwurf 37, T2)

```
k1520disktool tar-satz-neu --format k5601_ss40_16x256 satz.hfe --put datei=ziel/name --mkdir ordner
k1520disktool tar-satz-save satz1.hfe satz2.hfe satz3.hfe --rm alt.bin --put neu.bin       # zurueck unter den eigenen Namen
k1520disktool tar-satz-save e.img -o gross.hfe --put riesig.bin    # tar-Diskette laeuft ueber -> Satz gross1.hfe, gross2.hfe, …
k1520disktool tar-satz-save satz1.hfe satz2.hfe -o neu.cqm --dry-run   # nur den Plan zeigen
```
Der Satz wird als Ganzes geoeffnet (ein Strom im Speicher); die Schritte `--put QUELLE[=ZIEL]` (Ordner =
`insertAll`), `--rm NAME`, `--mkdir NAME`, `--attr NAME` (mit `--mode/--uid/--gid/--mtime`) laufen in der
Reihenfolge der Kommandozeile, ohne Diskettengroessen-Grenze.  Gespeichert wird auf Abbilder GLEICHEN Formats
(einheitliche Katalogformate: `tar-satz-neu` lehnt gemischte wie `cpa_ds80_5x1024_boot` ab): die Nummer steht am Ende des
Basisnamens **vor** der Endung (`name1.hfe`, `name2.hfe`, …; Container je Endung `.img|.hfe|.dmk|.cqm`), das letzte
Abbild ist mit Nullen aufgefuellt.  Ohne `-o` gelten die Namen des Satzes (Ziffern am Ende des ersten Abbilds
entfallen: `ariane1.cqm` → `ariane.cqm`).  Gespeichert wird alles-oder-nichts (erst Hilfsdateien, dann
Umbenennen); ein vorhandenes Abbild gleichen Namens wird einmal als `<name>~` gesichert.  **Alte, nicht mehr
gebrauchte Nummern werden nie geloescht** (`Hinweis:` auf stderr nennt sie).  Satz-Volumes lassen sich nicht direkt
auf eine physische Diskette schreiben (`DiskVolume::physischSchreibenGrund`); Weg: speichern, Einzelabbilder
oeffnen, je Abbild schreiben.  Kern-API: `DiskVolume::tarSatzNeu/tarZuSatz/tarSatzPlanen/tarSatzSpeichern`.
Ein `.img` mit kleiner, mehrdeutiger Geometrie wird beim Oeffnen geraten (Abbild hat keine Geometrie) — fuer
Saetze `.hfe/.dmk/.cqm` bevorzugen.

### tar im MUTOS-8000-Layout (`tar_ss77_26x128`, `tar_fm_ss77_26x128`)

Die alten Namen (`mutos8k_fm`, `mutos8k_mfm`, `mutos77`, `mutos80`, `tar_mutos8k_{fm,mfm}[_leer]`) gelten als Alias (`aliases:` in `data/formats.yaml`, `FsCatalog::find`; Wächter `FsCatalog.AlteProfilnamenLoesenAlsAliasAufDasNeueProfilAuf`), stehen aber in keiner Liste und nie als Erkennungsergebnis.

Das `tar` des MUTOS schreibt auf das Rohgeraet `/dev/rrkN` — in der Blockabbildung `Mutos8kDev` (ab Zylinder 1, verschraenkt), 494 Bloecke = 252 928 B je Diskette —, NICHT
linear ab Zylinder 0 wie `tar_ds80_9x512`.  Dafuer gibt es die Profile `tar_ss77_26x128` (K5601, Format `udos_ss77_26x128`) und `tar_fm_ss77_26x128` (8″, `mf3200_26x128`), je mit `…_leer`.  Gelesen und
geschrieben wie jede tar-Diskette; das Layout erkennt `tar-satz`/`info` am ersten Abbild von selbst (tar-Kopf bei Block 0):

```
k1520disktool tar-formate                                     # nennt beide Profile (252928 B)
k1520disktool create leer.hfe --fs tar_ss77_26x128_leer       # leere tar-Diskette (Datenbereich Null, Zyl. 0 bleibt E5); fm: tar_fm_ss77_26x128_leer
k1520disktool tar-satz-neu --format tar_ss77_26x128 satz.hfe --put a.bin --put b.bin    # -> satz1.hfe, satz2.hfe, …  (je 494 Bloecke)
k1520disktool tar-satz mutos1.hfe mutos2.hfe -l               # von MUTOS (tar cf - | dd) geschriebener Satz
k1520disktool tar-satz mutos1.hfe mutos2.hfe --format tar_ss77_26x128   # Layout vorgeben (z. B. .img, FM)
```
Unter MUTOS: `tar tvf /dev/rrk0`, `tar xvf /dev/rrk0`; ein Satz ueber `(dd if=/dev/rrk0 bs=512 count=494; <Diskette tauschen>; dd …) | tar xvf -`.  Ein `.img` ist ohne Angabe MFM.
Einzelheiten, Fallen (`tape read error` am Mediumende, `sync` vor dem Tausch): `doc/merkposten/tar_satz.md` Nr. 17, `doc/design/39_mutos8000.md` A5b.

**8x512 (DISK-Satz 1987, Ladediskette `…_k5601_8x512`): `tar_ss77_8x512`** (Format `mutos_ss77`, 5¼″ MFM) mit `…_leer`.  Dort rechnet der Treiber LINEAR: Block n = Zylinder 1 + n/8,
Sektor-ID n mod 8 + 1, 76 Zylinder = **608 Blöcke = 311 296 B** je Diskette (der Kernel lehnt Block ≥ 608 ab, auch auf einer 80-Zylinder-Diskette).  Aufrufe wie oben mit dem anderen Namen:
```
k1520disktool create leer.hfe --fs tar_ss77_8x512_leer
k1520disktool tar-satz-neu --format tar_ss77_8x512 satz.hfe --put a.bin --put b.bin    # -> satz1.hfe, satz2.hfe, …  (je 608 Bloecke)
k1520disktool tar-satz mutos1.hfe mutos2.hfe -l               # Layout wird am ersten Abbild erkannt (auch .img/.td0/.imd, nicht .cqm: gemischte Geometrie)
```
Unter MUTOS (8x512-Ladediskette): `tar tvf /dev/rrk0`, ein Satz `(dd if=/dev/rrk0 bs=512 count=608; <tauschen>; dd …) | tar xvf -`.  `tar` braucht dort die lauffähige `pwd` (die der DISK-ROOT-TD0 hängt:
`bau_8x512.py` → `…_root_8x512.hfe`).  Das UNIX-Dateisystem derselben Geometrie ist `mutos8k_ss77_8x512` (`create` begrenzt es auf 608 Blöcke, auch auf `mutos8k_ss80_8x512`).  `doc/design/39_mutos8000.md` A5c.

### `tar-export`, `tar-put` und die leere tar-Diskette `tar_ds80_9x512_leer`

```
k1520disktool tar-export <abbild> <ziel.tar>   # Rohinhalt der Diskette als .tar
k1520disktool create x.cqm --fs tar_ds80_9x512_leer    # leere 720K-tar-Diskette (img|hfe|dmk|cqm)
k1520disktool tar-put x.cqm quelle.tar         # .tar wird das Archiv der LEEREN Diskette (Container), --dry-run nur beurteilen
```
`tar-export`: die 512-Byte-Bloecke des Stroms 1:1. Beginnt die Diskette mit einem gueltigen
tar-Kopf, wird die Struktur abgelaufen und der Export endet hinter der Endmarke (zwei
Nullbloecke an einer Kopfposition); sonst — auch bei einem Folgeteil, dessen Dateidaten
Nullbloecke enthalten koennen — der ganze Strom. Geht an tar-Disketten und an roh geoeffneten
(kein Dateisystem erkannt), nicht an Disketten mit Dateisystem, nicht an einem leeren Archiv, nicht
an einem `tar-satz` aus mehreren Abbildern (eine tar-Diskette exportiert ihren Strom einschliesslich
nicht gespeicherter Aenderungen).

`tar_ds80_9x512_leer` ist ganz Null und wird nur dann so erkannt (VOR der CP/A-Regel, die eine
Null-Diskette sonst als „CP/A, Fuellbyte 0x00“ liest; `--fs cpa_auto` uebersteuert); das Profil bleibt,
weil sonst eine leere tar-Diskette beim Oeffnen nicht von einer CP/A-Diskette zu unterscheiden waere
(Erkennung ganz Null, `create`, `info`).  **Es gibt keinen Sonderweg „genau EIN .tar“ mehr:** `tar-put`
ist eine duenne Huelle ueber `DiskVolume::tarDateiBeurteilen` + `tarDateiAblegen(AlsContainer)` + Speichern.
Es legt die `.tar` als **Container** auf ein LEERES Archiv (ihr Inhalt wird das Archiv); auf einem Archiv
mit Inhalt, bei einer Datei ohne tar-Kopf am Anfang (Folgeteil) und bei einer Datei, die kein Vielfaches von
512 Byte ist, scheitert es mit Grund (als Datei kommt eine `.tar` per `put` hinein); passt der Container
nicht auf EIN Abbild, nennt es `tar-satz-neu … --tar-container`.  Ein erster Kopf ohne V7 (ustar-Magic, pax,
GNU-Langname, 100-Zeichen-Name, binaere Groesse) ergibt eine **Warnung auf stderr**, abgelegt wird trotzdem.
Die Diskette ist danach **nicht** schreibgeschuetzt und bearbeitbar (`put`, `rm` …), ein zweites
`tar-put` scheitert mit „nicht leer“. Rundlauf: siehe Handbuch („tar-Archive
herausholen, bearbeiten und zurueckschreiben“).

Passende Archive unter Linux: `tar --format=v7 -b 20 -cf wega.tar -C ordner .`, danach
`split -b 737280 -d -a 2 --additional-suffix=.tar wega.tar wega_part`; Zusammensetzen und
Entpacken: `cat wega_part*.tar | tar -xvf - -C ziel`.  **Nicht** `tar --format=v7 -M -L 720K`:
GNU tar bricht damit ab („GNU features wanted on incompatible archive format“), und mit einem
GNU-Format schreibt `-M` Fortsetzungsköpfe (Typ `M`), die kein V7 sind.  Die Rezepte stehen
mit Begründung im Handbuch (Abschnitt „Passende tar-Dateien unter Linux erzeugen und entpacken“).

## GIDE-Platten (Poppe / Kingstener) — `--gide-layout`, `--laufwerk`

Ein IDE-Plattenabbild der GIDE-Karte (`.img` oder `.img.gz`, mindestens 65 472 Sektoren ≈ 33 MB — nie eine Diskette) trägt **CP/M-Laufwerke**; wie sie aufgeteilt sind, bestimmt der
Gast-Treiber, und die beiden bekannten Layouts sind **unverträglich** (ein falscher Treiber vernichtet Daten): **`poppe`** (`GIDEHP…`, auch der im CP/A-BIOS eingebaute; bis 8 Laufwerke `lw0`…`lw7` je 8 MB,
`lw0` mit 2 Systemspuren) und **`kingstener`** (`gidn`; 1 Laufwerk `lw0`, jeder 128-B-Satz vierfach im 512-B-Hostsektor).  Das Werkzeug erkennt das Layout **nur lesend** aus den Verzeichnissen und rät nie
(`--gide-layout auto`, Vorgabe); bei Mehrdeutigkeit oder Unformatiertem scheitert `auto` mit Begründung (Exit 2), nichts wird geschrieben.  Namen: `lw0/NAME.EXT` (Nutzerbereich `lw0/3:NAME.EXT`).

```sh
k1520disktool create x.img.gz --gide-layout poppe [--sectors N] [--laufwerk N]   # leeres Abbild; Verzeichnisse aller (bzw. des einen) Laufwerke formatiert
k1520disktool ls|info|check|fsck x.img.gz [-l] [--full] [--json]               # Layout, Laufwerke, Dateien, Pruefung (fsck nur pruefend)
k1520disktool get  x.img.gz 'lw0/*' --to dir [--force]                         # Dateien nach dir/lwN/NAME (Nutzerbereich N: dir/lwN/uN/NAME)
k1520disktool put  x.img.gz DATEI... --as lw1[/NAME] | --laufwerk 1            # Kingstener: ohne --as
k1520disktool rm   x.img.gz 'lw1/*.COM' | NAME --laufwerk 1
k1520disktool format x.img.gz --gide-layout poppe --laufwerk 2 [--force]       # Verzeichnis leeren (ERADIR/GIDN /F); --force: auch wo Daten stehen
```

Nur bei erkanntem oder vorgegebenem Layout wird geschrieben, nur an Laufwerke mit plausiblem Verzeichnis; `format` verlangt `--gide-layout` und verweigert über Dateien, über fremden Daten und auf einer
Platte, die nach dem anderen Layout formatiert ist (ohne `--force`).  Eine fremde Sperre `<abbild>.lock` (laufender Emulator) macht das Abbild nur lesbar (`Abbild gesperrt`).  `.img.gz` wird ganz und atomar
zurückgeschrieben (vorher einmalig `<abbild>~`, `--no-backup` lässt es weg); rohe `.img` nur die geänderten Sektoren.  Nicht vorhanden für GIDE-Platten: `mkdir`, `attr`, Reparatur, Bootabbilder.
Hintergründe und Wächter: `doc/merkposten/disktool.md` (GIDE-Platten).

## Dateisysteme ergänzen

`data/formats.yaml` hat zwei Sektionen: `formats:` (Physik) und `filesystems:`
(logische Ebene — `type`, `data_start`, `block_size`, `dir_entries`).  `data_start`
ist eine **Spur**, kein Byte-Offset; bei gemischter Geometrie (cpa_ds80_5x1024_boot) wäre er als
Spurzahl nicht ausdrückbar.  Schema: Kopf der Datei und
`doc/design/13_k1520disktool.md` §6.3.  Ein Eintrag lohnt nur, wo die Regel oben
nicht greift oder ein besserer Name gewünscht ist.

## Fremde Diskette ohne Katalogeintrag

Passt **gar kein** `formats:`-Eintrag, wird die Geometrie aus dem Abbild vermessen
und die Diskette trotzdem geöffnet — `Format: (gemessen)`.  So lässt sich eine
fremde Diskette ansehen, ohne vorher den Katalog zu erweitern.

> **Schreiben ist dabei gesperrt, und zwar unaufhebbar.**  Die Geometrie ist
> gemessen, nicht belegt; ein Schreibvorgang landete beim geringsten Irrtum an der
> falschen Stelle, und fremde Abbilder sind meist Einzelstücke.  Wer schreiben
> will, trägt das Format in `data/formats.yaml` ein — `measure` liefert die Vorlage.

Trägt die vermessene Geometrie nichts Lesbares, nennt die Meldung die Messung:

```
$ k1520disktool ls fremd.hfe
Fehler: Das Abbild passt zu keinem Format in data/formats.yaml, und auf der
gemessenen Geometrie liegt kein lesbares Dateisystem (…).
Gemessen:
  Zylinder 0-79, Köpfe 0-1
  c0h0..c0h1 : 26 Sektoren à 128 B, IDs 1-26, mfm
  c1h0..c79h1 :  9 Sektoren à 512 B, IDs 1-9, mfm
```

## Prüfstand

`ctest -R cli_dt_` fährt die Kommandos als Prozess (Ausgabe **und** Exit-Codes);
`ctest -R "CpmFileSystem|UdosFileSystem|DiskVolume"` die Bibliothek darunter;
`ctest -R DiskTool.*Roundtrip` schreibt mit dem Werkzeug und liest mit dem
**echten CP/A bzw. UDOS** im Emulator zurück (Label `format_integration`).


## Die Oberfläche

`bash run_disktool.sh [abbild] [ordner]` startet das Fenster.  Links die Diskette,
rechts ein Linux-Ordner, dazwischen vier Knöpfe (oder einfach ziehen):

```
  →→|   alles von der Diskette in den Ordner
   →|   die AUSWAHL in den Ordner
   |←   die AUSWAHL auf die Diskette
  |←←   den ganzen Ordner auf die Diskette
```

**Menüleiste — hier steht alles.** Die Symbolleiste darüber ist nur die Abkürzung
für die häufigen Wege und lässt sich unter *Ansicht ▸ Symbolleiste* ausblenden
(Stil ebenda: nur Symbole, Symbole und Text, …).

| Menü | Was darin steht |
|------|-----------------|
| **Datei** | Abbild öffnen (Strg+O), Zuletzt geöffnet, Neue Diskette (Strg+N), Speichern (Strg+S), Speichern unter (Strg+Umschalt+S), Archivieren (Strg+Umschalt+A), Schließen (Strg+W), Beenden |
| **Bearbeiten** | Alles auswählen (Strg+A), In den Ordner holen (Strg+→), Auf die Diskette schreiben (Strg+←), Löschen (Entf), Eigenschaften (Alt+Eingabe) |
| **Diskette** | Schreibschutz (Strg+R), Dateisystem übersteuern, Alles extrahieren/einfügen, Bootabbild sichern, Diskeditor (Strg+E), Diskettenangaben |
| **Übertragung** | Binär / Text (CR LF ↔ LF), Zielordner wählen |
| **Ansicht** | Symbolleiste, Protokoll (F8), Symbolleistenstil, Aktualisieren (F5) |
| **Hilfe** | Handbuch (F1), Über |

**Wo etwas gemeldet wird** (der Entwurf dazu: `doc/design/13_k1520disktool.md` §20.4):

* **Fenstertitel** — Dateiname; ein `*` (bzw. das plattformübliche Zeichen) heißt
  *ungespeichert*.
* **Kopfbereich** — Pfad, Format, Dateisystem: was dauerhaft gilt.
* **Meldungsstreifen** darunter — was dauerhaft zu beachten ist („nicht eindeutig
  erkannt", „Altbestand im Medium", „es wurde nichts geschrieben"); wegklickbar.
* **Statuszeile** — links die letzte Aktion, rechts der Zustand: Zahl der Dateien,
  freier Platz, Übertragungsart und der Schreibschutz als 🔒 `R/O` bzw. 🔓 `R/W`
  (dasselbe zeigt der Knopf ganz rechts in der Symbolleiste).  Sie lässt sich
  nicht ausblenden — Symbolleiste und Protokoll schon.
* **Protokoll** (F8) — alles, mit Uhrzeit. Es ist beim Start zu und sammelt
  trotzdem mit; wer nachlesen will, klappt es auf.

Größe, Leisten, Übertragungsart und die zuletzt geöffneten Abbilder merkt sich das
Fenster bis zum nächsten Start.

**Arbeitsverzeichnisse wie beim Emulator.** Die Dateidialoge gehen im
Dokumentenordner auf, nicht im Installationsordner: `K1520emu/Disketten` für die
Abbilder, `K1520emu/Dateien` für die Ordnerseite (die beim Start bereits darauf
zeigt).  `K1520_DATA` verschiebt beides, `K1520_DISKS` nur die Abbilder;
`python3 app/disktool/main.py --paths` gibt die ganze Auflösung aus — die erste
Frage, wenn ein Dialog am falschen Ort aufgeht.

**F1 öffnet das Handbuch** — links das Inhaltsverzeichnis, oben ein Suchfeld. Es ist
eine gewöhnliche Markdown-Datei, `app/disktool/help/handbuch.md`; wer etwas ergänzen
will, ändert sie und startet neu, ohne Code anzufassen.

## SIOS 1526

IBM-Etikettendisketten des SIOS 1526 (A5120/A5130/K8924, 26×128 MFM einseitig, 40 oder 80 Spuren) werden an `ERMAP` + `VOL1` in Spur 0
erkannt (Profile `sios_ss40_26x128`/`sios_ss80_26x128`).  Beschreibung des Formats: `doc/sios_diskettenformat.md`.

```
$ k1520disktool ls -l SIOS1526_DP1.hfe
Dateisystem: sios_ss40_26x128 (erkannt) - 1 Seite - MWD051
Name                 Typ   Satz  Groesse  Kz  Lage
PHASELB              B      128   123136  E   BOE 01001 EOE 37026 EOD 38001
PHASELB/CATM         O      128     4608      AADR 0013 ML 12
...
$ k1520disktool get SIOS1526_DP1.hfe --to aus PHASELB/INIT    # -> aus/PHASELB_INIT (roh)
$ k1520disktool boot-get SIOS1526_SYLs.hfe sylspur0.bin       # Spur 0 (SYL-Lader + Etiketten)
```

Typ `F` = physische Datei (Groesse = Sektoren `BOE..EOD-1`), `B` = Bibliothek (Name endet auf `LB`), `O` = Objekt einer Bibliothek.  Kz =
Kennzeichen aus HDR1 (`P` Schreibschutz, `E` Austausch, `C` auf der Folgediskette fortgesetzt).  **Schreiben (D4):**

```
$ k1520disktool create neu.hfe --fs sios_ss40_26x128 --label TEST01     # leere Datendiskette (INIT-gleich)
$ k1520disktool put neu.hfe daten.bin --as ALPHA                 # physische Datei, Spurbereich ab Spur 1
$ k1520disktool put dp2.hfe objekt.bin --as PHASELB/NEU          # Objekt ans Ende einer Bibliothek (ML = Sektoren/2, Annahme)
$ k1520disktool rm neu.hfe ALPHA                                  # HDR1 -> DDR1, Daten bleiben
$ k1520disktool rm dp2.hfe PHASELB/NEU                            # Name blank, AADR/ML bleiben
```

Prüfung: `k1520disktool fsck <abbild>` kennt `sios.hdr1.ungueltig`, `sios.hdr1.ueberlappt` (Fehler), `sios.hdr1.eod`, die
Bibliotheksbefunde `sios.bib.aadr`/`.reihenfolge`/`.nd`/`.verzeichnis` (Warnung) und `.doppelt` (Fehler), `sios.ermap.fehlt`/`sios.vol1.fehlt`
(Fehler) sowie die Hinweise `sios.marke.aktiv`/`.frei` (Datenmarke F8/FB passt nicht zum Etikett; `fsck --repair` setzt sie, ohne Datenverlust).
ERMAP-Nummern, NV und VOL1-Felder außer der Kennung werden nicht geprüft (nicht belegt).

Rettung: `k1520disktool recover <abbild> [--full] [--to ordner] [--restore N[=NAME]]` findet gelöschte Dateien (`DDR1` mit
erhaltenem Bereich, Name und Größe bleiben) und gelöschte Bibliotheksobjekte (Name leer, nur Abstand zum nächsten AADR als Länge).
Die 17 `DATA10..26`-Platzhalter der SG1 (Bereich hinter dem Diskettenende) sind kein Fund.  `--restore` einer Datei trägt `HDR1` mit Marke FB
wieder ein, wenn kein lebendes Etikett den Bereich berührt; ein Objekt kommt **nur** mit vergebenem Namen zurück (`--restore 0=SOPH`).  Container: `.hfe`/`.dmk` für den Emulator;
`.img`/`.cqm`/`.td0`/`.imd` gehen, **verlieren aber die gelöschten Datenmarken F8** der Etikettensektoren ab Sektor 9.  Erkennung nur mit Nachweis
(ERMAP + VOL1), BCU-880- und MUTOS-Disketten behalten ihr Profil.

Namen: Datei 1–8, Objekt 1–5 Zeichen (Großbuchstaben/Ziffern/Satzzeichen des DKOI-Satzes), Satzlänge immer 128.  Abgelehnt (mit Meldung) wird: Bibliothek mit
mehr als 14 Einträgen, Fehlspurkarte mit Einträgen, voll belegte Spuren 1–37, `create --boot`, `boot-put`.  Gelöschter Bibliotheksplatz kehrt nicht zurück.  Ein Abbild, dessen Geometrie zu keinem Katalogformat passt (`SIOS1526_SYLp.hfe`),
braucht `--fs sios_ss40_26x128`.

### MicroDOS 1526 / 1715

Profile `microdos_ds80_5x1024_boot` (80 Zyl. DS, 104 Plätze), `microdos_ss40_5x1024_boot` (K5600.10, 64 Plätze), `microdos_ss40_26x128_boot` (K5600.10, 26 × 128 B, Lade-ROM V0.6/V0.9_2; System auf Spur 1–5), `microdos1715_ds80_5x1024_boot` (PC 1715). `fsck` prüft zusätzlich, ob `MicroDOS.SYS` am Ort des Laders liegt (`cpm.system.ort`, `cpm.system.fehlt`). Der SYL-Lader steht
in den ersten Verzeichnisplätzen, `MicroDOS.SYS` an festen Sektoren; `boot-get` liefert Lader + Systemdatei (16 640 B):

```
k1520disktool boot-get MicroDOS1526s.hfe boot.bin
k1520disktool create neu.hfe --fs microdos_ds80_5x1024_boot --boot boot.bin   # oder data/bootsektoren/boot_microdos_1526.bin
# Hinterlegte Abbilder -- das System ist fest auf Tastatur und Laufwerke generiert (alle bootend geprueft):
#   boot_microdos_1526.bin / _k7636.bin            800K, Tastatur K7637 bzw. K7636, 4 x K5601
#   boot_microdos_1526_200k.bin / _200k_k7636.bin  200K, K7637 bzw. K7636, 2 x K5600.10 (NICHT K5600.20)
#   boot_microdos_1526_128.bin                     100K 26x128 B (`microdos_ss40_26x128_boot`), K7637, 2 x K5600.10, Lade-ROM V0.6 oder V0.9_2
#   boot_microdos_1715.bin                         PC 1715
k1520disktool put neu.hfe PIP.COM ; k1520disktool attr neu.hfe PIP.COM --arc
```

## BS600 (PRG 700 / 710 / 710-1)

Systemdisketten des Numerik-Betriebssystems BS600 (BS610, BS620): Spur 0 = 26 × 128 B (Urlader Sektor 1–3, Kennsatz `VOL1` Sektor 7, Verzeichnis 8–25,
Belegungstabelle 26), Spur 1–39 = 15 × 256 B, einseitig, 54 Dateien, **jede Datei zusammenhängend** (nutzbar Spur 1–37).  Profil
`bs600_ss40_15x256_boot` (Format `ss40_1t26x128-15x256`), erkannt am Inhalt (`VOL1` + `PRG` + plausibles Verzeichnis).  Aufbau: `doc/bs600_diskettenformat.md`,
Entwurf `doc/design/48_bs600.md`, Festlegungen `doc/merkposten/bs600.md` (Abschnitt DiskTool-Seite D1-D11).  Beispieldiskette: `disks/prg710-1_bs620/prg710-1_bs620_system.hfe`.

```
$ k1520disktool ls -l BS620.hfe
Name   Typ  Groesse  Lage         Laden Ende  Start Datum    Sig
BS620  P       26624  06/15-13/13  6D00  D4FF  6D5F  20.12.88 KRU
$ k1520disktool put neu.hfe prog.bin --load 6D00 --entry 6D5F --type P --date 051124 --author KRU   # Name PROG (ohne Endung)
$ k1520disktool attr neu.hfe PROG --load 7000 --author OL        # Adressen hexadezimal; die Endadresse zieht mit
$ k1520disktool mv neu.hfe PROG NEUNAM
$ k1520disktool reorganize neu.hfe                               # Luecken schliessen (Dateien lueckenlos ab Spur 1)
```

* **Ohne Angaben** (`put` ohne `--type/--load/--entry/--date/--author` und ohne `.fileinfo`): Typ `P`, Ladeadresse `0000`, keine Startadresse, Datum heute, kein Signum.
  `get` legt je Datei ein `.fileinfo` (`fs=bs600`) neben die Datei; `put` liest es zurück.
* **Urlader und Zielgerät:** `SYL FOR BS620` (NKM-Lader) gehört zum **PRG 710-1**, `BOOTSTRAP FOR BS600` zum **PRG 700** (3-KB-ROM; bootet am 710/710-1 nicht).
  `info` nennt es in der Zeile *Systemspuren*, `create --boot`/`boot-put` nach dem Einspielen, `check` als Hinweis `bs600.urlader.prg700`.
  `--prg 700|710|710-1` weist einen Urlader der falschen Bauart vor dem Schreiben ab (710-1 nur mit `SYL FOR BS620`, 700 nur mit `BOOTSTRAP FOR BS600`;
  `SYL FOR BS610` = 710 ist Annahme [?]).  Fertige Urlader: `data/bootsektoren/boot_bs620_prg710-1.bin`, `boot_bs600_prg700.bin`.
* **Prüfung (`check`/`fsck`)** — Kennungen `bs600.*` sind ein Vertrag (Tabelle im Kopf von `core/filesystem/check/bs600_check.cpp`): Verzeichnis ↔ Belegungstabelle in beiden
  Richtungen (`tabelle.fehlt` = Gefahr, `tabelle.ueberzaehlig`), Überlappung (Gefahr), Lage/Ende/Spur 38+, Adressen und Sektorzahl, doppelte Namen, Kennsatz, Datum (Hinweis), Lücken (Hinweis).
  Reparaturen: Tabelle nachtragen (empfohlen), Tabelle freigeben (nicht vorausgewählt, gesperrt bei unbrauchbarem Eintrag), unbrauchbaren Eintrag löschen (nie vorausgewählt), Reorganisieren (nicht vorausgewählt).
* **Anlegen:** `create --fs bs600 …` legt eine Leerdiskette wie FORMAT unter BS620 an; mit `--boot` kommt ein Urlader dazu (Dateien per `put`/*Alles einfügen*); `reorganize` schliesst Lücken (`mv`/`attr` benennen und ändern Adressen).
* **Rettung (`recover`)** findet nur den **Inhalt** (Rohbereich ohne Namen): Stufe Verzeichnis = von der Tabelle belegte Sektoren ohne Eintrag, `--full` zusätzlich freie Sektoren mit Inhalt (Guete *Bruchstück*).
  Einen Eintrag wiederherstellen (`--restore`) geht nicht — Name, Typ, Adressen und Dateigrenzen stehen nur im Eintrag, und das Löschen überschreibt ihn mit Blanks.
