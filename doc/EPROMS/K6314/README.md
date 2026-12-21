# K6314 — EPROM-Abzüge (Hard-Copy-Drucker K6314, Breitversion des K6313)

Quelle: [robotron.webhop.net/docs/drucker/](https://robotron.webhop.net/docs/drucker/) (Liste `index-Dateien/sheet001.html`, Zeilen „K6314“; Dateien unter
`mikroprogramme/`, nur über `https://` erreichbar — `http://` antwortet mit einer 301-Seite von 316 Byte, die man leicht als „Abzug“ speichert), geholt 2026-11-22.
Etikettenschlüssel und Kennung wie bei K6313 (`doc/EPROMS/K6313/README.md`): `x.nn-F-ZS/PS`, `x` = 4 (K6314 alte Platine) bzw. 6 (neue Platine);
die Firmware trägt dieselbe Kennung als ASCII-Text am ROM-Ende, in der Reihenfolge `F ZS x nn PS` (10 KiB: `27F8H`, 16/32 KiB: `3FF8H`).
Güte: eigene Messung (WP11, 2026-11-22), Kennung und Größe aus den Dateien gelesen `[E]`; Etikett/Platine/Herkunft aus der Liste `[L]`.

| Datei | Größe | MD5 | Kennung im ROM | Etikett / Schnittstellen / Zeichensatz `[L]` | Platine `[L]` | Güte / Hinweis |
|---|---|---|---|---|---|---|
| `43530806.bin` | 10240 | `877dda0b0fc68666c193cf604a3d2dc0` | 4.35-3-08/06 | `HCD 132 V24/CL/CEN US ASCII/KYR 0` (Dank Ralf O.; 23.06.87) | 05-260-6111-0 B/L0a, 5×2k ROM + 4×0,5k RAM | ok `[E]`, Kennung = Datei |
| `43530809.bin` | 10240 | `386db547cb460b931ada64e588f44977` | 4.35-3-08/09 | `V24/CL/CEN EPS US ASCII/KYR 0` (eBay; 15.01.1987) | wie oben | Liste: **4. ROM defekt (Glasbruch) 1800H-1FFFH**; Messung: Block 1800H-1FFFH unauffällig (0 % FF, 3 % `00`), Kennung stimmt; ob der Abzug läuft, nicht gefahren `[?]` |
| `43538006.bin` | 10240 | `0004da1e0059738c38a62903b18e3ebe` | 4.35-3-80/06 | `HCD 132 V24/CL/CEN INT.` (Dank Guido S.; 28.07.87) | wie oben | ok; **3 Byte** Unterschied zu `/07` (`1B2DH`, `1B4BH`, Kennung) |
| `43538007.bin` | 10240 | `9491f9752582b1266085034654a05d63` | 4.35-3-80/07 | `HCD 132 V24/CL/CEN INT.` (03.Sep.1987) | wie oben | ok; 5 Byte Unterschied zu `/08` (`1108H-1110H`, `1129H-112AH`, Kennung) |
| `43538008.bin` | 10240 | `97c27a1959d3c26eca3f3b3bd993f399` | 4.35-3-80/08 | `HCD 132 V24/CL/CEN INT.` (28.Sep.1988) | wie oben | ok — **gefahren, Selbsttest + Text gegen das Orakel (`K6314.*`)** |
| `43538009.bin` | 10240 | `8c42e3b8a199d55912076fc442d01460` | 4.35-3-80/09 | `V24/CL/CEN EPS INT.` (19.12.89) | 05-260-6305-7 B/L0a | ok; **EPSON-Fassung** (`ESC`-Codes über DIL 13-2), 6862 Byte Unterschied zu `/08` — **Vorgabe** |
| `43538508.bin` | 10240 | `d96e296d4bd008ddecd2e4511e18eed9` | 4.35-3-85/08 | `V24/CL/CEN EPS INT./1715` (Dank Sven H.; 1987) | 05-260-6111-0 B/L0a | ok; Zusatz „1715“ wie bei `33538513` |
| `4b834000.bin` | 10240 | `b21178af65502523e6126b2f77880f28` | 4.B8-3-40/00 | `V24/CL/IFSP ISO US ASCII` (eBay; zwei Stücke, 1987/88) | 05-260-6111-0 B/L0a | ok; **Block 1800H-1FFFH zu 54 % `00`** (wie `3b834000` im K6313-Satz, 55 %; bei den übrigen 10-KiB-Abzügen ≤ 3 %) — Verdacht auf Nulltabelle oder beschädigten Abzug `[?]`, nicht als Vorgabe |
| `4b834001.bin` | 10240 | `69dd69d33137bae6f75453f6ae072668` | 4.B8-3-40/01 | `V24/CL/IFSP ISO US ASCII` (Dank Guido S.; 09.Sep.1988) | wie oben | ok |
| `4b834003.bin` | 10240 | `417031cdc104da765433479a659f8a90` | 4.B8-3-40/03 | `ISO V24/IFSS/IFSP` (eBay; Label Handschrift; 23.Feb.1988) | wie oben | ok |
| `63538500.bin` | 10240 | `ee4c1c3a74f6bc0d504970add5ec748c` | 6.35-3-85/00 | `V24/CL/CEN EPS INT./1715` (neue Platine, 17 05 90) | 05-260-6305-7 B/L0a | ok; **eine** `LD A,50H` mehr als die alten (Hinweis: wie `53538500` die neue Platine, /PC-Polarität `[?]`) |
| `6b834002.bin` | 10240 | `5a28c126b330eed186a1938b9d519e5d` | 6.B8-3-40/02 | `ISO V24/IFSS/IFSP` (neue Platine, 09 04 90) | 05-260-6305-7 B/L0a | ok |
| `40835008.bin` | 16384 | `efeabdce6f08fc7bfe83f51a9c3c6ba6` | 4.08-3-50/08 | `ISO V24/IFSS/IFSP`, „inkl. Prüfprogramme“ (Dank Elmar K.) | SDM 80-5, 1×16k ROM + 1×2k RAM | ok `[E]`: gleicher Speicherplan wie `30835007` (RAM F000H, Stapel F800H) |
| `40835008_1.bin` | 32768 | `bccfa8dfb5b3cb951a9c30fce9aa1c01` | 4.08-3-50/08 (Liste: Etikett „/03“, Tippfehler) | wie oben, 32k-ROM; Liste: „+1715 SCP + Tetris???“ | SDM 80/6 Birostroj SE | untere 16 KiB **byteidentisch** mit `40835008.bin` (gemessen), obere 16 KiB beschrieben (0 % FF, Fremdinhalt laut Liste), **`7FF8H` = `FF…`** (keine zweite Kennung); nicht aufgenommen |
| `44639112.bin` | 16384 | `ca5c1cdb5acef8f76a0158de682b8d66` | 4.46-3-91/12 | `V24/CEN/COM EPS/IBM/COM`, „nur 16k beschrieben, vermutl. Export-Drucker“ | SDM 80/6, 32k ROM | gelesen `[E]` (16 KiB Daten), **Orakel passt nicht** (anderes Programmgeschlecht), nicht im Katalog; Programmzweig 46 = `3.46-3-91` des K6313-Handbuchs (Programm mit Schriftart/Breite „COM“) |
| `46539209.bin` | 16384 | `c8e0391b3512d137d46246c645106beb` | 4.65-3-92/09 | `V24/DL/CEN EPS/IBM/SCH` (Dank Holger B.; „A14-Pin 27 am EPROM auf Vpp2 bzw. 5 V“) | SDM 80-5 | gelesen `[E]`, nicht im Katalog |
| **`46539210.bin`** | 16384 | `53170024888d8f911f7c8e9cced563da` | **3.65-3-92/11** | Etikett laut Liste 4.65-3-92/10 (`V24/CL/CEN EPS/IBM/SCH`; 27.10.89) | 1.92.606240.3 B/L0a, 32k ROM | **Befund: das ist ein K6313-Abzug** (Kennung 3.65-3-92/11, Zeilenbreite 80/132 statt 136/233). Er ist mit `K6313/36539211.bin` **vertauscht**: dessen Kennung ist 4.65-3-92/10 (136/233 Spalten). Beide Dateien sind byteweise nicht gleich (9184 Byte), tragen aber jeweils die Kennung des anderen Dateinamens. Hier unverändert abgelegt; maßgeblich ist die Kennung. |
| `4153a102.bin` | 32768 | `146b55d78b7a076844f1e5b53c97a9d7` | 4.15-3-A1/02 (`7FF8H`: 4.26-3-90/12) | `V24/CEN/IFSS EPS/IBM`, „enthält Teile eines zweiten µPGM: 4.26-3-90/12“ (Dank Guido S.) | 1.92.606240.3 B/L0a, 32k ROM | untere 16 KiB: Programm `4.15-3-A1/02` (wie `5c53a001` aus K6313, anderes Etikett); obere Hälfte trägt die Kennung `4.26-3-90/12` bei `7FF8H` — Liste und Messung stimmen überein; nicht aufgenommen |
| `6153a102.bin` | 16384 | `701e5e54cac0b0306748f183220e199b` | 6.15-3-A1/02 | `V24/CL/CEN EPS/IBM IBM SU`; Etikett der Liste: 6.15-3-a1/03 (Tippfehler) | 1.92.606240.3 B/L0a, 1×32k + 8k RAM | gelesen `[E]` (16 von 32 KiB); Orakel passt nicht, nicht im Katalog |
| `6153a103.bin` | 16384 | `49a2bd79f8ae38128bfb35766db433c8` | 6.15-3-A1/03 | wie oben | SDM 80/6, 32k ROM + 2k RAM | gelesen `[E]`; 1539 Byte Unterschied zu `/02`; Orakel passt nicht, nicht im Katalog |
| `6293a502.bin` | 32768 | `b6a88baa28d312f6f5b5408d5a06be9e` | 6.29-3-A5/02 (`7FF8H`) | `V24/CL/CEN/C=/AT UNIVERSAL` (drei Varianten, Dank Guido S.) | 32k ROM | volles 32-KiB-Programm (`0000H-7FFFH` beschrieben, Anlauf `LD IX,F028H`), Kennung bei `7FF8H` = ASCII `3A562902`; nicht aufgenommen |

