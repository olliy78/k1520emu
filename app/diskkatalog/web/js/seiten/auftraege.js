import { api, alsListe } from '../api.js';
import { h, adr, feld, laedt, leer, fehlerKasten, melden } from '../dom.js';
import { groesse, zeit, liste } from '../format.js';
import { vergleich, wert } from '../teile.js';

const ART = { abbild_archivieren: 'Abbild archivieren', diskette_archivieren: 'Diskette archivieren', neu_auslesen: 'Neu auslesen' };
const ZUSTAND = { wartet: 'wartet', laeuft: 'läuft', rueckfrage: 'braucht eine Antwort', fertig: 'fertig', fehler: 'Fehler', abgebrochen: 'abgebrochen' };
const OFFEN = ['wartet', 'laeuft', 'rueckfrage'];

// Felder, die beide Archivier-Formulare teilen.
function zusatzfelder() {
  const e = {
    ziel: h('input', { type: 'text', name: 'ziel', placeholder: 'leer = Archivordner' }),
    titel: h('input', { type: 'text', name: 'titel' }),
    rechner: h('input', { type: 'text', name: 'rechner' }),
    schlagworte: h('input', { type: 'text', name: 'schlagworte' }),
    ort: h('input', { type: 'text', name: 'ort' }),
  };
  return {
    elemente: [feld('Ziel im Archivordner (wahlfrei)', e.ziel), feld('Titel', e.titel), feld('Rechner (mit Komma getrennt)', e.rechner),
      feld('Schlagworte (mit Komma getrennt)', e.schlagworte), feld('Aufbewahrungsort', e.ort)],
    lesen() {
      const angaben = {};
      if (e.titel.value.trim()) angaben.titel = e.titel.value.trim();
      if (e.ort.value.trim()) angaben.ort = e.ort.value.trim();
      for (const k of ['rechner', 'schlagworte']) if (liste(e[k].value).length) angaben[k] = liste(e[k].value);
      return { ...(e.ziel.value.trim() && { ziel: e.ziel.value.trim() }), ...(Object.keys(angaben).length && { angaben }) };
    },
  };
}

function ergebnisTeile(e) {
  const fehl = e.fehlschlaege || [];
  const archive = e.archive || [];
  const vergleiche = e.vergleiche || [];
  const nachbessern = archive.filter((x) => x.angaben_fehler);
  const teile = [];
  if (fehl.length || nachbessern.length) {
    teile.push(h('div', { class: 'fehler', role: 'alert' },
      fehl.length > 0 && [h('strong', null, `Fehlgeschlagen: ${fehl.length}`), h('ul', null, fehl.map((f) => h('li', null,
        f.id !== undefined ? h('a', { href: adr.diskette(f.id) }, 'Diskette ansehen')
          : f.nr !== undefined && `Diskette ${f.nr}`, ' ', f.text)))],
      nachbessern.length > 0 && [h('strong', null, 'Archiviert, aber ohne die Angaben:'),
        h('ul', null, nachbessern.map((x) => h('li', null, `${x.pfad}: ${x.angaben_fehler}`)))]));
  }
  if (archive.length || vergleiche.length || (e.uebersprungen || []).length) {
    teile.push(h('details', { class: 'ergebnis' }, h('summary', null, 'Ergebnis'),
      archive.length > 0 && h('ul', null, archive.map((x) => h('li', { class: 'dateiname' }, x.pfad))),
      (e.uebersprungen || []).length > 0 && h('p', null, `Übersprungen: ${e.uebersprungen.join(', ')}`),
      vergleiche.map((v) => h('section', null,
        h('h3', null, h('a', { class: 'dateiname', href: adr.diskette(v.id) }, v.pfad)), vergleich(v.vergleich || {})))));
  }
  return teile;
}

