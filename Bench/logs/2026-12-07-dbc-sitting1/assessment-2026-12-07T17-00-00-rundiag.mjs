import { readFileSync } from 'node:fs'
const tools = '/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench'
const dir = '/private/tmp/claude-501/s/742132548929/scratchpad/diag/'
const { DevAgent, devPorts } = await import(tools + '/lib/dev.mjs')
const { Ace } = await import(tools + '/lib/ace.mjs')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const labels = {}
for (const l of readFileSync(dir + 'viadiag.lbl', 'utf8').split('\n')) { const m = l.match(/^al ([0-9A-F]+) \.(\w+)/); if (m) labels[m[2]] = parseInt(m[1], 16) }
const agent = DevAgent.open(), ace = Ace.open(devPorts().console)
async function basicReady(ms = 30000) { const until = Date.now() + ms; for (;;) { try { if (String(await ace.value('6*7')).trim() === '42') return true } catch {} ; if (Date.now() > until) return false; await sleep(1000) } }
const hex = (b) => '$' + b.toString(16).padStart(2, '0').toUpperCase()
try {
  await agent.upload(readFileSync(dir + 'viadiag.prg'), '/Programs/VIADIAG.PRG')
  for (const hz of process.argv.slice(2).map(Number)) {
    await agent.must('clock 1000000'); await agent.must('switch gpio bus'); await agent.must('reset'); await sleep(3000)
    if (!(await basicReady(60000))) throw new Error('no BASIC prompt')
    await agent.must('load program VIADIAG.PRG'); await agent.must('stop'); await ace.type('SYS 2060\r')
    const c = await agent.command(`clock ${hz}`)
    if (!c.ok) { console.log(`${hz} Hz: clock refused: ${JSON.stringify(c)}`); await agent.must('run'); continue }
    await agent.must('run')
    const t = Date.now()
    for (;;) { if ((await agent.command(`read ${labels.done} 1`)).bytes === 'A5') break; if (Date.now() - t > 600000) throw new Error('timeout'); await sleep(200) }
    const r = Buffer.from((await agent.command(`read ${labels.results} ${labels.done - labels.results + 1}`)).bytes, 'hex')
    const w = (k) => r.readUInt16LE(labels[k] - labels.results), b = (k) => r[labels[k] - labels.results]
    const n = b('nlog'), got = [], want = []
    for (let i = 0; i < Math.min(n, 16); i++) { got.push(r[labels.logGot - labels.results + i]); want.push(r[labels.logWant - labels.results + i]) }
    console.log(`${hz} Hz: read-only $A5 ${w('rdMissA5')}/65536, $5A ${w('rdMiss')}/65536, bits ${hex(b('rdBits'))}; write+8 reads: ${w('wrReads')}/131072 reads wrong, ${w('wrFirst')} of them the first after the write, ${w('wrAll')}/16384 with all 8 wrong, bits ${hex(b('wrBits'))}; ${((Date.now() - t) / 1000).toFixed(0)} s`)
    console.log('   first wrong (got/wanted): ' + got.map((g, i) => `${hex(g)}/${hex(want[i])}`).join(' '))
  }
} finally {
  try { await agent.must('clock 1000000'); await agent.must('switch gpio internal'); await agent.must('reset') } catch (e) { console.log('restore:', e.message) }
  agent.close(); ace.close()
}
