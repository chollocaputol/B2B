// Local synthetic UI test. No Supabase client or real records.
import React, { useRef } from 'react';
import {createRoot} from 'react-dom/client';
import App from '../src/App';
import '../src/styles.css';
import type { Row } from '../src/lib/studySf';
import type { HistoryRequest } from '../src/lib/rollingStudy';
import type { MapSession } from '../src/features/geolocation/VesselMap';
if (!import.meta.env.DEV || location.hostname !== '127.0.0.1') throw Error('Local dev only');
const report = document.querySelector('#fe24-report')!;
const now = Date.now(), hour = 3600000;
function weather(node:number, ago:number, seq:number, temperature:number):Row {
  const id = `11111111-1111-4111-8111-11111111111${node}:${seq}`;
  return {recorder_node_id:node,record_id:id,synced_at:new Date(now-1000).toISOString(),record_json:{record_id:id,recorder_node_id:node,kind:'weather',captured_at:new Date(now-ago*hour).toISOString(),uptime_ms:seq*1000,payload:{temperature_c:temperature,humidity_percent:80,pressure_hpa:1010,weather_state:1,micro:{input_valid:true,state:'NO_PATTERN',pattern:'NONE'},macro:null}}};
}
const monitoring = [weather(3,2,1,26), weather(3,1,2,27), weather(2,1,1,28)];
const archive = [...monitoring,weather(3,48,3,24),weather(3,240,4,22)];
const calls:HistoryRequest[]=[];
async function loadHistory(request:HistoryRequest):Promise<Row[]> {
  calls.push({...request});
  await new Promise(resolve=>setTimeout(resolve,100));
  return archive.filter(r=>(!request.node||String(r.recorder_node_id)===request.node)&&(request.kind!=='weather'||r.record_json.kind==='weather')&&(request.from===undefined||Date.parse(r.record_json.captured_at!)>=request.from)&&(request.through===undefined||Date.parse(r.record_json.captured_at!)<=request.through));
}
function Fixture(){const map=useRef<MapSession>({selectedId:'3'});return <App studyRows={monitoring} studyPhase="ready" mapSession={map.current} onHistory={loadHistory} relationalViews={{status:'raw-monitoring'}}/>;}
history.replaceState(null,'','/dashboard/weather');
createRoot(document.getElementById('root')!).render(<Fixture/>);
const q=(sel:string)=>document.querySelector<HTMLElement>(sel);
const has=(s:string)=>document.getElementById('root')!.textContent!.includes(s);
const assert=(v:unknown,msg:string)=>{if(!v)throw Error(msg);};
const wait=async(f:()=>boolean)=>{for(let i=0;i<100;i++){if(f())return;await new Promise(r=>setTimeout(r,100));}throw Error('Timed out waiting for UI');};
const range='[aria-label="Reading trends time range"]';
function change(sel:string,value:string){const e=document.querySelector<HTMLSelectElement>(sel);assert(e,'Missing '+sel);e!.value=value;e!.dispatchEvent(new Event('change',{bubbles:true}));}
function clickText(s:string){const b=[...document.querySelectorAll<HTMLButtonElement>('button')].find(x=>x.textContent?.includes(s));assert(b,'Missing button '+s);b!.click();}
async function test(name:string,f:()=>Promise<void>){await f();report.textContent+='\nPASS '+name;}
async function run(){
  report.textContent='FE24 · synthetic UI only';
  await wait(()=>!!q(range)&&!!q('.trend-chart'));
  await test('Default actual 24h; no historical request',async()=>{assert((q(range) as HTMLSelectElement).value==='wall24','Wrong default');assert(calls.length===0,'Unexpected archive fetch');assert(has('2 valid plotted samples'),'Expected two recent samples');});
  await test('Seven-day history loads selected vessel',async()=>{change(range,'wall168');await wait(()=>has('3 valid plotted samples')&&!!q('.trend-chart'));assert(calls.length===1&&calls[0].node==='3'&&calls[0].kind==='weather'&&calls[0].from!==undefined,'Wrong seven-day request');});
  await test('All history explicitly retrieves older readings',async()=>{change(range,'all');await wait(()=>has('4 valid plotted samples')&&!!q('.trend-chart'));assert(calls.length===2&&calls[1].from===undefined&&calls[1].node==='3','Wrong all-history request');});
  await test('Return to rolling 24h without archive fetch',async()=>{change(range,'wall24');await wait(()=>has('2 valid plotted samples')&&!!q('.trend-chart'));assert(calls.length===2,'Unexpected history reload');});
  await test('Logs archive requested on demand and return',async()=>{q('a[href="/dashboard/logs"]')?.click();await wait(()=>has('Load history for selected vessel/dates'));assert(calls.length===2,'Logs fetched prematurely');clickText('Load history for selected vessel/dates');await wait(()=>has('On-demand history:'));assert(calls.length===3&&calls[2].kind==='logs','Wrong logs request');clickText('Return to monitoring');await wait(()=>has('Monitoring snapshot (recent routine observations'));});
  report.textContent+='\nFE24 BROWSER UI PASS';report.setAttribute('data-result','pass');
}
run().catch(e=>{report.textContent+='\nFAIL '+String(e);report.setAttribute('data-result','fail');console.error(e);});
