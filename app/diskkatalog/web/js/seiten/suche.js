import { api } from '../api.js';
import { h, adr, laedt, leer, fehlerKasten, markiert, feld } from '../dom.js';
import { anzahl, groesse } from '../format.js';
import { angabenZeile, seitenwahl } from '../teile.js';

const BEREICHE = [['name', 'Dateiname'], ['text', 'Text in Dateien'], ['angaben', 'Angaben zur Diskette']];
const FILTER = [['fs', 'Dateisystem'], ['format', 'Format'], ['rechner', 'Rechner'], ['schlagwort', 'Schlagwort'], ['typ', 'Art des Dateisystems']];
const SORTIERUNG = [['relevanz', 'Beste Treffer'], ['anzeige', 'Name'], ['-erstellt', 'Neueste zuerst'], ['-dateizahl', 'Meiste Dateien'], ['-belegt', 'Am vollsten']];
const WARTEN_MS = 250;

export function suche({ ziel, p, signal }) {
  let werte = p;
  let lauf = null;
  let uhr = 0;

  const eingabe = h('input', {
    type: 'search', id: 'suchfeld', 'aria-label': 'Suchbegriff', autocomplete: 'off', spellcheck: 'false',
    placeholder: 'Suchen …  *.COM = Muster, "…" = wörtlich', on: { input: getippt },
  });
  const bereiche = BEREICHE.map(([k, t]) => h('label', { class: 'haken' },
    h('input', { type: 'checkbox', value: k, name: 'bereich', on: { change: bereichGeaendert } }), t));
  const sortierung = h('select', { id: 'sortierung', on: { change: () => setzen({ sort: sortierung.value === 'relevanz' ? '' : sortierung.value }) } },
    SORTIERUNG.map(([k, t]) => h('option', { value: k }, t)));
  const filterKasten = h('details', { class: 'filter' });
  filterKasten.open = window.matchMedia('(min-width: 46.01rem)').matches;
  const ergebnis = h('section', { 'aria-label': 'Treffer' });
  const zahl = h('p', { class: 'leise', role: 'status', id: 'trefferzahl' });

  ziel.append(
    h('h1', null, 'Suche'),
    h('form', { role: 'search', on: { submit: (e) => { e.preventDefault(); uebernehmen(); } } },
      h('div', { class: 'leiste suchkopf' }, eingabe, h('label', null, 'Sortierung ', sortierung)),
      h('div', { class: 'leiste' }, bereiche)),
    h('div', { class: 'zweispaltig' }, filterKasten, h('div', null, zahl, ergebnis)));

  function adresse(neu) {
    const s = neu.toString();
    return s ? `#/suche?${s}` : '#/suche';
  }

  // Filter, Sortierung und Seite sind eigene Eintraege im Verlauf.
  function setzen(aenderung) {
    clearTimeout(uhr);
    const neu = new URLSearchParams(werte);
    if (eingabe.value !== (neu.get('q') || '')) aendern(neu, 'q', eingabe.value);
    if (!('seite' in aenderung)) neu.delete('seite');
    for (const [k, v] of Object.entries(aenderung)) aendern(neu, k, v);
    location.hash = adresse(neu);
  }

  function aendern(params, name, v) {
    params.delete(name);
    if (Array.isArray(v)) for (const x of v) params.append(name, x);
    else if (v) params.set(name, v);
  }

  // Tippen ersetzt den Eintrag, sonst braeuchte "zurueck" einen Schritt je Buchstabe.
  function uebernehmen() {
    clearTimeout(uhr);
    const neu = new URLSearchParams(werte);
    aendern(neu, 'q', eingabe.value);
    neu.delete('seite');
    history.replaceState(null, '', adresse(neu));
    werte = neu;
    laden();
  }

  function getippt() {
    clearTimeout(uhr);
    if (lauf) lauf.abort();
    uhr = setTimeout(uebernehmen, WARTEN_MS);
  }

  function bereichGeaendert(e) {
    let an = bereiche.map((l) => l.firstChild).filter((x) => x.checked);
    if (!an.length) { e.target.checked = true; an = [e.target]; }
    setzen({ in: an.length === BEREICHE.length ? '' : an.map((x) => x.value).join(',') });
  }

  function formularFuellen() {
    const q = werte.get('q') || '';
    if (eingabe.value !== q) eingabe.value = q;
    const an = (werte.get('in') || 'name,text,angaben').split(',');
    for (const l of bereiche) l.firstChild.checked = an.includes(l.firstChild.value);
    sortierung.value = werte.get('sort') || 'relevanz';
  }

  function filterZeigen(angebot) {
    const fokus = filterKasten.contains(document.activeElement) ? document.activeElement.id : '';
    const gruppen = FILTER.map(([name, titel]) => {
      const gewaehlt = werte.getAll(name);
      const da = [...((angebot && angebot[name]) || [])];
      for (const w of gewaehlt) if (!da.some((x) => x.wert === w)) da.push({ wert: w, anzeige: w, anzahl: 0 });
      if (!da.length) return null;
      return h('fieldset', null, h('legend', null, titel), h('div', { class: 'werte' }, da.map((x, i) =>
        h('label', null,
          h('input', {
            type: 'checkbox', id: `f-${name}-${i}`, name, value: x.wert, checked: gewaehlt.includes(x.wert),
            on: { change: (e) => setzen({ [name]: e.target.checked ? [...gewaehlt, x.wert] : gewaehlt.filter((w) => w !== x.wert) }) },
          }),
          h('span', null, x.anzeige || x.wert), h('span', { class: 'leise' }, x.anzahl)))));
    });
    const datum = (name, titel) => feld(titel, h('input', {
      type: 'date', id: `f-${name}`, value: werte.get(name) || '', on: { change: (e) => setzen({ [name]: e.target.value }) },
    }));
    const aktiv = [...FILTER.map((f) => f[0]), 'von', 'bis'].some((n) => werte.has(n));
    filterKasten.replaceChildren(h('summary', null, aktiv ? 'Filter (aktiv)' : 'Filter'),
      aktiv ? h('button', { type: 'button', on: { click: () => setzen({ fs: '', format: '', rechner: '', schlagwort: '', typ: '', von: '', bis: '' }) } }, 'Filter zurücksetzen') : '',
      ...gruppen.filter(Boolean),
      h('fieldset', null, h('legend', null, 'Archiviert'), h('div', null, datum('von', 'von'), datum('bis', 'bis'))));
    if (fokus) document.getElementById(fokus)?.focus();
  }

  function fundstelle(d, q) {
    return h('li', null,
      h('a', { class: 'dateiname', href: adr.datei(d.id) }, d.ordner ? `${d.ordner}/` : '', markiert(d.name, q)),
      ' ', h('span', { class: 'leise' }, groesse(d.groesse)),
      d.beschaedigt && h('span', { class: 'marke-klein schlecht' }, 'beschädigt'),
      d.auszug && d.auszug.length > 0 && h('span', { class: 'auszug' },
        d.auszug.map((s) => (s.m ? h('mark', null, s.t) : s.t))));
  }

  function eintrag(t, q) {
    const rest = t.dateien_gesamt - t.dateien.length;
    return h('li', null,
      h('a', { class: 'titel', href: adr.diskette(t.archiv.id) }, markiert(t.archiv.anzeige || t.archiv.pfad, q)),
      angabenZeile(t.archiv),
      t.dateien.length > 0 && h('ul', { class: 'fundstellen' }, t.dateien.map((d) => fundstelle(d, q)),
        rest > 0 && h('li', { class: 'leise' }, `und ${anzahl(rest, 'weitere Datei', 'weitere Dateien')} auf dieser Diskette`)));
  }

  async function laden() {
    if (lauf) lauf.abort();
    lauf = new AbortController();
    const meiner = lauf;
    signal.addEventListener('abort', () => meiner.abort(), { once: true });
    formularFuellen();
    zahl.textContent = 'Suche läuft …';
    if (!ergebnis.firstChild) ergebnis.append(laedt());
    ergebnis.setAttribute('aria-busy', 'true');
    const anfrage = new URLSearchParams(werte);
    if (!anfrage.has('in')) anfrage.set('in', 'name,text,angaben');
    try {
      const d = await api(`/suche?${anfrage}`, { signal: meiner.signal });
      if (meiner.signal.aborted) return;
      const q = werte.get('q') || '';
      zahl.textContent = anzahl(d.gesamt, 'Diskette', 'Disketten');
      filterZeigen(d.filter);
      ergebnis.replaceChildren(d.treffer.length
        ? h('ul', { class: 'treffer' }, d.treffer.map((t) => eintrag(t, q)))
        : leer(q || [...werte.keys()].length ? 'Nichts gefunden. Weniger Filter oder ein kürzerer Begriff helfen vielleicht.'
          : 'Noch keine Disketten im Index. Unter „Aufträge“ lässt sich die erste archivieren.'),
        ...[seitenwahl(d, (n) => setzen({ seite: n > 1 ? String(n) : '' }))].filter(Boolean));
    } catch (e) {
      if (meiner.signal.aborted) return;
      zahl.textContent = '';
      filterZeigen(null);
      ergebnis.replaceChildren(fehlerKasten(e, laden));
    }
    ergebnis.removeAttribute('aria-busy');
  }

  signal.addEventListener('abort', () => clearTimeout(uhr), { once: true });
  laden();
  return {
    titel: 'Suche',
    fokus: () => eingabe.focus(),
    aktualisieren(neu) { clearTimeout(uhr); werte = neu; laden(); },
    wiederverbunden: laden,
    ereignis(name, d) {
      if (name === 'abgleich' && d.neu + d.geaendert + d.verschoben + d.geloescht > 0) laden();
    },
  };
}