Größen: 10 KiB = fünf 2716 (je 2 KiB), 16 KiB = ein 27128, 32 KiB = ein 27256.  Alle 21 Dateien sind gelesen, Größen stimmen mit den Listenangaben überein
(`4.65-3-92/09` trägt laut Liste „1×32k ROM“, die Datei ist 16 KiB: nur 16 KiB beschrieben).  Programme 4.35 (10 KiB) und 4.08/4.46/4.65 (16 KiB) tragen **dieselbe
Anlauffolge** wie die K6313-Abzüge (`DD 21 24 38 31 00 3C …` bzw. `DD 21 24 F0 31 00 F8 …`); Befund und Unterschiede: `doc/printer/k6313/firmware_diff.md` §9.

## Lauf im Emulator (WP11, `tests/integration/test_k6314.cpp`)

Gegen den Zeichengenerator im ROM geprüft (Selbsttest mit Kennungszeile + 136-Zeichen-Zeilen, Text über V.24/IFSS): `43538006`, `43538007`, `43538008`, `43538009`, `43538508`, `43530806`, `4b834000`,
`4b834001`, `40835008` (alle im Katalog); `63538500` ab der zweiten Zeile (neue Platine, wie `53538500` des K6313).  **Läuft nicht oder abweichend:** `43530809` (nie ONLINE, passt zu „ROM defekt“),
`4b834003` (V.24: ERR nach dem Anbinden; IFSS: ONLINE ohne Text), `6b834002` (neue Platine, ISO: Kennungszeile und Text der ersten Zeile abweichend), `46539209`, `44639112`, `6153a102`, `6153a103`
(16 KiB, anderes Programmgeschlecht, Zeile 137 Zeichen breit, Orakel passt nicht).  Nicht gefahren: die drei 32-KiB-Abzüge und `40835008_1`.

## Offen

* Die Abzüge `4153a102`, `40835008_1`, `6293a502` und alle 16-KiB-Abzüge außer `40835008` laufen nicht im Emulator bzw. sind nicht aufgenommen (siehe `firmware_diff.md` §9).
* `43530809`: Liste „4. ROM defekt“; ob der Abzug trotzdem eine lauffähige Fassung ist, ist nicht gefahren `[?]`.
