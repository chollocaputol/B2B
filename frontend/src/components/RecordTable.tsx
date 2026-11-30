import type { ReactNode } from 'react';
import { AlertCircle, ChevronLeft, ChevronRight, Inbox, LoaderCircle, Search } from 'lucide-react';
import type { SnapshotPhase } from '../lib/refreshState';

export const PAGE_SIZE = 25;
export function SortHeader({label, active, direction, onSort}: {label:string; active:boolean; direction:'asc'|'desc'; onSort:()=>void}) {
    return <th aria-sort={active ? direction === 'asc' ? 'ascending' : 'descending' : 'none'}><button type="button" className="fe12-sort" onClick={onSort}>{label} <span aria-hidden="true">{active ? direction === 'asc' ? '↑' : '↓' : '↕'}</span></button></th>;
}
export function PageSize({size,onSize,disabled=false}: {size:number; onSize:(n:number)=>void; disabled?:boolean}) { return <label className="fe12-size">Rows per page <select disabled={disabled} value={size} onChange={e=>onSize(Number(e.target.value))}>{[10,25,50,100].map(n=><option key={n} value={n}>{n}</option>)}</select></label>; }
export function TableState({ phase, empty, filtered = false }: { phase: SnapshotPhase; empty: boolean; filtered?: boolean }) {
    const loading = phase === 'loading', error = phase === 'error', nomatch = !empty && filtered;
    const Icon = loading ? LoaderCircle : error ? AlertCircle : nomatch ? Search : Inbox;
    return <div className={'record-table-state' + (loading ? ' is-loading' : '')} role="status"><Icon size={23} /><strong>{loading ? 'Loading records…' : error ? 'Unable to load records' : nomatch ? 'No matching records' : 'No records available'}</strong><span>{loading ? 'Retrieving synchronized observations.' : error ? 'Use Refresh or Retry to retrieve records again.' : nomatch ? 'Try changing the search or filters.' : 'No observations are available in this dataset.'}</span></div>;
}
export function TablePagination({ page, count, onPage, disabled = false, size = PAGE_SIZE, onSize }: { page: number; count: number; onPage: (p: number) => void; disabled?: boolean; size?: number; onSize?: (n:number) => void }) {
    const pages = Math.max(1, Math.ceil(count / size)), current = Math.min(page, pages - 1);
    return <div className="table-footer"><span aria-live="polite">{disabled ? '—' : count ? `Showing ${current * size + 1}–${Math.min((current + 1) * size, count)} of ${count} records` : '0 matching records'}</span><div className="fe12-footer-controls">{onSize && <PageSize size={size} onSize={onSize} disabled={disabled}/>}<div className="pagination"><button disabled={disabled || current === 0} onClick={() => onPage(current - 1)} aria-label="Previous page"><ChevronLeft size={15} /></button><span>Page {current + 1} of {pages}</span><button disabled={disabled || current + 1 >= pages} onClick={() => onPage(current + 1)} aria-label="Next page"><ChevronRight size={15} /></button></div></div></div>;
}
export function RecordTableBody({ children, columns, count, phase, empty, filtered = false }: { children: ReactNode; columns: number; count: number; phase: SnapshotPhase; empty: boolean; filtered?: boolean }) {
    return <tbody>{phase === 'loading' || phase === 'error' || count === 0 ? <tr className="record-state-row"><td colSpan={columns}><TableState phase={phase} empty={empty} filtered={filtered} /></td></tr> : <>{children}</>}</tbody>;
}
