import { useState, type PointerEvent, type KeyboardEvent } from 'react';
import { metrics, type Metric, type Reading } from '../lib/data';
import { gapLimit } from '../lib/fe12';
import { inspectPoint } from '../lib/chartInspection';
const dateFormat: Intl.DateTimeFormatOptions = { timeZone: 'Asia/Manila', month: 'short', day: 'numeric', hour: '2-digit', minute: '2-digit', hour12: false };
const detailFormat = new Intl.DateTimeFormat('en-PH', { ...dateFormat, year: 'numeric', second: '2-digit' });
export default function TrendChart({ readings, metric, synchronized = false }: { readings: Reading[]; metric: Metric; synchronized?: boolean }) {
    const [hover, setHover] = useState<number | null>(null);
    const config = metrics[metric];
    const valid = readings.map(r => typeof r[metric] === 'number' && Number.isFinite(r[metric]));
    const values = readings.filter((_, i) => valid[i]).map(r => r[metric]!);
    if (!values.length) return <div className="chart-empty"><strong>No {config.label.toLowerCase()} readings available</strong><span>This vessel has no valid samples for this metric in the selected range.</span></div>;
    const pad = metric === 'pressureTrend' ? 0.2 : metric === 'pressure' ? 0.3 : 1;
    const min = values.reduce((a,b)=>Math.min(a,b),Infinity) - pad, max = values.reduce((a,b)=>Math.max(a,b),-Infinity) + pad;
    const start = readings[0].timestamp, end = readings[readings.length - 1].timestamp;
    const x = (i: number) => 52 + (synchronized ? (readings[i].timestamp - start) / Math.max(1, end - start) : i / Math.max(1, readings.length - 1)) * 826;
    const xs = readings.map((_, i) => x(i));
    const y = (value: number) => 210 - (value - min) / (max - min) * 172;
    const precision = metric === 'signal' ? 0 : metric === 'pressureTrend' ? 2 : 1;
    const segments: string[][] = []; let segment: string[] = [];
    const flush = () => { if (segment.length) segments.push(segment); segment = []; };
    readings.forEach((r, i) => {
        if (synchronized && i > 0 && r.timestamp - readings[i-1].timestamp > gapLimit(metric)) flush();
        if (!valid[i]) { flush(); return; }
        segment.push(`${x(i).toFixed(2)},${y(r[metric]!).toFixed(2)}`);
    }); flush();
    const pointer = (e: PointerEvent<SVGSVGElement>) => {
        // Convert actual client coordinates through the SVG transform (including letterboxing).
        const svg = e.currentTarget, transform = svg.getScreenCTM();
        if (!transform) return;
        const p = svg.createSVGPoint(); p.x = e.clientX; p.y = e.clientY;
        const local = p.matrixTransform(transform.inverse());
        if (local.x < 46 || local.x > 884 || local.y < 30 || local.y > 216) { setHover(null); return; }
        const limit = synchronized ? (end > start ? Math.min(826, gapLimit(metric) / 2 / (end - start) * 826) : 12) : readings.length > 1 ? Math.max(12, 413 / (readings.length - 1)) : 12;
        // Bound selection to half the expected gap limit, never interpolate across missing history.
        setHover(inspectPoint(xs, valid, local.x, limit));
    };
    const keyboard = (e: KeyboardEvent<SVGSVGElement>) => {
        if (e.key === 'Escape') { setHover(null); return; }
        if (!['ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(e.key)) return;
        e.preventDefault();
        const step = e.key === 'ArrowLeft' || e.key === 'End' ? -1 : 1;
        let i = e.key === 'Home' ? 0 : e.key === 'End' ? readings.length - 1 : hover === null ? (step > 0 ? 0 : readings.length - 1) : hover + step;
        while (i >= 0 && i < readings.length && !valid[i]) i += step;
        if (i >= 0 && i < readings.length) setHover(i);
    };
    const active = hover !== null && valid[hover] ? hover : null;
    const sample = active === null ? null : readings[active];
    return <div className="chart-wrap fe12-inspect-chart"><div className="fe12-plot-area"><svg className="trend-chart" viewBox="0 0 910 258" role="img" tabIndex={0} aria-label={`${config.label} history. Use arrow keys to inspect recorded samples, Escape to clear.`} aria-describedby="trend-description" onPointerMove={e => { if (e.pointerType !== 'touch') pointer(e); }} onPointerDown={pointer} onPointerLeave={e => { if (e.pointerType !== 'touch') setHover(null); }} onKeyDown={keyboard} onBlur={() => setHover(null)}>
        <desc id="trend-description">{values.length} valid sample readings. Minimum {values.reduce((a,b)=>Math.min(a,b),Infinity)} {config.unit}, maximum {values.reduce((a,b)=>Math.max(a,b),-Infinity)} {config.unit}. Missing readings create gaps. No interpolated readings are shown.</desc>
        <defs><linearGradient id="chart-fill" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stopColor={config.color} stopOpacity="0.16"/><stop offset="100%" stopColor={config.color} stopOpacity="0.01"/></linearGradient></defs>
        {[0,1,2,3,4].map(i => { const value = min + (max-min)*i/4; return <g key={i}><line x1="52" x2="878" y1={y(value)} y2={y(value)} stroke="#edf0f2" strokeDasharray="4 5"/><text className="y-axis-label" x="40" y={y(value)+4} textAnchor="end">{value.toFixed(precision)}</text></g>; })}
        {segments.map((points,i) => <g key={i}><path d={`M ${points.join(' L ')} L ${points.at(-1)!.split(',')[0]},210 L ${points[0].split(',')[0]},210 Z`} fill="url(#chart-fill)"/><polyline points={points.join(' ')} fill="none" stroke={config.color} strokeWidth="2.5" strokeLinecap="round" strokeLinejoin="round"/>{points.length===1 && <circle cx={points[0].split(',')[0]} cy={points[0].split(',')[1]} r="3" fill={config.color}/>}</g>)}
        {(synchronized && start===end ? [0] : [0,1,2,3,4]).map(i=>{ const index=Math.round((readings.length-1)*i/4); return <text className={`x-axis-label tick-${i}`} key={i} x={synchronized?52+i/4*826:x(index)} y="244" textAnchor={i===0?'start':i===4?'end':'middle'}>{new Date(synchronized?start+(end-start)*i/4:readings[index].timestamp).toLocaleString('en-PH',dateFormat)}</text>; })}
        {active!==null && sample && <g pointerEvents="none"><line x1={x(active)} x2={x(active)} y1="38" y2="210" stroke="#526c7e" strokeDasharray="4 4"/><circle cx={x(active)} cy={y(sample[metric]!)} r="5" fill={config.color} stroke="white" strokeWidth="2"/></g>}
    </svg>{active!==null && sample && <div className="fe12-chart-tooltip" role="tooltip" style={{left:`clamp(4px, ${x(active)/910*100}%, calc(100% - min(220px, 88%) - 4px))`}}><span>{detailFormat.format(sample.timestamp)} PHT</span><strong><i style={{background:config.color}}/>{config.label}: {sample[metric]!.toFixed(precision)} {config.unit}</strong><small>{synchronized?'Recorded capture':'Demo sample'}</small></div>}</div><p className="fe12-chart-hover">Hover or tap to inspect readings.</p><span className="fe12-chart-sr" aria-live="polite">{sample ? `${detailFormat.format(sample.timestamp)} PHT, ${config.label} ${sample[metric]!.toFixed(precision)} ${config.unit}` : ''}</span></div>;
}
