import { useState } from 'react';
import { ShieldAlert } from 'lucide-react';
import type { Device, SosEvent } from '../../lib/data';
import type { Row } from '../../lib/studySf';
import type { SnapshotPhase } from '../../lib/refreshState';
import { groupedSos, fullTime } from '../records/logsModel';
import { NO_VIEWS, type ViewSnapshot } from '../../lib/relationalViews';
import { PAGE_SIZE, RecordTableBody, TablePagination, SortHeader } from '../../components/RecordTable';
import { timeCompare } from '../../lib/fe12';
export default function EmergencyHistory({ rows, samples, devices, now, phase = 'ready', views = NO_VIEWS }: { rows?: Row[]; samples: SosEvent[]; devices: Device[]; now: number; phase?: SnapshotPhase; views?: ViewSnapshot }) {
    const [status, setStatus] = useState(''), [page, setPage] = useState(0);
    const [size,setSize]=useState(PAGE_SIZE), [sort,setSort]=useState<{field:'observedAt'|'cancellationObservedAt'|'lastReceipt';direction:'asc'|'desc'}|null>(null);
    const chooseSort=(field:'observedAt'|'cancellationObservedAt'|'lastReceipt')=>{setSort(old=>({field,direction:old?.field===field&&old.direction==='desc'?'asc':'desc'}));setPage(0)};
    const hosted = rows !== undefined, pending = phase === 'loading' || phase === 'error';
    const reports = pending ? [] : groupedSos(now, rows, samples, devices, views);
    const attention = reports.filter(r => r.status === 'Needs attention').length, matched = reports.filter(r => !status || r.status === status);
    if(sort) matched.sort((a,b)=>timeCompare(a[sort.field],b[sort.field],sort.direction)||a.key.localeCompare(b.key));
    const current = Math.min(page, Math.max(0, Math.ceil(matched.length / size) - 1)), visible = matched.slice(current * size, current * size + size);
    return <section className="panel readings-panel package-b-records" id="alerts" aria-busy={phase === 'loading'}>
        <div className="readings-heading"><div><h2><ShieldAlert size={17} /> SOS activity <span className="scenario-badge">{hosted ? 'SYNCED' : 'DEMO'}</span></h2><p>One event per originating vessel and event ID · delayed observations, not live distress tracking.</p></div><span className={attention ? 'emergency-count active' : 'emergency-count'}>{pending ? '—' : `${attention} ${attention === 1 ? 'event needs' : 'events need'} attention`}</span></div>
        <div className="log-filters"><label>Status<select value={status} onChange={e => { setStatus(e.target.value); setPage(0) }}><option value="">All events</option><option>Needs attention</option><option>Cancellation observed</option><option>Cancellation only</option></select></label><button className="button" type="button" disabled={!sort} onClick={()=>{setSort(null);setPage(0)}}>Restore attention-first order</button></div>
        <div className="table-scroll record-table-scroll"><table className="record-table emergency-table"><colgroup>{[18, 22, 9, 19, 18, 14].map((w, i) => <col key={i} style={{ width: `${w}%` }} />)}</colgroup><thead><tr><th>Status</th><th>Originating vessel</th><th>Event</th><SortHeader label="SOS observed (PHT)" active={sort?.field==='observedAt'} direction={sort?.direction??'desc'} onSort={()=>chooseSort('observedAt')}/><SortHeader label="Cancellation observed (PHT)" active={sort?.field==='cancellationObservedAt'} direction={sort?.direction??'desc'} onSort={()=>chooseSort('cancellationObservedAt')}/><SortHeader label="Last receipt (PHT)" active={sort?.field==='lastReceipt'} direction={sort?.direction??'desc'} onSort={()=>chooseSort('lastReceipt')}/></tr></thead>
            <RecordTableBody columns={6} count={visible.length} phase={phase} empty={!reports.length} filtered={!!status}>{visible.map(r => <tr key={r.key} className="record-data-row"><td><span className={'emergency-status' + (r.status === 'Needs attention' ? ' active' : '')}>{r.status}</span></td><td><div className="record-cell-text" title={r.vessel}>{r.vessel}</div>{hosted && <small>{r.recordingNodes} recording {r.recordingNodes === 1 ? 'node' : 'nodes'}</small>}</td><td>{r.eventId ?? 'Sample'}</td><td>{r.sosCount ? fullTime(r.observedAt) : 'Not recorded'}</td><td>{r.cancelCount ? fullTime(r.cancellationObservedAt) : 'Not recorded'}</td><td>{hosted ? fullTime(r.lastReceipt) : 'Not applicable'}</td></tr>)}</RecordTableBody>
        </table></div>
        <TablePagination onSize={n=>{setSize(n);setPage(0)}} size={size} page={current} count={matched.length} onPage={setPage} disabled={pending} />
        <p className="log-help">Only a matching recorded cancellation clears attention. No time-based expiry. Cancellation does not establish rescue completion. No rescue request is sent.</p>
        {hosted && (views.status === 'unavailable' || views.status === 'raw-monitoring') && !pending && <p className="log-help">Events are grouped from authorized raw records; emergency history is independent of the routine monitoring window.</p>}
    </section>;
}
