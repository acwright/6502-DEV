// node via2.mjs [net-off]: dev-via at 1 MHz; wall-clock timing of selftest and the core's real cycle rate.
import { readFileSync } from 'node:fs'
const tools = '/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench'
const fw = '/Users/acwright/Developer/Kicad/6502-DEV/Firmware/DB Controller'
const { DevAgent, devPorts } = await import(tools + '/lib/dev.mjs')
const { Ace } = await import(tools + '/lib/ace.mjs')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const labels = {}
for (const l of readFileSync(fw + '/bench/build/dev-via.lbl', 'utf8').split('\n')) { const m = l.match(/^al ([0-9A-F]+) \.(\w+)/); if (m) labels[m[2]] = parseInt(m[1], 16) }
const agent = DevAgent.open(), ace = Ace.open(devPorts().console)
const netOff = process.argv.includes('net-off')
async function basicReady(ms = 30000) { const until = Date.now() + ms; for (;;) { try { if (String(await ace.value('6*7')).trim() === '42') return true } catch {} ; if (Date.now() > until) return false; await sleep(1000) } }
const cyc = async () => { const t = Date.now(); const c = (await agent.must('registers')).registers.cycles; return { t: (t + Date.now()) / 2, c } }
try {
  await agent.must(`network ${netOff ? 'off' : 'on'}`)
  await agent.must('clock 1000000'); await agent.must('switch gpio bus'); await agent.must('reset'); await sleep(3000)
  if (!(await basicReady(60000))) throw new Error('no BASIC prompt')
  // idle BASIC: the real cycle rate
  let a = await cyc(); await sleep(1000); let b = await cyc()
  console.log(`idle BASIC: ${Math.round((b.c - a.c) / ((b.t - a.t) / 1000))} cycles per real second`)
  let t = Date.now(); let st = (await agent.must('selftest', 30000)).selftest
  console.log(`idle selftest: reported ${st.millis} ms, took ${Date.now() - t} ms real (incl. the command); CPU ${(st.cpuShare * 100).toFixed(1)}%`)
  await agent.must('load program DEV-VIA.PRG'); await agent.must('stop'); await ace.type('SYS 2060\r'); await agent.must('run')
  const t0 = Date.now()
  await sleep(100)
  a = await cyc(); await sleep(700); b = await cyc()
  console.log(`during dev-via: ${Math.round((b.c - a.c) / ((b.t - a.t) / 1000))} cycles per real second`)
  t = Date.now(); st = (await agent.must('selftest', 30000)).selftest
  const real = Date.now() - t
  console.log(`during selftest: reported ${st.millis} ms, took ${real} ms real; cycles ${st.cycles}, moved ${st.moves}, externals ${st.externals}, batches ${st.batches}, yields ${st.yields}, CPU ${(st.cpuShare * 100).toFixed(1)}%`)
  for (;;) { if ((await agent.command(`read ${labels.done} 1`)).bytes === 'A5') break; await sleep(100) }
  const r = Buffer.from((await agent.command(`read ${labels.results} ${labels.done - labels.results + 1}`)).bytes, 'hex')
  const at = (k, n = 1) => n === 2 ? r.readUInt16LE(labels[k] - labels.results) : r[labels[k] - labels.results]
  console.log(`dev-via (network ${netOff ? 'off' : 'on'}): misses ${at('misses', 2)}; timer ${at('timingMisses', 2)}/256 not 8; ran ${((Date.now() - t0) / 1000).toFixed(1)} s real`)
} finally {
  try { await agent.must('switch gpio internal'); await agent.must('network on'); await agent.must('reset') } catch (e) { console.log('restore:', e.message) }
  agent.close(); ace.close()
}
