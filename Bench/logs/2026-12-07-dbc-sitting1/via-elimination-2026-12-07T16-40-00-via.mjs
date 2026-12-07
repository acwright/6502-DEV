// node via.mjs HZ [HZ...]: dev-via on the GPIO Card at each clock, results printed.
import { readFileSync } from 'node:fs'
const tools = '/Users/acwright/Developer/Kicad/6502-DEV/Tools/bench'
const fw = '/Users/acwright/Developer/Kicad/6502-DEV/Firmware/DB Controller'
const { DevAgent, devPorts } = await import(tools + '/lib/dev.mjs')
const { Ace } = await import(tools + '/lib/ace.mjs')
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const labels = {}
for (const l of readFileSync(fw + '/bench/build/dev-via.lbl', 'utf8').split('\n')) {
  const m = l.match(/^al ([0-9A-F]+) \.(\w+)/); if (m) labels[m[2]] = parseInt(m[1], 16)
}
const agent = DevAgent.open(), ace = Ace.open(devPorts().console)
async function basicReady(ms = 30000) {
  const until = Date.now() + ms
  for (;;) { try { if (String(await ace.value('6*7')).trim() === '42') return true } catch {} ; if (Date.now() > until) return false; await sleep(1000) }
}
try {
  for (const hz of process.argv.slice(2).map(Number)) {
    await agent.must('clock 1000000')
    await agent.must('switch gpio bus'); await agent.must('reset'); await sleep(3000)
    if (!(await basicReady(60000))) throw new Error('no BASIC prompt')
    await agent.must('load program DEV-VIA.PRG')
    await agent.must('stop')
    await ace.type('SYS 2060\r')
    await agent.must(`clock ${hz}`)
    await agent.must('run')
    const t = Date.now()
    await sleep(150)
    const during = (await agent.must('selftest', 30000)).selftest
    for (;;) {
      const d = await agent.command(`read ${labels.done} 1`)
      if (d.bytes === 'A5') break
      if (Date.now() - t > 20 * 60000) throw new Error('timeout')
      await sleep(200)
    }
    const r = Buffer.from((await agent.command(`read ${labels.results} ${labels.done - labels.results + 1}`)).bytes, 'hex')
    const at = (k, n = 1) => n === 2 ? r.readUInt16LE(labels[k] - labels.results) : r[labels[k] - labels.results]
    const st = during
    console.log(`${hz} Hz: misses ${at('misses', 2)} in ${at('passes', 2)} passes; timer ${at('timingMisses', 2)}/256 not 8 (last ${at('lastDiff')}); IFR $${at('ifr').toString(16)}; ${((Date.now() - t) / 1000).toFixed(0)} s; during: ${st.millis} ms, cycles ${st.cycles}, batches ${st.batches}, yields ${st.yields}, wakeLate ${st.worstWakeLate}, lead ${st.lowestLead}, CPU ${(st.cpuShare * 100).toFixed(1)}%, externals ${st.externals}, moved ${st.moves}, lateIdles ${st.lateIdles}, lateLatches ${st.lateLatches}, worstEnd ${st.worstEnd}`)
  }
} finally {
  try { await agent.must('switch gpio internal'); await agent.must('clock 1000000'); await agent.must('reset') } catch (e) { console.log('restore:', e.message) }
  agent.close(); ace.close()
}
