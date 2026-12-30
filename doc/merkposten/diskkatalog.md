<!-- Angelegt 2026-12-29 (AP A12, Entwurf 54).  Diese Datei gilt WIE CLAUDE.md, sobald an app/diskkatalog,
     app/disktool/archiv_aendern.py oder dem Schreiben von Diskettenarchiven gearbeitet wird. -->

# DiskKatalog (`app/diskkatalog/`) — Merkposten

Index, Suche und Pflege der Diskettenarchive (`.zip`) des k1520DiskTool: Python-Dienst auf SQLite, Oberfläche im
Browser, kleines Fenster zum Starten (`ui/`).  Entwurf und Verträge: `doc/design/54_diskkatalog.md`, Arbeitspakete
`54a_diskkatalog_arbeitspakete.md`, Handbuch `app/diskkatalog/help/handbuch.md`.  Der Name ist **DiskKatalog**; der
Zweig, auf dem er entstand, heißt noch `sammlung`.

| # | Festlegung | Wächter |
|---|------------|---------|
| 1 | **Das Archiv ist die Wahrheit, die Datenbank wegwerfbar.**  Angaben werden in die `.zip` geschrieben, nie nur in die DB; ein Neuaufbau ergibt denselben Bestand.  Ein anderer Archivordner baut den Index neu auf. | `test_diskkatalog_index::test_neuaufbau_ergibt_denselben_bestand`, `test_diskkatalog_dienst::test_ordnerwechsel_im_betrieb_und_beim_start`, `…_nicht_bei_offenen_auftraegen` |
| 2 | **Löschbremse:** fehlen mindestens fünf UND mehr als die Hälfte der Archive, wird nichts entfernt, sondern gefragt; ein fehlender oder unlesbarer Ordner fasst den Index nie an. | `…index::test_ueber_die_haelfte_fragt_nach`, `test_ordner_weg_fasst_nichts_an`, `test_unlesbarer_unterordner_loescht_nichts`, `test_unlesbarer_archivordner_gilt_als_fehlend` |
| 3 | **Sperren:** ein Dienst je Datenbank (`<db>.sperre`, `<db>.instanz` nur für den Besitzer lesbar); ein zweiter Start öffnet nur den Browser; dasselbe Archiv läuft nie in zwei Aufträgen zugleich; `index` arbeitet nicht neben einem Dienst. | `…dienst::test_instanzdatei_und_zweite_instanz`, `test_gleichzeitiger_start_ergibt_einen_dienst`, `…auftraege::test_dasselbe_archiv_nie_zweimal_zugleich`, `…gui::test_zweite_instanz_oeffnet_nur_den_browser` |
| 4 | **Unteilbar schreiben und nie überschreiben:** Teildatei `<ziel>.part` im selben Ordner, dann Ersetzen; vor dem Ersetzen wird die Prüfsumme verglichen (fremde Änderung -> Ablehnung `veraltet`); ein neues Archiv bekommt bei belegtem Namen `_2`, `_3`; „neu auslesen" verwirft nichts ohne Rückfrage. | `test_archiv_schreiben::test_zip_schreiben_nutzt_die_teildatei_im_selben_ordner`, `test_archiv_aendern::test_veraltet_schreibt_nichts`, `test_fremde_aenderung_waehrend_des_schreibens_wird_nicht_ueberschrieben`, `test_verlust_haelt_an`, `…auftraege::test_fehlschlag_entfernt_die_eigene_teildatei` |
| 5 | **Kennung:** jedes Archiv hat eine Kennung; Archive ohne Kennung bekommen eine abgeleitete, Kopien mit gleicher Kennung beim Bearbeiten eine eigene. | `…leser::test_kennungen_und_anzeige`, `…dienst::test_kopien_bekommen_eine_eigene_kennung`, `test_archiv_aendern::test_kennung_argument_nur_solange_keine_da_ist` |
| 6 | **Umlautregel:** ISO 646-DE wird nur INNERHALB von Wörtern als Umlaut gelesen; Klammern von Syntaxbeschreibungen und Pfade bleiben. | `…leser::test_umlaute_in_deutschem_text`, `test_klammern_und_pfade_bleiben`, `test_klammern_der_syntaxbeschreibungen_bleiben` |
| 7 | **Sicherheit:** nur `127.0.0.1`; Anmeldung über einen Einmalschlüssel (HEAD verbraucht ihn nicht), Cookie `HttpOnly`/`SameSite=Strict`; `Host` und `Origin`/`Sec-Fetch-Site` werden geprüft, kein CORS, CSP `default-src 'none'`; keine Pfade aus Fehlertexten, keine Pfadausbrüche.  Der Startlink wird nie protokolliert. | `…http::test_startlink_einmalig_und_cookie`, `test_head_verbraucht_den_schluessel_nicht`, `test_fremder_host`, `test_pfadausbruch`, `test_verknuepfung_hinaus`, `…dienst::test_fehlertexte_ohne_pfade`, `test_pfade_aus_der_datenbank_werden_geprueft` |
| 8 | **Export:** Aufbewahrungsort, lokale Pfade, `.txt`, Volltexte und Dateiinhalte nie; private Disketten (samt Kopien gleicher Kennung) nie; Abbilder nur auf ausdrücklichen Wunsch. | `…export::test_nichts_privates_kein_ort_keine_lokalen_pfade`, `test_eine_private_kopie_sperrt_die_diskette`, `test_abbilder` |
| 9 | **Paket:** `app/diskkatalog/` reist ganz mit (Web, Schema, Handbuch, `austausch/`, 48 KB); `bin/diskkatalog` ohne Argumente das Fenster, mit Argumenten die Kommandozeile im Verzeichnis des Aufrufers (Windows: dann `python.exe`); der Rauchtest `packaging/diskkatalog_probe.py` (FTS5/trigram, Dienst auf Port 0) läuft in `install.sh`, Setup, `release.yml` und `windows-ci.yml`; Benutzerdaten entfernt `uninstall` nie (`--purge` löscht wie bisher Datenordner und Konfiguration). | `test_packaging::test_diskkatalog_*`, `test_deinstallieren_laesst_die_daten_des_diskkatalogs` |

**Falle:** `app/diskkatalog/http/` verdeckt die Standardbibliothek `http`, wenn `app/diskkatalog/` in `sys.path` steht;
`main.py` entfernt den eigenen Ordner deshalb aus dem Pfad.

**Falle:** HTTP/1.1 erlaubt dem Browser nur sechs Verbindungen je Rechner; jeder Reiter hält den Ereignisstrom.  Verdeckte
Reiter schließen ihn deshalb (`web/js/api.js`, Wächter `test_diskkatalog_gesamt::test_viele_offene_reiter_bleiben_bedienbar`).
Sechs gleichzeitig SICHTBARE Fenster blockieren weiterhin.
