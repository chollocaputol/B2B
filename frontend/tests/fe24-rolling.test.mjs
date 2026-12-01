import test from 'node:test';
import assert from 'node:assert/strict';
import { initialMonitoring, incrementalMonitoring, historicalRows, pruneMonitoring, mergeRows, recentStart } from '../src/lib/rollingStudy.ts';
const now = Date.parse('2026-12-02T00:00:00Z');
const iso = t => new Date(t).toISOString().replace('.000Z','Z');
const row = (node,id,kind,capture,payload={},sync=capture??now) => ({recorder_node_id:node,record_id:`boot:${id}`,record_json:{recorder_node_id:node,record_id:`boot:${id}`,kind,captured_at:capture===null?null:iso(capture),uptime_ms:id,payload},synced_at:iso(sync)});
const old = now-2*86400000;
const oldFix=row(2,1,'gps',old,{gps_fix:true,latitude:8,longitude:124});
const oldSos=row(2,2,'sos',old,{event_id:1});
const oldCancel=row(2,3,'cancel',null,{event_id:1},old);
const recentGps=row(2,4,'gps',now-1000,{gps_fix:false});
const oldWeather=row(2,5,'weather',old,{});
const recentWeather=row(2,6,'weather',now-2000,{temperature_c:27,micro:{}});
const latestMacro=row(2,7,'weather',old+1000,{macro:{}});
const ancient=row(2,8,'weather',old-1000,{});
function mock(rows) {
    const requests=[];
    const val=(r,k)=>k.startsWith('record_json->payload->>') ? String(r.record_json.payload[k.split('->>').at(-1)]??'') : k.startsWith('record_json->>') ? r.record_json[k.split('->>').at(-1)] : r[k];
    class Q {
        filters=[]; sorts=[]; cols='';
        select(cols){this.cols=cols;return this;}
        lte(k,v){this.filters.push(r=>val(r,k)!=null&&val(r,k)<=v);return this;}
        gte(k,v){this.filters.push(r=>val(r,k)!=null&&val(r,k)>=v);return this;}
        eq(k,v){this.filters.push(r=>val(r,k)===v);return this;}
        in(k,v){this.filters.push(r=>v.includes(val(r,k)));return this;}
        not(k){this.filters.push(r=>val(r,k)!=null);return this;}
        order(k,o={}){this.sorts.push([k,o.ascending!==false]);return this;}
        range(a,b){requests.push({a,b,cols:this.cols});return Promise.resolve({data:rows.filter(r=>this.filters.every(f=>f(r))).sort((x,y)=>{for(const [k,asc] of this.sorts){const a=val(x,k),b=val(y,k);if(a!==b)return (a<b?-1:1)*(asc?1:-1);}return 0;}).slice(a,b+1),error:null,status:200});}
        limit(n){return this.range(0,n-1);}
    }
    return {client:{from(){return new Q();}},requests};
}
test('rolling cutoff uses UTC capture; boundary and duplicate handling',()=>{
    assert.equal(recentStart(now),'2026-12-01T00:00:00Z');
    const boundary=row(2,99,'weather',now-86400000,{});
    const merged=mergeRows([recentWeather],[recentWeather,boundary]);
    assert.equal(merged.length,2);
    const kept=pruneMonitoring([oldFix,oldSos,oldCancel,recentGps,oldWeather,recentWeather,latestMacro,ancient,boundary],now);
    for(const r of [oldFix,oldSos,oldCancel,recentGps,recentWeather,latestMacro,boundary]) assert.ok(kept.includes(r));
    assert.ok(!kept.includes(ancient));assert.ok(!kept.includes(oldWeather));
});
test('initial monitoring avoids all-history fetch and restores last valid GPS',async()=>{
    const archive=Array.from({length:10500},(_,i)=>row(2,100+i,'weather',old-i*1000));
    const {client,requests}=mock([...archive,oldFix,oldSos,oldCancel,recentGps,recentWeather]);
    const got=await initialMonitoring(client,iso(now),now,[2]);
    assert.deepEqual(new Set(got.map(r=>r.record_id)),new Set([oldFix,oldSos,oldCancel,recentGps,recentWeather].map(r=>r.record_id)));
    assert.ok(requests.length<10);
});
test('history can retrieve >10,000 records, selected vessel only',async()=>{
    const archive=Array.from({length:10500},(_,i)=>row(2,100+i,'weather',old-i*1000));
    const {client,requests}=mock([...archive,row(3,50000,'weather',now-1000)]);
    const got=await historicalRows(client,{kind:'weather',node:'2'});
    assert.equal(got.length,10500);assert.ok(got.every(r=>r.recorder_node_id===2));assert.ok(requests.length>20);
});
test('incremental overlap deduplicates and preserves delayed emergency',async()=>{
    const delayed=row(2,10,'sos',old,{event_id:9},now+1000);
    const delta=row(2,11,'weather',now+1000,{});
    const {client}=mock([recentWeather,delayed,delta,ancient]);
    const got=await incrementalMonitoring(client,[recentWeather,oldFix],iso(now),iso(now+1000),now+1000);
    assert.equal(got.filter(r=>r.record_id===recentWeather.record_id).length,1);
    assert.ok(got.includes(delayed));assert.ok(got.includes(delta));assert.ok(got.includes(oldFix));assert.ok(!got.includes(ancient));
});
