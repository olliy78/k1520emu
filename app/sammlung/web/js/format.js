export function groesse(n) {
  if (n === null || n === undefined || n === '') return '';
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toLocaleString('de-DE', { maximumFractionDigits: 1 })} KB`;
  return `${(n / 1048576).toLocaleString('de-DE', { maximumFractionDigits: 1 })} MB`;
}

export function zeit(iso) {
  const d = new Date(iso || '');
  if (Number.isNaN(d.getTime())) return iso || '';
  return d.toLocaleString('de-DE', { dateStyle: 'medium', timeStyle: 'short' });
}

export const anzahl = (n, eins, viele) => `${Number(n || 0).toLocaleString('de-DE')} ${n === 1 ? eins : viele}`;

export const liste = (text) => [...new Set(String(text).split(',').map((s) => s.trim()).filter(Boolean))];
