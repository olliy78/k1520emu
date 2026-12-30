import { api, alsListe, URL_API } from '../api.js';
import { h, adr, feld, laedt, leer, fehlerKasten, melden } from '../dom.js';
import { groesse, zeit, liste } from '../format.js';
import { angabenZeile, archivEintrag, dateiTabelle } from '../teile.js';

// Feld der Aenderung, Beschriftung, Art
const FELDER = [
  ['titel', 'Titel', 'text'], ['beschriftung', 'Beschriftung (Aufkleber)', 'text'],
  ['betriebssystem', 'Betriebssystem', 'text'], ['ort', 'Aufbewahrungsort', 'text'],
  ['rechner', 'Rechner (mit Komma getrennt)', 'liste'], ['schlagworte', 'Schlagworte (mit Komma getrennt)', 'liste'],
  ['beschreibung', 'Beschreibung', 'mehrzeilig'], ['privat', 'Privat – diese Diskette nie exportieren', 'haken'],
];

const alsText = (art, v) => (art === 'liste' ? (v || []).join(', ') : art === 'haken' ? !!v : (v || ''));
const herkunftText = (v) => (typeof v === 'string' ? v : JSON.stringify(v));

export function diskette({ ziel, teile, signal }) {
  const id = Number(teile[0]) || 0;
  let a = null;
  let dateien = [];
  let filterText = '';
  let formular = null;
  let bearbeitet = false;

  const angaben = h('div', null);
  const bearbeiten = h('details', { class: 'abschnitt', id: 'bearbeiten' });
  const meldebereich = h('div', { id: 'stand-hinweis' });
  const kopf = h('h1', null);
  const kurz = h('div', null);

  async function holen() {
    const [archiv, d] = await Promise.all([
      api(`/archive/${id}`, { signal }), api(`/archive/${id}/dateien`, { signal })]);
    a = archiv;
    dateien = alsListe(d);
  }

  async function laden() {
    ziel.replaceChildren(laedt());
    try {
      await holen();
    } catch (e) {
      if (signal.aborted) return;
      ziel.replaceChildren(h('h1', null, 'Diskette'), fehlerKasten(e, laden));
      return;
    }
    bauen();
  }

  function angabenZeigen() {
    // Auch Ueberschrift und Kurzzeile: nach dem Speichern heisst die Diskette anders.
    kopf.textContent = a.anzeige || a.pfad;
    kurz.replaceChildren(angabenZeile(a));
    document.title = `${a.anzeige || a.pfad} – DiskKatalog`;
    const zeile = (name, v) => v !== '' && v !== null && v !== undefined && [h('dt', null, name), h('dd', null, v)];
    angaben.replaceChildren(h('dl', { class: 'angaben' },
      zeile('Beschriftung', a.beschriftung), zeile('Titel', a.titel), zeile('Beschreibung', a.beschreibung),
      zeile('Rechner', (a.rechner || []).join(', ')), zeile('Betriebssystem', a.betriebssystem),
      zeile('Schlagworte', (a.schlagworte || []).join(', ')), zeile('Aufbewahrungsort', a.ort),
      zeile('Format', a.format_anzeige || a.format || 'nicht erkannt'),
      zeile('Dateisystem', a.dateisystem_anzeige || a.dateisystem || 'nicht erkannt'),
      zeile('Belegung', a.gesamt === null || a.gesamt === undefined ? ''
        : `${groesse(a.belegt)} belegt, ${groesse(a.frei)} frei von ${groesse(a.gesamt)}`),
      zeile('Archiviert', zeit(a.erstellt)), zeile('Quelle', a.quelle),
      Object.entries(a.herkunft || {}).map(([k, v]) => zeile(`Herkunft: ${k}`, herkunftText(v))),
      zeile('Archivdatei', h('span', { class: 'dateiname' }, a.pfad)),
      zeile('Kennung', h('span', { class: 'dateiname' }, a.kennung, a.kennung_abgeleitet ? ' (aus dem Inhalt abgeleitet)' : ''))));
  }

  function herkunftZeile(schluessel, wertText, fest) {
    const k = h('input', { type: 'text', class: 'h-name', value: schluessel, 'aria-label': 'Herkunft: Name der Angabe', readonly: schluessel !== '' });
    const v = h('input', { type: 'text', class: 'h-wert', value: wertText, 'aria-label': 'Herkunft: Wert', readonly: fest });
    const zeile = h('div', { class: 'leiste herkunft' }, k, v, h('button', {
      type: 'button', on: { click: () => { bearbeitet = true; zeile.remove(); } },
    }, 'Entfernen'));
    return zeile;
  }

  function formularBauen() {
    const eingaben = {};
    const felder = FELDER.map(([name, titel, art]) => {
      const v = alsText(art, a[name]);
      let e;
      if (art === 'mehrzeilig') e = h('textarea', { name, value: v });
      else if (art === 'haken') e = h('input', { type: 'checkbox', name, checked: v });
      else e = h('input', { type: 'text', name, value: v });
      eingaben[name] = e;
      if (art === 'haken') return h('label', { class: 'haken feld breit' }, e, titel);
      return feld(titel, e, art === 'mehrzeilig' ? 'breit' : '');
    });
    const herkunft = h('div', { class: 'feld breit' }, h('span', null, 'Herkunft'),
      Object.entries(a.herkunft || {}).map(([k, v]) => herkunftZeile(k, herkunftText(v), typeof v !== 'string')));
    const neu = h('button', { type: 'button', on: { click: () => herkunft.append(herkunftZeile('', '', false)) } }, 'Angabe zur Herkunft hinzufügen');
    const knopf = h('button', { type: 'submit', class: 'haupt' }, 'Speichern');
    formular = { eingaben, herkunft, knopf, basis: a };
    bearbeitet = false;
    bearbeiten.replaceChildren(h('summary', null, 'Angaben bearbeiten'), meldebereich,
      h('form', { on: { submit: speichern, input: () => { bearbeitet = true; } } },
        h('div', { class: 'formular' }, felder, herkunft), h('div', { class: 'leiste' }, neu, knopf,
          h('button', { type: 'button', on: { click: () => { meldebereich.replaceChildren(); formularBauen(); } } }, 'Verwerfen'))));
  }

  function herkunftLesen() {
    const e = {};
    for (const z of formular.herkunft.querySelectorAll('.herkunft')) {
      const k = z.querySelector('.h-name').value.trim();
      const v = z.querySelector('.h-wert');
      if (k) e[k] = { text: v.value, fest: v.readOnly };
    }
    return e;
  }

  // Nur was der Anwender gegenueber dem gelesenen Stand geaendert hat.
  function aenderung() {
    const ergebnis = {};
    const basis = formular.basis;
    for (const [name, , art] of FELDER) {
      const e = formular.eingaben[name];
      const v = art === 'haken' ? e.checked : e.value;
      if (v === alsText(art, basis[name])) continue;
      ergebnis[name] = art === 'liste' ? liste(v) : v;
    }
    const jetzt = herkunftLesen();
    const h2 = {};
    for (const k of Object.keys(basis.herkunft || {})) if (!(k in jetzt)) h2[k] = null;
    for (const [k, { text, fest }] of Object.entries(jetzt)) {
      const alt = (basis.herkunft || {})[k];
      if (!fest && (alt === undefined || herkunftText(alt) !== text)) h2[k] = text;
    }
    if (Object.keys(h2).length) ergebnis.herkunft = h2;
    return ergebnis;
  }

  async function speichern(ereignis) {
    ereignis.preventDefault();
    const neu = aenderung();
    if (!Object.keys(neu).length) { melden('Nichts geändert.'); return; }
    formular.knopf.disabled = true;
    try {
      await api(`/archive/${id}/angaben`, { methode: 'PATCH', daten: { aenderung: neu, erwartet_sha256: formular.basis.sha256 }, signal });
    } catch (e) {
      if (signal.aborted) return;
      formular.knopf.disabled = false;
      if (e.status === 409) await veraltet();
      else meldebereich.replaceChildren(fehlerKasten(e));
      return;
    }
    melden('Angaben gespeichert.');
    bearbeitet = false;
    meldebereich.replaceChildren();
    await nachladen();
    formularBauen();
  }

  // 409: neuen Stand holen; unberuehrte Felder folgen ihm, eigene Eingaben bleiben stehen.
  async function veraltet() {
    const eigene = aenderung();
    try {
      await holen();
    } catch (e) {
      meldebereich.replaceChildren(fehlerKasten(e));
      return;
    }
    const abweichend = [];
    for (const [name, titel, art] of FELDER) {
      const neu = alsText(art, a[name]);
      const vorher = alsText(art, formular.basis[name]);
      const e = formular.eingaben[name];
      if (name in eigene) {
        if (neu !== vorher) abweichend.push(`${titel}: ${art === 'haken' ? (neu ? 'ja' : 'nein') : neu || '(leer)'}`);
      } else if (art === 'haken') e.checked = neu;
      else e.value = neu;
    }
    const herkunftNeu = { ...(a.herkunft || {}) };
    for (const [k, v] of Object.entries(eigene.herkunft || {})) {
      if (v === null) delete herkunftNeu[k]; else herkunftNeu[k] = v;
    }
    formular.herkunft.replaceChildren(h('span', null, 'Herkunft'), ...Object.entries(herkunftNeu)
      .map(([k, v]) => herkunftZeile(k, herkunftText(v), typeof v !== 'string')));
    formular.basis = a;
    angabenZeigen();
    meldebereich.replaceChildren(h('div', { class: 'hinweis warn', role: 'alert' },
      h('p', null, 'Das Archiv wurde inzwischen an anderer Stelle geändert. Gespeichert wurde nichts; Ihre Eingaben stehen noch im Formular. Bitte prüfen und erneut speichern.'),
      abweichend.length > 0 && [h('p', null, 'Inzwischen gespeichert wurde (Speichern ersetzt das):'),
        h('ul', null, abweichend.map((t) => h('li', null, t)))]));
  }

  async function nachladen() {
    try {
      await holen();
    } catch (e) {
      if (!signal.aborted) meldebereich.replaceChildren(fehlerKasten(e));
      return;
    }
    angabenZeigen();
  }

  async function auftrag(pfad, daten, erfolg, dann) {
    try {
      await api(pfad, { methode: 'POST', daten, signal });
    } catch (e) {
      if (!signal.aborted) melden(e.text || String(e));
      return;
    }
    melden(erfolg);
    if (dann) location.hash = dann;
  }

  function verzeichnisKasten() {
    const inhalt = h('div', null);
    const k = h('details', { class: 'abschnitt', id: 'verzeichnis' }, h('summary', null, 'Verzeichnis (.txt)'), inhalt);
    k.addEventListener('toggle', async () => {
      if (!k.open || inhalt.querySelector('pre')) return;
      inhalt.replaceChildren(laedt());
      try {
        const text = await api(`/archive/${id}/verzeichnis`, { signal });
        inhalt.replaceChildren(h('p', null, h('a', { class: 'knopf', href: `${URL_API}/archive/${id}/verzeichnis`, download: '' }, 'Als Datei speichern')),
          h('pre', { tabindex: '0' }, String(text)));
      } catch (e) {
        if (!signal.aborted) inhalt.replaceChildren(fehlerKasten(e));
      }
    });
    return k;
  }

  function dateiKasten() {
    const tabelle = h('div', null);
    const zeigen = () => {
      const n = filterText.toLowerCase();
      const da = dateien.filter((d) => `${d.ordner}/${d.name} ${d.disk_name} ${d.typ}`.toLowerCase().includes(n));
      tabelle.replaceChildren(da.length ? dateiTabelle(da)
        : leer(dateien.length ? 'Keine Datei passt zum Filter.' : 'Auf dieser Diskette wurden keine Dateien erkannt.'));
    };
    zeigen();
    return h('section', null, h('h2', null, `Dateien (${dateien.length})`),
      h('input', { type: 'search', id: 'dateifilter', 'aria-label': 'Dateien filtern', placeholder: 'Dateien filtern …', value: filterText,
        on: { input: (e) => { filterText = e.target.value; zeigen(); } } }),
      tabelle);
  }

  function bauen() {
    const abbilder = a.abbilder || [];
    angabenZeigen();
    ziel.replaceChildren(
      kopf,
      kurz,
      a.fehler ? h('div', { class: 'fehler' }, a.fehler) : '',   // replaceChildren schriebe "false"
      h('div', { class: 'leiste' },
        h('a', { class: 'knopf', href: `${URL_API}/archive/${id}/download`, download: '' }, 'Archiv (.zip)'),
        abbilder.map((b) => h('a', { class: 'knopf', href: `${URL_API}/archive/${id}/abbild?nr=${Number(b.nr) || 1}`, download: '' },
          abbilder.length > 1 ? `Abbild ${Number(b.nr)} (.hfe)` : 'Abbild (.hfe)')),
        abbilder.length ? [
          h('button', { type: 'button', id: 'oeffnen', on: { click: () => auftrag(`/archive/${id}/oeffnen`, {}, 'Das DiskTool wird mit einer Kopie geöffnet.') } }, 'Im DiskTool öffnen'),
          h('button', { type: 'button', id: 'probelauf', title: 'Zeigt nur, was sich ändern würde',
            on: { click: () => auftrag(`/archive/${id}/neu-auslesen`, { probelauf: true }, 'Probelauf angelegt.', '#/auftraege') } }, 'Neu auslesen (Probelauf)'),
          h('button', { type: 'button', id: 'neu-auslesen',
            on: { click: () => auftrag(`/archive/${id}/neu-auslesen`, { probelauf: false }, 'Auftrag angelegt.', '#/auftraege') } }, 'Neu auslesen'),
        ] : h('span', { class: 'leise' }, 'Ohne Abbild: nur die Dateien sind archiviert.')),
      angaben, bearbeiten, dateiKasten(), verzeichnisKasten(),
      (a.gleiche || []).length > 0 ? h('section', null, h('h2', null, 'Gleiche Disketten'),
        h('ul', { class: 'treffer' }, a.gleiche.map((g) => h('li', null, archivEintrag(g))))) : '',
      h('p', null, h('a', { href: adr.diskette(id) }, 'Feste Adresse dieser Diskette')));
    formularBauen();
  }

  laden();
  return {
    titel: 'Diskette',
    ereignis(name, d) {
      if (name !== 'archiv' || d.id !== id || !a) return;
      if (d.art === 'geloescht') {
        ziel.prepend(h('div', { class: 'hinweis warn' }, 'Dieses Archiv ist nicht mehr im Archivordner.'));
      } else if (!bearbeitet) {
        nachladen().then(() => { if (!bearbeitet) formularBauen(); });
      } else {
        meldebereich.replaceChildren(h('div', { class: 'hinweis warn' }, 'Das Archiv hat sich geändert. Beim Speichern werden Sie gefragt.'));
      }
    },
  };
}
