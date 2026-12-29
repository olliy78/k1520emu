import { api } from '../api.js';
import { h, feld, laedt, leer, fehlerKasten, melden } from '../dom.js';
import { anzahl, liste } from '../format.js';
import { archivEintrag, seitenwahl } from '../teile.js';

const ARTEN = [['unbeschriftet', 'Unbeschriftet', 'Disketten ohne Beschriftung.'],
  ['fehler', 'Fehlerhaft', 'Dateien, die sich nicht als Archiv lesen lassen.'],
  ['veraltet', 'Veraltet', 'Ältere Archive ohne Formatangaben – „Neu auslesen“ ergänzt sie.']];

export function pflege({ ziel, p, signal }) {
  const gewaehlt = new Map();
  let art = 'unbeschriftet';
  let seite = 1;
  let lauf = 0;
  const bereich = h('div', null);
  const reiter = ARTEN.map(([k, t]) => h('button', { type: 'button', id: `art-${k}`, on: { click: () => { location.hash = `#/pflege?art=${k}`; } } }, t));
  const erklaerung = h('p', { class: 'leise' });
  const zaehler = h('strong', { id: 'auswahlzahl', role: 'status' });

  const f = {
    rechner: h('input', { type: 'text', name: 'rechner' }),
    betriebssystem: h('input', { type: 'text', name: 'betriebssystem' }),
    ort: h('input', { type: 'text', name: 'ort' }),
    dazu: h('input', { type: 'text', name: 'schlagworte_dazu' }),
    beschreibung: h('textarea', { name: 'beschreibung' }),
    privat: h('select', { name: 'privat' }, h('option', { value: '' }, 'unverändert'),
      h('option', { value: 'ja' }, 'ja'), h('option', { value: 'nein' }, 'nein')),
  };
  const anwenden = h('button', { type: 'submit', class: 'haupt', id: 'sammel-speichern' }, 'Auf Auswahl anwenden');
  const probe = h('button', { type: 'button', id: 'sammel-probelauf', on: { click: () => neuAuslesen(true) } }, 'Neu auslesen (Probelauf)');
  const echt = h('button', { type: 'button', id: 'sammel-neu', on: { click: () => neuAuslesen(false) } }, 'Neu auslesen');
  const ergebnis = h('div', { id: 'sammel-ergebnis' });
  const sammel = h('details', { class: 'abschnitt', id: 'sammel' },
    h('summary', null, 'Gemeinsame Angaben der Auswahl ändern'),
    h('p', { class: 'leise' }, 'Nur ausgefüllte Felder werden geändert.'),
    h('form', { on: { submit: speichern } }, h('div', { class: 'formular' },
      feld('Rechner (ersetzt, mit Komma getrennt)', f.rechner), feld('Betriebssystem', f.betriebssystem),
      feld('Aufbewahrungsort', f.ort), feld('Schlagworte hinzufügen', f.dazu), feld('Privat', f.privat),
      feld('Beschreibung (ersetzt)', f.beschreibung, 'breit')), anwenden));

  ziel.append(h('h1', null, 'Pflege'), h('div', { class: 'leiste reiter' }, reiter), erklaerung,
    h('div', { class: 'leiste' }, zaehler,
      h('button', { type: 'button', id: 'alle', on: { click: () => markiere(true) } }, 'Alle auf dieser Seite'),
      h('button', { type: 'button', id: 'keine', on: { click: () => { gewaehlt.clear(); markiere(false); } } }, 'Auswahl aufheben'),
      probe, echt),
    sammel, ergebnis, bereich);

  function stand() {
    zaehler.textContent = `${anzahl(gewaehlt.size, 'Diskette', 'Disketten')} ausgewählt`;
    for (const b of [anwenden, probe, echt]) b.disabled = gewaehlt.size === 0;
  }

  function markiere(an) {
    for (const k of bereich.querySelectorAll('input[type="checkbox"]')) {
      if (k.checked !== an) k.click();
    }
    stand();
  }

  async function neuAuslesen(probelauf) {
    try {
      await api('/auftraege', { methode: 'POST', daten: { art: 'neu_auslesen', angaben: { archive: [...gewaehlt.keys()], probelauf } }, signal });
    } catch (e) {
      if (!signal.aborted) ergebnis.replaceChildren(fehlerKasten(e));
      return;
    }
    location.hash = '#/auftraege';
  }

  async function speichern(ereignis) {
    ereignis.preventDefault();
    const aenderung = {};
    for (const k of ['betriebssystem', 'ort', 'beschreibung']) if (f[k].value.trim()) aenderung[k] = f[k].value;
    if (liste(f.rechner.value).length) aenderung.rechner = liste(f.rechner.value);
    if (f.privat.value) aenderung.privat = f.privat.value === 'ja';
    const dazu = liste(f.dazu.value);
    if (!Object.keys(aenderung).length && !dazu.length) { melden('Kein Feld ausgefüllt.'); return; }
    anwenden.disabled = true;
    ergebnis.replaceChildren(laedt('Speichere …'));
    const fehler = [];
    let gut = 0;
    try {
      if (dazu.length) {
        // Schlagworte je Archiv zusammenfuehren, deshalb einzeln mit dem gelesenen Stand.
        for (const [id, kurz] of gewaehlt) {
          try {
            const a = await api(`/archive/${id}`, { signal });
            const schlagworte = [...new Set([...(a.schlagworte || []), ...dazu])];
            await api(`/archive/${id}/angaben`, { methode: 'PATCH', daten: { aenderung: { ...aenderung, schlagworte }, erwartet_sha256: a.sha256 }, signal });
            gut += 1;
          } catch (e) {
            if (signal.aborted) return;
            fehler.push(`${kurz.anzeige}: ${e.text || e.message}`);
          }
        }
      } else {
        await api('/archive/angaben', { methode: 'POST', daten: { archive: [...gewaehlt.keys()], aenderung }, signal });
        gut = gewaehlt.size;
      }
    } catch (e) {
      if (signal.aborted) return;
      fehler.push(e.text || e.message);
    }
    ergebnis.replaceChildren(h('div', { class: fehler.length ? 'fehler' : 'hinweis', role: 'alert' },
      `${anzahl(gut, 'Diskette', 'Disketten')} geändert.`,
      fehler.length > 0 && h('ul', null, fehler.map((t) => h('li', null, t)))));
    if (!fehler.length) for (const e of Object.values(f)) e.value = '';
    stand();
    await laden();
  }

  async function laden() {
    const meiner = ++lauf;
    bereich.replaceChildren(laedt());
    try {
      const d = await api(`/pflege?art=${art}&seite=${seite}`, { signal });
      if (meiner !== lauf) return;
      bereich.replaceChildren(h('p', { class: 'leise' }, anzahl(d.gesamt, 'Eintrag', 'Einträge')),
        d.treffer.length ? h('ul', { class: 'treffer' }, d.treffer.map((a) => h('li', { class: 'leiste' },
          h('input', {
            type: 'checkbox', value: a.id, checked: gewaehlt.has(a.id), 'aria-label': `${a.anzeige || a.pfad} auswählen`,
            on: { change: (e) => { if (e.target.checked) gewaehlt.set(a.id, a); else gewaehlt.delete(a.id); stand(); } },
          }),
          h('div', null, archivEintrag(a), a.fehler && h('div', { class: 'auszug' }, a.fehler)))))
          : leer('Hier ist nichts zu tun.'),
        ...[seitenwahl(d, (s) => { location.hash = `#/pflege?art=${art}&seite=${s}`; })].filter(Boolean));
    } catch (e) {
      if (!signal.aborted && meiner === lauf) bereich.replaceChildren(fehlerKasten(e, laden));
    }
  }

  function aktualisieren(params) {
    const neu = ARTEN.some((x) => x[0] === params.get('art')) ? params.get('art') : 'unbeschriftet';
    if (neu !== art) { gewaehlt.clear(); ergebnis.replaceChildren(); }
    art = neu;
    seite = Number(params.get('seite')) || 1;
    for (const b of reiter) b.setAttribute('aria-pressed', String(b.id === `art-${art}`));
    erklaerung.textContent = ARTEN.find((x) => x[0] === art)[2];
    stand();
    laden();
  }

  aktualisieren(p);
  return { titel: 'Pflege', aktualisieren };
}
