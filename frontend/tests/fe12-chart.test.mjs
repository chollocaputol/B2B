import assert from 'node:assert/strict';
import { inspectPoint } from '../src/lib/chartInspection.ts';
const tests = [
 ['nearest actual point',()=>assert.equal(inspectPoint([0,10,20],[true,true,true],12,5),1)],
 ['missing observation remains missing',()=>assert.equal(inspectPoint([0,10,20],[true,false,true],10,6),null)],
 ['long recording gap not bridged',()=>assert.equal(inspectPoint([0,10,100],[true,true,true],50,6),null)],
 ['first/last endpoints',()=>{assert.equal(inspectPoint([0,10,20],[true,true,true],0,5),0);assert.equal(inspectPoint([0,10,20],[true,true,true],20,5),2)}],
 ['single sample',()=>{assert.equal(inspectPoint([52],[true],52,12),0);assert.equal(inspectPoint([52],[true],200,12),null)}],
 ['empty and invalid cursor',()=>{assert.equal(inspectPoint([],[],0,1),null);assert.equal(inspectPoint([1],[true],NaN,1),null)}],
 ['deterministic tie',()=>assert.equal(inspectPoint([0,10],[true,true],5,5),0)]
];
for (const [name,fn] of tests){fn();console.log('PASS '+name)}
console.log(`${tests.length} chart inspection test groups PASS`);