export function auftraege({ ziel, signal, app }) {
  const karten = new Map();
  const gewaehlt = new Set();
  const eingang = h('div', { id: 'eingang' });
  const laufwerk = h('div', null);
  const verlauf = h('div', { id: 'auftragsliste' }, laedt());
  const abbildFehler = h('div', null);

  async function anlegen(art, angaben, fehlerZiel) {
    fehlerZiel.replaceChildren();
    try {
      const a = await api('/auftraege', { methode: 'POST', daten: { art, angaben }, signal });
      melden('Auftrag angelegt.');
      if (a && a.id) karte(a);
      return true;
    } catch (e) {
      if (!signal.aborted) fehlerZiel.replaceChildren(fehlerKasten(e));
      return false;
    }
  }

  // --- Abbild aus dem Eingangsordner ---------------------------------------
  const beschriftung = h('input', { type: 'text', name: 'beschriftung', id: 'abbild-beschriftung' });
  const zusatz = zusatzfelder();
  const hochladen = h('input', { type: 'file', multiple: true, id: 'hochladen', on: { change: laden_hoch } });

  async function laden_hoch() {
    const dateien = [...hochladen.files];
    for (const d of dateien) {
      try {
        const r = await api(`/eingang?name=${encodeURIComponent(d.name)}`, { methode: 'POST', roh: d, signal });
        gewaehlt.add((r && r.name) || d.name);
        melden(`Hochgeladen: ${d.name}`);
      } catch (e) {
        if (!signal.aborted) abbildFehler.replaceChildren(fehlerKasten(e));
      }
    }
    hochladen.value = '';
    await eingangLaden();
  }

  async function eingangLaden() {
    try {
      const d = alsListe(await api('/eingang', { signal })).map((x) => (typeof x === 'string' ? { name: x } : x));
      for (const n of gewaehlt) if (!d.some((x) => x.name === n)) gewaehlt.delete(n);
      eingang.replaceChildren(d.length ? h('div', { class: 'werte' }, d.map((x) => h('label', null,
        h('input', {
          type: 'checkbox', value: x.name, checked: gewaehlt.has(x.name),
          on: { change: (e) => { if (e.target.checked) gewaehlt.add(x.name); else gewaehlt.delete(x.name); } },
        }),
        h('span', { class: 'dateiname' }, x.name), h('span', { class: 'leise' }, groesse(x.groesse)))))
        : leer('Der Eingangsordner ist leer.'));
    } catch (e) {
      if (!signal.aborted) eingang.replaceChildren(fehlerKasten(e, eingangLaden));
    }
  }

  const abbildForm = h('form', { id: 'abbild-form', on: { submit: async (ereignis) => {
    ereignis.preventDefault();
    if (!gewaehlt.size) { abbildFehler.replaceChildren(fehlerKasten({ text: 'Bitte mindestens ein Abbild auswählen.' })); return; }
    // Reihenfolge beim tar-Satz = Reihenfolge der Namen.
    const dateien = [...gewaehlt].sort((a, b) => a.localeCompare(b, 'de', { numeric: true }));
    if (await anlegen('abbild_archivieren', { dateien, beschriftung: beschriftung.value.trim(), ...zusatz.lesen() }, abbildFehler)) {
      gewaehlt.clear();
      beschriftung.value = '';
      eingangLaden();
    }
  } } },
    h('fieldset', null, h('legend', null, 'Abbilder im Eingangsordner (mehrere = ein tar-Satz)'), eingang),
    h('div', { class: 'formular' }, feld('Abbild hochladen', hochladen, 'breit'), feld('Beschriftung', beschriftung), zusatz.elemente),
    abbildFehler, h('button', { type: 'submit', class: 'haupt' }, 'Archivieren'));

  // --- Diskette vom Laufwerk ------------------------------------------------
  let laufwerkDa;
  function laufwerkZeigen(status) {
    const da = status ? !!status.greaseweazle : null;
    if (da === laufwerkDa) return;
    laufwerkDa = da;
    if (!da) {
      laufwerk.replaceChildren(h('p', { class: 'leise' }, status
        ? 'Kein Greaseweazle verfügbar: Disketten lassen sich hier nicht direkt lesen.' : 'Prüfe Laufwerk …'));
      return;
    }
    const name = h('input', { type: 'text', name: 'beschriftung', id: 'disk-beschriftung' });
    const reihe = h('input', { type: 'checkbox', id: 'reihe', on: { change: () => { reiheFelder.hidden = !reihe.checked; } } });
    const zahl = h('input', { type: 'number', min: '1', value: '10', id: 'reihe-anzahl' });
    const start = h('input', { type: 'number', min: '0', value: '1', id: 'reihe-start' });
    const reiheFelder = h('div', { class: 'formular' }, feld('Anzahl Disketten', zahl), feld('Erste Nummer', start));
    reiheFelder.hidden = true;
    const mehr = zusatzfelder();
    const fehler = h('div', null);
    laufwerk.replaceChildren(h('form', { id: 'disk-form', on: { submit: (e) => {
      e.preventDefault();
      const angaben = { beschriftung: name.value.trim(), ...mehr.lesen() };
      if (reihe.checked) angaben.reihe = { anzahl: Number(zahl.value) || 1, start: Number(start.value) || 0 };
      anlegen('diskette_archivieren', angaben, fehler);
    } } },
      h('div', { class: 'formular' }, feld('Beschriftung', name), h('label', { class: 'haken feld' }, reihe, 'Reihe mit fortlaufender Nummer'), mehr.elemente),
      reiheFelder, fehler, h('button', { type: 'submit', class: 'haupt' }, 'Lesen und archivieren')));
  }

  // --- Verlauf ----------------------------------------------------------------
  async function senden(id, pfad, daten, kasten) {
    for (const b of kasten.querySelectorAll('button')) b.disabled = true;
    try {
      await api(`/auftraege/${id}/${pfad}`, { methode: 'POST', daten, signal });
      const a = await api(`/auftraege/${id}`, { signal });
      karte(a);
    } catch (e) {
      if (signal.aborted) return;
      melden(e.text || String(e));
      for (const b of kasten.querySelectorAll('button')) b.disabled = false;
    }
  }

  function frageKasten(id, f) {
    const kasten = h('div', { class: 'frage', role: 'group', 'aria-label': 'Rückfrage' });
    const knopf = (text, antwort, klasse) => h('button', {
      type: 'button', class: klasse, 'data-antwort': text,
      on: { click: () => senden(id, 'antwort', typeof antwort === 'function' ? antwort() : antwort, kasten) },
    }, text);
    if (f.art === 'einlegen') {
      const name = h('input', { type: 'text', class: 'frage-beschriftung', value: f.beschriftung || '' });
      kasten.append(h('p', null, h('strong', null, `Bitte Diskette ${f.nr ?? ''} einlegen.`)), feld('Beschriftung', name),
        h('div', { class: 'leiste' }, knopf('Weiter', () => ({ weiter: true, beschriftung: name.value }), 'haupt'),
          knopf('Überspringen', { ueberspringen: true }), knopf('Reihe beenden', { ende: true })));
    } else if (f.art === 'lesefehler') {
      kasten.append(h('p', null, h('strong', null, `Lesefehler bei Diskette ${f.nr ?? ''}.`)), h('p', null, f.text),
        h('div', { class: 'leiste' }, knopf('Wiederholen', { wiederholen: true }, 'haupt'),
          knopf('Überspringen', { ueberspringen: true }), knopf('Reihe beenden', { ende: true })));
    } else if (f.art === 'verlust') {
      kasten.append(h('p', null, h('strong', null, 'Neu auslesen würde etwas verwerfen: '),
        h('a', { href: adr.diskette(f.archiv) }, 'Diskette ansehen')), vergleich(f.vergleich || {}),
        h('div', { class: 'leiste' }, knopf('Altes Archiv behalten', { uebernehmen: false }, 'haupt'),
          knopf('Trotzdem übernehmen', { uebernehmen: true })));
    } else {
      kasten.append(h('p', null, 'Unbekannte Rückfrage.'), wert(f));
    }
    return kasten;
  }

  function karte(a) {
    let k = karten.get(a.id);
    if (!k) {
      const protokoll = h('pre', { tabindex: '0' });
      k = {
        kopf: h('div', null), balken: h('progress', { max: '1', 'aria-label': 'Fortschritt' }), meldung: h('p', null),
        frage: h('div', null), ergebnis: h('div', null), protokoll, frageText: '',
      };
      k.protokollKasten = h('details', null, h('summary', null, 'Protokoll'), protokoll);
      k.protokollKasten.addEventListener('toggle', () => { if (k.protokollKasten.open) einzeln(a.id); });
      k.element = h('article', { class: 'auftrag', id: `auftrag-${Number(a.id)}` },
        k.kopf, k.balken, k.meldung, k.frage, k.ergebnis, k.protokollKasten);
      karten.set(a.id, k);
      if (!verlauf.querySelector('article')) verlauf.replaceChildren();
      // Neueste oben.
      const naechste = [...verlauf.children].find((e) => Number(e.id.slice(8)) < a.id);
      verlauf.insertBefore(k.element, naechste || null);
    }
    const offen = OFFEN.includes(a.zustand);
    const ab = h('button', { type: 'button', class: 'abbrechen', on: { click: () => senden(a.id, 'abbrechen', {}, k.kopf) } }, 'Abbrechen');
    const beschr = a.angaben && (a.angaben.beschriftung || (a.angaben.dateien || []).join(', '));
    k.kopf.replaceChildren(h('div', { class: 'leiste' },
      h('strong', null, `${ART[a.art] || a.art}${a.angaben && a.angaben.probelauf ? ' (Probelauf)' : ''}`),
      h('span', { class: `marke-klein${a.zustand === 'fehler' ? ' schlecht' : ''}` }, ZUSTAND[a.zustand] || a.zustand),
      h('span', { class: 'dateiname' }, beschr || ''), h('span', { class: 'leise' }, zeit(a.erstellt)), offen && ab));
    k.balken.hidden = !offen;
    k.balken.value = Number(a.anteil) || 0;
    k.meldung.textContent = a.meldung || '';
    const frageText = a.zustand === 'rueckfrage' && a.frage ? JSON.stringify(a.frage) : '';
    // Nur bei neuer Frage neu bauen, sonst ginge eine Eingabe verloren.
    if (frageText !== k.frageText) {
      k.frageText = frageText;
      k.frage.replaceChildren(...(frageText ? [frageKasten(a.id, a.frage)] : []));
    }
    const ergebnis = a.ergebnis ? JSON.stringify(a.ergebnis) : '';
    if (ergebnis !== k.ergebnisText) {
      k.ergebnisText = ergebnis;
      // Aufgeklappt bleibt aufgeklappt, auch wenn eine Reihe weiterlaeuft.
      const offenWar = !!k.ergebnis.querySelector('details[open]');
      k.ergebnis.replaceChildren(...ergebnisTeile(a.ergebnis || {}));
      if (offenWar) k.ergebnis.querySelector('details')?.setAttribute('open', '');
    }
    const mitFehlern = a.zustand === 'fertig' && ((a.ergebnis && a.ergebnis.fehlschlaege) || []).length > 0;
    if (mitFehlern) {
      const marke = k.kopf.querySelector('.marke-klein');
      marke.textContent = 'fertig, mit Fehlern';
      marke.classList.add('schlecht');
    }
    if (a.protokoll !== undefined && a.protokoll !== '') k.protokoll.textContent = a.protokoll;
  }

  async function einzeln(id) {
    try {
      karte(await api(`/auftraege/${Number(id)}`, { signal }));
    } catch (e) {
      if (!signal.aborted) melden(e.text || String(e));
    }
  }

  async function verlaufLaden() {
    try {
      const d = alsListe(await api('/auftraege', { signal }));
      if (!d.length && !karten.size) verlauf.replaceChildren(leer('Noch keine Aufträge.'));
      else for (const a of d) karte(a);
    } catch (e) {
      if (!signal.aborted) verlauf.replaceChildren(fehlerKasten(e, () => { karten.clear(); verlaufLaden(); }));
    }
  }

  ziel.append(h('h1', null, 'Aufträge'),
    h('details', { class: 'abschnitt', id: 'abbild', open: true }, h('summary', null, 'Abbild archivieren'), abbildForm),
    h('details', { class: 'abschnitt', id: 'diskette', open: true }, h('summary', null, 'Diskette vom Laufwerk archivieren'), laufwerk),
    h('h2', null, 'Verlauf'), verlauf);
  laufwerkZeigen(app.status);
  eingangLaden();
  verlaufLaden();

  return {
    titel: 'Aufträge',
    status: laufwerkZeigen,
    wiederverbunden: verlaufLaden,
    ereignis(name, a) {
      if (name === 'auftrag') karte(a);
    },
  };
}
