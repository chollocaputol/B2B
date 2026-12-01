// FE12 presentation only. Stored capture times, raw measurements and indices remain authoritative.
export const ZAMBRETTI = [
  'Unmapped', 'Settled fine', 'Fine weather', 'Fine, becoming less settled',
  'Fairly fine, showery later', 'Showery, becoming more unsettled', 'Unsettled, rain later',
  'Rain at times, worse later', 'Rain at times, becoming very unsettled', 'Very unsettled, rain',
  'Settled fine', 'Fine weather', 'Fine, possibly showers', 'Fairly fine, showers likely',
  'Showery, bright intervals', 'Changeable, some rain', 'Unsettled, rain at times',
  'Rain at frequent intervals', 'Very unsettled, rain', 'Stormy, much rain',
  'Settled fine', 'Fine weather', 'Becoming fine', 'Fairly fine, improving',
  'Fairly fine, possibly showers early', 'Showery early, improving', 'Changeable, mending',
  'Rather unsettled, clearing later', 'Unsettled, probably improving', 'Unsettled, short fine intervals',
  'Very unsettled, finer at times', 'Stormy, possibly improving', 'Stormy, much rain'
] as const;
export function zDescription(z: number | null | undefined): string | null {
  return typeof z === 'number' && Number.isInteger(z) && z >= 1 && z <= 32 ? ZAMBRETTI[z] : null;
}
export function zBranch(z: number | null | undefined): string | null {
  return zDescription(z) ? z! <= 9 ? 'Pressure falling' : z! <= 19 ? 'Pressure steady' : 'Pressure rising' : null;
}
export type HistoryRange = '24' | '168' | 'all' | 'custom' | 'wall24' | 'wall168';
export function historyWindow<T extends {deviceId: string; timestamp: number}>(rows: T[], node: string, range: HistoryRange, now: number, from = '', through = '') {
  const eligible = rows.filter(r => r.deviceId === node && Number.isFinite(r.timestamp) && r.timestamp <= now).sort((a,b) => a.timestamp-b.timestamp);
  const latest = eligible.at(-1)?.timestamp ?? null;
  const first = eligible[0]?.timestamp ?? null;
  const date = (x: string) => /^\d{4}-\d{2}-\d{2}$/.test(x) ? Date.parse(x+'T00:00:00+08:00') : NaN;
  let end = range === 'wall24' || range === 'wall168' ? now : latest, start = end === null ? null : end - (range === '168' || range === 'wall168' ? 168 : 24)*3600000;
  if (range === 'all') start = first;
  if (range === 'custom') { start = from ? date(from) : first; end = through ? date(through)+86400000-1 : latest; }
  const valid = start !== null && end !== null && Number.isFinite(start) && Number.isFinite(end) && start <= end;
  return { latest, start: valid ? start : null, end: valid ? end : null, rows: valid ? eligible.filter(r => r.timestamp >= start! && r.timestamp <= end!) : [], invalid: range === 'custom' && (!valid && (from !== '' || through !== '')) };
}
export function timeCompare(a: number | null, b: number | null, direction: 'asc'|'desc'): number {
  const ka = a !== null && Number.isFinite(a), kb = b !== null && Number.isFinite(b);
  if (ka !== kb) return ka ? -1 : 1;
  return ka && kb ? (direction === 'asc' ? a!-b! : b!-a!) : 0;
}
// The macro and micro records are independent. A newer explicit invalid result must not resurrect an old valid result.
export function summaryChoice(macro: {state: number; inputValid: boolean; index: number|null; historyCount: number} | null, macroAt: number|null, micro: {state:string; inputValid:boolean}|null, microAt:number|null) {
  const macroReady = !!macro?.inputValid && macro.historyCount === 10 && macro.state !== 0 && !!zDescription(macro.index);
  const microReady = !!micro?.inputValid && microAt !== null;
  // Apply alert priority only to co-temporal layer results (macro schedule 10 min + 1 min tolerance).
  const aligned = macroAt !== null && microAt !== null && Math.abs(macroAt-microAt) <= 660000;
  if (macro?.inputValid && macro.state === 3 && (aligned || microAt === null || macroAt! >= microAt)) return {label:'Squall signal', source:'Macro', at:macroAt};
  if (microReady && (aligned || macroAt === null || microAt! >= macroAt)) {
    if (micro!.state === 'EXPERIMENTAL_RISK_WATCH') return {label:'Risk watch',source:'Micro · experimental',at:microAt};
    if (micro!.state === 'CANDIDATE') return {label:'Developing conditions',source:'Micro · experimental',at:microAt};
  }
  if (macroReady) return {label:zDescription(macro!.index)!,source:'Macro · '+zBranch(macro!.index),at:macroAt};
  return {label:'Outlook unavailable',source:'Recorded weather',at:macroAt};
}
export const gapLimit = (metric: string) => metric === 'pressureTrend' ? 11*60000 : 90000;
