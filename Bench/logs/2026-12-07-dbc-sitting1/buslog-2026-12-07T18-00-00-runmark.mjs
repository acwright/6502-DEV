// node runmark.mjs [HZ]: viamark on the GPIO Card at IO 6; then the diagnostic build's record of bus cycles.
import { readFileSync, writeFileSync } from 'node:fs'
const tools = '/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench'
const dir = '/private/tmp/claude-501/s/742132548929/scratchpad/diag/'
const { DevAgent, devPorts } = await import(tools + '/lib/dev.mjs')
const { Ace } = await import(tools + '/lib/ace.mjs')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const labels = {}
for (const l of readFileSync(dir + 'viamark.lbl', 'utf8').split('\n')) { const m = l.match(/^al ([0-9A-F]+) \.(\w+)/); if (m) labels[m[2]] = parseInt(m[1], 16) }
const agent = DevAgent.open(), ace = Ace.open(process.env.DEV_PORTS ? undefined : devPorts().console)
async function basicReady(ms = 30000) { const until = Date.now() + ms; for (;;) { try { if (String(await ace.value('6*7')).trim() === '42') return true } catch {} ; if (Date.now() > until) return false; await sleep(1000) } }
const hex = (v, n = 2) => '$' + v.toString(16).toUpperCase().padStart(n, '0')
const hz = Number(process.argv[2] ?? 1000000)
try {
  await agent.upload(readFileSync(dir + 'viamark.prg'), '/Programs/VIAMARK.PRG')
  await agent.must('clock 1000000'); await agent.must('switch gpio bus'); await agent.must('reset'); await sleep(3000)
  if (!(await basicReady(60000))) throw new Error('no BASIC prompt')
  await agent.must('load program VIAMARK.PRG'); await agent.must('stop'); await ace.type('SYS 2060\r')
  if (hz !== 1000000) await agent.must(`clock ${hz}`)
  await agent.must('buslog clear')
  await agent.must('run')
  const t = Date.now()
  for (;;) { if ((await agent.command(`read ${labels.done} 1`)).bytes === 'A5') break; if (Date.now() - t > 300000) throw new Error('timeout'); await sleep(200) }
  const misses = parseInt((await agent.command(`read ${labels.misses} 1`)).bytes, 16)
  const log = await agent.must('buslog 64')
  writeFileSync(dir + `buslog-${Date.now()}.json`, JSON.stringify({ hz, misses, log }, null, 1))
  console.log(`${hz} Hz: ${misses} misses (count wraps at 256); record frozen ${log.frozen}, ${log.written} written`)
  console.log('period    addr  rw data early late  ahead   put(from-to) latch(from-to) idle(from-to) wake phi2@put,@latch flags')
  const P = 600000000 / hz
  for (const e of log.entries.slice(-14)) {
    const f = e.flags, ph = `${f & 2 ? 'H' : 'l'},${f & 8 ? 'H' : 'l'}`
    const other = [(f & 16) && 'held', (f & 32) && 'idleFirst', (f & 64) && 'RDYlow'].filter(Boolean).join(',')
    const span = (a, b) => `${String(a).padStart(4)}-${String(b).padEnd(4)}`
    console.log(`${String(e.period).padStart(9)} ${hex(e.address, 4)} ${e.rwb ? 'R' : 'W'}  ${hex(e.data)}  ${hex(e.early)}  ${hex(e.late)} ${String(e.ahead).padStart(6)}  ${span(e.putFrom, e.put)}  ${span(e.latchFrom, e.latch)}  ${span(e.idleFrom, e.idle)} ${String(e.wakeLate).padStart(4)}  ${ph}  ${other}`)
  }
} finally {
  try { await agent.must('switch gpio internal'); await agent.must('clock 1000000'); await agent.must('reset') } catch (e) { console.log('restore:', e.message) }
  agent.close(); ace.close()
}
