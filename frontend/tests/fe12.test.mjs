import assert from 'node:assert/strict';
import {ZAMBRETTI,zDescription,zBranch,historyWindow,timeCompare,summaryChoice,gapLimit} from '../src/lib/fe12.ts';
let n=0; function test(name,f){f();n++;console.log('PASS '+name)}
test('all 32 indices, exact boundary descriptions and invalid inputs',()=>{assert.equal(ZAMBRETTI.length,33);for(let i=1;i<=32;i++)assert.ok(zDescription(i));for(const i of [null,0,33,1.5,NaN])assert.equal(zDescription(i),null);assert.equal(zDescription(6),'Unsettled, rain later');assert.equal(zDescription(23),'Fairly fine, improving');assert.equal(zDescription(32),'Stormy, much rain')});
test('recorded branch mapping does not reclassify legacy trend',()=>{for(let i=1;i<=32;i++)assert.equal(zBranch(i),i<=9?'Pressure falling':i<=19?'Pressure steady':'Pressure rising')});
const at=Date.parse('2026-11-29T18:29:05Z'),now=Date.parse('2026-11-30T19:29:00Z');const rows=[{deviceId:'3',timestamp:at},{deviceId:'3',timestamp:at-3600000},{deviceId:'2',timestamp:at},{deviceId:'3',timestamp:now+1000}];
test('delayed records visible, real last 24 hours empty',()=>{assert.equal(historyWindow(rows,'3','24',now).rows.length,2);assert.equal(historyWindow(rows,'3','wall24',now).rows.length,0)});
test('PHT custom range and bounds',()=>{assert.equal(historyWindow(rows,'3','custom',now,'2026-11-30','2026-11-30').rows.length,2);assert.equal(historyWindow(rows,'3','custom',now,'2026-12-01','2026-11-30').invalid,true);assert.equal(historyWindow(rows,'9','all',now).rows.length,0)});
test('unknown times last in either direction',()=>{for(const d of ['asc','desc'])assert.deepEqual([null,2,1].sort((a,b)=>timeCompare(a,b,d)),d==='asc'?[1,2,null]:[2,1,null])});
test('gap limits per cadence',()=>{assert.equal(gapLimit('temperature'),90000);assert.equal(gapLimit('pressureTrend'),660000)});
const macro={state:1,inputValid:true,index:6,historyCount:10}, micro={state:'NO_PATTERN',inputValid:true};
test('macro description, invalid macro unavailable',()=>{assert.equal(summaryChoice(macro,at,micro,at).label,'Unsettled, rain later');assert.equal(summaryChoice({...macro,inputValid:false},at,micro,at).label,'Outlook unavailable')});
test('alert precedence and unrelated old micro not merged',()=>{assert.equal(summaryChoice(macro,at,{...micro,state:'EXPERIMENTAL_RISK_WATCH'},at).label,'Risk watch');assert.equal(summaryChoice({...macro,state:3},at,{...micro,state:'EXPERIMENTAL_RISK_WATCH'},at).label,'Squall signal');assert.equal(summaryChoice(macro,at,{...micro,state:'CANDIDATE'},at-720000).label,'Unsettled, rain later')});
console.log(`${n} FE12 model test groups PASS`);
