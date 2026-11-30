// Local Vite dev fixture only. No Supabase credentials, network, auth bypass in production, or real data.
import React, {useState, useRef} from 'react';
import {createRoot} from 'react-dom/client';
import App from '../src/App';
import '../src/styles.css';
import type {Row} from '../src/lib/studySf';
import type {MapSession} from '../src/features/geolocation/VesselMap';
if (!import.meta.env.DEV || location.hostname !== '127.0.0.1') throw Error('Local dev test only');
const manual = new URLSearchParams(location.search).has('manual');
const report = document.querySelector('#fe12-report')!;
const rows: Row[]=[];
const t = Date.now()-25*3600000;
let count=0;
const add=(node:number,kind:Row['record_json']['kind'],capture:number|null,payload:Record<string,unknown>)=>{
  const id=`11111111-1111-4111-8111-11111111111${node}:${++count}`;
  rows.push({recorder_node_id:node,record_id:id,synced_at:new Date(Date.now()-60000+count).toISOString(),record_json:{record_id:id,recorder_node_id:node,kind,captured_at:capture===null?null:new Date(capture).toISOString(),uptime_ms:count*1000,payload}});
};
const wx={temperature_c:25.6,humidity_percent:92.5,pressure_hpa:1010.94,weather_state:1};
for(let i=0;i<30;i++) add(3,'weather',t-((i>14?i+10:i)*60000),{...wx,temperature_c:25.6+i/20,pressure_trend_hpa:null,macro:null,micro:{input_valid:true,state:'NO_PATTERN',pattern:'NONE'}});
add(3,'weather',t-120000,{...wx,pressure_trend_hpa:-.81,micro:null,macro:{input_valid:true,history_count:10,state:1,zambretti_index:6}});
add(3,'weather',t-720000,{...wx,pressure_trend_hpa:-.6,micro:null,macro:{input_valid:true,history_count:10,state:1,zambretti_index:6}});
add(2,'gps',t-60000,{gps_fix:true,latitude:8.28,longitude:124.24,battery_percent:80});
add(3,'gps',t-60000,{gps_fix:true,latitude:8.217826,longitude:124.257623,battery_percent:76});
add(3,'gps',null,{gps_fix:false,latitude:null,longitude:null,battery_percent:75});
add(3,'sos',t-200000,{origin_node_id:3,event_id:1,source:'local'});
add(3,'cancel',t-100000,{origin_node_id:3,event_id:1,source:'local'});
add(2,'sos',t-60000,{origin_node_id:2,event_id:2,source:'local'});
function Fixture(){
  const [data,setData]=useState(rows),[phase,setPhase]=useState<'loading'|'ready'>('ready');
  const map=useRef<MapSession>({selectedId:'3'});
  return <App studyRows={data} studyPhase={phase} mapSession={map.current} studyControls={<><button className="button" data-fixture-refresh disabled={phase==='loading'} onClick={()=>{setPhase('loading');setData([]);setTimeout(()=>{setData([...rows]);setPhase('ready')},400)}}>{phase==='loading'?'Refreshing…':'Refresh'}</button><button className="button" disabled title="Synthetic fixture; no account session">Sign out</button></>}/>;
}
history.replaceState(null,'',manual?'/dashboard':'/dashboard/weather');
createRoot(document.getElementById('root')!).render(<Fixture/>);
const sleep=(n:number)=>new Promise(r=>setTimeout(r,n));
const find=(sel:string)=>document.querySelector<HTMLElement>(sel);
const click=(sel:string)=>{const e=find(sel);if(!e)throw Error('Missing '+sel);e.click()};
const change=(sel:string,value:string)=>{const e=document.querySelector<HTMLSelectElement>(sel);if(!e)throw Error('Missing '+sel);e.value=value;e.dispatchEvent(new Event('change',{bubbles:true}));};
const until=async(f:()=>boolean)=>{for(let i=0;i<80;i++){if(f())return;await sleep(100)}throw Error('Wait condition failed')};
const has=(s:string)=>document.getElementById('root')!.textContent!.includes(s);
const check=(b:unknown,msg:string)=>{if(!b)throw Error(msg)};
const refresh=async()=>{click('[data-fixture-refresh]');await until(()=>!!document.querySelector('[data-fixture-refresh]:disabled'));await until(()=>!!document.querySelector('[data-fixture-refresh]:not(:disabled)'));};
const chooseVessel=async(id:string)=>{click('.vessel-picker-trigger');await until(()=>!!find('.vessel-picker-options'));const b=[...document.querySelectorAll<HTMLButtonElement>('.vessel-picker-options button')].find(x=>x.textContent?.includes('Vessel '+id));check(b,'missing vessel '+id);b!.click();await until(()=>!!find('.vessel-picker-trigger')?.textContent?.includes('Vessel '+id));};
const test=async(name:string,f:()=>Promise<void>)=>{await f();report.textContent+='\nPASS '+name};
async function run(){
  report.textContent='FE12 · synthetic observations only';
  await until(()=>has('Unsettled, rain later'));
  await test('independent macro pressure change and historical chart',async()=>{check(has('-0.81')||has('−0.81'),'macro change missing');check(has('Pressure falling'),'branch missing');check(find('.trend-chart'),'historical 24h chart missing');check(document.querySelectorAll('.trend-chart polyline').length>=2,'gap not visible');});
  await test('interactive recorded sample tooltip',async()=>{const svg=document.querySelector<SVGSVGElement>('.trend-chart');check(svg,'chart missing');const line=svg!.querySelector('polyline');check(line,'series missing');const xy=line!.getAttribute('points')!.trim().split(' ')[0].split(',').map(Number);const p=svg!.createSVGPoint();p.x=xy[0];p.y=xy[1];const transform=svg!.getScreenCTM();check(transform,'SVG transform missing');const client=p.matrixTransform(transform!);svg!.dispatchEvent(new PointerEvent('pointermove',{bubbles:true,pointerType:'mouse',clientX:client.x,clientY:client.y}));await until(()=>!!find('.fe12-chart-tooltip'));check(find('.fe12-chart-tooltip')?.textContent?.includes('PHT'),'capture timestamp missing');check(find('.fe12-chart-tooltip')?.textContent?.includes('°C'),'measurement missing');svg!.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}));await until(()=>!find('.fe12-chart-tooltip'));svg!.dispatchEvent(new KeyboardEvent('keydown',{key:'Home',bubbles:true}));await until(()=>!!find('.fe12-chart-tooltip'));svg!.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}));await until(()=>!find('.fe12-chart-tooltip'));});
  await test('chart labels share responsive panel inset',async()=>{await until(()=>!!find('.fe12-chart-hover'));const heading=find('.trends .panel-heading > div:first-child');check(heading,'chart heading missing');const left=heading!.getBoundingClientRect().left;for(const sel of ['.fe12-range-note','.metric-tabs','.chart-unit','.fe12-chart-hover']){const el=find('.trends '+sel);check(el,'missing '+sel);check(Math.abs(el!.getBoundingClientRect().left-left)<=2,'unaligned '+sel);}const rangeNote=find('.fe12-range-note');check(rangeNote?.textContent?.includes('Based on capture time, not upload time.'),'capture context missing');check(find('.fe12-chart-hover')?.textContent==='Hover or tap to inspect readings.','chart helper text');check(find('.trend-chart')?.getAttribute('aria-label')?.includes('Use arrow keys'),'accessible keyboard help lost');});
  await test('actual last 24h remains honest; recorded 24h available',async()=>{change('[aria-label="Reading trends time range"]','wall24');await until(()=>has('No temperature readings available'));change('[aria-label="Reading trends time range"]','24');await until(()=>!!find('.trend-chart'));});
  await test('metric, range, and vessel survive refresh',async()=>{await chooseVessel('2');await refresh();await until(()=>!!find('.vessel-picker-trigger')?.textContent?.includes('Vessel 2'));await chooseVessel('3');change('[aria-label="Reading trends time range"]','168');const btn=[...document.querySelectorAll<HTMLButtonElement>('.metric-tabs button')].find(e=>e.textContent?.includes('Macro pressure change'));check(btn,'missing trend tab');btn!.click();await until(()=>!!find('.trend-chart'));await refresh();await until(()=>!!find('.trend-chart'));check(document.querySelector<HTMLSelectElement>('[aria-label="Reading trends time range"]')?.value==='168','range reset');check(find('.metric-tabs .selected')?.textContent?.includes('Macro pressure change'),'metric reset');await until(()=>!!find('.vessel-picker-trigger')?.textContent?.includes('Vessel 3'));check(find('.vessel-picker-trigger')?.textContent?.includes('Vessel 3'),'vessel reset');});
  await test('Overview single summary; geolocation recenter',async()=>{click('a[href="/dashboard"]');await until(()=>has('Weather outlook'));check(!find('.weather-layers'),'duplicate macro/micro cards on Overview');check(has('Unsettled, rain later'),'overview outlook missing');click('a[href="/dashboard/geolocation"]');await until(()=>!!find('[aria-label="Center on selected vessel (or Acmac if no fix)"]'));click('[aria-label="Center on selected vessel (or Acmac if no fix)"]');});
  await test('Logs sort, adjustable page size, refresh preserves sorting',async()=>{click('a[href="/dashboard/logs"]');await until(()=>!!find('th[aria-sort="descending"]'));click('th[aria-sort="descending"] button');await until(()=>!!find('th[aria-sort="ascending"]'));change('.fe12-size select','10');await until(()=>document.querySelectorAll('.record-data-row').length===10);await refresh();await until(()=>document.querySelectorAll('.record-data-row').length===10);check(find('th[aria-sort="ascending"]'),'sort reset');check(document.querySelector<HTMLSelectElement>('.fe12-size select')?.value==='10','page size reset');});
  await test('SOS attention first and sortable timestamps',async()=>{click('a[href="/dashboard/sos"]');await until(()=>has('Needs attention'));check(find('.record-data-row')?.textContent?.includes('Needs attention'),'attention priority lost');click('th:nth-child(4) button');await until(()=>!!find('th[aria-sort="descending"]'));});
  report.textContent+='\nFE12 BROWSER SMOKE PASS';report.setAttribute('data-result','pass');
}
if(manual){report.textContent='LOCAL SYNTHETIC PREVIEW · no account or real observations';}else run().catch(e=>{report.textContent+='\nFAIL '+String(e);report.setAttribute('data-result','fail');console.error(e)});
