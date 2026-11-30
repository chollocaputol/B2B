import { Activity, Clock3, Droplets, Gauge, Thermometer } from 'lucide-react';
import { dateTime, metrics, weatherLabel, type Reading } from '../../lib/data';
import type { RecordedMacro } from './wxbatPresentation';
import { zBranch } from '../../lib/fe12';

type Props = { latest: Reading | null | undefined; loading: boolean; countPending: boolean; study: boolean; macro?: RecordedMacro };
export default function WeatherMeasurements({ latest, loading, countPending, study, macro }: Props) {
    return <section className="weather-measurements" aria-label="Latest sensor samples" aria-busy={loading}>
        <div className="stats-grid weather-measurement-grid">
            {(['temperature', 'humidity', 'pressure', 'pressureTrend'] as const).map(key => {
                const trend = key === 'pressureTrend';
                const Icon = key === 'temperature' ? Thermometer : key === 'humidity' ? Droplets : trend ? Activity : Gauge;
                const label = metrics[key].label;
                const unit = trend ? 'hPa' : metrics[key].unit;
                const value = trend && study ? (macro?.macro?.inputValid && macro.macro.historyCount === 10 && macro.macro.state !== 0 ? macro.macro.trend : null) : latest?.[key];
                const valid = !countPending && typeof value === 'number' && Number.isFinite(value);
                return <article className={'stat-card ' + key} key={key}><div className="stat-top"><span>{label}</span><span className="stat-icon"><Icon size={18} /></span></div><div className="stat-value">{loading ? <span className="value-skeleton" aria-label="Loading sample" /> : valid ? (trend && value > 0 ? '+' : '') + value.toFixed(trend ? 2 : 1) : '—'}<span>{unit}</span></div><div className="stat-foot">{loading ? 'Loading sample…' : valid ? (study ? (trend ? `Macro (100 min) · ${zBranch(macro?.macro?.index) ?? 'Branch unavailable'} · ${macro?.captureAt != null ? dateTime(macro.captureAt) + ' PHT' : 'Unknown capture'}` : 'Recorded sensor sample') : 'Fictional sensor sample') : 'Unavailable'}</div></article>;
            })}
        </div>
        <div className="weather-sample-context"><span><Clock3 size={14} />{loading ? 'Loading observation…' : countPending || !latest || !Number.isFinite(latest.timestamp) ? 'Observation time unavailable' : (study ? 'Captured: ' : 'Sample: ') + dateTime(latest.timestamp) + ' PHT'}</span><span className={'weather-state state-' + (countPending ? -1 : latest?.weatherState ?? -1)}>{loading ? 'Loading…' : countPending || !latest ? 'Unavailable' : 'Sensor state: ' + weatherLabel(latest.weatherState)}</span></div>
        <p className="weather-measurement-note">Recorded sensor state only; not an official forecast or a guarantee of safe conditions.</p>
    </section>
}
