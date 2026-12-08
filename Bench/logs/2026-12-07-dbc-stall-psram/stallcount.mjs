// node stallcount.mjs N: N selftests, counting the stall's footprints (release build: no batchstats).
const {DevAgent}=await import('/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench/lib/dev.mjs');
const sleep=(ms)=>new Promise(r=>setTimeout(r,ms));
let a=DevAgent.open();
async function cmd(c, ms=30000){ for (let k=0;k<3;k++){ try { return await a.must(c, ms) } catch(e){ try{a.close()}catch{}; await sleep(4000); a=DevAgent.open(); } } throw new Error('gave up on '+c) }
const info=await cmd('info'); console.log('firmware', info.firmware, info.version, 'psram', info.psram, 'sd', info.sd);
await cmd('switch gpio bus'); await cmd('reset'); await sleep(3000);
const n=Number(process.argv[2]??30); let slow=0, over=0, movedBursts=0, longPass=0; const t0=Date.now();
for (let i=0;i<n;i++){ const t=Date.now(); const s=(await cmd('selftest',60000)).selftest; const took=Date.now()-t;
  if (took>1500) slow++; if (s.cpuShare>1) over++; if (s.moves>100000) movedBursts++; if (s.longestPass>500000) longPass++; }
console.log(`${n} selftests in ${((Date.now()-t0)/1000).toFixed(0)} s: ${slow} slower than 1.5 s, ${over} over 100% CPU, ${movedBursts} with a burst of moves, ${longPass} with a loop() pass over 0.5 s`);
await cmd('switch gpio internal'); a.close()
