// Bausteine, die mehrere Seiten brauchen.
import { h, adr } from './dom.js';
import { anzahl, groesse, zeit } from './format.js';

export function angabenZeile(a) {
  const stueck = [
    a.beschriftung && a.beschriftung !== a.anzeige && `Beschriftung: ${a.beschriftung}`,
    a.format_anzeige || a.format,
    a.dateisystem_anzeige || a.dateisystem || 'kein Dateisystem erkannt',
    (a.rechner || []).join(', '),
    anzahl(a.dateizahl, 'Datei', 'Dateien'),
    a.erstellt && zeit(a.erstellt),
  ].filter(Boolean);
  return h('div', { class: 'angaben-zeile' }, stueck.map((s) => h('span', null, s)),
    (a.schlagworte || []).map((s) => h('span', { class: 'marke-klein' }, s)),
    a.privat && h('span', { class: 'marke-klein' }, 'privat'),
    a.zustand && a.zustand !== 'ok' && h('span', { class: 'marke-klein schlecht' },
      a.zustand === 'kein_archiv' ? 'kein Archiv' : 'fehlerhaft'));
}

export function archivEintrag(a) {
  return [
    h('a', { class: 'titel', href: adr.diskette(a.id) }, a.anzeige || a.pfad || 'ohne Namen'),
    angabenZeile(a),
  ];
}

export function seitenwahl(d, gehe) {
  const seiten = Math.max(1, Math.ceil((d.gesamt || 0) / (d.je_seite || 50)));
  if (seiten <= 1 && d.seite <= 1) return null;
  return h('nav', { class: 'leiste seiten', 'aria-label': 'Seiten' },
    h('button', { type: 'button', disabled: d.seite <= 1, on: { click: () => gehe(d.seite - 1) } }, 'Zurück'),
    h('span', null, `Seite ${d.seite} von ${seiten}`),
    h('button', { type: 'button', disabled: d.seite >= seiten, on: { click: () => gehe(d.seite + 1) } }, 'Weiter'));
}

export function dateiTabelle(dateien, mitArchiv) {
  return h('div', { class: 'rollbar' }, h('table', null,
    h('thead', null, h('tr', null, mitArchiv && h('th', null, 'Diskette'), h('th', null, 'Name'), h('th', null, 'Ordner'),
      h('th', { class: 'zahl' }, 'Größe'), h('th', null, 'Typ'), h('th', null, 'Attribute'), h('th', null, 'Datum'))),
    h('tbody', null, dateien.map((d) => h('tr', null,
      mitArchiv && h('td', null, d.archiv
        ? h('a', { href: adr.diskette(d.archiv.id) }, d.archiv.anzeige)
        : h('a', { href: adr.diskette(d.archiv_id) }, 'Diskette')),
      h('td', null, h('a', { class: 'dateiname', href: adr.datei(d.id) }, d.name),
        d.disk_name && h('div', { class: 'leise dateiname' }, `auf Diskette: ${d.disk_name}`),
        d.beschaedigt && h('span', { class: 'marke-klein schlecht' }, 'beschädigt')),
      h('td', { class: 'dateiname' }, d.ordner), h('td', { class: 'zahl' }, groesse(d.groesse)),
      h('td', null, d.typ), h('td', { class: 'fest' }, d.attribute), h('td', null, d.datum))))));
}

// Gegenueberstellung von "Neu auslesen".
export function vergleich(v) {
  const paar = (name, werte) => Array.isArray(werte) && [h('dt', null, name),
    h('dd', null, werte[0] === werte[1] ? (werte[0] || 'keins') : `${werte[0] || 'keins'} → ${werte[1] || 'keins'}`)];
  const namen = (titel, l) => l && l.length > 0 && [h('h3', null, `${titel} (${l.length})`),
    h('ul', null, l.map((n) => h('li', { class: 'dateiname' }, typeof n === 'string' ? n : JSON.stringify(n))))];
  const dateien = v.dateien || {};
  return h('div', null,
    h('p', null, v.verlust ? h('strong', null, 'Achtung: beim Übernehmen ginge etwas verloren.')
      : (v.geaendert ? 'Das Ergebnis weicht vom Archiv ab.' : 'Keine Änderung.')),
    h('dl', { class: 'angaben' }, paar('Format', v.format), paar('Dateisystem', v.dateisystem)),
    namen('Neue Dateien', dateien.neu), namen('Fehlende Dateien', dateien.fehlt), namen('Geänderte Dateien', dateien.anders),
    (v.hinweise || []).map((t) => h('p', { class: 'leise' }, t)));
}

// Antwort unbekannter Form lesbar zeigen.
export function wert(v) {
  if (v === null || v === undefined || v === '') return '–';
  if (typeof v === 'boolean') return v ? 'ja' : 'nein';
  if (Array.isArray(v)) return v.length ? h('ul', null, v.slice(0, 200).map((x) => h('li', null, wert(x)))) : '–';
  if (typeof v === 'object') {
    return h('dl', { class: 'angaben' }, Object.entries(v).map(([k, x]) => [h('dt', null, k), h('dd', null, wert(x))]));
  }
  return String(v);
}
