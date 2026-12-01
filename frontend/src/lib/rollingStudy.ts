import type { SupabaseClient } from '@supabase/supabase-js';
import { identity, type Row } from './studySf.ts';
import { excludeKnownFixtures } from './studyDashboardData.ts';

const DAY = 86400000;
const PAGE = 500;
const fields = 'recorder_node_id,record_id,record_json,synced_at';
const capture = (r: Row) => Date.parse(r.record_json.captured_at ?? '');
const kind = (r: Row) => r.record_json.kind;
const emergency = (r: Row) => kind(r) === 'sos' || kind(r) === 'cancel';
const stamp = (t: number) => new Date(Math.floor(t / 1000) * 1000).toISOString().replace('.000Z', 'Z');
export const recentStart = (now: number) => stamp(now - DAY);
export class RollingAccessError extends Error {}
const accessFailure = (status: number, code?: string) => status === 401 || status === 403 || ['42501','PGRST301','PGRST302','PGRST303'].includes(code ?? '');
function checked<T>(data: T | null, error: { code?: string } | null, status: number): T {
    if (accessFailure(status, error?.code)) throw new RollingAccessError('Operator access could not be verified.');
    if (error || data === null) throw Error('Study read failed');
    return data;
}
function base(c: SupabaseClient, cutoff: string) { return c.from('study_sf_records').select(fields).lte('synced_at', cutoff); }
type Query = ReturnType<typeof base>;
async function pages(make: () => Query): Promise<Row[]> {
    const out: Row[] = [];
    for (let offset = 0; ; offset += PAGE) {
        const { data, error, status } = await make().order('recorder_node_id').order('record_id').range(offset, offset + PAGE - 1);
        const batch = checked(data, error, status) as Row[];
        out.push(...batch);
        if (batch.length < PAGE) return out;
    }
}
export async function watermark(c: SupabaseClient): Promise<string> {
    const { data, error, status } = await c.from('study_sf_records').select('synced_at').order('synced_at', { ascending: false }).limit(1);
    return checked(data, error, status)[0]?.synced_at ?? '1970-01-01T00:00:00Z';
}
export function mergeRows(...groups: Row[][]): Row[] {
    const map = new Map<string, Row>();
    for (const group of groups) for (const row of group) map.set(identity(row), row);
    return [...map.values()];
}
const validFix = (r: Row) => { const p = r.record_json.payload; return kind(r) === 'gps' && p.gps_fix === true && typeof p.latitude === 'number' && Math.abs(p.latitude) <= 90 && typeof p.longitude === 'number' && Math.abs(p.longitude) <= 180; };
// Keep ties: the existing presentation layer rejects ambiguous cross-boot timestamps.
function newest(rows: Row[], predicate: (r: Row) => boolean, now: number): Row[] {
    let max = -Infinity, result: Row[] = [];
    for (const r of rows) { const t = capture(r); if (!Number.isFinite(t) || t > now || !predicate(r)) continue; if (t > max) { max = t; result = [r]; } else if (t === max) result.push(r); }
    return result;
}
export function pruneMonitoring(rows: Row[], now: number): Row[] {
    const keep = rows.filter(r => emergency(r) || (Number.isFinite(capture(r)) && capture(r) >= now - DAY));
    for (const node of new Set(rows.map(r => r.recorder_node_id))) {
        const own = rows.filter(r => r.recorder_node_id === node);
        keep.push(...newest(own, validFix, now), ...newest(own, r => kind(r) === 'gps', now), ...newest(own, r => kind(r) === 'weather', now));
        // Preserve one independent last macro and micro capture, even when stale.
        keep.push(...newest(own, r => kind(r) === 'weather' && r.record_json.payload.macro != null, now), ...newest(own, r => kind(r) === 'weather' && r.record_json.payload.micro != null, now));
    }
    return mergeRows(keep);
}
async function anchor(c: SupabaseClient, cutoff: string, node: number, k: 'gps'|'weather', fix = false): Promise<Row[]> {
    // Query by canonical UTC capture time; never use upload time as capture time.
    const make = () => { let q = base(c, cutoff).eq('recorder_node_id', node).eq('record_json->>kind', k).not('record_json->>captured_at', 'is', null); if (fix) q = q.eq('record_json->payload->>gps_fix', 'true'); return q; };
    for (let offset = 0; ; offset += PAGE) {
        const { data, error, status } = await make().order('record_json->>captured_at', { ascending:false }).order('record_id').range(offset, offset + PAGE - 1);
        const batch = checked(data,error,status) as Row[];
        const usable = excludeKnownFixtures(batch).records.filter(r => Number.isFinite(capture(r)) && (!fix || validFix(r)));
        if (usable.length) {
            const t = Math.max(...usable.map(capture));
            return excludeKnownFixtures(await pages(() => make().eq('record_json->>captured_at', stamp(t)))).records.filter(r => !fix || validFix(r));
        }
        if (batch.length < PAGE) return [];
    }
}
export async function initialMonitoring(c: SupabaseClient, cutoff: string, now: number, nodes: number[]): Promise<Row[]> {
    const [recent, emergencies] = await Promise.all([
        pages(() => base(c,cutoff).gte('record_json->>captured_at',recentStart(now))),
        pages(() => base(c,cutoff).in('record_json->>kind',['sos','cancel']))
    ]);
    const rows = excludeKnownFixtures(mergeRows(recent,emergencies)).records;
    const anchors = await Promise.all([...new Set([...nodes,...rows.map(r=>r.recorder_node_id)])].flatMap(node => {
        const own = rows.filter(r=>r.recorder_node_id===node);
        return [!own.some(validFix) && anchor(c,cutoff,node,'gps',true), !own.some(r=>kind(r)==='gps') && anchor(c,cutoff,node,'gps'), !own.some(r=>kind(r)==='weather') && anchor(c,cutoff,node,'weather')].filter((x): x is Promise<Row[]> => x !== false);
    }));
    return pruneMonitoring(mergeRows(rows,...anchors),now);
}
export async function incrementalMonitoring(c: SupabaseClient, previous: Row[], previousCutoff: string, cutoff: string, now: number): Promise<Row[]> {
    // Overlap accommodates ordinary concurrent uploads; identity dedup handles repeat delivery.
    const lower = new Date(Date.parse(previousCutoff)-120000).toISOString();
    const delta = await pages(() => base(c,cutoff).gte('synced_at',lower));
    return pruneMonitoring(mergeRows(previous,excludeKnownFixtures(delta).records),now);
}
export type HistoryRequest = { kind: 'weather'|'logs'; node?: string; from?: number; through?: number };
export async function historicalRows(c: SupabaseClient, request: HistoryRequest): Promise<Row[]> {
    const cutoff = await watermark(c);
    return excludeKnownFixtures(await pages(() => {
        let q = base(c,cutoff);
        if (request.kind === 'weather') q = q.eq('record_json->>kind','weather');
        if (request.node) q = q.eq('recorder_node_id',Number(request.node));
        if (request.from !== undefined) q = q.gte('record_json->>captured_at',stamp(request.from));
        if (request.through !== undefined) q = q.lte('record_json->>captured_at',stamp(request.through));
        return q;
    })).records;
}
